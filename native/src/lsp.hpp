// Language Server Protocol server (stdio): qnxport diagnostics and quick fixes in any LSP editor.
#pragma once

namespace qnxport {
/** Serve LSP on stdin/stdout until `exit`. */
int runLsp();
}  // namespace qnxport
