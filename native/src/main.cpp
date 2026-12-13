// qnxport — port C/C++ projects to QNX 8.0.
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <csignal>
#include <ctime>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "lsp.hpp"
#include "recipe.hpp"
#include "mcp.hpp"
#include "output.hpp"
#include "scanner.hpp"
#include "toolchain.hpp"
#include "version.hpp"

namespace fs = std::filesystem;
using namespace qnxport;

namespace {

const char* HELP = R"(qnxport )" QNXPORT_VERSION R"( — port C/C++ projects to QNX 8.0

USAGE
  qnxport <command> [path] [options]

ANALYSIS
  scan [path]       Find code that will not build or behave the same on QNX
                      --format=pretty|json|sarif|markdown   (default: pretty)
                      --min=info|warning|error              hide less severe findings
                      --stdin --filename=<name>             analyse one buffer from stdin
                      --threads=N  --stats  --no-color
  report [path]     Write QNX_PORTING.md + QNX_PORTING.html (readiness score, checklist, fixes)
                      --format=all|markdown|html  --out=<dir>
  fix [path]        Show mechanical fixes as a unified diff     --write to apply   --rule=QP043,...
  rules [--json]    List every rule

BUILD & RUN
  init [path]       Write .qnxport.json and qnx/ toolchain files   --arch=aarch64le|x86_64
                      --qnx-ports[=<dir>] [--name=<n>]   a recipe in qnx-ports/build-files layout
  build [path]      Cross-compile with the QNX SDP (Docker on macOS, or a local SDP)
  deploy [path]     Copy "artifacts" to the QNX target over SSH
  run [path]        build + deploy + run "run" on the target; on a crash, fetch the core and show a backtrace
  doctor [path]     Check Docker, the SDP and the target

AI AGENTS
  mcp               Model Context Protocol server on stdio (scan, fix, build, run on QNX)
  lsp               Language Server Protocol on stdio: diagnostics + quick fixes in any LSP editor

QNX TARGET (QEMU)
  target image|up|status|ssh|log|down   A QNX 8.0 VM on localhost:2222 (qnxport target help)

Exit status: 0 = no errors, 1 = errors found, 2 = usage problem.
)";

struct Args {
  std::string cmd;
  std::string path = ".";
  std::map<std::string, std::string> flags;
  bool has(const std::string& k) const { return flags.count(k) > 0; }
  std::string get(const std::string& k, const std::string& d = "") const {
    auto it = flags.find(k);
    return it == flags.end() ? d : it->second;
  }
};

Args parseArgs(int argc, char** argv) {
  Args a;
  std::vector<std::string> pos;
  for (int i = 1; i < argc; ++i) {
    std::string s = argv[i];
    if (s.rfind("--", 0) == 0) {
      auto eq = s.find('=');
      a.flags[s.substr(2, eq == std::string::npos ? std::string::npos : eq - 2)] = eq == std::string::npos ? "" : s.substr(eq + 1);
    } else if (s == "-h") a.flags["help"] = "";
    else pos.push_back(s);
  }
  if (!pos.empty()) a.cmd = pos[0];
  if (pos.size() > 1) a.path = pos[1];
  return a;
}

bool useColor(const Args& a) { return !a.has("no-color") && isatty(STDOUT_FILENO) && !std::getenv("NO_COLOR"); }

std::string slurp(std::istream& in) { return std::string(std::istreambuf_iterator<char>(in), {}); }

bool writeFile(const fs::path& p, const std::string& s) {
  std::ofstream o(p, std::ios::binary);
  o << s;
  return bool(o);
}

/** fork/exec with inherited stdio; prints the command first. */
int exec(const std::vector<std::string>& argv, bool echo = true, bool quiet = false) {
  if (echo) {
    std::string line;
    for (auto& a : argv) line += (line.empty() ? "" : " ") + (a.find_first_of(" \"'$&|;<>()") == std::string::npos ? a : "'" + a + "'");
    std::fprintf(stderr, "\x1b[2m$ %s\x1b[0m\n", line.c_str());
  }
  std::vector<char*> cargv;
  for (auto& a : argv) cargv.push_back(const_cast<char*>(a.c_str()));
  cargv.push_back(nullptr);
  pid_t pid = fork();
  if (pid < 0) { std::perror("fork"); return 127; }
  if (pid == 0) {
    if (quiet) {
      if (FILE* n = std::fopen("/dev/null", "w")) { dup2(fileno(n), 1); dup2(fileno(n), 2); }
    }
    execvp(cargv[0], cargv.data());
    std::fprintf(stderr, "qnxport: cannot run %s: %s\n", cargv[0], std::strerror(errno));
    _exit(127);
  }
  int status = 0;
  waitpid(pid, &status, 0);
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
}

// ------------------------------------------------------------------ scan
/** "Already ported to QNX" lines after a scan: dependencies with a recipe in qnx-ports/build-files. */
void printPorts(const ProjectScan& scan, bool color) {
  if (scan.qnxPorts.empty()) return;
  const char* b = color ? "\x1b[1m" : "";
  const char* g = color ? "\x1b[32m" : "";
  const char* r = color ? "\x1b[0m" : "";
  for (const auto& p : scan.qnxPorts)
    if (p.self) std::cout << g << "★ " << r << b << p.port << r << " already has a QNX port: " << portUrl(p.port) << "\n";
  int n = 0, total = 0;
  for (const auto& p : scan.qnxPorts) total += !p.self;
  if (!total) return;
  std::cout << g << "★ " << r << "Already ported to QNX (qnx-ports/build-files), reuse instead of porting:\n";
  for (const auto& p : scan.qnxPorts) {
    if (p.self) continue;
    if (++n > 8) { std::cout << "   … and " << total - 8 << " more (qnxport report lists them all)\n"; break; }
    std::string where = p.file.empty() || p.line < 0 ? "" : "  " + p.file + ":" + std::to_string(p.line + 1);
    std::printf("   %s%-14s%s %s%s\n", b, p.port.c_str(), r, p.via.c_str(), where.c_str());
  }
}

int cmdScan(const Args& a) {
  const std::string format = a.get("format", a.has("json") ? "json" : a.has("sarif") ? "sarif" : "pretty");
  const std::string min = a.get("min", "info");
  const int minSev = min == "error" ? 2 : min == "warning" ? 1 : 0;

  ProjectScan scan;
  std::unordered_map<std::string, std::string> stdinText;
  if (a.has("stdin")) {
    const std::string name = a.get("filename", "stdin.c");
    stdinText[name] = slurp(std::cin);
    scan.root = name;
    scan.filesScanned = 1;
    scan.bytesScanned = stdinText[name].size();
    scan.buildSystem = "unknown";
    scan.findings = scanSource(stdinText[name], name).findings;
    sortFindings(scan.findings);
  } else {
    std::error_code ec;
    if (!fs::exists(a.path, ec)) { std::fprintf(stderr, "qnxport: no such file or directory: %s\n", a.path.c_str()); return 2; }
    unsigned threads = a.has("threads") ? unsigned(std::stoul(a.get("threads"))) : 0;
    scan = scanProject(a.path, threads);
  }
  std::vector<Finding> kept;
  for (auto& f : scan.findings) if (int(f.severity) >= minSev) kept.push_back(std::move(f));
  scan.findings = std::move(kept);

  if (format == "json") std::cout << scanJson(scan) << "\n";
  else if (format == "sarif") std::cout << sarif(scan) << "\n";
  else if (format == "markdown") std::cout << markdown(scan, fs::path(a.path).filename().string());
  else {
    // Source lines for snippets, read lazily per file.
    std::unordered_map<std::string, std::vector<std::string>> cache;
    const bool isFile = fs::is_regular_file(a.path);
    auto lineOf = [&](const std::string& file, int ln) -> std::string {
      auto it = cache.find(file);
      if (it == cache.end()) {
        std::string text;
        if (stdinText.count(file)) text = stdinText[file];
        else {
          std::ifstream in(isFile ? fs::path(a.path) : fs::path(a.path) / file, std::ios::binary);
          text = slurp(in);
        }
        std::vector<std::string> lines;
        std::stringstream ss(text);
        for (std::string l; std::getline(ss, l);) { if (!l.empty() && l.back() == '\r') l.pop_back(); lines.push_back(l); }
        it = cache.emplace(file, std::move(lines)).first;
      }
      return ln >= 0 && size_t(ln) < it->second.size() ? it->second[size_t(ln)] : std::string();
    };
    const bool color = useColor(a);
    std::cout << pretty(scan.findings, color, lineOf);
    auto c = count(scan.findings);
    const char* r = color ? "\x1b[0m" : "";
    std::cout << (color ? "\x1b[1m" : "") << scan.filesScanned << (scan.filesScanned == 1 ? " file" : " files") << r << " · build system: " << scan.buildSystem << " · "
              << (color ? "\x1b[31m" : "") << c.error << " errors" << r << " · " << (color ? "\x1b[33m" : "") << c.warning << " warnings" << r
              << " · " << (color ? "\x1b[34m" : "") << c.info << " info" << r << "\n";
    const Readiness rd = readiness(scan);
    if (c.error + c.warning) {
      std::cout << "QNX readiness " << (color ? "\x1b[1m" : "") << rd.score << "%" << r << " (" << rd.files - rd.filesWithErrors << "/" << rd.files
                << " files error-free)";
      if (rd.autoFixable) std::cout << " · " << rd.autoFixable << " fixable with `qnxport fix`";
      std::cout << "\n";
    }
    if (c.error + c.warning + c.info == 0) std::cout << "✓ nothing Linux-specific found — try `qnxport build`\n";
    printPorts(scan, color);
  }
  if (a.has("stats")) {
    double mb = double(scan.bytesScanned) / (1024.0 * 1024.0);
    std::fprintf(stderr, "scanned %d files, %.1f MiB in %.1f ms (%.0f MiB/s)\n", scan.filesScanned, mb, scan.millis,
                 scan.millis > 0 ? mb / (scan.millis / 1000.0) : 0.0);
  }
  return count(scan.findings).error > 0 ? 1 : 0;
}

int cmdReport(const Args& a) {
  std::error_code ec;
  if (!fs::exists(a.path, ec)) { std::fprintf(stderr, "qnxport: no such file or directory: %s\n", a.path.c_str()); return 2; }
  auto scan = scanProject(a.path);
  const fs::path dir = fs::is_regular_file(a.path, ec) ? fs::path(a.path).parent_path() : fs::path(a.path);
  std::string name = fs::absolute(dir).lexically_normal().filename().string();
  if (name.empty()) name = fs::absolute(dir).lexically_normal().parent_path().filename().string();
  const std::string format = a.get("format", "all");
  std::unordered_map<std::string, std::vector<std::string>> cache;
  auto lineOf = [&](const std::string& file, int ln) -> std::string {
    auto it = cache.find(file);
    if (it == cache.end()) {
      std::ifstream in(dir / file, std::ios::binary);
      std::vector<std::string> lines;
      for (std::string l; std::getline(in, l);) { if (!l.empty() && l.back() == '\r') l.pop_back(); lines.push_back(l); }
      it = cache.emplace(file, std::move(lines)).first;
    }
    return ln >= 0 && size_t(ln) < it->second.size() ? it->second[size_t(ln)] : std::string();
  };
  std::time_t now = std::time(nullptr);
  char when[64];
  std::strftime(when, sizeof when, "%Y-%m-%d %H:%M UTC", std::gmtime(&now));
  auto emit = [&](const char* file, const std::string& body) {
    const fs::path out = a.has("out") ? fs::path(a.get("out")) / file : dir / file;
    if (!writeFile(out, body)) { std::fprintf(stderr, "qnxport: cannot write %s\n", out.c_str()); return false; }
    std::printf("wrote %s\n", out.c_str());
    return true;
  };
  if ((format == "all" || format == "markdown") && !emit("QNX_PORTING.md", markdown(scan, name))) return 2;
  if ((format == "all" || format == "html") && !emit("QNX_PORTING.html", html(scan, name, when, lineOf))) return 2;
  const Readiness r = readiness(scan);
  std::printf("QNX readiness %d%% · %d fixable with `qnxport fix`\n", r.score, r.autoFixable);
  return 0;
}

int cmdRules(const Args& a) {
  if (a.has("json")) { std::cout << rulesJson() << "\n"; return 0; }
  for (const auto& r : RULES) std::printf("%s  %-7s %-12s %s\n", r.id, severityName(r.severity), kindName(r.kind), r.title);
  return 0;
}

// ------------------------------------------------------------------ build & run
int cmdInit(const Args& a) {
  const fs::path root(a.path);
  if (a.has("qnx-ports")) {  // a recipe in the qnx-ports/build-files layout
    const fs::path abs = fs::absolute(root).lexically_normal();
    std::string name = a.get("name");
    if (name.empty()) name = (abs.has_filename() ? abs.filename() : abs.parent_path().filename()).string();
    std::string out = a.get("qnx-ports");
    if (out.empty() || out == "true") out = (root / "qnx" / "ports" / name).string();
    const ProjectScan scan = scanProject(a.path);
    const auto files = writeQnxPortsRecipe(name, scan.buildSystem, scan, out);
    std::printf("qnx-ports recipe for %s (%s) in %s:\n", name.c_str(), scan.buildSystem.c_str(), out.c_str());
    for (const auto& f : files) std::printf("  %s\n", f.c_str());
    std::printf("build: source qnxsdp-env.sh && QNX_PROJECT_ROOT=%s make -C %s install\n", fs::absolute(root).lexically_normal().c_str(), out.c_str());
    return 0;
  }
  Config c = loadConfig(a.path);
  if (a.has("arch")) {
    if (!validArch(a.get("arch"))) { std::fprintf(stderr, "qnxport: --arch must be aarch64le or x86_64\n"); return 2; }
    c.arch = a.get("arch");
  }
  const fs::path cfg = root / kConfigFile;
  if (!fs::exists(cfg) || a.has("arch")) {
    writeFile(cfg, configJson(c));
    std::printf("wrote %s\n", cfg.c_str());
  }
  fs::create_directories(root / "qnx");
  for (const char* arch : {"aarch64le", "x86_64"}) {
    writeFile(root / "qnx" / (std::string("toolchain-") + arch + ".cmake"), cmakeToolchain(arch));
    writeFile(root / "qnx" / (std::string("meson-") + arch + ".ini"), mesonCrossFile(arch));
  }
  std::printf("wrote qnx/toolchain-{aarch64le,x86_64}.cmake and qnx/meson-{aarch64le,x86_64}.ini\n");
  std::printf("build system: %s · target arch: %s\n", detectBuildSystem(a.path).c_str(), c.arch.c_str());
  return 0;
}

int cmdBuild(const Args& a) {
  Config c = loadConfig(a.path);
  if (!fs::exists(fs::path(a.path) / "qnx" / ("toolchain-" + c.arch + ".cmake"))) {
    Args i = a;
    i.flags.erase("arch");
    cmdInit(i);
  }
  return exec(sdpArgv(c, a.path, buildCommands(detectBuildSystem(a.path), c.arch)));
}

int cmdDeploy(const Args& a) {
  Config c = loadConfig(a.path);
  if (c.artifacts.empty()) { std::fprintf(stderr, "qnxport: add \"artifacts\" (files to copy) to %s\n", kConfigFile); return 2; }
  std::vector<std::string> files;
  for (auto& f : c.artifacts) {
    fs::path p = fs::path(a.path) / f;
    if (!fs::exists(p)) { std::fprintf(stderr, "qnxport: missing artifact %s (build first?)\n", f.c_str()); return 1; }
    files.push_back(p.string());
  }
  if (int rc = exec(sshArgv(c, "mkdir -p " + c.dir))) return rc;
  return exec(scpArgv(c, files));
}

/** Run argv and return its stdout (stderr discarded). */
std::string output(const std::vector<std::string>& argv) {
  int fd[2];
  if (pipe(fd) != 0) return {};
  pid_t pid = fork();
  if (pid < 0) { close(fd[0]); close(fd[1]); return {}; }
  if (pid == 0) {
    dup2(fd[1], 1);
    if (FILE* n = std::fopen("/dev/null", "w")) dup2(fileno(n), 2);
    close(fd[0]); close(fd[1]);
    std::vector<char*> cargv;
    for (auto& x : argv) cargv.push_back(const_cast<char*>(x.c_str()));
    cargv.push_back(nullptr);
    execvp(cargv[0], cargv.data());
    _exit(127);
  }
  close(fd[1]);
  std::string out;
  char buf[4096];
  for (ssize_t n; (n = read(fd[0], buf, sizeof buf)) > 0;) out.append(buf, size_t(n));
  close(fd[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) out.pop_back();
  return out;
}

/** After a failed `run`: QNX's dumper writes a core for a crashed process. Fetch it and print a backtrace with the SDP's gdb. */
int diagnoseCrash(const Args& a, const Config& c, int rc, const std::string& before, const std::string& after) {
  const bool color = useColor(a);
  const char* b = color ? "\x1b[1m" : "";
  const char* r = color ? "\x1b[0m" : "";
  if (rc > 128 && rc < 128 + 64) std::fprintf(stderr, "%sthe program was killed by signal %d (%s)%s\n", b, rc - 128, strsignal(rc - 128), r);
  std::string core;
  {
    std::istringstream in(after);
    for (std::string l; std::getline(in, l);) {
      if (before.find(l) != std::string::npos) continue;
      const size_t sp = l.rfind(' ');
      if (sp != std::string::npos) { core = l.substr(sp + 1); break; }
    }
  }
  if (core.empty()) {
    if (rc > 128) std::fprintf(stderr, "no core file found: is dumper running on the target? (`pidin ar | grep dumper`)\n");
    return rc;
  }
  std::fprintf(stderr, "%score dump on the target: %s%s\n", b, core.c_str(), r);
  const fs::path dir = fs::path(a.path) / ".qnxport" / "cores";
  std::error_code ec;
  fs::create_directories(dir, ec);
  const std::string name = fs::path(core).filename().string();
  if (exec(scpFromArgv(c, core, (dir / name).string()), true, false) != 0) return rc;
  // the core is named after the program: sensor_hub.core → the artifact called sensor_hub
  std::string prog = name.substr(0, name.find(".core"));
  std::string binary;
  for (const auto& art : c.artifacts) if (fs::path(art).filename() == prog) binary = art;
  if (binary.empty() && !c.artifacts.empty()) binary = c.artifacts.front();
  if (binary.empty()) return rc;
  const std::string cpu = c.arch == "x86_64" ? "x86_64" : "aarch64";
  const std::string gdb = "nto" + cpu + "-gdb -q -batch -ex 'set sysroot $QNX_TARGET/" + c.arch + "' -ex 'bt' -ex 'info registers pc' '" +
                          binary + "' '.qnxport/cores/" + name + "'";
  std::fprintf(stderr, "%sbacktrace (SDP gdb):%s\n", b, r);
  exec(sdpArgv(c, a.path, {gdb}), false, false);
  std::fprintf(stderr, "core kept at %s\n", (dir / name).c_str());
  return rc;
}

int cmdRun(const Args& a) {
  Config c = loadConfig(a.path);
  if (c.run.empty()) { std::fprintf(stderr, "qnxport: add a \"run\" command to %s\n", kConfigFile); return 2; }
  if (int rc = cmdBuild(a)) return rc;
  if (int rc = cmdDeploy(a)) return rc;
  // Where QNX's dumper writes cores; listed before and after, a new or changed line is this run's core.
  static const char* kList = "ls -l /data/var/dumper/*.core* /var/dumps/*.core* 2>/dev/null";
  const std::string before = a.has("no-core") ? "" : output(sshArgv(c, kList));
  const int rc = exec(sshArgv(c, "cd " + c.dir + " && " + c.run));
  if (rc == 0 || a.has("no-core")) return rc;
  return diagnoseCrash(a, c, rc, before, output(sshArgv(c, kList)));
}

// ------------------------------------------------------------------ fix
struct Edit {
  size_t b, e;
  std::string text;
};

/** Unified diff of `src` → `src` with `edits` applied (sorted, non-overlapping), 3 lines of context. */
std::string unifiedDiff(const std::string& path, const std::string& src, const std::vector<Edit>& edits, bool color) {
  std::vector<size_t> starts{0};
  for (size_t i = 0; i < src.size(); ++i) if (src[i] == '\n' && i + 1 < src.size()) starts.push_back(i + 1);
  const int nLines = src.empty() ? 0 : int(starts.size());
  auto lineOf = [&](size_t pos) { return int(std::upper_bound(starts.begin(), starts.end(), pos) - starts.begin()) - 1; };
  auto lineEnd = [&](int l) { return size_t(l) + 1 < starts.size() ? starts[size_t(l) + 1] : src.size(); };
  auto lineText = [&](int l) {
    std::string t = src.substr(starts[size_t(l)], lineEnd(l) - starts[size_t(l)]);
    if (!t.empty() && t.back() == '\n') t.pop_back();
    return t;
  };
  // Expand every edit to whole lines; merge edits that share lines.
  struct Group { int from, count; std::vector<std::string> added; };
  std::vector<Group> groups;
  for (size_t i = 0; i < edits.size();) {
    const bool pureInsert = edits[i].b == edits[i].e && (edits[i].b == src.size() || starts[size_t(lineOf(edits[i].b))] == edits[i].b);
    int from = edits[i].b >= src.size() && !src.empty() && src.back() == '\n' ? nLines : lineOf(edits[i].b);
    int to = pureInsert ? from - 1 : lineOf(std::max(edits[i].b, edits[i].e ? edits[i].e - 1 : 0));
    size_t j = i + 1;
    while (j < edits.size() && !pureInsert && lineOf(edits[j].b) <= to) { to = std::max(to, lineOf(std::max(edits[j].b, edits[j].e - 1))); ++j; }
    const size_t rb = from < nLines ? starts[size_t(from)] : src.size();
    const size_t re = to >= from ? lineEnd(to) : rb;
    std::string region;
    size_t cur = rb;
    for (size_t k = i; k < j; ++k) { region += src.substr(cur, edits[k].b - cur) + edits[k].text; cur = edits[k].e; }
    region += src.substr(cur, re - cur);
    Group g{from, to - from + 1, {}};
    std::istringstream ss(region);
    for (std::string l; std::getline(ss, l);) g.added.push_back(l);
    groups.push_back(std::move(g));
    i = j;
  }
  const char *red = color ? "\x1b[31m" : "", *green = color ? "\x1b[32m" : "", *cyan = color ? "\x1b[36m" : "",
             *bold = color ? "\x1b[1m" : "", *reset = color ? "\x1b[0m" : "";
  std::string out = std::string(bold) + "--- a/" + path + "\n+++ b/" + path + reset + "\n";
  int delta = 0;
  for (size_t gi = 0; gi < groups.size();) {
    size_t gj = gi + 1;  // hunks whose context would touch merge into one
    while (gj < groups.size() && groups[gj].from - (groups[gj - 1].from + groups[gj - 1].count) <= 6) ++gj;
    const int start = std::max(0, groups[gi].from - 3);
    const int end = std::min(nLines, groups[gj - 1].from + groups[gj - 1].count + 3);
    std::string body;
    int oldN = 0, newN = 0, hunkDelta = 0;
    size_t g = gi;
    for (int l = start; l <= end; ++l) {
      while (g < gj && groups[g].from == l) {
        for (int k = 0; k < groups[g].count; ++k) { body += std::string(red) + "-" + lineText(l + k) + reset + "\n"; ++oldN; }
        for (auto& s : groups[g].added) { body += std::string(green) + "+" + s + reset + "\n"; ++newN; }
        hunkDelta += int(groups[g].added.size()) - groups[g].count;
        l += groups[g].count;
        ++g;
      }
      if (l < end) { body += " " + lineText(l) + "\n"; ++oldN; ++newN; }
    }
    out += std::string(cyan) + "@@ -" + std::to_string(start + 1) + "," + std::to_string(oldN) + " +" + std::to_string(start + 1 + delta) + "," +
           std::to_string(newN) + " @@" + reset + "\n" + body;
    delta += hunkDelta;
    gi = gj;
  }
  return out;
}

int cmdFix(const Args& a) {
  std::error_code ec;
  if (!fs::exists(a.path, ec)) { std::fprintf(stderr, "qnxport: no such file or directory: %s\n", a.path.c_str()); return 2; }
  const fs::path base = fs::is_regular_file(a.path, ec) ? fs::path(a.path).parent_path() : fs::path(a.path);
  std::set<std::string> only;
  for (std::stringstream ss(a.get("rule")); ss.good();) {
    std::string id;
    std::getline(ss, id, ',');
    if (!id.empty()) only.insert(id);
  }
  ProjectScan scan = scanProject(a.path);
  std::map<std::string, std::vector<std::pair<Edit, std::string>>> perFile;  // file → (edit, label)
  for (const auto& f : scan.findings) {
    // Info findings are hints: fixed only when their rule is asked for by name (--rule QP090).
    if (f.inactive || (!only.empty() && !only.count(f.rule->id)) || (f.severity == Severity::Info && only.empty())) continue;
    for (const auto& x : f.fixes) perFile[x.file.empty() ? f.file : x.file].push_back({{x.begin, x.end, x.text}, std::string(f.rule->id) + " " + x.label});
  }
  const bool write = a.has("write"), color = useColor(a);
  int applied = 0;
  for (auto& [file, list] : perFile) {
    std::stable_sort(list.begin(), list.end(), [](auto& x, auto& y) { return x.first.b < y.first.b; });
    std::string src;
    {
      std::ifstream in(base / file, std::ios::binary);
      if (!in) continue;
      src = slurp(in);
    }
    std::vector<Edit> edits;
    for (auto& [e, label] : list) {
      if (e.e > src.size() || e.b > e.e) continue;
      if (!edits.empty() && (e.b < edits.back().e || (e.b == edits.back().b && e.text == edits.back().text))) continue;  // overlap / duplicate
      edits.push_back(e);
      if (write) std::printf("%s: %s\n", file.c_str(), label.c_str());
    }
    if (edits.empty()) continue;
    applied += int(edits.size());
    if (write) {
      std::string out;
      size_t cur = 0;
      for (auto& e : edits) { out += src.substr(cur, e.b - cur) + e.text; cur = e.e; }
      out += src.substr(cur);
      if (!writeFile(base / file, out)) { std::fprintf(stderr, "qnxport: cannot write %s\n", file.c_str()); return 1; }
    } else {
      std::cout << unifiedDiff(file, src, edits, color);
    }
  }
  if (!applied) std::fprintf(stderr, "qnxport: nothing to fix automatically\n");
  else if (write) std::fprintf(stderr, "applied %d fix%s in %zu file%s\n", applied, applied == 1 ? "" : "es", perFile.size(), perFile.size() == 1 ? "" : "s");
  else std::fprintf(stderr, "%d fix%s available — apply with: qnxport fix %s --write   (or pipe this diff to `git apply`)\n", applied,
                    applied == 1 ? "" : "es", a.path.c_str());
  return 0;
}

// ------------------------------------------------------------------ target (QNX 8.0 in QEMU)
const char* TARGET_HELP = R"(qnxport target — a QNX 8.0 virtual target in QEMU

  target image     Build a bootable QNX 8.0 aarch64 image with mkqnximage (needs the SDP)
  target up        Boot it in QEMU; waits for "Startup complete" and SSH   --cpus=N --mem=MB --accel=tcg|hvf
  target status    Is it running? (prints uname from the target)
  target ssh [cmd] Open a shell, or run one command, on the target
  target log       Print the serial console
  target down      Shut it down

State lives in $QNXPORT_HOME (default ~/.qnxport/target). SSH is forwarded to localhost:2222,
which is the default "target" in .qnxport.json, so deploy/run work with no further setup.
)";

void sleepMs(int ms) {
  struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L};
  nanosleep(&ts, nullptr);
}

pid_t targetPid(const fs::path& home) {
  std::ifstream in(home / "qemu.pid");
  long pid = 0;
  if (!(in >> pid) || pid <= 0) return 0;
  return kill(pid_t(pid), 0) == 0 ? pid_t(pid) : 0;
}

int cmdTarget(int argc, char** argv) {
  const std::string sub = argc > 2 ? argv[2] : "";
  std::vector<std::string> rest;
  Args a;
  for (int i = 3; i < argc; ++i) {
    std::string s = argv[i];
    if (sub != "ssh" && s.rfind("--", 0) == 0) {
      auto eq = s.find('=');
      a.flags[s.substr(2, eq == std::string::npos ? std::string::npos : eq - 2)] = eq == std::string::npos ? "" : s.substr(eq + 1);
    } else rest.push_back(s);
  }
  const fs::path home = targetHome();
  Config c = loadConfig(".");
  const fs::path log = home / "console.log";

  if (sub == "image") {
    fs::create_directories(home);
    if (!fs::exists(home / "id_ed25519") &&
        exec({"ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "qnxport-target", "-f", (home / "id_ed25519").string()}) != 0)
      return 1;
    const std::string out = c.sdpMode == "local" ? fs::absolute(home).string() : "/work";
    return exec(sdpArgv(c, home.string(),
                        {"test -f $QNX_TARGET/aarch64le/boot/sys/startup-qemu-virt || { echo 'qnxport: install the QEMU target packages: "
                         "qnxsoftwarecenter_clt -installPackage com.qnx.qnx800.target.qemuvirt,com.qnx.qnx800.target.driver.virtio.devb,"
                         "com.qnx.qnx800.target.net.devsvirtio (scripts/setup-sdp.sh does this)' >&2; exit 3; }",
                         "rm -rf /tmp/qnximage && mkdir -p /tmp/qnximage && cd /tmp/qnximage",
                         "mkqnximage --type=qemu --arch=aarch64le --hostname=qnxport-target --ssh-ident=" + out + "/id_ed25519.pub --build",
                         "cp output/ifs.bin output/disk-qemu " + out + "/", "echo \"image ready in " + home.string() + "\""}));
  }
  if (sub == "up") {
    if (pid_t p = targetPid(home)) { std::printf("already running (pid %d)\n", int(p)); return 0; }
    if (!fs::exists(home / "ifs.bin")) { std::fprintf(stderr, "qnxport: no image yet — run `qnxport target image`\n"); return 1; }
    // Apple Silicon note: QNX startup reads ID_AA64PFR0_EL1.GIC; Apple cores report no GIC system-register
    // interface, so under HVF startup asks for a memory-mapped GICC that QEMU's virt GICv3 board lacks. TCG works.
    const std::string accel = a.get("accel", "tcg");
    std::vector<std::string> q = {"qemu-system-aarch64", "-machine", "virt,gic-version=3", "-smp", a.get("cpus", "4"),
                                  "-m", a.get("mem", "1024")};
    if (accel == "hvf") { q.insert(q.end(), {"-accel", "hvf", "-cpu", "host"}); }
    else q.insert(q.end(), {"-accel", "tcg,thread=multi", "-cpu", "cortex-a57"});
    q.insert(q.end(), {"-kernel", (home / "ifs.bin").string(),
                       "-drive", "file=" + (home / "disk-qemu").string() + ",if=none,id=drv0,format=raw",
                       "-device", "virtio-blk-device,drive=drv0",
                       "-netdev", "user,id=net0,hostfwd=tcp:127.0.0.1:" + std::to_string(c.port) + "-:22",
                       "-device", "virtio-net-device,netdev=net0",
                       "-object", "rng-random,filename=/dev/urandom,id=rng0", "-device", "virtio-rng-device,rng=rng0",
                       "-display", "none", "-monitor", "none", "-serial", "file:" + log.string(),
                       "-pidfile", (home / "qemu.pid").string(), "-daemonize"});
    std::error_code ec;
    fs::remove(log, ec);
    if (int rc = exec(q)) return rc;
    const auto t0 = std::chrono::steady_clock::now();
    auto secs = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    std::fprintf(stderr, "booting QNX 8.0");
    bool booted = false;
    while (secs() < 300) {
      std::ifstream in(log);
      const std::string s = slurp(in);
      if (s.find("Startup complete") != std::string::npos) { booted = true; break; }
      if (s.find("ASSERT") != std::string::npos || !targetPid(home)) break;
      std::fputc('.', stderr);
      sleepMs(1000);
    }
    if (!booted) { std::fprintf(stderr, " failed — see `qnxport target log`\n"); return 1; }
    std::fprintf(stderr, " up in %.1fs; waiting for sshd", secs());
    while (secs() < 900) {  // first boot generates SSH host keys: slow under TCG
      if (exec(sshArgv(c, "true"), false, true) == 0) {
        std::fprintf(stderr, " ready (%.1fs)\n", secs());
        return exec(sshArgv(c, "uname -a"), false);
      }
      std::fputc('.', stderr);
      sleepMs(1000);
    }
    std::fprintf(stderr, " sshd did not answer on localhost:%d\n", c.port);
    return 1;
  }
  if (sub == "status") {
    pid_t p = targetPid(home);
    if (!p) { std::printf("not running\n"); return 1; }
    std::printf("running (qemu pid %d), ssh localhost:%d\n", int(p), c.port);
    return exec(sshArgv(c, "uname -a; pidin info | head -2"), false);
  }
  if (sub == "ssh") {
    std::vector<std::string> s = {"ssh", isatty(STDIN_FILENO) ? "-t" : "-T", "-p", std::to_string(c.port), "-o", "StrictHostKeyChecking=no", "-o",
                                  "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR"};
    if (!c.identity.empty()) s.insert(s.end(), {"-i", c.identity});
    s.push_back(c.user + "@" + c.host);
    for (auto& r : rest) s.push_back(r);
    return exec(s, false);
  }
  if (sub == "log") {
    std::ifstream in(log);
    std::cout << slurp(in);
    return in ? 0 : 1;
  }
  if (sub == "down") {
    pid_t p = targetPid(home);
    if (!p) { std::printf("not running\n"); return 0; }
    kill(p, SIGTERM);
    for (int i = 0; i < 50 && kill(p, 0) == 0; ++i) sleepMs(100);
    std::printf("stopped\n");
    return 0;
  }
  std::cout << TARGET_HELP;
  return sub.empty() || sub == "help" ? 0 : 2;
}

int cmdDoctor(const Args& a) {
  Config c = loadConfig(a.path);
  const bool color = useColor(a);
  int bad = 0;
  auto check = [&](bool ok, const std::string& what, const std::string& fix = "") {
    std::printf("%s %s\n", ok ? (color ? "\x1b[32m✔\x1b[0m" : "ok  ") : (color ? "\x1b[31m✘\x1b[0m" : "FAIL"), what.c_str());
    if (!ok && !fix.empty()) std::printf("    → %s\n", fix.c_str());
    bad += !ok;
  };
  if (c.sdpMode == "docker") {
    check(exec({"docker", "info"}, false, true) == 0, "Docker is running", "start Docker Desktop");
    check(exec({"docker", "image", "inspect", c.sdpImage}, false, true) == 0, "SDP image " + c.sdpImage, "run scripts/setup-sdp.sh");
    check(exec({"docker", "volume", "inspect", c.sdpVolume}, false, true) == 0, "SDP volume " + c.sdpVolume, "run scripts/setup-sdp.sh");
  }
  check(exec(sdpArgv(c, a.path, {"qcc -V >/dev/null 2>&1 || qcc --version"}), false, true) == 0, "qcc works with the SDP environment",
        "install QNX SDP 8.0 (docs/SETUP.md)");
  check(exec(sshArgv(c, "uname -a"), false, true) == 0, "QNX target at " + c.user + "@" + c.host + ":" + std::to_string(c.port),
        "boot the QEMU target: qnxport target image && qnxport target up");
  return bad ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::ios::sync_with_stdio(false);
  if (argc > 1 && std::strcmp(argv[1], "target") == 0) {
    try { return cmdTarget(argc, argv); } catch (const std::exception& e) { std::fprintf(stderr, "qnxport: %s\n", e.what()); return 2; }
  }
  if (argc > 1 && (std::strcmp(argv[1], "--version") == 0 || std::strcmp(argv[1], "version") == 0)) {
    std::printf("qnxport %s\n", QNXPORT_VERSION);
    return 0;
  }
  if (argc > 1 && std::strcmp(argv[1], "mcp") == 0) return runMcp(argv[0]);
  if (argc > 1 && std::strcmp(argv[1], "lsp") == 0) return runLsp();
  Args a = parseArgs(argc, argv);
  if (a.cmd.empty() || a.has("help") || a.cmd == "help") { std::cout << HELP; return a.cmd.empty() && !a.has("help") ? 2 : 0; }
  if (a.cmd == "version" || a.has("version")) { std::cout << "qnxport " QNXPORT_VERSION "\n"; return 0; }
  try {
    if (a.cmd == "scan") return cmdScan(a);
    if (a.cmd == "report") return cmdReport(a);
    if (a.cmd == "fix") return cmdFix(a);
    if (a.cmd == "rules") return cmdRules(a);
    if (a.cmd == "init") return cmdInit(a);
    if (a.cmd == "build") return cmdBuild(a);
    if (a.cmd == "deploy") return cmdDeploy(a);
    if (a.cmd == "run") return cmdRun(a);
    if (a.cmd == "doctor") return cmdDoctor(a);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "qnxport: %s\n", e.what());
    return 2;
  }
  std::fprintf(stderr, "qnxport: unknown command '%s'\n\n%s", a.cmd.c_str(), HELP);
  return 2;
}
