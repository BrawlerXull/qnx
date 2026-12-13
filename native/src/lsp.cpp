// `qnxport lsp`: a Language Server Protocol server over stdio.
// The engine the VS Code extension runs as WebAssembly, for every other editor: CLion (LSP4IJ), Neovim, Helix, Zed,
// Emacs (eglot / lsp-mode), Sublime Text, Kate. Diagnostics as you type; the engine's fixes as quick fixes.
#include "lsp.hpp"

#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <iostream>
#include <map>
#include <string>

#include "json.hpp"
#include "output.hpp"
#include "rules.hpp"
#include "scanner.hpp"
#include "version.hpp"

namespace qnxport {
namespace {

using json::q;

// Raw read(2): iostreams may block filling a whole buffer from a pipe the editor keeps open.
class Input {
 public:
  bool line(std::string& out) {
    out.clear();
    for (;;) {
      const size_t nl = buf_.find('\n', pos_);
      if (nl != std::string::npos) { out = buf_.substr(pos_, nl - pos_); pos_ = nl + 1; return true; }
      if (!fill()) return false;
    }
  }
  bool bytes(size_t n, std::string& out) {
    while (buf_.size() - pos_ < n) if (!fill()) return false;
    out = buf_.substr(pos_, n);
    pos_ += n;
    return true;
  }

 private:
  bool fill() {
    if (pos_ > 0) { buf_.erase(0, pos_); pos_ = 0; }
    char tmp[65536];
    ssize_t n;
    do n = ::read(0, tmp, sizeof tmp); while (n < 0 && errno == EINTR);
    if (n <= 0) return false;
    buf_.append(tmp, size_t(n));
    return true;
  }
  std::string buf_;
  size_t pos_ = 0;
};

bool readMessage(Input& in, std::string& body) {
  size_t len = 0;
  bool any = false;
  for (std::string line; in.line(line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) {
      if (!any) continue;
      return in.bytes(len, body);
    }
    any = true;
    static const std::string key = "content-length:";
    std::string lower;
    for (char c : line.substr(0, key.size())) lower += char(std::tolower(static_cast<unsigned char>(c)));
    if (lower == key) len = std::stoul(line.substr(key.size()));
  }
  return false;
}

void send(const std::string& body) {
  std::cout << "Content-Length: " << body.size() << "\r\n\r\n" << body;
  std::cout.flush();
}
void reply(const std::string& id, const std::string& result) { send("{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":" + result + "}"); }
void notify(const std::string& method, const std::string& params) {
  send("{\"jsonrpc\":\"2.0\",\"method\":" + q(method) + ",\"params\":" + params + "}");
}

std::string range(int l0, int c0, int l1, int c1) {
  return "{\"start\":{\"line\":" + std::to_string(l0) + ",\"character\":" + std::to_string(c0) + "},\"end\":{\"line\":" +
         std::to_string(l1) + ",\"character\":" + std::to_string(c1) + "}}";
}

/** file:///a/b%20c/x.c → /a/b c/x.c (for the file name the engine sees: platform-file inference, .c vs .cpp). */
std::string pathOf(const std::string& uri) {
  std::string p = uri.rfind("file://", 0) == 0 ? uri.substr(7) : uri;
  std::string out;
  for (size_t i = 0; i < p.size(); ++i) {
    if (p[i] == '%' && i + 2 < p.size()) { out += char(std::stoi(p.substr(i + 1, 2), nullptr, 16)); i += 2; }
    else out += p[i];
  }
  return out;
}

struct Doc { std::string text, language; };

bool isSource(const std::string& path, const std::string& language) {
  if (language == "c" || language == "cpp" || language == "objective-c" || language == "objective-cpp" || language == "cuda") return true;
  const size_t dot = path.rfind('.');
  if (dot == std::string::npos) return false;
  const std::string e = path.substr(dot);
  return e == ".c" || e == ".h" || e == ".cc" || e == ".cpp" || e == ".cxx" || e == ".hpp" || e == ".hh" || e == ".hxx" || e == ".ipp" ||
         e == ".inl" || e == ".m" || e == ".mm";
}

std::string diagnosticsFor(const std::string& uri, const Doc& d) {
  std::string out = "[";
  if (!isSource(pathOf(uri), d.language)) return "[]";
  const std::string path = pathOf(uri);
  const size_t slash = path.rfind('/');
  FileResult r = scanSource(d.text, path.substr(slash == std::string::npos ? 0 : slash + 1));
  for (const auto& f : r.findings) {
    if (out.size() > 1) out += ",";
    const int sev = f.severity == Severity::Error ? 1 : f.severity == Severity::Warning ? 2 : 3;
    std::string msg = findingTitle(f) + ". " + f.rule->suggestion;
    if (!f.note.empty()) msg += "\n(" + f.note + ")";
    std::string fixes = "[";
    for (const auto& x : f.fixes) {
      if (!x.file.empty() && x.file != f.file) continue;  // single-document mode: edits to other files are left to `qnxport fix`
      if (fixes.size() > 1) fixes += ",";
      fixes += "{\"title\":" + q(x.label) + ",\"range\":" + range(x.line, x.col, x.endLine, x.endCol) + ",\"newText\":" + q(x.text) + "}";
    }
    fixes += "]";
    out += "{\"range\":" + range(f.line, f.col, f.line, std::max(f.endCol, f.col + 1)) + ",\"severity\":" + std::to_string(sev) +
           ",\"code\":" + q(f.rule->id) + ",\"source\":\"qnxport\",\"message\":" + q(msg) +
           (*f.rule->docs ? ",\"codeDescription\":{\"href\":" + q(f.rule->docs) + "}" : std::string()) +
           (f.inactive ? ",\"tags\":[1]" : "") + ",\"data\":{\"fixes\":" + fixes + "}}";
  }
  return out + "]";
}

void publish(const std::string& uri, const Doc& d) {
  notify("textDocument/publishDiagnostics", "{\"uri\":" + q(uri) + ",\"diagnostics\":" + diagnosticsFor(uri, d) + "}");
}

/** Quick fixes: every engine fix carried in the diagnostics the client sends back (the `data` we attached). */
std::string codeActions(const json::Value& params) {
  const std::string uri = params.get("textDocument") ? params.get("textDocument")->str("uri", "") : "";
  std::string out = "[";
  const json::Value* ctx = params.get("context");
  const json::Value* diags = ctx ? ctx->get("diagnostics") : nullptr;
  if (!diags || diags->type != json::Value::Type::Array) return "[]";
  for (const auto& d : diags->a) {
    if (d.str("source", "") != "qnxport") continue;
    const json::Value* data = d.get("data");
    const json::Value* fixes = data ? data->get("fixes") : nullptr;
    if (!fixes || fixes->type != json::Value::Type::Array) continue;
    for (const auto& x : fixes->a) {
      if (out.size() > 1) out += ",";
      out += "{\"title\":" + q(x.str("title", "qnxport fix")) + ",\"kind\":\"quickfix\",\"isPreferred\":true,\"diagnostics\":[" + json::dump(d) +
             "],\"edit\":{\"changes\":{" + q(uri) + ":[{\"range\":" + (x.get("range") ? json::dump(*x.get("range")) : "null") +
             ",\"newText\":" + q(x.str("newText", "")) + "}]}}}";
    }
  }
  return out + "]";
}

}  // namespace

int runLsp() {
  Input in;
  std::map<std::string, Doc> docs;
  bool shutdown = false;
  for (std::string body; readMessage(in, body);) {
    const json::Value m = json::parse(body);
    const std::string method = m.str("method", "");
    const json::Value* idv = m.get("id");
    const std::string id = idv ? json::dump(*idv) : "";
    const json::Value* params = m.get("params");
    const json::Value empty;
    const json::Value& p = params ? *params : empty;
    const json::Value* td = p.get("textDocument");

    if (method == "initialize") {
      reply(id, "{\"capabilities\":{\"positionEncoding\":\"utf-16\",\"textDocumentSync\":{\"openClose\":true,\"change\":1},"
                "\"codeActionProvider\":{\"codeActionKinds\":[\"quickfix\"]}},\"serverInfo\":{\"name\":\"qnxport\",\"version\":" +
                    q(QNXPORT_VERSION) + "}}");
    } else if (method == "shutdown") {
      shutdown = true;
      reply(id, "null");
    } else if (method == "exit") {
      return shutdown ? 0 : 1;
    } else if (method == "textDocument/didOpen" && td) {
      Doc& d = docs[td->str("uri", "")];
      d = {td->str("text", ""), td->str("languageId", "")};
      publish(td->str("uri", ""), d);
    } else if (method == "textDocument/didChange" && td) {
      const json::Value* ch = p.get("contentChanges");
      auto it = docs.find(td->str("uri", ""));
      if (it != docs.end() && ch && ch->type == json::Value::Type::Array && !ch->a.empty()) {
        it->second.text = ch->a.back().str("text", it->second.text);  // full sync: the last change is the whole document
        publish(it->first, it->second);
      }
    } else if (method == "textDocument/didClose" && td) {
      docs.erase(td->str("uri", ""));
      notify("textDocument/publishDiagnostics", "{\"uri\":" + q(td->str("uri", "")) + ",\"diagnostics\":[]}");
    } else if (method == "textDocument/codeAction") {
      reply(id, codeActions(p));
    } else if (!id.empty() && !method.empty()) {
      send("{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"error\":{\"code\":-32601,\"message\":" + q("method not found: " + method) + "}}");
    }
  }
  return 0;
}

}  // namespace qnxport
