// Model Context Protocol server (stdio) exposing qnxport to AI coding agents.
#pragma once
#include <string>

namespace qnxport {
/** Serve MCP on stdin/stdout until EOF. `self` is how to re-invoke this executable (argv[0]). */
int runMcp(const std::string& self);
}  // namespace qnxport
