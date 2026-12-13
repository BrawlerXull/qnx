// `qnxport init --qnx-ports`: a build recipe in the layout of github.com/qnx-ports/build-files/ports/<name>,
// so a finished port can be built the way QNX's own ports are, and contributed there.
#pragma once
#include <string>
#include <vector>

#include "scanner.hpp"

namespace qnxport {

/** Write the recipe into `outDir` (created). Returns the files written, relative to outDir. */
std::vector<std::string> writeQnxPortsRecipe(const std::string& name, const std::string& buildSystem, const ProjectScan& scan,
                                             const std::string& outDir);

}  // namespace qnxport
