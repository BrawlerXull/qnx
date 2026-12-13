#include "output.hpp"
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include "json.hpp"
#include "version.hpp"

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

Readiness readiness(const ProjectScan& s) {
  Readiness r;
  r.files = s.filesScanned;
  std::set<std::string> bad;
  for (const auto& f : s.findings) {
    if (f.severity == Severity::Error) bad.insert(f.file);
    if (f.inactive || f.severity == Severity::Info) continue;
    (f.fixes.empty() ? r.manual : r.autoFixable)++;
  }
  r.filesWithErrors = int(std::min<size_t>(bad.size(), size_t(std::max(0, r.files))));
  r.score = r.files ? int((100L * (r.files - r.filesWithErrors)) / r.files) : 100;
  if (r.score == 100 && !bad.empty()) r.score = 99;  // never claim 100 with errors outstanding
  return r;
}

static std::string title(const Finding& f) {
  std::string t = f.rule->title;
  if (f.why == Why::Preprocessor) t += " (compiled out on QNX)";
  else if (f.why == Why::PlatformFile) t += " (platform-specific file)";
  else if (f.why == Why::FeatureGuard) t += " (behind a feature check)";
  return t;
}

std::string findingTitle(const Finding& f) { return title(f); }

std::string findingJson(const Finding& f) {
  std::string o = "{\"ruleId\":" + q(f.rule->id) + ",\"severity\":" + q(severityName(f.severity)) + ",\"kind\":" + q(kindName(f.rule->kind)) +
                  ",\"title\":" + q(title(f)) + ",\"suggestion\":" + q(f.rule->suggestion);
  if (*f.rule->docs) o += ",\"docs\":" + q(f.rule->docs);
  o += ",\"file\":" + q(f.file) + ",\"line\":" + std::to_string(f.line) + ",\"col\":" + std::to_string(f.col) +
       ",\"endCol\":" + std::to_string(f.endCol) + ",\"inactive\":" + (f.inactive ? "true" : "false") +
       (f.why == Why::PlatformFile ? ",\"why\":\"platform-file\"" : f.why == Why::Preprocessor ? ",\"why\":\"preprocessor\""
        : f.why == Why::FeatureGuard ? ",\"why\":\"feature-guard\"" : "");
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

static std::string portsJson(const ProjectScan& s) {
  std::string o = "[";
  for (const auto& p : s.qnxPorts) {
    if (o.size() > 1) o += ",";
    o += "{\"port\":" + q(p.port) + ",\"self\":" + (p.self ? "true" : "false") + ",\"via\":" + q(p.via) + ",\"file\":" + q(p.file) +
         ",\"line\":" + std::to_string(p.line) + ",\"url\":" + q(portUrl(p.port)) + "}";
  }
  return o + "]";
}

static std::string readinessJson(const ProjectScan& s) {
  Readiness r = readiness(s);
  return "{\"score\":" + std::to_string(r.score) + ",\"filesWithErrors\":" + std::to_string(r.filesWithErrors) +
         ",\"autoFixable\":" + std::to_string(r.autoFixable) + ",\"manual\":" + std::to_string(r.manual) + "}";
}

std::string scanJson(const ProjectScan& s) {
  auto c = count(s.findings);
  char ms[32];
  std::snprintf(ms, sizeof ms, "%.2f", s.millis);
  return "{\"root\":" + q(s.root) + ",\"buildSystem\":" + q(s.buildSystem) + ",\"filesScanned\":" + std::to_string(s.filesScanned) +
         ",\"bytesScanned\":" + std::to_string(s.bytesScanned) + ",\"millis\":" + ms + ",\"summary\":{\"error\":" + std::to_string(c.error) +
         ",\"warning\":" + std::to_string(c.warning) + ",\"info\":" + std::to_string(c.info) + "},\"readiness\":" + readinessJson(s) + ",\"qnxPorts\":" + portsJson(s) + ",\"findings\":" + findingsJson(s.findings) + "}";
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
                   " |\n| Info | " + std::to_string(c.info) + " |\n| **QNX readiness** | **" + std::to_string(readiness(s).score) +
                   "%** of source files have no errors |\n| Fixable by `qnxport fix` | " + std::to_string(readiness(s).autoFixable) + " |\n\n";
  if (!s.qnxPorts.empty()) {
    md += "## Already ported to QNX\n\nThese have build recipes in [qnx-ports/build-files](https://github.com/qnx-ports/build-files): "
          "use them instead of porting them again.\n\n| Port | Found via |\n|---|---|\n";
    for (const auto& p : s.qnxPorts)
      md += "| [" + p.port + "](" + portUrl(p.port) + ")" + (p.self ? " (this project)" : "") + " | `" + p.via + "`" +
            (p.file.empty() || p.line < 0 ? "" : " in " + p.file + ":" + std::to_string(p.line + 1)) + " |\n";
    md += "\n";
  }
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

// ------------------------------------------------------------------ HTML report
namespace qnxport {

static std::string esc(const std::string& s) {
  std::string o;
  o.reserve(s.size());
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      default: o += c;
    }
  }
  return o;
}

/** Byte offset of UTF-16 column `col` in `line`. */
static size_t byteOfCol(const std::string& line, int col) {
  size_t i = 0;
  for (int n = 0; i < line.size() && n < col; ++i) {
    unsigned char c = static_cast<unsigned char>(line[i]);
    if ((c & 0xC0) != 0x80) n += c >= 0xF0 ? 2 : 1;
  }
  while (i < line.size() && (static_cast<unsigned char>(line[i]) & 0xC0) == 0x80) ++i;
  return i;
}

std::string html(const ProjectScan& s, const std::string& name, const std::string& generated,
                 const std::function<std::string(const std::string&, int)>& lineOf) {
  static const char* sev[] = {"info", "warning", "error"};
  const Counts c = count(s.findings);
  const Readiness rd = readiness(s);
  std::map<std::string, std::vector<const Finding*>> by;
  for (const auto& f : s.findings) by[f.rule->id].push_back(&f);
  std::vector<std::pair<std::string, std::vector<const Finding*>>> groups(by.begin(), by.end());
  auto worst = [](const std::vector<const Finding*>& v) { int w = 0; for (auto* f : v) w = std::max(w, int(f->severity)); return w; };
  std::stable_sort(groups.begin(), groups.end(), [&](auto& a, auto& b) {
    return worst(a.second) != worst(b.second) ? worst(a.second) > worst(b.second) : a.second.size() > b.second.size();
  });
  const double circ = 2 * 3.14159265 * 52;
  const char* tone = rd.score >= 90 ? "good" : rd.score >= 60 ? "fair" : "poor";

  std::string h = R"~(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>QNX porting report — )~" + esc(name) + R"~(</title>
<style>
:root{--bg:#fbfbfa;--fg:#1d1d1f;--mute:#6b6b70;--line:#e6e6e3;--card:#fff;--code:#f4f4f2;--err:#c4302b;--warn:#b46a00;--info:#2f6fb3;--good:#1f8a4c;--fair:#b46a00;--poor:#c4302b;--add:#e6f4ea;--mark:#fde7e5}
@media (prefers-color-scheme:dark){:root{--bg:#141416;--fg:#ececee;--mute:#9a9aa2;--line:#2a2a2e;--card:#1b1b1e;--code:#202024;--err:#ff6b61;--warn:#f0a53a;--info:#6aa8f0;--good:#4cc27f;--fair:#f0a53a;--poor:#ff6b61;--add:#173323;--mark:#3d1c1a}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.5 -apple-system,BlinkMacSystemFont,"Segoe UI",Inter,sans-serif}
main{max-width:980px;margin:0 auto;padding:48px 24px 80px}header{display:flex;gap:32px;align-items:center;flex-wrap:wrap;margin-bottom:36px}
h1{font-size:28px;margin:0 0 4px;letter-spacing:-.01em}.sub{color:var(--mute);font-size:13px}
.ring{position:relative;width:128px;height:128px;flex:none}.ring svg{transform:rotate(-90deg)}.ring b{position:absolute;inset:0;display:grid;place-items:center;font-size:30px;font-variant-numeric:tabular-nums}
.score{display:flex;flex-direction:column;align-items:center;gap:6px;flex:none}.score small{color:var(--mute);font-size:12px}
.tiles{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:12px;margin:0 0 36px}
.tile{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:14px 16px}.tile b{display:block;font-size:24px;font-variant-numeric:tabular-nums}.tile span{color:var(--mute);font-size:13px}
.error{color:var(--err)}.warning{color:var(--warn)}.info{color:var(--info)}
details{background:var(--card);border:1px solid var(--line);border-radius:10px;margin:0 0 10px}summary{cursor:pointer;padding:14px 16px;display:flex;gap:12px;align-items:baseline;list-style:none}
summary::-webkit-details-marker{display:none}summary .id{font:600 12px ui-monospace,SFMono-Regular,Menlo,monospace}summary .n{margin-left:auto;color:var(--mute);font-variant-numeric:tabular-nums}
.chip{font-size:11px;font-weight:600;text-transform:uppercase;letter-spacing:.04em;padding:2px 7px;border-radius:99px;border:1px solid currentColor}
.body{padding:0 16px 14px;border-top:1px solid var(--line)}.help{color:var(--mute);margin:12px 0}.help a{color:var(--info)}
.occ{margin:12px 0 0}.loc{font:12px ui-monospace,SFMono-Regular,Menlo,monospace;color:var(--mute)}.note{font-size:13px;color:var(--mute)}
pre{background:var(--code);border-radius:6px;padding:8px 10px;margin:4px 0 0;overflow-x:auto;font:13px/1.45 ui-monospace,SFMono-Regular,Menlo,monospace}
mark{background:var(--mark);color:inherit;border-bottom:2px solid var(--err);border-radius:2px}.fix{background:var(--add)}
.dim{opacity:.6}h2{font-size:17px;margin:40px 0 12px}ol{padding-left:20px}code{font:13px ui-monospace,SFMono-Regular,Menlo,monospace;background:var(--code);padding:1px 5px;border-radius:4px}
footer{margin-top:48px;color:var(--mute);font-size:12px}
</style></head><body><main>
<header><div class="score"><div class="ring"><svg width="128" height="128" viewBox="0 0 128 128"><circle cx="64" cy="64" r="52" fill="none" style="stroke:var(--line)" stroke-width="12"/>
<circle cx="64" cy="64" r="52" fill="none" style="stroke:var(--)~" + tone + R"~()" stroke-width="12" stroke-linecap="round" stroke-dasharray=")~" +
                  std::to_string(circ * rd.score / 100.0) + " " + std::to_string(circ) + R"~("/></svg><b>)~" + std::to_string(rd.score) + R"~(%</b></div><small>QNX readiness</small></div>
<div><h1>)~" + esc(name) + R"~( → QNX 8.0</h1><div class="sub">)~" + std::to_string(rd.files - rd.filesWithErrors) + " of " + std::to_string(rd.files) +
                  " source files have no blocking issue · build system: " + esc(s.buildSystem) + " · " + esc(generated) + R"~(</div></div></header>
<section class="tiles">
<div class="tile"><b class="error">)~" + std::to_string(c.error) + R"~(</b><span>errors — will not build</span></div>
<div class="tile"><b class="warning">)~" + std::to_string(c.warning) + R"~(</b><span>warnings — builds, behaves differently</span></div>
<div class="tile"><b class="info">)~" + std::to_string(c.info) + R"~(</b><span>info — compiled out / advice</span></div>
<div class="tile"><b>)~" + std::to_string(rd.autoFixable) + R"~(</b><span>fixable by <code>qnxport fix</code></span></div>
</section>
)~";
  if (!s.qnxPorts.empty()) {
    h += "<h2>Already ported to QNX</h2><p class=\"help\">These have build recipes in <a href=\"https://github.com/qnx-ports/build-files\">qnx-ports/build-files</a>: "
         "use them instead of porting them again.</p><p>";
    for (const auto& p : s.qnxPorts)
      h += "<a class=\"port\" href=\"" + esc(portUrl(p.port)) + "\">" + esc(p.port) + (p.self ? " · this project" : "") + "</a> <span class=\"note\">" + esc(p.via) + "</span><br>";
    h += "</p>\n";
  }
  if (groups.empty()) h += "<p>✅ Nothing Linux-specific found. Next: <code>qnxport build</code>.</p>\n";
  else h += "<h2>Findings by rule</h2>\n";
  for (auto& [id, fs] : groups) {
    const Rule* r = ruleById(id);
    const int w = worst(fs);
    h += std::string("<details") + (w == 2 ? " open" : "") + "><summary><span class=\"chip " + sev[w] + "\">" + sev[w] + "</span><span class=\"id\">" +
         esc(id) + "</span><span>" + esc(r->title) + "</span><span class=\"n\">" + std::to_string(fs.size()) + "</span></summary><div class=\"body\">" +
         "<p class=\"help\">" + esc(r->suggestion) + (*r->docs ? std::string(" <a href=\"") + esc(r->docs) + "\">QNX docs ↗</a>" : "") + "</p>\n";
    for (size_t i = 0; i < fs.size() && i < 50; ++i) {
      const Finding& f = *fs[i];
      const std::string src = lineOf(f.file, f.line);
      h += std::string("<div class=\"occ") + (f.inactive ? " dim" : "") + "\"><div class=\"loc\">" + esc(f.file) + ":" + std::to_string(f.line + 1) +
           ":" + std::to_string(f.col + 1) + (f.why == Why::Preprocessor ? " · compiled out on QNX" : f.why == Why::PlatformFile ? " · platform-specific file" : "") +
           "</div>";
      if (!src.empty()) {
        const size_t b = byteOfCol(src, f.col), e = std::max(b, byteOfCol(src, f.endCol));
        h += "<pre>" + esc(src.substr(0, b)) + "<mark>" + esc(src.substr(b, e - b)) + "</mark>" + esc(src.substr(e)) + "</pre>";
      }
      for (const auto& x : f.fixes)
        h += "<pre class=\"fix\">✎ " + esc(x.label) + (x.file.empty() || x.file == f.file ? "" : " — " + esc(x.file)) + "\n+ " + esc(x.text) + "</pre>";
      if (!f.note.empty()) h += "<div class=\"note\">" + esc(f.note) + "</div>";
      h += "</div>\n";
    }
    if (fs.size() > 50) h += "<p class=\"note\">… and " + std::to_string(fs.size() - 50) + " more (see <code>qnxport scan</code>)</p>";
    h += "</div></details>\n";
  }
  h += R"~(<h2>Next steps</h2><ol>
<li><code>qnxport fix --write</code> applies the mechanical fixes (<code>qnxport fix</code> shows the diff first).</li>
<li>Work through the remaining errors above; each has the QNX replacement and a link to the QNX 8.0 docs.</li>
<li><code>qnxport init</code> then <code>qnxport build</code> cross-compiles with qcc.</li>
<li><code>qnxport target up</code> boots QNX 8.0 in QEMU; <code>qnxport run</code> deploys and runs your program there.</li>
</ol><footer>Generated by qnxport )" QNXPORT_VERSION R"~( · every rule is verified against the QNX SDP 8.0 headers and libraries.</footer>
</main></body></html>
)~";
  return h;
}

}  // namespace qnxport
