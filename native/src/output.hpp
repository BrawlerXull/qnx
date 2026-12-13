#pragma once
#include <functional>
#include <string>
#include "scanner.hpp"

namespace qnxport {

struct Counts { int error = 0, warning = 0, info = 0; };
Counts count(const std::vector<Finding>& f);

/** JSON for one finding / a whole scan / the rule catalogue. */
std::string findingJson(const Finding& f);
std::string scanJson(const ProjectScan& s);
std::string findingsJson(const std::vector<Finding>& f);
std::string rulesJson();

/** SARIF 2.1.0 (GitHub code scanning). */
std::string sarif(const ProjectScan& s);

/** Markdown checklist (QNX_PORTING.md). */
std::string markdown(const ProjectScan& s, const std::string& projectName);

/** Compiler-style human output with source snippets. lineOf(file, line) returns the source line. */
std::string pretty(const std::vector<Finding>& f, bool color,
                   const std::function<std::string(const std::string&, int)>& lineOf);

}  // namespace qnxport
