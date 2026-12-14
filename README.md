# qnxport

**Port C and C++ code to QNX 8.0: find what will break, fix what can be fixed mechanically, cross-compile with qcc, and run the result on a QNX target, from the terminal, VS Code, CI, or an AI agent.**

[![CI](https://github.com/BrawlerXull/qnx/actions/workflows/ci.yml/badge.svg)](https://github.com/BrawlerXull/qnx/actions/workflows/ci.yml)
![rules](https://img.shields.io/badge/rules-78-blue) ![checks](https://img.shields.io/badge/verified%20against%20SDP%208.0-257%20checks-brightgreen) ![license](https://img.shields.io/badge/license-Apache--2.0-lightgrey)

**Website: [qnxport.vercel.app](https://qnxport.vercel.app)** · **Try it in the browser: [qnxport.vercel.app/playground](https://qnxport.vercel.app/playground/)** (mirror: [brawlerxull.github.io/qnx](https://brawlerxull.github.io/qnx/))

```console
$ qnxport scan test/fixtures/linuxy
…
server.c:13:14: warning: epoll call [QP021]
 13 |     int ep = epoll_create1(0);
    |              ^~~~~~~~~~~~~
  = help: Replace with poll()/select(), or ionotify() + MsgReceive() for a QNX-native event loop.
  = docs: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/i/ionotify.html

server.c:16:14: error: syscall() does not exist on QNX [QP020]
 16 |     long n = syscall(SYS_gettid);
    |              ^~~~~~~
  = help: QNX is a microkernel with no Linux syscall table, and has no syscall(). Call the libc function instead (e.g. gettid() from <process.h>).
…
1 file · build system: make · 6 errors · 2 warnings · 3 info
QNX readiness 0% (0/1 files error-free)

$ qnxport fix . --write        # mechanical fixes, shown as a git-applyable diff without --write
$ qnxport build .              # qcc / q++ for aarch64le or x86_64 (CMake, Meson, autotools, make)
$ qnxport target up            # boots QNX 8.0 in QEMU on this machine, SSH on localhost:2222
$ qnxport run .                # build → copy to the target → run it there
```

![QNX porting report for nginx](docs/img/report-nginx.png)

## Why

Most C/C++ code that "runs on Unix" was only ever built on Linux and macOS. On QNX 8.0 it breaks in ways that are tedious to discover one compiler error at a time: there is no `epoll`, no `syscall()`, no `/proc/self/exe`, the BSD socket API needs `libsocket`, `inotify` needs `libfsnotify`, `if(UNIX AND NOT APPLE)` in CMake is suddenly true, and `config.sub` from 2010 rejects the target triple. Some problems only show at run time, such as `/dev/shm` or the `/proc` layout.

qnxport finds all of these in one pass, tells you the QNX replacement with a link to the QNX 8.0 documentation, and then takes you the rest of the way: cross-compiling with the real SDP and running on a real QNX kernel.

## What's in the box

| | |
|---|---|
| **CLI** (C++17, one static binary) | `scan`, `fix`, `report`, `rules`, `init`, `build`, `deploy`, `run`, `target`, `doctor`, `mcp`, `lsp` |
| **VS Code extension** | diagnostics as you type, from the same C++ engine compiled to WebAssembly (no server, no Python, nothing to install), quick fixes, error and warning counts in the status bar, and build/run commands |
| **GitHub Action** | `uses: BrawlerXull/qnx@main`: SARIF into code scanning, a job summary, and a severity gate |
| **Any other editor** | `qnxport lsp`: a Language Server for Neovim, Helix, Emacs, Sublime Text, Kate and CLion ([setup](docs/EDITORS.md)) |
| **Already ported?** | `scan` and `report` name the dependencies (and the project itself) that already have a QNX recipe in [qnx-ports/build-files](https://github.com/qnx-ports/build-files), so you reuse them instead of porting them again |
| **Upstream-ready recipes** | `qnxport init --qnx-ports` writes a build recipe in the [qnx-ports/build-files](https://github.com/qnx-ports/build-files) layout (recursive make, both architectures, the flags the scan found), so a finished port builds like QNX's own and can be contributed there |
| **MCP server** | `qnxport mcp`: 11 tools so Claude Code, Cursor and other agents can scan, fix, build and run on QNX |
| **QNX target** | `qnxport target up` builds a QNX 8.0 image with `mkqnximage` and boots it in QEMU; deploy and run work with no further setup. When the program crashes, `run` fetches the core QNX's `dumper` wrote and prints a backtrace with the SDP's gdb |
| **Playground** | [qnxport.vercel.app/playground](https://qnxport.vercel.app/playground/) (source: [`docs/playground/`](docs/playground/index.html)): paste C/C++ in a browser and see QNX findings and apply fixes, with the WebAssembly engine running locally in the page |
| **Reports** | `QNX_PORTING.html` (readiness score, highlighted source, fix previews) and `QNX_PORTING.md` (checklist) |
| **Runs on QNX** | qnxport cross-compiles itself with its own `build` command and runs on QNX 8.0, including the MCP server ([evidence](docs/EVIDENCE.md)) |

## How it works

qnxport is a small compiler front end, not a grep:

- **Lexer.** It understands comments, line splices, string and raw-string literals, and `#include` header names. `epoll_wait(` inside a string or comment is not a finding.
- **Preprocessor evaluated from QNX's point of view.** `#if` / `#ifdef` / `#elif` are evaluated three-valued (true / false / unknown) with QNX's predefined macros (`__QNX__`, `__QNXNTO__`, `__unix__`, `__ELF__`, `__GNUC__`) and `__has_include`. Code under `#ifdef __linux__` is reported as info ("compiled out on QNX"), not error. A Linux-only `#if` chain that falls through to `#error` on QNX is an error (QP051).
- **Feature-check aware.** Code under a positive `#ifdef HAVE_EPOLL` or `#if defined(JEMALLOC_MADVISE_DONTDUMP)` is info: on QNX the configure check fails and the code is left out. Its `#else` branch is what QNX compiles, so findings there stay errors.
- **Platform-file aware.** `ae_epoll.c`, `linux.c` and `src/win/` are compiled only for their platform, so their findings are info.
- **Build files too.** It reads CMake, Meson, Make and autotools files and finds missing `-lsocket` and `-lfsnotify`, `if(UNIX AND NOT APPLE)`, an outdated `config.sub`, and options qcc rejects.
- **One engine, three targets.** The same C++ sources build the native CLI, the WebAssembly module in the VS Code extension (about 130 KB, `-sSINGLE_FILE`), and the QNX binary. The CLI and the editor cannot disagree, and a test checks this file by file.
- **Fast.** It scans files in parallel and reads each file once. Columns are reported in UTF-16 units, so editor squiggles line up with non-ASCII source.

### Verified against QNX SDP 8.0, not from memory

Every rule that says "X does not exist on QNX" (or "use Y instead") is checked by `tools/verify/run.py`. It compiles and links a probe program with `qcc` for both aarch64le and x86_64, and runs path and service checks on a live QNX 8.0 target. **201 checks, 0 mismatches**, including programs built with qcc and run on the target, because some differences only show at run time (`sysconf(_SC_PHYS_PAGES)` compiles on QNX and returns -1). See [docs/VERIFIED.md](docs/VERIFIED.md). Running the verifier corrected the rule set several times. inotify *does* exist on QNX 8.0 (in `libfsnotify`), and so do `<malloc.h>`, `/proc/self/cmdline` and `/dev/mqueue`. `syscall()` does not exist at all. qcc rejects `-static-libstdc++`. 56 of the 60 rules are backed by a check; the other 4 are preprocessor and build-logic rules covered by unit tests. Full list: [docs/RULES.md](docs/RULES.md).

## Results on real projects

Measured on an Apple M1 (8 cores), warm cache, with `qnxport scan <dir> --stats`:

| Project | Files | Size | Scan time | Errors | Warnings | Readiness |
|---|---:|---:|---:|---:|---:|---:|
| curl | 1,118 | 9.6 MiB | 38 ms | 2 | 18 | 99% |
| redis | 856 | 15.2 MiB | 34 ms | 12 | 13 | 98% |
| libuv | 382 | 3.3 MiB | 10 ms | 1 | 7 | 99% |
| nginx | 411 | 6.5 MiB | 14 ms | 1 | 1 | 99% |
| systemd | 3,508 | 46.2 MiB | 122 ms | 1,633 | 566 | 84% |
| Valkey 9.2.2 | 916 | 14.8 MiB | 37 ms | 24 | 16 | 97% |

That is 300–490 MiB/s with 54 MB peak RSS on systemd. The errors in curl and nginx are true positives: curl's `ephiperfifo.c` epoll example and nginx using sockets without `-lsocket`. So are the `-ldl`/`-lrt`/`-lpthread` link errors in redis, libuv and Valkey: QNX 8.0 has none of those libraries, and each of these lines sits in a branch QNX takes (redis's "all other OSes", Valkey's CMake `elseif (UNIX)`, libuv's host test build); the same flags inside `if(APPLE)` or `ifeq ($(uname_S),Linux)` are reported as info. redis and Valkey share code, and with it the problems we hit porting Valkey to QNX for real ([examples/valkey](examples/valkey)): an empty `#define _XOPEN_SOURCE`, `IOV_MAX`, a `struct malloc_stats` that QNX's `<malloc.h>` already defines, plus hiredis's sd-event adapter and jemalloc's `#include <sys/syscall.h>`. systemd is Linux by design, and qnxport says so. During development, the platform-file and feature-check inference removed 40 false errors from libuv and redis alone.

*Readiness* is the share of source files with no error finding, i.e. the files expected to compile for QNX unchanged.

## Quick start

Prebuilt binaries (Linux x86_64/aarch64, static; macOS arm64/x86_64) and the VS Code extension are on the
[releases page](https://github.com/BrawlerXull/qnx/releases). Install the latest into `~/.local/bin`:

```sh
curl -fsSL https://raw.githubusercontent.com/BrawlerXull/qnx/main/install.sh | sh
```

No install at all: open the repository in GitHub Codespaces (*Code › Codespaces*). The dev container builds qnxport and
installs the VS Code extension; `qnxport scan examples/codelab/sensor-hub` works right away. As a
[pre-commit](https://pre-commit.com) hook: `{ repo: https://github.com/BrawlerXull/qnx, rev: v0.3.2, hooks: [{ id: qnxport }] }`.

Or build from source:

```sh
git clone https://github.com/BrawlerXull/qnx && cd qnx
make -C native                       # → native/build/qnxport (needs a C++17 compiler)
native/build/qnxport scan path/to/your/project
native/build/qnxport report path/to/your/project     # QNX_PORTING.html + .md
```

To build and run on QNX you need the QNX SDP 8.0 (a free non-commercial licence from [qnx.com](https://www.qnx.com/products/everywhere/)). On macOS and Linux, qnxport runs the SDP in Docker:

```sh
scripts/setup-sdp.sh                 # one time: builds the image, installs SDP 8.0 into a volume (asks for your myQNX login)
native/build/qnxport doctor          # checks Docker, the SDP, qcc and the target
native/build/qnxport init  myproj --arch=aarch64le   # .qnxport.json + CMake toolchain / Meson cross file
native/build/qnxport init  myproj --qnx-ports        # or: a qnx-ports/build-files recipe in myproj/qnx/ports/<name>
native/build/qnxport build myproj
native/build/qnxport target image && native/build/qnxport target up
native/build/qnxport run   myproj    # set "artifacts" and "run" in .qnxport.json
```

The step-by-step tutorial is [docs/CODELAB.md](docs/CODELAB.md): it takes a small Linux network service to QNX 8.0 in QEMU.

### VS Code

```sh
make -C native wasm                  # WebAssembly engine (uses the emscripten Docker image)
cd vscode && npm install && npm run package   # → qnxport-vscode-0.3.2.vsix
code --install-extension qnxport-vscode-0.3.2.vsix
```

Diagnostics appear as you type in C/C++ files. Compiled-out code is faded. Quick fixes apply the engine's exact edits, add an `#elif defined(__QNX__)` branch, or open the QNX docs. *qnxport: Scan Workspace* uses the CLI when it is installed (adding the build-file rules) and falls back to WebAssembly.

### GitHub Actions

```yaml
permissions: { contents: read, security-events: write }
steps:
  - uses: actions/checkout@v4
  - uses: BrawlerXull/qnx@main
    with: { path: ., min-severity: warning, fail-on: error }
```

Findings appear in the Security tab and the job summary. The SARIF includes `fixes`.

### Other editors (LSP)

`qnxport lsp` is a Language Server Protocol server running the same engine: diagnostics and quick fixes in Neovim, Helix,
Emacs, Sublime Text, Kate and CLion (via LSP4IJ). Setup for each: [docs/EDITORS.md](docs/EDITORS.md).

### AI agents (MCP)

`.mcp.json` in this repo registers the server for Claude Code. For other clients, run `qnxport mcp` on stdio. The tools are `qnx_scan`, `qnx_check_code`, `qnx_explain_rule`, `qnx_list_rules`, `qnx_fix`, `qnx_report`, `qnx_build`, `qnx_run`, `qnx_target`, `qnx_target_exec` and `qnx_doctor`. With them, an agent can take a project from "doesn't build" to "running on QNX" and check its own work on the target (`pidin`, `slog2info`).

## For judges

| Criterion | Where to look |
|---|---|
| Works, and is not a mock-up | [docs/EVIDENCE.md](docs/EVIDENCE.md) is generated by `scripts/evidence.sh` from live runs: qnxport cross-compiled with qcc 12.2.0, QNX 8.0 booting in QEMU on a Mac, and qnxport scanning code *on QNX* |
| Technical depth | the C++ engine (`native/src/analyzer.cpp`): lexer, three-valued preprocessor, feature-check and platform-file inference; one engine shipped as native, WebAssembly and QNX binaries |
| Use of QNX technology | QNX SDP 8.0 (qcc, `mkqnximage`, QNX 8.0 kernel in QEMU, `io-sock`), rules for QNX 4/6/7 → 8.0 migration (PCI server API, QNX 4 API, dropped 32-bit targets), advice that points at QNX primitives (`ionotify`, pulses, `name_attach`, `SYSPAGE_ENTRY`, slog2) |
| Accuracy | [docs/VERIFIED.md](docs/VERIFIED.md): 257 compile, link and run-time checks against SDP 8.0; results on curl, redis, libuv, nginx, systemd and Valkey above; 161 tests (`npm test`) |
| Developer experience | VS Code as-you-type diagnostics, an LSP server for every other editor, "already ported" pointers to qnx-ports recipes, `fix` with git-applyable diffs, HTML report, GitHub code scanning, MCP for agents |
| Measured against real ports | [docs/EVAL.md](docs/EVAL.md): the unpatched upstream source of 72 qnx-ports projects, scored against the files and lines QNX engineers actually changed, next to a `__linux__` grep baseline. The gaps it found became nine new rules |
| Tutorial | [docs/CODELAB.md](docs/CODELAB.md) |
| Real port | [examples/valkey](examples/valkey): Valkey 9.2.2 (the Redis fork) built with qcc and serving `GET`/`SET`/Lua/`BGSAVE` on QNX 8.0. Every problem qnxport missed became a verified rule (QP083–QP091). Also [examples/codelab](examples/codelab) |

## Limits (honest)

- qnxport reads tokens and the preprocessor, not types. It cannot tell that a `d_type` access is on a struct you defined yourself, and it does not expand your own macros. Feature-check and platform-file inference are heuristics; they are tested, and each finding says why it was downgraded.
- `fix` covers mechanical rewrites only: headers, clock ids, a missing include, CMake link libraries. Replacing epoll with poll, or Linux affinity with `ThreadCtl(_NTO_TCTL_RUNMASK)`, is your call. qnxport tells you what to use and links the docs.
- On Apple Silicon the QEMU target runs under TCG (emulation), not HVF. QNX's startup reads `ID_AA64PFR0_EL1.GIC`; Apple cores report no GIC system-register interface, so startup asks for a memory-mapped GIC CPU interface that QEMU's virt GICv3 board does not have. It still boots in about 3 s and is SSH-ready in about 9 s. The QEMU target is aarch64 only for now.
- Building and running need the QNX SDP 8.0 and a licence from QNX. Scanning, fixing, reports, the extension and the Action do not.
- CMake's QCC compiler module passes `-lang-c++`, which qcc 12 warns is deprecated. That warning comes from CMake, not from qnxport's toolchain file.

## Layout

```
native/        C++ engine + CLI + MCP server (src/), WebAssembly build (scripts/), Makefile, CMakeLists.txt
vscode/        VS Code extension (TypeScript; loads the WebAssembly engine)
action.yml     GitHub Action
tools/verify/  ground-truth probes against QNX SDP 8.0 and the target
scripts/       setup-sdp.sh (SDP in Docker), evidence.sh, sdp-shell.sh
docker/        the SDP build image
test/          node --test suite: native and WebAssembly engines, CLI, fix, report, MCP
docs/          RULES, VERIFIED, EVIDENCE, CODELAB
examples/      real projects ported with qnxport
```

## License

Apache-2.0. QNX is a trademark of BlackBerry Limited; this project is not affiliated with or endorsed by BlackBerry or QNX.
