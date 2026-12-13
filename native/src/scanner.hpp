#pragma once
#include "ports.hpp"
#include <string>
#include <string_view>
#include <vector>
#include "rules.hpp"

namespace qnxport {

enum class Why : unsigned char { None, Preprocessor, PlatformFile, FeatureGuard };

/** A mechanical edit that resolves a finding (`qnxport fix`, editor quick fixes). */
struct Fix {
  std::string label;
  std::string file;              // file to edit; empty = the finding's file
  size_t begin = 0, end = 0;     // byte range in that file (begin == end: insertion)
  int line = 0, col = 0;         // the same range in editor coordinates (0-based, UTF-16 columns)
  int endLine = 0, endCol = 0;
  std::string text;              // replacement
};

struct Finding {
  const Rule* rule;
  Severity severity;
  std::string file;
  int line = 0;    // 0-based
  int col = 0;     // 0-based, in UTF-16 code units (what VS Code and JS use)
  int endCol = 0;  // exclusive
  /** Code that the QNX preprocessor compiles out (e.g. inside #ifdef __linux__). Reported as info. */
  bool inactive = false;
  Why why = Why::None;
  std::string note;  // extra context, e.g. the #error message
  std::vector<Fix> fixes;
};

struct FileResult {
  std::vector<Finding> findings;
  int socketIncludeLine = -1;
  int regexLine = -1;          // first active regcomp()/regexec() call, or -1  // first active #include of a socket header, or -1
  int inotifyIncludeLine = -1; // first active #include <sys/inotify.h>, or -1
  int minMaxLine = -1, minMaxCol = 0;  // first active MIN()/MAX() use, when the file does not define them
  bool definesMinMax = false, includesSysParam = false, definesIovMax = false;
  std::string platformFile;    // non-empty when the file name marks it platform-specific (e.g. "linux")
};

struct ProjectScan {
  std::string root;
  int filesScanned = 0;
  unsigned long long bytesScanned = 0;
  double millis = 0;
  std::string buildSystem;
  std::vector<Finding> findings;
  std::vector<PortHit> qnxPorts;
  bool hasInstallRules = false;  // any build file has CMake install() / an install: target  // dependencies (or the project) already ported in qnx-ports/build-files
};

/** Analyse one C/C++ translation unit's text. */
FileResult scanSource(std::string_view text, const std::string& file);

/** Scan a whole tree, in parallel. threads == 0 → hardware concurrency. */
ProjectScan scanProject(const std::string& root, unsigned threads = 0);

std::string detectBuildSystem(const std::string& root);
bool isSourceFile(std::string_view filename);

/** Stable ordering: file, line, column, rule id. */
void sortFindings(std::vector<Finding>& f);

}  // namespace qnxport
