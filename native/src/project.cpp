// Project scan: walk the tree, analyse sources in parallel, then run build-system rules.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fnmatch.h>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_set>
#include "scanner.hpp"

namespace fs = std::filesystem;

namespace qnxport {
namespace {

bool readFile(const fs::path& p, std::string& out) {
  FILE* f = std::fopen(p.string().c_str(), "rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  long n = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  if (n < 0) { std::fclose(f); return false; }
  out.resize(size_t(n));
  size_t got = n ? std::fread(out.data(), 1, size_t(n), f) : 0;
  std::fclose(f);
  out.resize(got);
  return true;
}

bool isBuildFile(const std::string& name) {
  auto ends = [&](std::string_view s) { return name.size() >= s.size() && name.compare(name.size() - s.size(), s.size(), s) == 0; };
  return name == "CMakeLists.txt" || ends(".cmake") || name == "meson.build" || name == "Makefile" || name == "Makefile.am" ||
         name == "Makefile.in" || name == "makefile" || name == "GNUmakefile" || name == "configure.ac" || ends(".mk") ||
         name == "config.sub";
}

const std::unordered_set<std::string>& skipDirs() {
  static const std::unordered_set<std::string> s = {".git", ".hg", ".svn", "node_modules", "build", "dist", "out", ".cache", "CMakeFiles", ".vscode", ".idea"};
  return s;
}

bool wordAt(const std::string& s, size_t pos, size_t len) {
  auto w = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
  return (pos == 0 || !w(s[pos - 1])) && (pos + len >= s.size() || !w(s[pos + len]));
}

bool containsWord(const std::string& s, const std::string& word) {
  for (size_t p = s.find(word); p != std::string::npos; p = s.find(word, p + 1))
    if (wordAt(s, p, word.size())) return true;
  return false;
}

struct BuildFile { std::string rel, name, text; };

Finding buildFinding(const char* id, const std::string& file, int line, int col, int len) {
  Finding f;
  f.rule = ruleById(id);
  f.severity = f.rule->severity;
  f.file = file;
  f.line = line;
  f.col = col;
  f.endCol = col + std::max(1, len);
  return f;
}

/** Insert `link_libraries(<lib>)` for QNX right after project() in the top-level CMakeLists.txt. */
void cmakeLinkFix(const std::vector<BuildFile>& files, const char* lib, Finding& f) {
  for (const auto& b : files) {
    if (b.rel != "CMakeLists.txt") continue;
    const std::string& t = b.text;
    size_t p = std::string::npos;
    for (size_t q = 0; (q = t.find("project", q)) != std::string::npos; q += 7) {
      size_t k = q + 7;
      while (k < t.size() && (t[k] == ' ' || t[k] == '\t')) ++k;
      if (k < t.size() && t[k] == '(' && wordAt(t, q, 7)) { p = k; break; }
    }
    if (p == std::string::npos) return;
    int depth = 0;
    size_t e = p;
    for (; e < t.size(); ++e) {
      if (t[e] == '(') ++depth;
      else if (t[e] == ')' && --depth == 0) break;
    }
    if (e >= t.size()) return;
    size_t nl = t.find('\n', e);
    const bool eof = nl == std::string::npos;
    size_t at = eof ? t.size() : nl + 1;
    Fix x;
    x.label = std::string("Link ") + lib + " on QNX (CMakeLists.txt)";
    x.file = b.rel;
    x.begin = x.end = at;
    x.line = x.endLine = int(std::count(t.begin(), t.begin() + long(at), '\n'));
    const size_t lineStart = at == 0 ? 0 : (t.rfind('\n', at - 1) == std::string::npos ? 0 : t.rfind('\n', at - 1) + 1);
    x.col = x.endCol = eof ? int(at - lineStart) : 0;
    x.text = std::string(eof ? "\n" : "") + "if(CMAKE_SYSTEM_NAME STREQUAL \"QNX\")\n  link_libraries(" + lib + ")\nendif()\n";
    f.fixes.push_back(std::move(x));
    return;
  }
}

/** A QNX target, triple or compiler variant QNX 8.0 no longer ships: (position, length) or npos. */
std::pair<size_t, size_t> droppedTarget(const std::string& line) {
  for (const char* pat : {"gcc_ntoarmv7le", "ntoarmv7-", "armle-v7", "arm-unknown-nto-qnx", "i386-pc-nto-qnx", "i486-pc-nto-qnx",
                          "i586-pc-nto-qnx", "ntox86-"}) {
    size_t p = line.find(pat);
    if (p != std::string::npos) return {p, std::char_traits<char>::length(pat)};
  }
  // gcc_ntox86 but not gcc_ntox86_64; and any gcc_nto…_cpp variant
  for (size_t p = line.find("gcc_nto"); p != std::string::npos; p = line.find("gcc_nto", p + 1)) {
    size_t e = p;
    while (e < line.size() && (std::isalnum(static_cast<unsigned char>(line[e])) || line[e] == '_')) ++e;
    const std::string v = line.substr(p, e - p);
    const bool x86_32 = v == "gcc_ntox86" || v.rfind("gcc_ntox86_cpp", 0) == 0 || v.rfind("gcc_ntox86_gpp", 0) == 0;
    const bool dinkum = v.size() > 4 && v.compare(v.size() - 4, 4, "_cpp") == 0;
    if (x86_32 || dinkum) return {p, e - p};
  }
  return {std::string::npos, 0};
}

struct LibUse { const FileResult* user = nullptr; std::string file; int line = -1; };

/** Functions QNX keeps in libsocket (each checked with qcc: links with -lsocket, not without). */
bool inLibsocket(const std::string& fn) {
  static const std::unordered_set<std::string> s = {
      "socket", "bind", "connect", "accept", "accept4", "listen", "recv", "recvmsg", "recvfrom", "recvmmsg", "send", "sendmsg",
      "sendto", "sendmmsg", "getaddrinfo", "getnameinfo", "freeaddrinfo", "gai_strerror", "gethostbyname", "gethostbyname_r",
      "gethostbyaddr", "inet_pton", "inet_ntop", "inet_aton", "inet_addr", "inet_ntoa", "setsockopt", "getsockopt", "socketpair",
      "getifaddrs", "if_nametoindex", "if_indextoname", "shutdown", "getpeername", "getsockname", "getservbyname", "getprotobyname"};
  return s.count(fn) > 0;
}

/** QP067: configure-time checks for libsocket functions that will fail on QNX and switch a feature off. */
void silentChecks(const std::vector<BuildFile>& files, std::vector<Finding>& out) {
  auto lower = [](std::string t) { for (auto& c : t) c = char(std::tolower(static_cast<unsigned char>(c))); return t; };
  // Anywhere in the project: socket already added to the checks' link line?
  for (const auto& b : files) {
    std::istringstream in(b.text);
    for (std::string l; std::getline(in, l);) {
      const std::string lw = lower(l);
      if ((lw.find("cmake_required_libraries") != std::string::npos || lw.find("ac_search_libs") != std::string::npos ||
           lw.find("ac_check_lib") != std::string::npos || lw.find("find_library") != std::string::npos) && containsWord(l, "socket"))
        return;
    }
  }
  for (const auto& b : files) {
    const std::string t = lower(b.text);
    std::vector<std::pair<size_t, std::string>> hit;  // (offset, function)
    size_t first = std::string::npos;
    for (std::string_view fn : {"check_function_exists", "check_symbol_exists", "check_cxx_symbol_exists", "ac_check_funcs",
                                "ac_check_func", "ac_replace_funcs", "has_function"}) {
      for (size_t p = t.find(fn); p != std::string::npos; p = t.find(fn, p + 1)) {
        if (p > 0 && (std::isalnum(static_cast<unsigned char>(t[p - 1])) || t[p - 1] == '_')) continue;
        size_t q = p + fn.size();
        while (q < t.size() && (t[q] == ' ' || t[q] == '\t')) ++q;
        if (q >= t.size() || t[q] != '(') continue;
        // the first argument: one name, or a bracketed / spaced list (AC_CHECK_FUNCS([recvmsg sendmsg]))
        size_t e = q + 1;
        const bool list = fn.substr(0, 3) == "ac_";
        while (e < t.size() && t[e] != ')' && (list || (t[e] != ',' && t[e] != ' ' && t[e] != '\t' && t[e] != '\n')) && t[e] != ',') ++e;
        std::string arg = b.text.substr(q + 1, e - q - 1), w;
        for (size_t i = 0; i <= arg.size(); ++i) {
          const char c = i < arg.size() ? arg[i] : ' ';
          if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') { w += c; continue; }
          if (!w.empty() && inLibsocket(w) &&
              std::none_of(hit.begin(), hit.end(), [&](const auto& h) { return h.second == w; })) {
            hit.emplace_back(p, w);
            if (first == std::string::npos || p < first) first = p;
          }
          w.clear();
        }
      }
    }
    if (hit.empty()) continue;
    const int line = int(std::count(b.text.begin(), b.text.begin() + long(first), '\n'));
    const size_t ls = b.text.rfind('\n', first == 0 ? 0 : first - 1);
    const size_t lineStart = (first == 0 || ls == std::string::npos) ? 0 : ls + 1;
    out.push_back(buildFinding("QP067", b.rel, line, int(first - lineStart), 1));
    std::stable_sort(hit.begin(), hit.end());
    std::string names;
    for (size_t i = 0; i < hit.size(); ++i) names += (i ? ", " : "") + hit[i].second;
    out.back().note = "checked here without libsocket: " + names;
    const bool cmake = b.name == "CMakeLists.txt" || (b.name.size() > 6 && b.name.compare(b.name.size() - 6, 6, ".cmake") == 0);
    if (cmake) {
      Fix x;
      x.label = "Add libsocket to CMake's checks on QNX";
      x.file = b.rel;
      x.begin = x.end = lineStart;
      x.line = x.endLine = line;
      x.col = x.endCol = 0;
      x.text = "if(CMAKE_SYSTEM_NAME STREQUAL \"QNX\")\n  list(APPEND CMAKE_REQUIRED_LIBRARIES socket)\nendif()\n";
      out.back().fixes.push_back(std::move(x));
    }
  }
}

/** Tracks CMake if()/else() and Make ifeq/else blocks, to tell whether a line sits in a branch QNX never takes. */
struct BranchTracker {
  struct Frame { std::string cond; bool negated; };
  std::vector<Frame> stack;
  std::string target;  // Make: the rule whose recipe this line belongs to
  static std::string lower(std::string t) { for (auto& c : t) c = char(std::tolower(static_cast<unsigned char>(c))); return t; }
  void feed(const std::string& raw, bool cmake) {
    const size_t b = raw.find_first_not_of(" \t");
    if (b == std::string::npos) return;
    const std::string l = lower(raw.substr(b));
    auto starts = [&](const char* w) {
      const size_t n = std::char_traits<char>::length(w);
      return l.compare(0, n, w) == 0 && (l.size() == n || !(std::isalnum(static_cast<unsigned char>(l[n])) || l[n] == '_'));
    };
    if (cmake) {
      if (starts("if")) stack.push_back({l, false});
      else if (starts("elseif") && !stack.empty()) stack.back() = {l, false};
      else if (starts("else") && !stack.empty()) stack.back().negated = !stack.back().negated;
      else if (starts("endif") && !stack.empty()) stack.pop_back();
    } else {
      if (raw[0] != '\t') {  // a recipe line keeps its rule; anything else ends it
        target.clear();
        const size_t c = l.find(':');
        if (c != std::string::npos && c > 0 && (c + 1 >= l.size() || (l[c + 1] != '=' && l[c + 1] != ':')) && l.find('=') > c &&
            l.find('$') > c && l[0] != '.')
          target = l.substr(0, c);
      }
      if (starts("if")) stack.push_back({l, false});  // automake: if LINUX ... else ... endif
      else if (starts("ifeq") || starts("ifdef")) stack.push_back({l, false});
      else if (starts("ifneq") || starts("ifndef")) stack.push_back({l, true});
      else if (starts("else") && !stack.empty()) {
        const std::string rest = l.substr(4);
        if (rest.find("ifeq") != std::string::npos || rest.find("ifdef") != std::string::npos) stack.back() = {rest, false};
        else if (rest.find("ifneq") != std::string::npos || rest.find("ifndef") != std::string::npos) stack.back() = {rest, true};
        else stack.back().negated = !stack.back().negated;
      } else if (starts("endif") && !stack.empty()) stack.pop_back();
    }
  }
  /** True when an enclosing branch is for another OS (if(APPLE), ifeq ($(uname_S),Linux)) or excludes QNX. */
  bool excludesQnx() const {
    for (const auto& f : stack) {
      const bool qnx = f.cond.find("qnx") != std::string::npos;
      const bool neg = f.cond.find("not ") != std::string::npos || f.cond.find('!') != std::string::npos;
      if (qnx) { if (f.negated != (f.cond.find("not qnx") != std::string::npos || f.cond.find("not (qnx") != std::string::npos)) return true; continue; }
      if (f.negated || neg) continue;
      if (namesOtherOs(f.cond)) return true;
    }
    return !target.empty() && namesOtherOs(target);
  }
  static bool namesOtherOs(const std::string& t) {
    for (const char* os : {"linux", "apple", "darwin", "macos", "osx", "freebsd", "netbsd", "openbsd", "dragonfly", "bsd", "aix", "hpux",
                           "win32", "windows", "msvc", "mingw", "cygwin", "android", "sunos", "solaris", "illumos", "haiku", "emscripten", "ios"})
      for (size_t p = t.find(os); p != std::string::npos; p = t.find(os, p + 1))
        if (wordAt(t, p, std::char_traits<char>::length(os))) return true;
    return false;
  }
};

void buildRules(const std::vector<BuildFile>& files, const FileResult* socketUser, const std::string& socketFile, const LibUse& inotify,
                const LibUse& regex, std::vector<Finding>& out) {
  // QP065: inotify used but libfsnotify never linked
  if (inotify.user && !files.empty()) {
    bool linked = std::any_of(files.begin(), files.end(), [](const BuildFile& b) { return b.text.find("fsnotify") != std::string::npos; });
    if (!linked) {
      out.push_back(buildFinding("QP065", inotify.file, inotify.line, 0, 1));
      cmakeLinkFix(files, "fsnotify", out.back());
    }
  }
  // QP069: POSIX regex used but libregex never linked
  if (regex.user && !files.empty()) {
    bool linked = std::any_of(files.begin(), files.end(), [](const BuildFile& b) {
      return b.name != "config.sub" && (b.text.find("-lregex") != std::string::npos || containsWord(b.text, "regex"));
    });
    if (!linked) {
      out.push_back(buildFinding("QP069", regex.file, regex.line, 0, 1));
      cmakeLinkFix(files, "regex", out.back());
    }
  }
  // QP060: sockets used but libsocket never linked
  if (socketUser && !files.empty()) {
    bool linked = std::any_of(files.begin(), files.end(), [](const BuildFile& b) {
      return b.name != "config.sub" && (b.text.find("-lsocket") != std::string::npos || containsWord(b.text, "socket"));
    });
    if (!linked) {
      out.push_back(buildFinding("QP060", socketFile, socketUser->socketIncludeLine, 0, 1));
      cmakeLinkFix(files, "socket", out.back());
    }
  }
  silentChecks(files, out);
  // a project target called util (add_library(util ...)) is not libutil
  const bool utilTarget = std::any_of(files.begin(), files.end(), [](const BuildFile& b) {
    for (const char* d : {"add_library(util", "add_library( util", "add_executable(util"}) if (b.text.find(d) != std::string::npos) return true;
    return false;
  });
  for (const auto& b : files) {
    if (b.name == "config.sub") {  // QP063
      if (b.text.find("nto-qnx") == std::string::npos && b.text.find("qnx") == std::string::npos)
        out.push_back(buildFinding("QP063", b.rel, 0, 0, 1));
      continue;
    }
    const bool cmake = b.name == "CMakeLists.txt" || (b.name.size() > 6 && b.name.compare(b.name.size() - 6, 6, ".cmake") == 0);
    BranchTracker branches;
    const bool autoconf = b.name == "configure" || b.name == "configure.ac" || b.name == "configure.in" ||
                          (b.name.size() > 3 && b.name.compare(b.name.size() - 3, 3, ".m4") == 0);
    int ln = 0;
    size_t start = 0;
    while (start <= b.text.size()) {
      size_t nl = b.text.find('\n', start);
      std::string line = b.text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
      branches.feed(line, cmake);
      // QP061: -lpthread / -ldl / -lrt / -lutil, or CMake link_libraries(... pthread dl rt): no such library on QNX 8.0
      auto qp061 = [&](size_t p, size_t len) {
        out.push_back(buildFinding("QP061", b.rel, ln, int(p), int(len)));
        if (branches.excludesQnx()) {
          out.back().severity = Severity::Info;
          out.back().note = "inside a build branch QNX does not take (another OS, or NOT QNX)";
        } else if (autoconf) {
          out.back().severity = Severity::Info;
          out.back().note = "configure scripts usually add this for a specific host or after a library check; make sure the QNX host path does not";
        }
      };
      const size_t code = line.find_first_not_of(" \t");
      const bool comment = code != std::string::npos && (line[code] == '#' || line.compare(code, 3, "dnl") == 0);
      for (const char* lib : {"-lpthread", "-ldl", "-lrt", "-lutil"}) {
        if (comment) break;
        size_t p = line.find(lib);
        while (p != std::string::npos && !wordAt(line, p + 1, std::char_traits<char>::length(lib) - 1)) p = line.find(lib, p + 1);
        if (p != std::string::npos && line.rfind("$(filter", p) == std::string::npos) { qp061(p, std::char_traits<char>::length(lib)); break; }
      }
      if (cmake && line.find("link_libraries") != std::string::npos) {
        for (const char* lib : {"pthread", "dl", "rt", "util"}) {
          if (std::string(lib) == "util" && utilTarget) continue;
          for (size_t p = line.find(lib); p != std::string::npos; p = line.find(lib, p + 1)) {
            const size_t e = p + std::char_traits<char>::length(lib);
            // a bare library name, not -lpthread, ${dl}, Threads::Threads or a path
            if (wordAt(line, p, e - p) && (p == 0 || (line[p - 1] != '-' && line[p - 1] != '{' && line[p - 1] != ':' && line[p - 1] != '/' && line[p - 1] != '.')) &&
                (e >= line.size() || (line[e] != '}' && line[e] != ':' && line[e] != '/' && line[e] != '.'))) {
              qp061(p, e - p);
              break;
            }
          }
        }
      }
      // QP066: 32-bit QNX targets and the Dinkum C++ variant are gone in 8.0
      if (const auto [p, len] = droppedTarget(line); p != std::string::npos) out.push_back(buildFinding("QP066", b.rel, ln, int(p), int(len)));
      // QP064: gcc-driver options qcc rejects
      for (const char* opt : {"-static-libstdc++", "-static-libgcc"}) {
        size_t p = line.find(opt);
        if (p != std::string::npos) { out.push_back(buildFinding("QP064", b.rel, ln, int(p), int(std::char_traits<char>::length(opt)))); break; }
      }
      // QP068: CMAKE_SYSTEM_NAME MATCHES "Linux|Darwin|FreeBSD" without QNX
      if (cmake && line.find("CMAKE_SYSTEM_NAME") != std::string::npos) {
        const size_t m = line.find("MATCHES");
        // a generic Unix list (Linux plus Darwin or a BSD) in a build file that never considers QNX
        if (m != std::string::npos && b.text.find("QNX") == std::string::npos) {
          const bool lin = line.find("Linux", m) != std::string::npos;
          bool other = false;
          for (const char* os : {"Darwin", "FreeBSD", "NetBSD", "OpenBSD", "DragonFly", "SunOS"}) other |= line.find(os, m) != std::string::npos;
          if (lin && other) out.push_back(buildFinding("QP068", b.rel, ln, int(m), 7));
        }
      }
      // QP062: if(UNIX AND NOT APPLE)
      if (cmake) {
        std::string norm;
        for (char c : line) if (!std::isspace(static_cast<unsigned char>(c))) norm += char(std::toupper(static_cast<unsigned char>(c)));
        for (const char* pat : {"IF(UNIXANDNOTAPPLE)", "IF(NOTAPPLEANDUNIX)"}) {
          size_t p = norm.find(pat);
          const bool boundary = p != std::string::npos &&
              (p == 0 || !std::isalnum(static_cast<unsigned char>(norm[p - 1])) || (p >= 4 && norm.compare(p - 4, 4, "ELSE") == 0));
          if (boundary) {
            size_t col = line.find_first_not_of(" \t");
            out.push_back(buildFinding("QP062", b.rel, ln, int(col == std::string::npos ? 0 : col), int(line.size() - (col == std::string::npos ? 0 : col))));
            break;
          }
        }
      }
      if (nl == std::string::npos) break;
      start = nl + 1;
      ++ln;
    }
  }
}

/** .qnxportignore: one glob per line (fnmatch); a trailing '/' matches a directory prefix; '#' comments. */
class IgnoreList {
 public:
  explicit IgnoreList(const fs::path& root) {
    std::ifstream in(root / ".qnxportignore");
    for (std::string l; std::getline(in, l);) {
      while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
      size_t b = l.find_first_not_of(" \t");
      if (b == std::string::npos || l[b] == '#') continue;
      l = l.substr(b);
      if (l.rfind("./", 0) == 0) l = l.substr(2);
      if (!l.empty() && l[0] == '/') l = l.substr(1);
      pats_.push_back(l);
    }
  }
  bool ignored(const std::string& rel) const {
    for (const auto& p : pats_) {
      if (p.back() == '/') { if (rel.rfind(p, 0) == 0 || ("/" + rel).find("/" + p) != std::string::npos) return true; continue; }
      if (fnmatch(p.c_str(), rel.c_str(), 0) == 0) return true;
      const size_t slash = rel.rfind('/');
      if (p.find('/') == std::string::npos && fnmatch(p.c_str(), rel.c_str() + (slash == std::string::npos ? 0 : slash + 1), 0) == 0) return true;
    }
    return false;
  }
  bool empty() const { return pats_.empty(); }

 private:
  std::vector<std::string> pats_;
};

}  // namespace

bool isSourceFile(std::string_view name) {
  static const std::unordered_set<std::string_view> exts = {".c", ".h", ".cc", ".cpp", ".cxx", ".c++", ".hpp", ".hh", ".hxx", ".h++", ".inl", ".ipp", ".tcc", ".m", ".mm"};
  size_t dot = name.rfind('.');
  if (dot == std::string_view::npos) return false;
  std::string ext(name.substr(dot));
  for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
  return exts.count(ext) > 0;
}

std::string detectBuildSystem(const std::string& root) {
  auto has = [&](const char* f) { std::error_code ec; return fs::exists(fs::path(root) / f, ec); };
  if (has("CMakeLists.txt")) return "cmake";
  if (has("meson.build")) return "meson";
  if (has("configure.ac") || has("configure.in") || has("configure")) return "autotools";
  if (has("Makefile") || has("makefile") || has("GNUmakefile")) return "make";
  return "unknown";
}

ProjectScan scanProject(const std::string& root, unsigned threads) {
  const auto t0 = std::chrono::steady_clock::now();
  ProjectScan scan;
  scan.root = root;
  scan.buildSystem = detectBuildSystem(root);

  // 1. Collect files (sorted, so output is deterministic).
  std::vector<std::pair<std::string, fs::path>> sources;  // (relative, absolute)
  std::vector<BuildFile> buildFiles;
  std::vector<std::string> vendored;
  std::error_code ec;
  const fs::path base(root);
  const IgnoreList ignore(base);
  if (fs::is_regular_file(base, ec)) {
    sources.emplace_back(base.filename().string(), base);
  } else {
    for (fs::recursive_directory_iterator it(base, fs::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec)) {
      if (ec) { ec.clear(); continue; }
      const auto& p = it->path();
      const std::string name = p.filename().string();
      if (!ignore.empty()) {
        const bool dir = it->is_directory(ec);
        const std::string r = p.lexically_relative(base).generic_string() + (dir ? "/" : "");
        if (ignore.ignored(r)) { if (dir) it.disable_recursion_pending(); continue; }
      }
      if (it->is_directory(ec)) {
        static const std::unordered_set<std::string> vendorParents = {"deps", "third_party", "thirdparty", "3rdparty", "third-party",
                                                                      "external", "extern", "vendor", "contrib", "subprojects", "dependencies"};
        if (it.depth() <= 3 && vendorParents.count(p.parent_path().filename().string()))
          vendored.push_back(p.lexically_relative(base).generic_string());
        if (skipDirs().count(name) || name.rfind("build-qnx", 0) == 0 || name.rfind("cmake-build-", 0) == 0) it.disable_recursion_pending();
        continue;
      }
      if (!it->is_regular_file(ec)) continue;
      std::string rel = p.lexically_relative(base).generic_string();
      if (isBuildFile(name)) {
        BuildFile b{rel, name, {}};
        if (readFile(p, b.text)) buildFiles.push_back(std::move(b));
      } else if (isSourceFile(name)) {
        sources.emplace_back(std::move(rel), p);
      }
    }
  }
  std::sort(sources.begin(), sources.end());
  std::sort(buildFiles.begin(), buildFiles.end(), [](const BuildFile& a, const BuildFile& b) { return a.rel < b.rel; });

  // 2. Analyse sources in parallel.
  std::vector<FileResult> results(sources.size());
  std::atomic<size_t> next{0};
  std::atomic<unsigned long long> bytes{0};
  auto worker = [&] {
    std::string buf;
    for (size_t i; (i = next.fetch_add(1)) < sources.size();) {
      if (!readFile(sources[i].second, buf)) continue;
      bytes += buf.size();
      results[i] = scanSource(buf, sources[i].first);
    }
  };
  unsigned n = threads ? threads : std::max(1u, std::thread::hardware_concurrency());
  n = unsigned(std::min<size_t>(n, std::max<size_t>(1, sources.size())));
  std::vector<std::thread> pool;
  for (unsigned k = 1; k < n; ++k) pool.emplace_back(worker);
  worker();
  for (auto& th : pool) th.join();

  // 3. Merge, then project-level rules.
  const FileResult* socketUser = nullptr;
  std::string socketFile;
  LibUse inotify, regex;
  for (size_t i = 0; i < results.size(); ++i) {
    auto& r = results[i];
    if (!socketUser && r.socketIncludeLine >= 0 && r.platformFile.empty()) { socketUser = &r; socketFile = sources[i].first; }
    if (!inotify.user && r.inotifyIncludeLine >= 0 && r.platformFile.empty()) inotify = {&r, sources[i].first, r.inotifyIncludeLine};
    if (!regex.user && r.regexLine >= 0 && r.platformFile.empty()) regex = {&r, sources[i].first, r.regexLine};
    for (auto& f : r.findings) scan.findings.push_back(std::move(f));
  }
  buildRules(buildFiles, socketUser, socketFile, inotify, regex, scan.findings);
  // QP084: a project that defines IOV_MAX itself (nginx's ngx_posix_config.h) already handles QNX.
  for (size_t i = 0; i < results.size(); ++i) {
    if (!results[i].definesIovMax) continue;
    for (auto& f : scan.findings)
      if (f.rule->id == std::string_view("QP084") && !f.inactive && f.severity != Severity::Info) {
        f.severity = Severity::Info;
        f.note = "the project defines IOV_MAX itself in " + sources[i].first + "; check that the definition is used on QNX";
        f.fixes.clear();
      }
    break;
  }
  // QP087 across files: <sys/param.h> included somewhere (e.g. a config header), MIN()/MAX() used, defined nowhere.
  {
    bool param = false, defined = false, reported = false;
    int users = 0, first = -1;
    std::string names;
    for (size_t i = 0; i < results.size(); ++i) {
      param |= results[i].includesSysParam;
      const std::string& name = sources[i].first;  // a MIN() defined in a .c file serves only that file
      const auto dot = name.rfind('.');
      const std::string ext = dot == std::string::npos ? "" : name.substr(dot);
      defined |= results[i].definesMinMax && (ext == ".h" || ext == ".hpp" || ext == ".hh" || ext == ".hxx");
      if (results[i].minMaxLine >= 0 && results[i].platformFile.empty()) {
        if (++users <= 4) names += (names.empty() ? "" : ", ") + sources[i].first;
        if (first < 0) first = int(i);
      }
    }
    for (const auto& f : scan.findings) reported |= f.rule->id == std::string_view("QP087");
    if (param && !defined && !reported && first >= 0) {
      scan.findings.push_back(buildFinding("QP087", sources[size_t(first)].first, results[size_t(first)].minMaxLine, results[size_t(first)].minMaxCol, 3));
      scan.findings.back().note = "the project includes <sys/param.h> and never defines MIN()/MAX(); used in " + names + (users > 4 ? " and " + std::to_string(users - 4) + " more" : "");
    }
  }
  sortFindings(scan.findings);

  // 4. Dependencies that QNX has already ported (qnx-ports/build-files): use those instead of porting them again.
  {
    std::vector<NamedText> named;
    for (const auto& b : buildFiles) {
      named.push_back({b.rel, b.name, b.text});
      if (b.text.find("install(") != std::string::npos || b.text.find("install (") != std::string::npos ||
          b.text.find("\ninstall:") != std::string::npos)
        scan.hasInstallRules = true;
    }
    std::string gm;
    if (readFile(base / ".gitmodules", gm)) {
      for (size_t p = gm.find("path"); p != std::string::npos; p = gm.find("path", p + 4)) {
        size_t eq = gm.find('=', p), nl = gm.find('\n', p);
        if (eq == std::string::npos || (nl != std::string::npos && eq > nl)) continue;
        std::string v = gm.substr(eq + 1, (nl == std::string::npos ? gm.size() : nl) - eq - 1);
        while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(0, 1);
        while (!v.empty() && (v.back() == ' ' || v.back() == '\r' || v.back() == '\t')) v.pop_back();
        if (!v.empty()) vendored.push_back(v);
      }
    }
    std::sort(vendored.begin(), vendored.end());
    const fs::path abs = fs::absolute(base, ec).lexically_normal();
    std::string rootName = (abs.has_filename() ? abs.filename() : abs.parent_path().filename()).string();
    if (!fs::is_directory(base, ec)) rootName.clear();
    scan.qnxPorts = findQnxPorts(rootName, named, vendored);
  }

  scan.filesScanned = int(sources.size());
  scan.bytesScanned = bytes.load();
  scan.millis = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  return scan;
}

}  // namespace qnxport
