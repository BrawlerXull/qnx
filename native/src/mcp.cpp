// `qnxport mcp`: a Model Context Protocol server over stdio (JSON-RPC 2.0, one message per line).
// Lets an AI coding agent scan, explain, fix, build, and run code on a QNX target through qnxport itself.
#include "mcp.hpp"

#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "json.hpp"
#include "rules.hpp"
#include "version.hpp"

namespace qnxport {
namespace {

using json::q;

/** Run argv, feeding `input` to stdin; returns exit status and fills `out` with stdout+stderr. Never touches our stdout. */
int capture(const std::vector<std::string>& argv, const std::string& input, std::string& out) {
  int inP[2], outP[2];
  if (pipe(inP) != 0) return 127;
  if (pipe(outP) != 0) { close(inP[0]); close(inP[1]); return 127; }
  pid_t pid = fork();
  if (pid < 0) return 127;
  if (pid == 0) {
    dup2(inP[0], 0);
    dup2(outP[1], 1);
    dup2(outP[1], 2);
    close(inP[0]); close(inP[1]); close(outP[0]); close(outP[1]);
    std::vector<char*> c;
    for (auto& a : argv) c.push_back(const_cast<char*>(a.c_str()));
    c.push_back(nullptr);
    setenv("NO_COLOR", "1", 1);
    execvp(c[0], c.data());
    std::fprintf(stderr, "cannot run %s: %s\n", c[0], std::strerror(errno));
    _exit(127);
  }
  close(inP[0]);
  close(outP[1]);
  size_t written = 0;
  if (input.empty()) { close(inP[1]); inP[1] = -1; }
  char buf[65536];
  for (;;) {
    struct pollfd fds[2] = {{outP[0], POLLIN, 0}, {inP[1], POLLOUT, 0}};
    int n = poll(fds, inP[1] >= 0 ? 2 : 1, -1);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) break;
    if (inP[1] >= 0 && (fds[1].revents & (POLLOUT | POLLERR | POLLHUP))) {
      ssize_t w = write(inP[1], input.data() + written, input.size() - written);
      if (w > 0) written += size_t(w);
      if (w < 0 || written == input.size()) { close(inP[1]); inP[1] = -1; }
    }
    if (fds[0].revents & (POLLIN | POLLHUP | POLLERR)) {
      ssize_t r = read(outP[0], buf, sizeof buf);
      if (r <= 0) break;
      out.append(buf, size_t(r));
    }
  }
  if (inP[1] >= 0) close(inP[1]);
  close(outP[0]);
  int status = 0;
  waitpid(pid, &status, 0);
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
}

/** Keep tool output valid UTF-8 and bounded (builds can be long: keep the start and the end, where errors are). */
std::string tidy(std::string s) {
  std::string o;
  o.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    bool ok = n && i + n <= s.size();
    for (size_t k = 1; ok && k < n; ++k) ok = (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
    if (c == 0x1b) {  // strip ANSI colour sequences
      size_t e = i + 1;
      if (e < s.size() && s[e] == '[') { ++e; while (e < s.size() && !std::isalpha(static_cast<unsigned char>(s[e]))) ++e; }
      i = e + 1;
      continue;
    }
    if (ok) { o.append(s, i, n); i += n; } else { o += '?'; ++i; }
  }
  const size_t kMax = 80000;
  if (o.size() > kMax) {
    size_t head = 20000, tail = kMax - head;
    while (head < o.size() && (static_cast<unsigned char>(o[head]) & 0xC0) == 0x80) ++head;
    size_t from = o.size() - tail;
    while (from < o.size() && (static_cast<unsigned char>(o[from]) & 0xC0) == 0x80) ++from;
    o = o.substr(0, head) + "\n… [" + std::to_string(o.size() - head - (o.size() - from)) + " bytes omitted] …\n" + o.substr(from);
  }
  return o;
}

struct Tool {
  const char* name;
  const char* description;
  const char* schema;  // JSON Schema for the arguments
  bool readOnly;
};

const Tool TOOLS[] = {
    {"qnx_scan",
     "Scan a C/C++ project (or one file) for code that will not build or will behave differently on QNX 8.0. Returns "
     "compiler-style findings with the QNX replacement for each, and a readiness score. Preprocessor-aware: code under "
     "#ifdef __linux__ or a failing feature check is reported as info, not error.",
     R"({"type":"object","properties":{"path":{"type":"string","description":"Directory or file to scan"},"min_severity":{"type":"string","enum":["info","warning","error"],"default":"warning"},"format":{"type":"string","enum":["text","json","sarif"],"default":"text"}},"required":["path"]})",
     true},
    {"qnx_check_code",
     "Check a C/C++ snippet or file content for QNX 8.0 portability problems before writing it to disk.",
     R"({"type":"object","properties":{"code":{"type":"string"},"filename":{"type":"string","default":"snippet.c","description":"Used for language and platform-file detection"}},"required":["code"]})",
     true},
    {"qnx_explain_rule", "Explain a qnxport rule (e.g. QP021): what breaks on QNX, the QNX replacement, and the QNX docs link.",
     R"({"type":"object","properties":{"rule_id":{"type":"string","pattern":"^QP[0-9]{3}$"}},"required":["rule_id"]})", true},
    {"qnx_list_rules", "List every qnxport rule (id, severity, title). Each was verified against the QNX SDP 8.0 headers and libraries.",
     R"({"type":"object","properties":{}})", true},
    {"qnx_fix",
     "Mechanical fixes for a project: by default returns them as a unified diff (git apply-able) without changing files; "
     "with apply=true writes them. Covers <sys/vfs.h>, Linux clock ids, a missing <sys/socket.h>, and linking socket/fsnotify on QNX.",
     R"({"type":"object","properties":{"path":{"type":"string"},"apply":{"type":"boolean","default":false},"rules":{"type":"string","description":"Comma-separated rule ids to limit fixes to"}},"required":["path"]})",
     false},
    {"qnx_report", "Write QNX_PORTING.md and QNX_PORTING.html (readiness score, checklist, fixes) into a project.",
     R"({"type":"object","properties":{"path":{"type":"string"}},"required":["path"]})", false},
    {"qnx_build",
     "Cross-compile a project for QNX 8.0 with qcc (CMake, Meson, autotools or make), using the QNX SDP in Docker. "
     "Creates .qnxport.json and toolchain files on first use.",
     R"({"type":"object","properties":{"path":{"type":"string"}},"required":["path"]})", false},
    {"qnx_run",
     "Build, copy the configured artifacts to the QNX target over SSH and run the configured command there "
     "(\"artifacts\" and \"run\" in .qnxport.json). Returns the program's output from QNX.",
     R"({"type":"object","properties":{"path":{"type":"string"}},"required":["path"]})", false},
    {"qnx_target",
     "Manage the QNX 8.0 virtual target (QEMU): up boots it and waits for SSH, status prints uname, log prints the serial console, down stops it.",
     R"({"type":"object","properties":{"action":{"type":"string","enum":["status","up","down","log"]}},"required":["action"]})", false},
    {"qnx_target_exec", "Run a shell command on the QNX target and return its output (e.g. pidin, slog2info, ls /dev).",
     R"({"type":"object","properties":{"command":{"type":"string"}},"required":["command"]})", false},
    {"qnx_doctor", "Check the toolchain: Docker, the QNX SDP image and volume, qcc, and the QNX target.",
     R"({"type":"object","properties":{"path":{"type":"string","default":"."}}})", true},
};

std::string text(const std::string& s, bool isError = false) {
  return "{\"content\":[{\"type\":\"text\",\"text\":" + q(s) + "}],\"isError\":" + (isError ? "true" : "false") + "}";
}

std::string callTool(const std::string& self, const std::string& name, const json::Value& args) {
  auto arg = [&](const char* k, const std::string& d = "") { return args.str(k, d); };
  auto flag = [&](const char* k) { auto v = args.get(k); return v && v->type == json::Value::Type::Bool && v->b; };
  auto run = [&](std::vector<std::string> argv, const std::string& input = "") {
    argv.insert(argv.begin(), self);
    std::string out;
    int rc = capture(argv, input, out);
    // exit 1 from scan means "errors found": a result, not a tool failure
    return text(tidy(out) + (rc > 1 || (rc == 1 && name != "qnx_scan" && name != "qnx_check_code") ? "\n[exit status " + std::to_string(rc) + "]" : ""),
                rc > 1 || (rc == 1 && name != "qnx_scan" && name != "qnx_check_code"));
  };
  auto need = [&](const char* k) {
    if (arg(k).empty()) throw std::runtime_error(std::string("missing argument: ") + k);
    return arg(k);
  };

  if (name == "qnx_scan") {
    const std::string fmt = arg("format", "text");
    std::vector<std::string> a = {"scan", need("path"), "--no-color", "--min=" + arg("min_severity", "warning")};
    if (fmt == "json" || fmt == "sarif") a.push_back("--format=" + fmt);
    return run(a);
  }
  if (name == "qnx_check_code") return run({"scan", "--stdin", "--filename=" + arg("filename", "snippet.c"), "--no-color"}, need("code"));
  if (name == "qnx_explain_rule") {
    const Rule* r = ruleById(need("rule_id"));
    if (!r) return text("unknown rule " + arg("rule_id") + " (see qnx_list_rules)", true);
    static const char* sev[] = {"info", "warning", "error"};
    return text(std::string(r->id) + " — " + r->title + "\nseverity: " + sev[int(r->severity)] + "\n\n" + r->suggestion +
                (*r->docs ? std::string("\n\nQNX docs: ") + r->docs : "") + (r->fixable ? "\n\nqnx_fix can apply this mechanically." : ""));
  }
  if (name == "qnx_list_rules") return run({"rules"});
  if (name == "qnx_fix") {
    std::vector<std::string> a = {"fix", need("path"), "--no-color"};
    if (flag("apply")) a.push_back("--write");
    if (!arg("rules").empty()) a.push_back("--rule=" + arg("rules"));
    return run(a);
  }
  if (name == "qnx_report") return run({"report", need("path")});
  if (name == "qnx_build") return run({"build", need("path")});
  if (name == "qnx_run") return run({"run", need("path")});
  if (name == "qnx_target") {
    const std::string act = need("action");
    if (act != "up" && act != "down" && act != "status" && act != "log") return text("action must be up, down, status or log", true);
    return run({"target", act});
  }
  if (name == "qnx_target_exec") return run({"target", "ssh", need("command")});
  if (name == "qnx_doctor") return run({"doctor", arg("path", "."), "--no-color"});
  return "";
}

void reply(const std::string& id, const std::string& result) {
  std::cout << "{\"jsonrpc\":\"2.0\",\"id\":" << id << ",\"result\":" << result << "}\n" << std::flush;
}
void error(const std::string& id, int code, const std::string& msg) {
  std::cout << "{\"jsonrpc\":\"2.0\",\"id\":" << id << ",\"error\":{\"code\":" << code << ",\"message\":" << q(msg) << "}}\n" << std::flush;
}

}  // namespace

int runMcp(const std::string& self) {
  std::signal(SIGPIPE, SIG_IGN);
  std::string line;
  while (std::getline(std::cin, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty()) continue;
    json::Value msg;
    try {
      msg = json::parse(line);
    } catch (const std::exception& e) {
      error("null", -32700, e.what());
      continue;
    }
    const json::Value* idv = msg.get("id");
    const bool isRequest = idv && idv->type != json::Value::Type::Null;
    const std::string id = isRequest ? json::dump(*idv) : "null";
    const std::string method = msg.str("method", "");
    const json::Value* params = msg.get("params");
    static const json::Value empty;
    const json::Value& p = params ? *params : empty;
    if (!isRequest) continue;  // notifications (initialized, cancelled): nothing to answer

    if (method == "initialize") {
      // Answer with the client's protocol version when we can; every version since 2024-11-05 has what we use.
      const std::string v = p.str("protocolVersion", "2025-06-18");
      reply(id, "{\"protocolVersion\":" + q(v) + ",\"capabilities\":{\"tools\":{\"listChanged\":false}},\"serverInfo\":{\"name\":\"qnxport\",\"version\":\"" QNXPORT_VERSION
                "\"},\"instructions\":" +
                    q("qnxport ports C/C++ code to QNX 8.0. Typical loop: qnx_scan a project, qnx_fix (preview, then apply), fix the remaining "
                      "errors by hand using qnx_explain_rule, qnx_build to cross-compile with qcc, then qnx_target up and qnx_run to run it on QNX.") +
                    "}");
    } else if (method == "ping") {
      reply(id, "{}");
    } else if (method == "tools/list") {
      std::string tools;
      for (const auto& t : TOOLS) {
        if (!tools.empty()) tools += ',';
        tools += std::string("{\"name\":") + q(t.name) + ",\"description\":" + q(t.description) + ",\"inputSchema\":" + t.schema +
                 ",\"annotations\":{\"readOnlyHint\":" + (t.readOnly ? "true" : "false") + "}}";
      }
      reply(id, "{\"tools\":[" + tools + "]}");
    } else if (method == "tools/call") {
      const std::string name = p.str("name", "");
      static const json::Value noArgs = json::parse("{}");
      const json::Value* args = p.get("arguments");
      try {
        std::string r = callTool(self, name, args && args->type == json::Value::Type::Object ? *args : noArgs);
        if (r.empty()) error(id, -32602, "unknown tool: " + name);
        else reply(id, r);
      } catch (const std::exception& e) {
        reply(id, text(e.what(), true));
      }
    } else if (method == "resources/list") {
      reply(id, "{\"resources\":[]}");
    } else if (method == "prompts/list") {
      reply(id, "{\"prompts\":[]}");
    } else {
      error(id, -32601, "method not found: " + method);
    }
  }
  return 0;
}

}  // namespace qnxport
