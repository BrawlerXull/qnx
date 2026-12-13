// Single-file analysis: lex, track the QNX view of the preprocessor, apply rules.
// Pure (no I/O, no threads) so it also compiles to WebAssembly for the VS Code extension.
#include <algorithm>
#include <cctype>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include "lexer.hpp"
#include "scanner.hpp"

namespace qnxport {
namespace {

// ------------------------------------------------------------ three-valued logic
enum class Tri : unsigned char { F, T, U };
Tri triNot(Tri a) { return a == Tri::T ? Tri::F : a == Tri::F ? Tri::T : Tri::U; }
Tri triAnd(Tri a, Tri b) {
  if (a == Tri::F || b == Tri::F) return Tri::F;
  if (a == Tri::U || b == Tri::U) return Tri::U;
  return Tri::T;
}
Tri triOr(Tri a, Tri b) {
  if (a == Tri::T || b == Tri::T) return Tri::T;
  if (a == Tri::U || b == Tri::U) return Tri::U;
  return Tri::F;
}

// ------------------------------------------------------------ what the QNX 8.0 compiler predefines
const std::unordered_set<std::string_view>& qnxDefined() {
  static const std::unordered_set<std::string_view> s = {"__QNX__", "__QNXNTO__", "__unix__", "__unix", "__ELF__", "__GNUC__"};
  return s;
}

const std::unordered_set<std::string_view>& linuxMacros() {
  static const std::unordered_set<std::string_view> s = {"__linux__", "__linux", "linux", "__gnu_linux__"};
  return s;
}

// Constants that are NOT defined on QNX 8.0 (each verified with a qcc probe), mapped to their rule.
const std::unordered_map<std::string_view, const char*>& flagRules() {
  static const std::unordered_map<std::string_view, const char*> m = [] {
    std::unordered_map<std::string_view, const char*> m;
    for (auto n : {"MAP_POPULATE", "MAP_HUGETLB", "MAP_NORESERVE", "MAP_GROWSDOWN", "O_DIRECT", "O_TMPFILE", "O_NOATIME", "O_PATH",
                   "MADV_DONTDUMP", "MADV_HUGEPAGE", "MADV_HWPOISON", "MFD_CLOEXEC", "MSG_MORE", "TCP_CORK", "SO_BINDTODEVICE",
                   "SO_PEERCRED", "IP_FREEBIND", "IP_TRANSPARENT", "AF_PACKET", "PF_PACKET", "F_SETPIPE_SZ", "F_GETPIPE_SZ",
                   "SOL_TCP", "IP_PKTINFO", "CLONE_NEWNS", "CLONE_NEWPID", "CLONE_NEWNET", "CLONE_NEWIPC", "CLONE_NEWUTS", "CLONE_NEWUSER", "CLONE_NEWCGROUP"})
      m[n] = "QP027";
    for (auto n : {"CLOCK_MONOTONIC_RAW", "CLOCK_BOOTTIME", "CLOCK_REALTIME_COARSE", "CLOCK_MONOTONIC_COARSE", "CLOCK_BOOTTIME_ALARM",
                   "CLOCK_REALTIME_ALARM"})
      m[n] = "QP043";
    m["UNIX_PATH_MAX"] = "QP046";
    m["SA_RESTART"] = "QP071";
    for (auto n : {"DT_DIR", "DT_REG", "DT_LNK", "DT_UNKNOWN", "DT_FIFO", "DT_SOCK", "DT_CHR", "DT_BLK"}) m[n] = "QP047";
    return m;
  }();
  return m;
}

/** Drop-in QNX clock for a Linux-only clock id, or null when there is none. */
const char* clockReplacement(std::string_view id) {
  if (id == "CLOCK_MONOTONIC_RAW" || id == "CLOCK_BOOTTIME" || id == "CLOCK_MONOTONIC_COARSE" || id == "CLOCK_BOOTTIME_ALARM")
    return "CLOCK_MONOTONIC";
  if (id == "CLOCK_REALTIME_COARSE" || id == "CLOCK_REALTIME_ALARM") return "CLOCK_REALTIME";
  if (id == "SOL_TCP") return "IPPROTO_TCP";
  return nullptr;
}

// Macros that are certainly NOT defined when compiling for QNX.
const std::unordered_set<std::string_view>& qnxUndefinedOs() {
  static const std::unordered_set<std::string_view> s = {
      "__linux__", "__linux", "linux", "__gnu_linux__", "__GLIBC__", "__GNU_LIBRARY__", "__APPLE__", "__MACH__",
      "_WIN32", "_WIN64", "__CYGWIN__", "__MINGW32__", "__MINGW64__", "_MSC_VER", "__FreeBSD__", "__NetBSD__",
      "__OpenBSD__", "__DragonFly__", "__sun", "__sun__", "__ANDROID__", "__EMSCRIPTEN__", "__HAIKU__", "_AIX",
      "__hpux", "__wasi__", "__Fuchsia__", "__GNU__", "__MVS__", "__OS400__", "__VXWORKS__", "__ZEPHYR__"};
  return s;
}

bool isPlatformMacro(std::string_view id) {
  return (qnxUndefinedOs().count(id) || qnxDefined().count(id)) && id != "__GNUC__" && id != "__ELF__";
}

// Words that, as a component of a macro name (split on '_'), mark a platform or a Linux-only
// feature: NGX_LINUX, HAVE_APPLE_MSG_X, HAVE_SYS_EPOLL_H, USE_INOTIFY, NGX_HAVE_CAPABILITIES...
// A configure step run for QNX would never define such a macro.
const std::unordered_set<std::string_view>& foreignWords() {
  static const std::unordered_set<std::string_view> s = {
      "LINUX", "DARWIN", "APPLE", "MACOS", "MACOSX", "OSX", "IOS", "WIN32", "WIN64", "WINDOWS", "MINGW", "MINGW32", "MINGW64",
      "CYGWIN", "MSVC", "FREEBSD", "NETBSD", "OPENBSD", "DRAGONFLY", "SOLARIS", "SUNOS", "ILLUMOS", "AIX", "HPUX", "ANDROID",
      "HAIKU", "HURD", "BSD", "OS390", "ZOS", "EMSCRIPTEN", "WASI", "FUCHSIA", "GLIBC",
      "EPOLL", "INOTIFY", "EVENTFD", "TIMERFD", "SIGNALFD", "PRCTL", "SYSINFO", "MEMFD", "GETRANDOM", "CAPABILITY",
      "CAPABILITIES", "SECCOMP", "NETLINK", "URING", "KQUEUE", "IOCP", "BPF", "EBPF"};
  return s;
}

/** Does a macro name look like a platform / Linux-feature switch? (never true for names mentioning QNX) */
bool foreignMacroName(std::string_view id) {
  bool foreign = false;
  size_t b = 0;
  while (b <= id.size()) {
    size_t e = id.find('_', b);
    if (e == std::string_view::npos) e = id.size();
    if (e > b) {
      std::string w(id.substr(b, e - b));
      for (auto& c : w) c = char(std::toupper(static_cast<unsigned char>(c)));
      if (w == "QNX" || w == "QNXNTO" || w == "NTO") return false;
      if (foreignWords().count(w)) foreign = true;
    }
    b = e + 1;
  }
  return foreign;
}

Tri definedOnQnx(std::string_view id) {
  if (qnxDefined().count(id)) return Tri::T;
  if (id == "IOV_MAX") return Tri::F;  // QNX <limits.h> #undefs it (UIO_MAXIOV instead)
  if (qnxUndefinedOs().count(id) || flagRules().count(id)) return Tri::F;
  if (id.substr(0, 4) == "SYS_" || id.substr(0, 5) == "__NR_") return Tri::F;  // Linux syscall numbers
  if (foreignMacroName(id)) return Tri::F;
  return Tri::U;
}

/** Is this file platform-specific by name (src/unix/linux.c, ae_epoll.c, ngx_darwin_config.h, msvc_compat/...)? */
std::string platformFileWord(std::string_view path) {
  std::string word;
  size_t b = 0;
  for (size_t i = 0; i <= path.size(); ++i) {
    const bool sep = i == path.size() || path[i] == '/' || path[i] == '\\' || path[i] == '.' || path[i] == '_' || path[i] == '-';
    if (!sep) continue;
    if (i > b) {
      std::string w(path.substr(b, i - b));
      for (auto& c : w) c = char(std::toupper(static_cast<unsigned char>(c)));
      if (w == "QNX" || w == "NTO" || w == "QNXNTO") return {};
      // path components also catch directories such as src/win/ and platform/mac/
      if (word.empty() && (foreignWords().count(w) || w == "WIN" || w == "MAC") && w != "GLIBC") word = w;
    }
    b = i + 1;
  }
  for (auto& c : word) c = char(std::tolower(static_cast<unsigned char>(c)));
  return word;
}

// ------------------------------------------------------------ rule tables
const Rule* R(std::string_view id) { return ruleById(id); }

const Rule* matchInclude(std::string_view h) {
  if (h == "hw/pci.h") return R("QP080");
  if (h == "sys/kernel.h" || h == "sys/proxy.h" || h == "sys/psinfo.h" || h == "sys/osinfo.h" || h == "sys/vc.h" || h == "i86.h" ||
      h == "sys/sendmx.h")
    return R("QP081");
  auto starts = [&](std::string_view p) { return h.substr(0, p.size()) == p; };
  // Every header listed here was verified absent from QNX SDP 8.0 (tools/verify).
  if (starts("linux/") || starts("asm/") || starts("asm-generic/")) return R("QP001");
  if (h == "sys/epoll.h") return R("QP002");
  if (h == "pty.h" || h == "util.h" || h == "libutil.h") return R("QP005");
  if (h == "elf.h" || h == "link.h") return R("QP010");
  if (h == "endian.h" || h == "byteswap.h") return R("QP052");
  if (h == "sys/prctl.h") return R("QP003");
  if (h == "sys/sysinfo.h") return R("QP004");
  if (h == "sys/syscall.h") return R("QP020");
  if (h == "sys/eventfd.h" || h == "sys/timerfd.h" || h == "sys/signalfd.h") return R("QP006");
  if (h == "sys/vfs.h" || h == "sys/statfs.h") return R("QP007");
  if (h == "sys/sendfile.h") return R("QP008");
  if (h == "execinfo.h") return R("QP009");
  if (h == "features.h" || starts("gnu/") || starts("bits/")) return R("QP011");
  if (h == "sys/fanotify.h") return R("QP012");
  if (h == "sys/capability.h") return R("QP013");
  if (h == "error.h") return R("QP014");
  if (h == "argp.h") return R("QP015");
  if (h == "liburing.h" || starts("liburing/")) return R("QP016");
  if (starts("systemd/")) return R("QP017");
  if (h == "sys/random.h") return R("QP018");
  if (h == "mntent.h") return R("QP019");
  return nullptr;
}

bool isSocketCall(std::string_view n) {
  static const std::unordered_set<std::string_view> s = {"socket", "bind", "listen", "accept", "connect", "send", "recv", "sendto",
                                                         "recvfrom", "sendmsg", "recvmsg", "setsockopt", "getsockopt", "shutdown",
                                                         "socketpair", "getsockname", "getpeername"};
  return s.count(n) > 0;
}

/** Headers that ship with the C/C++ toolchain or the OS (so cannot be a project header that pulls in <sys/socket.h>). */
bool isSystemHeader(std::string_view h) {
  static const std::unordered_set<std::string_view> s = {
      // C
      "assert.h", "complex.h", "ctype.h", "errno.h", "fenv.h", "float.h", "inttypes.h", "iso646.h", "limits.h", "locale.h", "math.h",
      "setjmp.h", "signal.h", "stdalign.h", "stdarg.h", "stdatomic.h", "stdbool.h", "stddef.h", "stdint.h", "stdio.h", "stdlib.h",
      "stdnoreturn.h", "string.h", "tgmath.h", "threads.h", "time.h", "uchar.h", "wchar.h", "wctype.h",
      // POSIX and common OS headers
      "pty.h", "util.h", "libutil.h", "elf.h", "link.h", "endian.h", "byteswap.h", "regex.h", "unix.h", "gulliver.h", "process.h",
      "glob.h", "fnmatch.h", "wordexp.h", "spawn.h", "sched.h", "semaphore.h", "mqueue.h", "aio.h", "iconv.h", "langinfo.h", "libgen.h",
      "aio.h", "cpio.h", "dirent.h", "dlfcn.h", "fcntl.h", "fnmatch.h", "ftw.h", "glob.h", "grp.h", "iconv.h", "langinfo.h", "libgen.h",
      "monetary.h", "mqueue.h", "netdb.h", "nl_types.h", "poll.h", "pthread.h", "pwd.h", "regex.h", "sched.h", "search.h", "semaphore.h",
      "spawn.h", "strings.h", "syslog.h", "tar.h", "termios.h", "ulimit.h", "unistd.h", "utime.h", "utmp.h", "utmpx.h", "wordexp.h",
      "malloc.h", "alloca.h", "getopt.h", "ifaddrs.h", "endian.h", "err.h", "paths.h", "resolv.h", "execinfo.h", "error.h", "mntent.h",
      "process.h", "devctl.h", "hw/inout.h", "sys/neutrino.h",
      // C++
      "algorithm", "any", "array", "atomic", "bitset", "cassert", "cctype", "cerrno", "cfloat", "chrono", "cinttypes", "climits", "cmath",
      "condition_variable", "cstdarg", "cstddef", "cstdint", "cstdio", "cstdlib", "cstring", "ctime", "deque", "exception", "filesystem",
      "fstream", "functional", "future", "iomanip", "ios", "iosfwd", "iostream", "istream", "iterator", "limits", "list", "locale", "map",
      "memory", "mutex", "new", "numeric", "optional", "ostream", "queue", "random", "ratio", "regex", "set", "shared_mutex", "sstream",
      "stack", "stdexcept", "streambuf", "string", "string_view", "system_error", "thread", "tuple", "type_traits", "typeinfo",
      "unordered_map", "unordered_set", "utility", "valarray", "variant", "vector", "csignal", "span", "bit", "charconv", "codecvt"};
  if (s.count(h)) return true;
  for (std::string_view p : {"sys/", "netinet/", "arpa/", "net/", "linux/", "asm/", "bits/", "machine/", "x86/", "aarch64/", "openssl/"})
    if (h.substr(0, p.size()) == p) return true;
  return false;
}

bool isSocketHeader(std::string_view h) {
  return h == "sys/socket.h" || h == "netdb.h" || h == "arpa/inet.h" || h == "netinet/in.h";
}

const std::unordered_map<std::string_view, const Rule*>& callRules() {
  static const std::unordered_map<std::string_view, const Rule*> m = [] {
    std::unordered_map<std::string_view, const Rule*> m;
    for (auto n : {"epoll_create", "epoll_create1", "epoll_ctl", "epoll_wait", "epoll_pwait", "epoll_pwait2"}) m[n] = R("QP021");
    for (auto n : {"eventfd", "eventfd_read", "eventfd_write", "timerfd_create", "timerfd_settime", "timerfd_gettime", "signalfd"}) m[n] = R("QP022");
    for (auto n : {"sched_setaffinity", "sched_getaffinity", "pthread_setaffinity_np", "pthread_getaffinity_np"}) m[n] = R("QP023");
    for (auto n : {"pci_attach", "pci_attach_device", "pci_find_device"}) m[n] = R("QP080");
    for (auto n : {"qnx_spawn", "qnx_getclock", "qnx_osinfo", "qnx_proxy_attach", "qnx_name_attach", "getprio", "setprio"}) m[n] = R("QP081");
    m["MsgKeyData"] = R("QP082");
    for (auto n : {"bzero", "bcopy", "bcmp"}) m[n] = R("QP086");
    for (auto n : {"sysinfo", "get_nprocs", "get_nprocs_conf", "get_phys_pages", "get_avphys_pages"}) m[n] = R("QP004");
    for (auto n : {"getrandom", "getentropy", "arc4random", "arc4random_buf", "arc4random_uniform"}) m[n] = R("QP024");
    for (auto n : {"malloc_trim", "malloc_info", "malloc_stats"}) m[n] = R("QP025");
    for (auto n : {"clone", "clone3", "unshare", "setns", "pivot_root"}) m[n] = R("QP026");
    for (auto n : {"memfd_create"}) m[n] = R("QP028");
    for (auto n : {"fallocate", "fallocate64"}) m[n] = R("QP029");
    for (auto n : {"sched_getcpu", "getcpu"}) m[n] = R("QP030");
    for (auto n : {"getauxval"}) m[n] = R("QP031");
    for (auto n : {"splice", "vmsplice", "copy_file_range"}) m[n] = R("QP032");
    for (auto n : {"pidfd_open", "pidfd_send_signal", "pidfd_getfd"}) m[n] = R("QP033");
    for (auto n : {"dup3"}) m[n] = R("QP034");
    for (auto n : {"preadv", "pwritev", "preadv2", "pwritev2"}) m[n] = R("QP035");
    for (auto n : {"syncfs"}) m[n] = R("QP036");
    for (auto n : {"readahead"}) m[n] = R("QP037");
    for (auto n : {"capset", "capget", "cap_get_proc", "cap_set_proc"}) m[n] = R("QP038");
    for (auto n : {"sd_notify", "sd_notifyf", "sd_journal_print", "sd_journal_send", "sd_booted"}) m[n] = R("QP039");
    for (auto n : {"FD_SET"}) m[n] = R("QP045");
    return m;
  }();
  return m;
}

struct PathPrefix { std::string_view prefix; const char* rule; };
// qnxport-ignore-begin QP040,QP041,QP042 (this table lists the paths the rules look for)
const PathPrefix PATHS[] = {
    {"/proc/self/exe", "QP040"}, {"/proc/self/maps", "QP040"}, {"/proc/self/status", "QP040"}, {"/proc/self/fd", "QP040"},
    {"/proc/meminfo", "QP040"},  {"/proc/cpuinfo", "QP040"},   {"/proc/stat", "QP040"},        {"/proc/loadavg", "QP040"},
    {"/proc/sys/", "QP040"},     {"/proc/mounts", "QP040"},    {"/sys/class/", "QP041"},       {"/sys/devices/", "QP041"},
    {"/sys/bus/", "QP041"},      {"/sys/kernel/", "QP041"},    {"/sys/fs/", "QP041"},          {"/dev/shm/", "QP042"},
};
// qnxport-ignore-end

// ------------------------------------------------------------ position mapping
class LineMap {
 public:
  explicit LineMap(std::string_view s) : s_(s) {
    starts_.push_back(0);
    for (size_t i = 0; i < s.size(); ++i) if (s[i] == '\n') starts_.push_back(i + 1);
  }
  int line(size_t pos) const { return int(std::upper_bound(starts_.begin(), starts_.end(), pos) - starts_.begin()) - 1; }
  /** UTF-16 column of byte offset pos on its line. */
  int col(size_t pos) const { return utf16(starts_[size_t(line(pos))], pos); }
  int utf16(size_t b, size_t e) const {
    int n = 0;
    for (size_t i = b; i < e && i < s_.size(); ++i) {
      unsigned char c = static_cast<unsigned char>(s_[i]);
      if ((c & 0xC0) != 0x80) n += (c >= 0xF0) ? 2 : 1;
    }
    return n;
  }
  std::string_view lineText(int ln) const {
    size_t b = starts_[size_t(ln)];
    size_t e = size_t(ln) + 1 < starts_.size() ? starts_[size_t(ln) + 1] - 1 : s_.size();
    auto t = s_.substr(b, e - b);
    if (!t.empty() && t.back() == '\r') t.remove_suffix(1);
    return t;
  }

 private:
  std::string_view s_;
  std::vector<size_t> starts_;
};

// ------------------------------------------------------------ #if expression evaluation (QNX view)
class CondEval {
 public:
  CondEval(const std::vector<Token>& t, size_t b, size_t e) : t_(t), i_(b), e_(e) {}
  Tri run() {
    Tri v = orExpr();
    return i_ == e_ ? v : Tri::U;  // trailing junk → unknown
  }

 private:
  const std::vector<Token>& t_;
  size_t i_, e_;
  bool is(std::string_view p) const { return i_ < e_ && t_[i_].kind == Tok::Punct && t_[i_].text == p; }

  Tri orExpr() {
    Tri v = andExpr();
    while (is("||")) { ++i_; v = triOr(v, andExpr()); }
    return v;
  }
  Tri andExpr() {
    Tri v = relExpr();
    while (is("&&")) { ++i_; v = triAnd(v, relExpr()); }
    return v;
  }
  // Any arithmetic / comparison makes the value unknown (we only reason about definedness).
  Tri relExpr() {
    Tri v = unary();
    static constexpr std::string_view ops[] = {"==", "!=", "<", ">", "<=", ">=", "+", "-", "*", "/", "%", "&", "|", "^", "<<", ">>", "?", ":"};
    bool any = false;
    while (i_ < e_ && t_[i_].kind == Tok::Punct && std::find(std::begin(ops), std::end(ops), t_[i_].text) != std::end(ops)) {
      ++i_;
      unary();
      any = true;
    }
    return any ? Tri::U : v;
  }
  Tri unary() {
    if (is("!")) { ++i_; return triNot(unary()); }
    if (is("(")) {
      ++i_;
      Tri v = orExpr();
      if (is(")")) ++i_;
      return v;
    }
    if (i_ >= e_) return Tri::U;
    const Token& tk = t_[i_++];
    if (tk.kind == Tok::Number) {
      std::string_view n = tk.text;
      while (!n.empty() && (n.back() == 'u' || n.back() == 'U' || n.back() == 'l' || n.back() == 'L')) n.remove_suffix(1);
      if (n == "0") return Tri::F;
      bool digits = !n.empty() && std::all_of(n.begin(), n.end(), [](char c) { return c >= '0' && c <= '9'; });
      return digits ? Tri::T : Tri::U;
    }
    if (tk.kind == Tok::Ident) {
      if (tk.text == "defined") {
        bool paren = is("(");
        if (paren) ++i_;
        Tri v = Tri::U;
        if (i_ < e_ && t_[i_].kind == Tok::Ident) v = definedOnQnx(t_[i_++].text);
        if (paren && is(")")) ++i_;
        return v;
      }
      if (tk.text == "__has_include" || tk.text == "__has_include_next") return hasInclude();
      if (is("(")) { skipParens(); return Tri::U; }  // function-like macro
      if (tk.text == "true") return Tri::T;
      if (tk.text == "false") return Tri::F;
      // Plain identifier: undefined identifiers evaluate to 0 in #if.
      Tri d = definedOnQnx(tk.text);
      return d == Tri::F ? Tri::F : (d == Tri::T && tk.text != "__GNUC__") ? Tri::T : Tri::U;
    }
    return Tri::U;
  }
  void skipParens() {
    int depth = 0;
    do {
      if (is("(")) ++depth;
      else if (is(")")) --depth;
      ++i_;
    } while (i_ < e_ && depth > 0);
  }
  Tri hasInclude() {
    if (!is("(")) return Tri::U;
    size_t b = i_;
    skipParens();
    // Rebuild the header name from the tokens between the parens.
    std::string h;
    for (size_t k = b + 1; k + 1 < i_; ++k) {
      auto x = t_[k].text;
      if (x == "<" || x == ">") continue;
      if (t_[k].kind == Tok::String && x.size() >= 2) x = x.substr(1, x.size() - 2);
      h += x;
    }
    const Rule* r = matchInclude(h);
    return (r && r->severity == Severity::Error) ? Tri::F : Tri::U;
  }
};

// ------------------------------------------------------------ the analysis pass
struct Frame {
  Tri cur;              // is the current branch compiled on QNX?
  Tri anyTaken;         // has an earlier branch of this chain been taken?
  bool mentionsPlatform = false;
  std::vector<std::string_view> tested;  // macros the current branch's condition tests positively (#ifdef X, defined(X) && …)
};

/** Words of an identifier or header name, upper-cased: "MADV_DONTDUMP" → {MADV, DONTDUMP}. */
std::vector<std::string> wordsOf(std::string_view s) {
  std::vector<std::string> out;
  std::string w;
  for (size_t i = 0; i <= s.size(); ++i) {
    if (i < s.size() && std::isalnum(static_cast<unsigned char>(s[i]))) { w += char(std::toupper(static_cast<unsigned char>(s[i]))); continue; }
    if (!w.empty()) out.push_back(std::move(w));
    w.clear();
  }
  return out;
}

/** A QNX 7 network-stack process or driver name in a string ("io-pkt-v6-hc", "/sbin/io-pkt…", "devnp-e1000.so"), not prose about it. */
bool mentionsIoPkt(std::string_view s) {
  for (size_t p = s.find("io-pkt"); p != std::string_view::npos; p = s.find("io-pkt", p + 1)) {
    const bool atStart = p == 0 || s[p - 1] == '/' || s[p - 1] == '"';
    const bool binary = s.substr(p + 6, 2) == "-v";  // io-pkt-v4, io-pkt-v4-hc, io-pkt-v6-hc
    if (atStart || binary) return true;
  }
  for (size_t p = s.find("devnp-"); p != std::string_view::npos; p = s.find("devnp-", p + 1)) {
    if (p + 6 >= s.size() || !std::isalnum(static_cast<unsigned char>(s[p + 6]))) continue;  // "devnp-*.so" in prose is not a driver
    const size_t e = s.find_first_of(" \t\"'", p);
    if (s.substr(p, e == std::string_view::npos ? std::string_view::npos : e - p).find(".so") != std::string_view::npos) return true;
  }
  return false;
}

/** Identifiers that can precede a call without making it a declaration (`return f(x)`, `else f(x)`). */
bool isStatementKeyword(std::string_view w) {
  static const std::unordered_set<std::string_view> s = {"return", "else", "do", "case", "goto", "sizeof", "throw", "co_return",
                                                          "co_await", "co_yield", "typeof", "decltype", "alignof", "__typeof__", "defined", "new", "delete"};
  return s.count(w) > 0;
}

/** Autoconf/CMake-style feature-test macro: HAVE_X, PROJECT_HAVE_X. */
bool isFeatureMacro(std::string_view n) { return n.substr(0, 5) == "HAVE_" || n.find("_HAVE_") != std::string_view::npos; }

class Analyzer {
 public:
  Analyzer(std::string_view text, const std::string& file) : text_(text), file_(file), lines_(text), toks_(lex(text)) {}

  FileResult run() {
    for (size_t k = 0; k < toks_.size(); ++k) {
      const Token& t = toks_[k];
      if (t.kind != Tok::Ident) continue;
      if (t.text == "__QNX__" || t.text == "__QNXNTO__") mentionsQnx_ = true;
      if (t.text == "_QNX_SOURCE") mentionsQnxSource_ = true;
      if (t.text == "pthread_atfork") hasAtfork_ = true;
      if (k >= 2 && toks_[k - 1].text == "define" && toks_[k - 2].kind == Tok::Hash) {
        if (t.text == "MIN" || t.text == "MAX") definesMinMax_ = true;
        if (t.text == "FD_SETSIZE") definesFdSetsize_ = true;
        if (t.text == "IOV_MAX") res_.definesIovMax = true;
        definedNames_.insert(t.text);
      }
      // `size_t splice(size_t k)` declares a function; calls to a function this file declares are calls to that function.
      if (k > 0 && k + 1 < toks_.size() && toks_[k + 1].text == "(" && toks_[k - 1].kind == Tok::Ident && !isStatementKeyword(toks_[k - 1].text))
        localFns_.insert(t.text);
    }
    size_t i = 0;
    while (i < toks_.size()) {
      if (toks_[i].kind == Tok::Hash) i = directive(i);
      else { code(i, i + 1); ++i; }
    }
    // QP044: socket calls in a file that never includes <sys/socket.h> itself.
    if (socketCallPos_ != std::string_view::npos && !includesSysSocket_) {
      add(R("QP044"), socketCallPos_, socketCallLen_);
      const bool atEof = includeInsertPos_ == text_.size() && !text_.empty() && text_.back() != '\n';
      fix("Add #include <sys/socket.h>", includeInsertPos_, includeInsertPos_,
          std::string(atEof ? "\n" : "") + "#include <sys/socket.h>\n");
      if (hasLocalIncludes_) {  // it may arrive through a project header: lower confidence
        res_.findings.back().severity = Severity::Info;
        res_.findings.back().note = "this file includes project headers; check whether one of them includes <sys/socket.h>";
      }
    }
    // QP054: struct timeval / fd_set with none of the QNX headers that declare them
    if (timevalPos_ != std::string_view::npos && !includesTimeval_) {
      add(R("QP054"), timevalPos_, timevalLen_);
      const bool atEof = includeInsertPos_ == text_.size() && !text_.empty() && text_.back() != '\n';
      fix("Add #include <sys/time.h>", includeInsertPos_, includeInsertPos_, std::string(atEof ? "\n" : "") + "#include <sys/time.h>\n");
      auto ends = [&](std::string_view e) { return file_.size() >= e.size() && file_.compare(file_.size() - e.size(), e.size(), e) == 0; };
      const bool header = ends(".h") || ends(".hpp") || ends(".hh") || ends(".hxx");
      if (hasLocalIncludes_ || header) {
        res_.findings.back().severity = Severity::Info;
        res_.findings.back().note = header ? "a header may rely on the file that includes it" : "this file includes project headers; check whether one of them includes <sys/time.h>";
      }
    }
    // QP087: MIN()/MAX() expected from <sys/param.h>
    if (minMaxPos_ != std::string_view::npos && includesSysParam_ && !definesMinMax_) add(R("QP087"), minMaxPos_, 3);
    res_.definesMinMax = definesMinMax_;
    res_.includesSysParam = includesSysParam_;
    if (minMaxPos_ != std::string_view::npos && !definesMinMax_) { res_.minMaxLine = lines_.line(minMaxPos_); res_.minMaxCol = lines_.col(minMaxPos_); }
    // QP091: fork() in a file that also locks mutexes, without pthread_atfork()
    if (forkPos_ != std::string_view::npos && locksMutex_ && !hasAtfork_) add(R("QP091"), forkPos_, 4);
    applySuppressions();
    if (std::string w = platformFileWord(file_); !w.empty()) {
      res_.platformFile = w;
      for (auto& f : res_.findings) {
        if (f.inactive) continue;
        f.inactive = true;
        f.why = Why::PlatformFile;
        f.severity = Severity::Info;
        f.note = "file name marks it as " + w + "-specific; build systems normally compile it only for that platform";
        f.fixes.clear();
      }
    }
    return std::move(res_);
  }

 private:
  std::string_view text_;
  const std::string& file_;
  LineMap lines_;
  std::vector<Token> toks_;
  std::vector<Frame> stack_;
  bool mentionsQnx_ = false;
  bool reportedGuard_ = false;
  bool inDefine_ = false;
  bool includesSysSocket_ = false;
  bool hasLocalIncludes_ = false;
  size_t includeInsertPos_ = 0;
  std::unordered_set<std::string_view> localFns_;  // functions this file declares or defines
  size_t includeDepth_ = size_t(-1);
  size_t socketCallPos_ = std::string_view::npos, socketCallLen_ = 0;
  size_t minMaxPos_ = std::string_view::npos, forkPos_ = std::string_view::npos;
  bool includesSysParam_ = false, definesMinMax_ = false, definesFdSetsize_ = false;
  bool reportedFdSetsize_ = false, includesTimeval_ = false;
  std::unordered_set<std::string_view> definedNames_;  // every macro this file #defines (a fallback for a missing constant)
  bool isC_ = file_.size() >= 2 && file_.compare(file_.size() - 2, 2, ".c") == 0;
  size_t timevalPos_ = std::string_view::npos, timevalLen_ = 0;
  bool locksMutex_ = false, hasAtfork_ = false, mentionsQnxSource_ = false, reportedStrict_ = false;
  FileResult res_;

  // ---- suppression comments ---------------------------------------------------------
  //   // qnxport-ignore [QP001,QP040]            this line
  //   // qnxport-ignore-next-line [ids]          the next line
  //   // qnxport-ignore-begin [ids] ... // qnxport-ignore-end
  //   // qnxport-ignore-file [ids]               the whole file
  struct Suppression { int from, to; std::vector<std::string> ids; };

  void applySuppressions() {
    static constexpr std::string_view key = "qnxport-ignore";
    std::vector<Suppression> sup;
    std::vector<std::pair<int, std::vector<std::string>>> open;  // begin markers
    for (size_t p = text_.find(key); p != std::string_view::npos; p = text_.find(key, p + key.size())) {
      const int ln = lines_.line(p);
      size_t e = p + key.size();
      std::string_view kind;
      for (std::string_view k : {"-next-line", "-begin", "-end", "-file"})
        if (text_.substr(e, k.size()) == k) { kind = k; e += k.size(); break; }
      // optional rule ids: QPnnn separated by commas/spaces, up to end of line
      std::vector<std::string> ids;
      const size_t eol = std::min(text_.find('\n', e), text_.size());
      std::string_view rest = text_.substr(e, eol - e);
      for (size_t k = rest.find("QP"); k != std::string_view::npos; k = rest.find("QP", k + 2))
        if (k + 5 <= rest.size()) ids.emplace_back(rest.substr(k, 5));
      if (kind.empty()) sup.push_back({ln, ln, ids});
      else if (kind == "-next-line") sup.push_back({ln + 1, ln + 1, ids});
      else if (kind == "-file") sup.push_back({0, 1 << 30, ids});
      else if (kind == "-begin") open.push_back({ln, ids});
      else if (!open.empty()) { sup.push_back({open.back().first, ln, open.back().second}); open.pop_back(); }
    }
    for (auto& o : open) sup.push_back({o.first, 1 << 30, o.second});
    if (sup.empty()) return;
    auto suppressed = [&](const Finding& f) {
      for (const auto& x : sup) {
        if (f.line < x.from || f.line > x.to) continue;
        if (x.ids.empty()) return true;
        for (const auto& id : x.ids) if (id == f.rule->id) return true;
      }
      return false;
    };
    auto& v = res_.findings;
    v.erase(std::remove_if(v.begin(), v.end(), suppressed), v.end());
  }

  Tri state() const {
    Tri s = Tri::T;
    for (const auto& f : stack_) s = triAnd(s, f.cur);
    return s;
  }

  void add(const Rule* r, size_t pos, size_t len, std::string note = {}) {
    Finding f;
    f.rule = r;
    f.file = file_;
    f.line = lines_.line(pos);
    f.col = lines_.col(pos);
    f.endCol = f.col + std::max(1, lines_.utf16(pos, pos + len));
    f.inactive = state() == Tri::F;
    if (f.inactive) f.why = Why::Preprocessor;
    f.severity = f.inactive ? Severity::Info : r->severity;
    f.note = std::move(note);
    if (!f.inactive && r->kind != Kind::Preprocessor) {
      if (std::string_view g = featureGuard(pos, len); !g.empty()) {
        f.severity = Severity::Info;
        f.why = Why::FeatureGuard;
        f.note = "guarded by " + std::string(g) + ": on QNX that feature check fails and the code is left out";
      }
    }
    res_.findings.push_back(std::move(f));
  }

  /** Macros (of unknown value on QNX) that a branch condition tests positively: `#ifdef X`, `#if defined(X) && Y`. */
  std::vector<std::string_view> positiveTests(std::string_view directive, size_t b, size_t e) const {
    std::vector<std::string_view> out;
    auto unknown = [&](std::string_view n) { return definedOnQnx(n) == Tri::U; };
    if (directive == "ifdef" || directive == "elifdef") {
      if (b < e && toks_[b].kind == Tok::Ident && unknown(toks_[b].text)) out.push_back(toks_[b].text);
      return out;
    }
    if (directive != "if" && directive != "elif") return out;
    for (size_t k = b; k < e; ++k) {
      if (toks_[k].kind != Tok::Ident || toks_[k].text == "defined" || !unknown(toks_[k].text)) continue;
      auto is = [&](size_t j, std::string_view s) { return j >= b && j < e && toks_[j].text == s; };
      const bool negated = (k >= 1 && is(k - 1, "!")) || (k >= 2 && is(k - 1, "defined") && is(k - 2, "!")) ||
                           (k >= 3 && is(k - 1, "(") && is(k - 2, "defined") && is(k - 3, "!")) || (k >= 2 && is(k - 1, "(") && is(k - 2, "!"));
      if (!negated) out.push_back(toks_[k].text);
    }
    return out;
  }

  /**
   * A feature check guarding the finding at [pos, pos+len): a positively tested HAVE_X macro, or a tested macro that
   * names the same feature as the flagged token (JEMALLOC_MADVISE_DONTDUMP guarding MADV_DONTDUMP). On QNX such a check
   * fails, so the code is left out.
   */
  std::string_view featureGuard(size_t pos, size_t len) const {
    std::vector<std::string> tokWords;
    for (auto it = stack_.rbegin(); it != stack_.rend(); ++it) {
      if (it->cur == Tri::F) continue;
      for (std::string_view m : it->tested) {
        const auto mw = wordsOf(m);
        if (std::any_of(mw.begin(), mw.end(), [](const std::string& w) { return w == "QNX" || w == "NTO" || w == "QNXNTO"; })) continue;
        if (isFeatureMacro(m)) return m;
        if (tokWords.empty()) tokWords = wordsOf(text_.substr(pos, len));
        for (const auto& w : mw)
          if (w.size() >= 4 && std::find(tokWords.begin(), tokWords.end(), w) != tokWords.end()) return m;
      }
    }
    return {};
  }

  /** Attach a fix to the finding just added (never to compiled-out code). */
  void fix(std::string label, size_t b, size_t e, std::string text) {
    if (res_.findings.empty() || res_.findings.back().inactive) return;
    Fix x;
    x.label = std::move(label);
    x.begin = b;
    x.end = e;
    x.line = lines_.line(b);
    x.col = lines_.col(b);
    x.endLine = lines_.line(e);
    x.endCol = lines_.col(e);
    x.text = std::move(text);
    res_.findings.back().fixes.push_back(std::move(x));
  }

  // `sun_path` used with the Linux size 108 in the same statement.
  void sunPath(size_t k) {
    for (size_t m = k; m < toks_.size() && m < k + 24; ++m) {
      if (toks_[m].kind == Tok::Punct && (toks_[m].text == ";" || toks_[m].text == "{")) break;
      if (toks_[m].kind == Tok::Number && toks_[m].text == "108") { add(R("QP046"), toks_[k].pos, toks_[k].text.size()); return; }
    }
    for (size_t m = k; m > 0 && m + 24 > k; --m) {
      if (toks_[m - 1].kind == Tok::Punct && (toks_[m - 1].text == ";" || toks_[m - 1].text == "{" || toks_[m - 1].text == "}")) break;
      if (toks_[m - 1].kind == Tok::Number && toks_[m - 1].text == "108") { add(R("QP046"), toks_[k].pos, toks_[k].text.size()); return; }
    }
  }

  // QP053: `#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__linux__)`: a Unix list that leaves QNX out.
  void platformList(size_t i, size_t cb, size_t end, Tri c) {
    static const std::unordered_set<std::string_view> unixes = {
        "__linux__", "__linux", "linux", "__gnu_linux__", "__APPLE__", "__MACH__", "__FreeBSD__", "__NetBSD__", "__OpenBSD__",
        "__DragonFly__", "__sun", "__sun__", "_AIX", "__hpux", "__CYGWIN__", "__HAIKU__", "__GNU__", "__ANDROID__", "__FreeBSD_kernel__"};
    if (c != Tri::F) return;
    bool orOp = false;
    std::vector<std::string_view> named;
    for (size_t k = cb; k < end; ++k) {
      const auto& t = toks_[k];
      if (t.kind == Tok::Punct && t.text == "||") orOp = true;
      if (t.kind != Tok::Ident) continue;
      if (t.text == "__QNX__" || t.text == "__QNXNTO__" || t.text == "__unix__" || t.text == "__unix" || t.text == "unix" ||
          t.text == "_POSIX_VERSION")
        return;
      if (unixes.count(t.text) && std::find(named.begin(), named.end(), t.text) == named.end()) named.push_back(t.text);
    }
    if (!orOp || named.size() < 2) return;
    if (!res_.findings.empty() && res_.findings.back().rule->id == std::string_view("QP050") &&
        res_.findings.back().line == lines_.line(toks_[i].pos))
      return;  // QP050 already speaks for this line
    auto lt = lines_.lineText(lines_.line(toks_[i].pos));
    while (!lt.empty() && (lt.back() == ' ' || lt.back() == '\t' || lt.back() == '\\')) lt.remove_suffix(1);
    const size_t lineStart = size_t(lt.data() - text_.data());
    std::string list;
    for (auto n : named) list += (list.empty() ? "" : ", ") + std::string(n);
    add(R("QP053"), toks_[i].pos, lineStart + lt.size() - toks_[i].pos, "names " + list + "; QNX takes the other branch");
    res_.findings.back().inactive = false;
    res_.findings.back().why = Why::None;
    res_.findings.back().severity = R("QP053")->severity;
  }

  // `#define _XOPEN_SOURCE` / `_POSIX_C_SOURCE`: QP083 (value QNX rejects), QP090 (hides QNX extensions).
  void featureMacro(size_t i, size_t cb, size_t end) {
    if (cb >= end || toks_[cb].kind != Tok::Ident) return;
    const std::string_view n = toks_[cb].text;
    if (n != "_XOPEN_SOURCE" && n != "_POSIX_C_SOURCE") return;
    const Token& nt = toks_[cb];
    if (n == "_XOPEN_SOURCE") {
      const bool ok = cb + 2 == end && toks_[cb + 1].kind == Tok::Number &&
                      (toks_[cb + 1].text == "500" || toks_[cb + 1].text == "600" || toks_[cb + 1].text == "700");
      if (!ok) {
        add(R("QP083"), nt.pos, nt.text.size());
        if (cb + 1 == end) fix("Define _XOPEN_SOURCE as 700", nt.pos + nt.text.size(), nt.pos + nt.text.size(), " 700");
        else if (cb + 2 == end && toks_[cb + 1].kind == Tok::Number)
          fix("Define _XOPEN_SOURCE as 700", toks_[cb + 1].pos, toks_[cb + 1].pos + toks_[cb + 1].text.size(), "700");
      }
    }
    if (!mentionsQnxSource_ && !reportedStrict_ && state() != Tri::F) {
      reportedStrict_ = true;
      add(R("QP090"), toks_[i].pos, nt.pos + nt.text.size() - toks_[i].pos);
      size_t nl = text_.find('\n', nt.pos);
      size_t at = nl == std::string_view::npos ? text_.size() : nl + 1;
      fix("Also define _QNX_SOURCE", at, at, std::string(nl == std::string_view::npos ? "\n" : "") + "#define _QNX_SOURCE\n");
    }
  }

  static bool isMemberAccess(const Token& t) { return t.kind == Tok::Punct && (t.text == "." || t.text == "->" || t.text == "::"); }

  /** Apply code rules to tokens [i, j) (j == i+1 for ordinary code; directive bodies for #define). */
  void code(size_t i, size_t j) {
    for (size_t k = i; k < j; ++k) {
      const Token& t = toks_[k];
      if (t.kind == Tok::Ident) {
        const bool call = k + 1 < toks_.size() && toks_[k + 1].kind == Tok::Punct && toks_[k + 1].text == "(";
        const bool member = k > 0 && isMemberAccess(toks_[k - 1]);
        // `size_t splice(size_t k)` declares a function; calls to a function this file declares are to that function.
        if (call && !member && !localFns_.count(t.text)) {
          if (t.text == "syscall") {
            add(R("QP020"), t.pos, t.text.size());
          } else if ((t.text == "MIN" || t.text == "MAX") && state() != Tri::F) {
            if (minMaxPos_ == std::string_view::npos && featureGuard(t.pos, 3).empty()) minMaxPos_ = t.pos;
          } else if (t.text == "fork" && state() != Tri::F && !inDefine_) {
            if (forkPos_ == std::string_view::npos) forkPos_ = t.pos;
          } else if ((t.text == "regcomp" || t.text == "regexec") && state() != Tri::F && res_.regexLine < 0) {
            res_.regexLine = lines_.line(t.pos);
          } else if (t.text == "pthread_mutex_lock" && state() != Tri::F) {
            locksMutex_ = true;
          } else if (auto it = callRules().find(t.text); it != callRules().end()) {
            add(it->second, t.pos, t.text.size());
          } else if (isSocketCall(t.text) && socketCallPos_ == std::string_view::npos && state() != Tri::F && !inDefine_) {
            socketCallPos_ = t.pos;
            socketCallLen_ = t.text.size();
          }
        }
        if (!member && state() != Tri::F && timevalPos_ == std::string_view::npos &&
            ((t.text == "timeval" && k > 0 && toks_[k - 1].text == "struct") || t.text == "fd_set" || t.text == "FD_ZERO" ||
             (call && (t.text == "gettimeofday" || t.text == "settimeofday" || t.text == "timersub" || t.text == "timeradd")))) {
          timevalPos_ = t.pos;
          timevalLen_ = t.text.size();
        }
        if (member) {
          if (t.text == "d_type") add(R("QP047"), t.pos, t.text.size());
          else if (t.text == "domainname" && k >= 2 && toks_[k - 1].text == ".") add(R("QP048"), t.pos, t.text.size());
          else if (t.text == "sun_path") sunPath(k);
        } else if (auto f = flagRules().find(t.text); f != flagRules().end() && !definedNames_.count(t.text)) {
          add(R(f->second), t.pos, t.text.size());
          if (const char* rep = clockReplacement(t.text)) fix(std::string("Use ") + rep, t.pos, t.pos + t.text.size(), rep);
        } else if (t.text == "_SC_PHYS_PAGES" || t.text == "_SC_AVPHYS_PAGES") {
          add(R("QP070"), t.pos, t.text.size());  // compiles on QNX, but sysconf() answers -1 at run time
        } else if (t.text == "IOV_MAX" && !res_.definesIovMax) {
          add(R("QP084"), t.pos, t.text.size());
          fix("Use UIO_MAXIOV", t.pos, t.pos + t.text.size(), "UIO_MAXIOV");
        } else if (t.text == "FD_SETSIZE" && !definesFdSetsize_) {
          if (!reportedFdSetsize_ && state() != Tri::F) { reportedFdSetsize_ = true; add(R("QP089"), t.pos, t.text.size()); }
        } else if (k > 0 && toks_[k - 1].text == "struct" && t.text == "timezone") {
          add(R("QP088"), t.pos, t.text.size());
        } else if (k > 0 && toks_[k - 1].text == "struct" && t.text == "malloc_stats" && k + 1 < toks_.size() && toks_[k + 1].text == "{") {
          add(R("QP085"), t.pos, t.text.size(), "<malloc.h> on QNX already defines struct malloc_stats");
        } else if (call && (t.text == "min" || t.text == "max") && isC_ && k > 0 && toks_[k - 1].kind == Tok::Ident &&
                   !isStatementKeyword(toks_[k - 1].text)) {
          add(R("QP085"), t.pos, t.text.size(), "QNX <stdlib.h> defines " + std::string(t.text) + "() as a macro for C; name yours differently or #undef it after the includes");
        } else if (call && (t.text == "bswap16" || t.text == "bswap32" || t.text == "bswap64") && k > 0 &&
                   toks_[k - 1].kind == Tok::Ident && !isStatementKeyword(toks_[k - 1].text)) {
          add(R("QP085"), t.pos, t.text.size(), "<net/netbyte.h> on QNX defines " + std::string(t.text) + "() as a macro");
        }
      } else if (t.kind == Tok::String) {
        const size_t q = t.text.find('"');  // skips any u8/L/u/U prefix
        if (q == std::string_view::npos) continue;
        std::string_view body = t.text.substr(q + 1);
        if (q > 0 && t.text[q - 1] == 'R') {  // raw string: R"delim( ... )delim"
          const size_t paren = body.find('(');
          if (paren == std::string_view::npos) continue;
          body = body.substr(paren + 1);
        }
        bool hit = false;
        for (const auto& p : PATHS) {
          if (body.substr(0, p.prefix.size()) == p.prefix) { add(R(p.rule), t.pos + q, t.text.size() - q); hit = true; break; }
        }
        if (!hit && mentionsIoPkt(body)) add(R("QP049"), t.pos + q, t.text.size() - q);
      }
    }
  }

  /** Handle a directive starting at Hash token i. Returns the index after its EndDirective. */
  size_t directive(size_t i) {
    size_t end = i + 1;
    while (end < toks_.size() && toks_[end].kind != Tok::EndDirective) ++end;
    const size_t next = end < toks_.size() ? end + 1 : end;
    if (i + 1 >= end || toks_[i + 1].kind != Tok::Ident) return next;  // null directive

    const std::string_view name = toks_[i + 1].text;
    const size_t cb = i + 2;  // condition / body begins

    auto scanMentions = [&](Frame& f) {
      bool linux = false;
      for (size_t k = cb; k < end; ++k) {
        if (toks_[k].kind != Tok::Ident) continue;
        if (isPlatformMacro(toks_[k].text)) f.mentionsPlatform = true;
        if (linuxMacros().count(toks_[k].text)) linux = true;
      }
      if (linux && !mentionsQnx_ && !reportedGuard_ && (name == "if" || name == "ifdef" || name == "elif")) {
        reportedGuard_ = true;
        auto lt = lines_.lineText(lines_.line(toks_[i].pos));
        while (!lt.empty() && (lt.back() == ' ' || lt.back() == '\t')) lt.remove_suffix(1);
        size_t lineStart = size_t(lt.data() - text_.data());
        add(R("QP050"), toks_[i].pos, lineStart + lt.size() - toks_[i].pos);
        res_.findings.back().inactive = false;  // the directive itself is always "seen"
        res_.findings.back().severity = R("QP050")->severity;
      }
    };
    auto ident = [&]() -> std::string_view { return cb < end && toks_[cb].kind == Tok::Ident ? toks_[cb].text : std::string_view{}; };

    if (name == "if" || name == "ifdef" || name == "ifndef") {
      Tri c = name == "if" ? CondEval(toks_, cb, end).run()
            : name == "ifdef" ? definedOnQnx(ident()) : triNot(definedOnQnx(ident()));
      stack_.push_back(Frame{c, c, false, {}});
      if (c != Tri::F) stack_.back().tested = positiveTests(name, cb, end);
      scanMentions(stack_.back());
      if (name == "if") platformList(i, cb, end, c);
    } else if (name == "elif" || name == "elifdef" || name == "elifndef") {
      if (stack_.empty()) return next;
      Frame& f = stack_.back();
      Tri c = name == "elif" ? CondEval(toks_, cb, end).run()
            : name == "elifdef" ? definedOnQnx(ident()) : triNot(definedOnQnx(ident()));
      f.cur = triAnd(triNot(f.anyTaken), c);
      f.anyTaken = triOr(f.anyTaken, c);
      f.tested.clear();
      if (f.cur != Tri::F) f.tested = positiveTests(name, cb, end);
      scanMentions(f);
      if (name == "elif") platformList(i, cb, end, c);
    } else if (name == "else") {
      if (stack_.empty()) return next;
      Frame& f = stack_.back();
      f.cur = triNot(f.anyTaken);
      f.anyTaken = Tri::T;
      f.tested.clear();  // the fallback branch is what a failed feature check compiles
    } else if (name == "endif") {
      if (!stack_.empty()) stack_.pop_back();
    } else if (name == "include" || name == "include_next" || name == "import") {
      if (cb < end && toks_[cb].kind == Tok::HeaderName) {
        const Token& h = toks_[cb];
        const bool quoted = h.pos > 0 && text_[h.pos - 1] == '"';
        const Rule* r = matchInclude(h.text);
        // "util.h", "elf.h", "endian.h": common names for a project's own headers; only <...> means the system one
        if (r && quoted && (r->id == std::string_view("QP005") || r->id == std::string_view("QP010") || r->id == std::string_view("QP052")))
          r = nullptr;
        if (r) {
          add(r, h.pos, h.text.size());
          if (r->id == std::string_view("QP007")) fix("Include <sys/statvfs.h>", h.pos, h.pos + h.text.size(), "sys/statvfs.h");
          if (r->id == std::string_view("QP005")) fix("Include <unix.h>", h.pos, h.pos + h.text.size(), "unix.h");
          if (r->id == std::string_view("QP010")) {
            const std::string to = "sys/" + std::string(h.text);
            fix("Include <" + to + ">", h.pos, h.pos + h.text.size(), to);
          }
        }
        // A missing #include goes after the last active one at the shallowest nesting (header guards count as one level).
        if (state() != Tri::F && stack_.size() <= includeDepth_) {
          includeDepth_ = stack_.size();
          size_t nl = text_.find('\n', h.pos);
          includeInsertPos_ = nl == std::string_view::npos ? text_.size() : nl + 1;
        }
        if (h.text == "sys/socket.h") includesSysSocket_ = true;
        if (h.text == "sys/time.h" || h.text == "sys/select.h" || h.text == "sys/resource.h" || h.text == "sys/socket.h") includesTimeval_ = true;
        if (h.text == "sys/param.h" && state() != Tri::F) includesSysParam_ = true;
        // A project header may include <sys/socket.h> for us: quoted includes, and <name.h> that is no system header (nginx style).
        if ((h.pos > 0 && text_[h.pos - 1] == '"') || !isSystemHeader(h.text)) hasLocalIncludes_ = true;
        if (h.text == "sys/inotify.h" && state() != Tri::F && res_.inotifyIncludeLine < 0) res_.inotifyIncludeLine = lines_.line(h.pos);
        if (isSocketHeader(h.text) && state() != Tri::F && res_.socketIncludeLine < 0) res_.socketIncludeLine = lines_.line(h.pos);
      }
    } else if (name == "define") {
      featureMacro(i, cb, end);
      inDefine_ = true;
      code(cb + 1 < end ? cb + 1 : end, end);  // macro body (skip the macro name)
      inDefine_ = false;
    } else if (name == "error") {
      const Tri s = state();
      bool platformCheck = std::any_of(stack_.begin(), stack_.end(), [](const Frame& f) { return f.mentionsPlatform; });
      if (s != Tri::F && platformCheck) {
        auto lt = lines_.lineText(lines_.line(toks_[i].pos));
        size_t lineStart = size_t(lt.data() - text_.data());
        std::string msg(lt.substr(toks_[i].pos - lineStart));
        add(R("QP051"), toks_[i].pos, lineStart + lt.size() - toks_[i].pos, msg);
        if (s == Tri::U) res_.findings.back().severity = Severity::Warning;
      }
    }
    return next;
  }
};

}  // namespace

FileResult scanSource(std::string_view text, const std::string& file) { return Analyzer(text, file).run(); }

void sortFindings(std::vector<Finding>& f) {
  std::stable_sort(f.begin(), f.end(), [](const Finding& a, const Finding& b) {
    if (a.file != b.file) return a.file < b.file;
    if (a.line != b.line) return a.line < b.line;
    if (a.col != b.col) return a.col < b.col;
    return std::string_view(a.rule->id) < std::string_view(b.rule->id);
  });
}

}  // namespace qnxport
