// WebAssembly entry points used by the VS Code extension (and vscode.dev).
// Same analyzer as the native CLI — one engine everywhere.
#include <cstdlib>
#include <cstring>
#include <string>
#include "output.hpp"
#include "scanner.hpp"

static char* dup(const std::string& s) {
  char* p = static_cast<char*>(std::malloc(s.size() + 1));
  std::memcpy(p, s.c_str(), s.size() + 1);
  return p;
}

extern "C" {

/** Analyse one buffer. Returns a malloc'd JSON array of findings; free with qp_free. */
char* qp_scan(const char* text, const char* filename) {
  auto r = qnxport::scanSource(text, filename);
  qnxport::sortFindings(r.findings);
  std::string socketLine = std::to_string(r.socketIncludeLine);
  return dup("{\"socketIncludeLine\":" + socketLine + ",\"findings\":" + qnxport::findingsJson(r.findings) + "}");
}

/** The rule catalogue as JSON. */
char* qp_rules() { return dup(qnxport::rulesJson()); }

void qp_free(char* p) { std::free(p); }
}
