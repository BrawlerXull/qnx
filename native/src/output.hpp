#pragma once
#include <functional>
#include <string>
#include "scanner.hpp"

namespace qnxport {

struct Counts { int error = 0, warning = 0, info = 0; };
Counts count(const std::vector<Finding>& f);

/**
 * QNX readiness: the share of scanned source files with no (active) error finding, i.e. files expected to
 * compile for QNX unchanged. Also counts what `qnxport fix` can do mechanically.
 */
struct Readiness { int score = 100; int files = 0; int filesWithErrors = 0; int autoFixable = 0; int manual = 0; };
Readiness readiness(const ProjectScan& s);

/** JSON for one finding / a whole scan / the rule catalogue. */
std::string findingJson(const Finding& f);
std::string scanJson(const ProjectScan& s);
std::string findingsJson(const std::vector<Finding>& f);
/** "Rule title (compiled out on QNX)": the title with why a finding is downgraded. */
std::string findingTitle(const Finding& f);
std::string rulesJson();

/** SARIF 2.1.0 (GitHub code scanning). */
std::string sarif(const ProjectScan& s);

/** Markdown checklist (QNX_PORTING.md). */
std::string markdown(const ProjectScan& s, const std::string& projectName);

/** Self-contained HTML report (QNX_PORTING.html). */
std::string html(const ProjectScan& s, const std::string& projectName, const std::string& generated,
                 const std::function<std::string(const std::string&, int)>& lineOf);

/** Compiler-style human output with source snippets. lineOf(file, line) returns the source line. */
std::string pretty(const std::vector<Finding>& f, bool color,
                   const std::function<std::string(const std::string&, int)>& lineOf);

}  // namespace qnxport
