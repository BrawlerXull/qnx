#include "output.hpp"
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include "json.hpp"

namespace qnxport {

using json::q;

Counts count(const std::vector<Finding>& fs) {
  Counts c;
  for (const auto& f : fs) {
    if (f.severity == Severity::Error) ++c.error;
    else if (f.severity == Severity::Warning) ++c.warning;
    else ++c.info;
  }
  return c;
}

static std::string title(const Finding& f) {
  std::string t = f.rule->title;
  if (f.why == Why::Preprocessor) t += " (compiled out on QNX)";
  else if (f.why == Why::PlatformFile) t += " (platform-specific file)";
  return t;
}

std::string findingJson(const Finding& f) {
  std::string o = "{\"ruleId\":" + q(f.rule->id) + ",\"severity\":" + q(severityName(f.severity)) + ",\"kind\":" + q(kindName(f.rule->kind)) +
                  ",\"title\":" + q(title(f)) + ",\"suggestion\":" + q(f.rule->suggestion);
  if (*f.rule->docs) o += ",\"docs\":" + q(f.rule->docs);
  o += ",\"file\":" + q(f.file) + ",\"line\":" + std::to_string(f.line) + ",\"col\":" + std::to_string(f.col) +
       ",\"endCol\":" + std::to_string(f.endCol) + ",\"inactive\":" + (f.inactive ? "true" : "false") +
       (f.why == Why::PlatformFile ? ",\"why\":\"platform-file\"" : f.why == Why::Preprocessor ? ",\"why\":\"preprocessor\"" : "");
  if (!f.note.empty()) o += ",\"note\":" + q(f.note);
  if (!f.fixes.empty()) {
    o += ",\"fixes\":[";
    for (size_t i = 0; i < f.fixes.size(); ++i) {
      const Fix& x = f.fixes[i];
      o += std::string(i ? "," : "") + "{\"label\":" + q(x.label) + ",\"file\":" + q(x.file.empty() ? f.file : x.file) +
           ",\"line\":" + std::to_string(x.line) + ",\"col\":" + std::to_string(x.col) + ",\"endLine\":" + std::to_string(x.endLine) +
           ",\"endCol\":" + std::to_string(x.endCol) + ",\"text\":" + q(x.text) + "}";
    }
    o += "]";
  }
  return o + "}";
}

std::string findingsJson(const std::vector<Finding>& fs) {
  std::string o = "[";
  for (size_t i = 0; i < fs.size(); ++i) { if (i) o += ','; o += findingJson(fs[i]); }
  return o + "]";
}

std::string scanJson(const ProjectScan& s) {
  auto c = count(s.findings);
  char ms[32];
  std::snprintf(ms, sizeof ms, "%.2f", s.millis);
  return "{\"root\":" + q(s.root) + ",\"buildSystem\":" + q(s.buildSystem) + ",\"filesScanned\":" + std::to_string(s.filesScanned) +
         ",\"bytesScanned\":" + std::to_string(s.bytesScanned) + ",\"millis\":" + ms + ",\"summary\":{\"error\":" + std::to_string(c.error) +
         ",\"warning\":" + std::to_string(c.warning) + ",\"info\":" + std::to_string(c.info) + "},\"findings\":" + findingsJson(s.findings) + "}";
}

std::string rulesJson() {
  std::string o = "[";
  bool first = true;
  for (const auto& r : RULES) {
    if (!first) o += ',';
    first = false;
    o += "{\"id\":" + q(r.id) + ",\"kind\":" + q(kindName(r.kind)) + ",\"severity\":" + q(severityName(r.severity)) + ",\"title\":" + q(r.title) +
         ",\"suggestion\":" + q(r.suggestion) + (*r.docs ? ",\"docs\":" + q(r.docs) : std::string()) + "}";
  }
  return o + "]";
}

std::string sarif(const ProjectScan& s) {
  static const char* level[] = {"note", "warning", "error"};
  std::set<std::string> ids;
  for (const auto& f : s.findings) ids.insert(f.rule->id);
  std::string rules;
  for (const auto& id : ids) {
    const Rule* r = ruleById(id);
    if (!rules.empty()) rules += ',';
    rules += "{\"id\":" + q(r->id) + ",\"shortDescription\":{\"text\":" + q(r->title) + "},\"help\":{\"text\":" + q(r->suggestion) + "}" +
             (*r->docs ? ",\"helpUri\":" + q(r->docs) : std::string()) + ",\"defaultConfiguration\":{\"level\":" + q(level[int(r->severity)]) + "}}";
  }
  std::string results;
  for (const auto& f : s.findings) {
    if (!results.empty()) results += ',';
    results += "{\"ruleId\":" + q(f.rule->id) + ",\"level\":" + q(level[int(f.severity)]) + ",\"message\":{\"text\":" +
               q(title(f) + ". " + f.rule->suggestion) + "},\"locations\":[{\"physicalLocation\":{\"artifactLocation\":{\"uri\":" + q(f.file) +
               "},\"region\":{\"startLine\":" + std::to_string(f.line + 1) + ",\"startColumn\":" + std::to_string(f.col + 1) +
               ",\"endColumn\":" + std::to_string(f.endCol + 1) + "}}}]";
    if (!f.fixes.empty()) {  // SARIF 2.1.0 §3.55: fixes as artifact replacements (1-based lines and UTF-16 columns)
      results += ",\"fixes\":[";
      for (size_t i = 0; i < f.fixes.size(); ++i) {
        const Fix& x = f.fixes[i];
        results += std::string(i ? "," : "") + "{\"description\":{\"text\":" + q(x.label) + "},\"artifactChanges\":[{\"artifactLocation\":{\"uri\":" +
                   q(x.file.empty() ? f.file : x.file) + "},\"replacements\":[{\"deletedRegion\":{\"startLine\":" + std::to_string(x.line + 1) +
                   ",\"startColumn\":" + std::to_string(x.col + 1) + ",\"endLine\":" + std::to_string(x.endLine + 1) +
                   ",\"endColumn\":" + std::to_string(x.endCol + 1) + "},\"insertedContent\":{\"text\":" + q(x.text) + "}}]}]}";
      }
      results += "]";
    }
    results += "}";
  }
  return "{\"version\":\"2.1.0\",\"$schema\":\"https://json.schemastore.org/sarif-2.1.0.json\",\"runs\":[{\"tool\":{\"driver\":{\"name\":\"qnxport\","
         "\"informationUri\":\"https://github.com/BrawlerXull/qnx\",\"rules\":[" + rules + "]}},\"results\":[" + results + "]}]}";
}

std::string markdown(const ProjectScan& s, const std::string& name) {
  static const char* icon[] = {"🔵", "🟡", "🔴"};
  auto c = count(s.findings);
  std::string md = "# QNX 8.0 porting report — " + name + "\n\n| | |\n|---|---|\n| Build system | `" + s.buildSystem + "` |\n| Source files scanned | " +
                   std::to_string(s.filesScanned) + " |\n| Errors | " + std::to_string(c.error) + " |\n| Warnings | " + std::to_string(c.warning) +
                   " |\n| Info | " + std::to_string(c.info) + " |\n\n";
  if (s.findings.empty()) return md + "✅ No Linux-specific constructs found. Next: `qnxport build`.\n";
  // group by rule, most severe first
  std::map<std::string, std::vector<const Finding*>> by;
  for (const auto& f : s.findings) by[f.rule->id].push_back(&f);
  std::vector<std::pair<std::string, std::vector<const Finding*>>> groups(by.begin(), by.end());
  std::stable_sort(groups.begin(), groups.end(), [](auto& a, auto& b) {
    auto worst = [](auto& v) { int w = 0; for (auto* f : v) w = std::max(w, int(f->severity)); return w; };
    return worst(a.second) > worst(b.second);
  });
  md += "## Checklist\n\n";
  for (auto& [id, fs] : groups) {
    const Rule* r = ruleById(id);
    int worst = 0;
    for (auto* f : fs) worst = std::max(worst, int(f->severity));
    md += "### " + std::string(icon[worst]) + " " + id + " — " + r->title + " (" + std::to_string(fs.size()) + ")\n\n" + r->suggestion;
    if (*r->docs) md += std::string(" [QNX docs](") + r->docs + ")";
    md += "\n\n";
    for (size_t i = 0; i < fs.size() && i < 30; ++i)
      md += "- [ ] `" + fs[i]->file + ":" + std::to_string(fs[i]->line + 1) + "`" + (fs[i]->why == Why::Preprocessor ? " _(compiled out on QNX)_" : fs[i]->why == Why::PlatformFile ? " _(platform-specific file)_" : "") + "\n";
    if (fs.size() > 30) md += "- … and " + std::to_string(fs.size() - 30) + " more\n";
    md += "\n";
  }
  return md;
}

std::string pretty(const std::vector<Finding>& fs, bool color, const std::function<std::string(const std::string&, int)>& lineOf) {
  const char* R = color ? "\x1b[0m" : "";
  const char* B = color ? "\x1b[1m" : "";
  const char* D = color ? "\x1b[2m" : "";
  const char* C = color ? "\x1b[36m" : "";
  const char* sev[] = {color ? "\x1b[1;34minfo" : "info", color ? "\x1b[1;33mwarning" : "warning", color ? "\x1b[1;31merror" : "error"};
  const char* car[] = {color ? "\x1b[1;34m" : "", color ? "\x1b[1;33m" : "", color ? "\x1b[1;31m" : ""};
  std::string o;
  for (const auto& f : fs) {
    o += std::string(B) + f.file + ":" + std::to_string(f.line + 1) + ":" + std::to_string(f.col + 1) + ": " + R + sev[int(f.severity)] + R + B + ": " +
         title(f) + R + " " + D + "[" + f.rule->id + "]" + R + "\n";
    std::string src = lineOf(f.file, f.line);
    if (!src.empty()) {
      for (auto& ch : src) if (ch == '\t') ch = ' ';
      std::string num = std::to_string(f.line + 1);
      std::string pad(num.size(), ' ');
      o += std::string(C) + " " + num + " | " + R + src + "\n";
      // caret line (columns are UTF-16; good enough for the ASCII-heavy code this sees)
      std::string caret(size_t(f.col), ' ');
      caret += '^';
      if (f.endCol - f.col > 1) caret += std::string(size_t(f.endCol - f.col - 1), '~');
      o += std::string(C) + " " + pad + " | " + R + car[int(f.severity)] + caret + R + "\n";
    }
    o += std::string(C) + "  = help: " + R + f.rule->suggestion + "\n";
    if (*f.rule->docs) o += std::string(C) + "  = docs: " + R + f.rule->docs + "\n";
    o += "\n";
  }
  return o;
}

}  // namespace qnxport
