// Dependencies (and projects) that already have a QNX port in github.com/qnx-ports/build-files.
#pragma once
#include <string>
#include <vector>

#include "ports_index.hpp"

namespace qnxport {

struct PortHit {
  std::string port;  // directory name under build-files/ports
  std::string via;   // how we found it: "find_package(ZLIB)", "deps/lua", "-lz", "project(curl)"
  std::string file;  // where (relative), may be empty
  int line = -1;     // 0-based, -1 when not tied to a line
  bool self = false; // the scanned project itself is the port
};

struct NamedText { std::string rel, name, text; };

/** Match build files, vendored directories and the project name against the qnx-ports index. */
std::vector<PortHit> findQnxPorts(const std::string& rootName, const std::vector<NamedText>& buildFiles,
                                  const std::vector<std::string>& vendoredDirs);

inline std::string portUrl(const std::string& port) {
  return "https://github.com/qnx-ports/build-files/tree/" + std::string(QNX_PORTS_COMMIT.substr(0, 12)) + "/ports/" + port;
}

}  // namespace qnxport
