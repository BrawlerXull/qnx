# Devpost submission: qnxport

*Paste-ready text for the Devpost form. Each section matches a Devpost field. Numbers are from the README and docs/EVIDENCE.md and can be reproduced with the commands given there.*

**Tagline (≤ 200 chars):** Port C/C++ to QNX 8.0 in an afternoon: find what breaks, auto-fix what's mechanical, build with qcc, and run it on QNX in QEMU, from the terminal, VS Code, CI or an AI agent.

**Category:** Developer Tooling & Host Tools · also submitted for Best Codelab/Tutorial.

**Website:** https://qnxport.vercel.app · **Try it in the browser (no install):** https://qnxport.vercel.app/playground/ · **Code:** https://github.com/BrawlerXull/qnx

---

## Inspiration

Bringing existing C/C++ code to QNX usually starts with a compiler error, then another, then a hundred more. Then come the problems that don't show up at compile time: `/proc/self/exe` isn't there, `sysconf(_SC_PHYS_PAGES)` returns -1, the socket API lives in `libsocket`, and `if(UNIX AND NOT APPLE)` in CMake is suddenly true. The knowledge needed to fix all this is scattered across QNX docs, forum posts and people's heads. We wanted one tool that knows all of it, proves every claim against the real SDP, and takes you from "does this build on QNX?" to "it's running on QNX" without leaving your editor.

## What it does

qnxport is a single C++ binary (also compiled to WebAssembly) that covers the whole porting loop:

- **`scan`**: 78 rules covering what will not build or will behave differently on QNX 8.0. Each finding shows the source, the QNX replacement and a link to the QNX 8.0 docs. The scanner evaluates `#if` from QNX's point of view, so code under `#ifdef __linux__`, behind a failing `HAVE_*` feature check, or in `*_linux.c` files is reported as info, not error. A Linux `#if` chain that falls through to `#error` on QNX is an error. Build files are checked too: missing `-lsocket`/`-lfsnotify`, `if(UNIX AND NOT APPLE)`, an outdated `config.sub`, and options qcc rejects. There are also rules for older QNX code moving to 8.0: the QNX 6 PCI API, the QNX 4 API, and dropped 32-bit targets.
- **Already ported?** `scan` names the dependencies (and the project itself) that already have a QNX recipe in QNX's [qnx-ports/build-files](https://github.com/qnx-ports/build-files) (153 ports): curl's scan points at the QNX recipes for c-ares, nghttp2, zstd, zlib and libuv, so nobody ports them twice.
- **`fix`**: mechanical fixes as a `git apply`-able diff, or applied in place. It never touches compiled-out code, and running it twice changes nothing.
- **`report`**: a self-contained HTML page with a readiness score, highlighted source and fix previews, plus a Markdown checklist.
- **`init` / `build`**: generates CMake toolchain files and Meson cross files, then cross-compiles with qcc in the QNX SDP. On a Mac, the SDP runs in Docker. `init --qnx-ports` writes a build recipe in the qnx-ports layout (recursive make, both architectures, the link flags the scan found), so a finished port builds like QNX's own ports and can be contributed upstream.
- **`target up`**: builds a QNX 8.0 image with `mkqnximage` and boots it in QEMU on your laptop, SSH-ready in about 9 s. **`run`** builds, copies to the target and runs your program there. If it crashes, `run` copies the core dump QNX's `dumper` wrote and prints a backtrace with the SDP's gdb (`#0 average (n=4, r=0x0) at crashy.c:5`).
- **VS Code extension**: diagnostics as you type from the same engine compiled to WebAssembly (no language server, nothing to install), with quick fixes. Tested in a real VS Code in CI.
- **Every other editor (`qnxport lsp`)**: a Language Server with the same diagnostics and quick fixes for Neovim, Helix, Emacs, Sublime Text, Kate and CLion.
- **Easy to try:** static release binaries for Linux and macOS with a one-line installer, a Codespaces dev container, a pre-commit hook, and a browser playground at https://qnxport.vercel.app/playground/ (landing page: https://qnxport.vercel.app).
- **GitHub Action**: SARIF into code scanning (including SARIF `fixes`) and a severity gate.
- **MCP server (`qnxport mcp`)**: 11 tools, so an AI coding agent can scan, fix, build and run on QNX, and check its own work on the target.
- **A codelab** that ports a Linux epoll/timerfd service to QNX, then rewrites it QNX-native with timer pulses, `ionotify()` and slog2.

## How we built it

- **Engine (C++17):** a hand-written lexer (comments, line splices, raw strings, header names) and a three-valued (true/false/unknown) `#if` evaluator seeded with QNX's predefined macros and `__has_include`. On top sit rule tables and inference for feature-check guards and platform-specific files. Columns are in UTF-16 so editor squiggles line up. Scanning is parallel; all of systemd (46 MiB) takes about 0.1 s on an M1.
- **One engine, three binaries:** the same sources build the native CLI, a 130 KB WebAssembly module for VS Code (emscripten), and a QNX aarch64 binary built with qnxport's own `build` command. qnxport, including its MCP server, runs *on* QNX 8.0.
- **Ground truth instead of memory:** `tools/verify` compiles and links a probe program with qcc for aarch64le and x86_64 for every API claim. It runs path and service checks, and small programs, on the live QNX target. That's 257 checks with 0 mismatches. The verifier repeatedly corrected us:
  - inotify *does* exist on QNX 8.0 (in libfsnotify), and so do `<malloc.h>`, `/proc/self/cmdline` and `/dev/mqueue`;
  - `syscall()` does not exist at all;
  - qcc rejects `-static-libstdc++`;
  - `-lpthread`, `-ldl`, `-lrt` and `-lutil` do not just add nothing on QNX 8.0: the libraries do not exist, so the link fails. We had called them harmless (info); the evaluation against real ports made us check, and the rule is now an error;
  - `sysconf(_SC_PHYS_PAGES)` compiles but returns -1. We had recommended it, and we found out by running the codelab on the target.
- **Target:** `mkqnximage` in the SDP container builds the disk and IFS. QEMU runs on the host, and qnxport manages the key, port forwarding, boot detection and SSH.
- **Measured on real code:** curl, redis, libuv, nginx and systemd. Feature-check and platform-file inference removed 40 false errors from libuv and redis; the errors that remain are true positives.

## Challenges we ran into

- **QNX on Apple Silicon.** HVF acceleration fails in QNX's startup. It reads `ID_AA64PFR0_EL1.GIC`, Apple cores report no GIC system-register interface, and startup then asks for a memory-mapped GIC CPU interface that QEMU's virt board doesn't have. We use TCG instead (boots in about 3 s) and documented why.
- **Licence activation is bound to the machine.** In Docker, every container is a new machine. We pinned the container's hostname and MAC address everywhere qnxport runs the SDP.
- **False positives on real projects.** Real code is full of `#ifdef HAVE_EPOLL`, `ae_epoll.c` and `<ngx_config.h>`-style project headers. Getting libuv from 9 errors to 0 without hiding real problems took the three-valued preprocessor plus feature-check and platform-file inference, each tested both ways (the `#else` branch of a feature check stays live).
- **A deadlock that only exists on QNX.** Valkey with `--daemonize yes` logged "Ready" and then froze. `pidin` showed the main thread in MUTEX state. QNX mutexes check ownership, so a fork() child cannot unlock a mutex its parent held; Linux lets that through. We confirmed it with a 10-line program on the target and turned it into rule QP091.
- **Being right about QNX.** Several "obvious" Linux-vs-QNX facts we started with were wrong. We stopped trusting memory and made the SDP and the target the source of truth.

## Accomplishments that we're proud of

- 257 compile, link and run-time checks against QNX SDP 8.0 and a live target, with 0 mismatches.
- A Linux service ported, built and running on QNX 8.0 in QEMU on a laptop. Then the same service rewritten as an idiomatic QNX pulse-driven server, all captured in a codelab with real output.
- **Measured against what QNX engineers actually changed.** [EVAL.md](EVAL.md) scans the unpatched upstream source of 72 ports from qnx-ports and checks which of the files the porters modified qnxport flags. Blind, before tuning: 26% of modified C/C++ files at any severity, against 14% for a `__linux__` grep. The misses became nine qcc-checked rules (`<pty.h>`, `<elf.h>`, `<endian.h>`, `struct timeval` without `<sys/time.h>`, `SA_RESTART`, `regcomp` without libregex, …), which raise that to 32%. That second figure is no longer blind, and the doc says so.
- **Valkey 9.2.2 runs on QNX 8.0.** The Redis fork is built with qcc and serves `GET`, `SET`, Lua `EVAL`, `BGSAVE` and `valkey-benchmark` on the target. The port found 11 problems, and qnxport had missed most of them. Each one became a rule, checked against the SDP and the target: an empty `_XOPEN_SOURCE`, `IOV_MAX`, names QNX headers already use, `FD_SETSIZE` at 256, and a fork-while-holding-a-mutex deadlock that only exists on QNX. qnxport now flags them on the unmodified Valkey source in 37 ms.
- The tool ports itself: qnxport cross-compiles qnxport, and it runs on QNX, MCP server included.
- One engine that is identical in the terminal, the editor, CI and on QNX, checked file by file by the test suite (161 tests).

## What we learned

- QNX 8.0 is very POSIX. Most porting work is about Linux-isms that were never POSIX (epoll, timerfd, `syscall()`, `/proc`, `sysinfo()`) plus a few QNX packaging facts (`libsocket`, `libfsnotify`).
- Some differences only exist at run time, so a porting tool has to end with a run on a real QNX kernel.
- QNX's message-passing model (channels, pulses, `ionotify()`, resource managers) makes event loops simpler than their Linux equivalents once you use it.

## What's next for qnxport

- More `fix` coverage: epoll → poll rewrites for simple loops, and CMake/Meson conditions.
- Type-aware checks through a clang plugin, for cases a token-level engine can't see.
- An x86_64 QEMU target, and running test suites on the target (`qnxport test`).
- Upstreaming QNX support patches found with qnxport to the projects we scanned.

## Built with

C++17 · WebAssembly (emscripten) · TypeScript · VS Code API · QNX SDP 8.0 (qcc/q++ 12.2, mkqnximage) · QNX 8.0 (io-sock, slog2, pulses, ionotify) · QEMU · Docker · CMake · Meson · SARIF · GitHub Actions · Model Context Protocol · Node.js test runner · Python

## Links

- Website: https://qnxport.vercel.app (mirror: https://brawlerxull.github.io/qnx/)
- Browser playground (WebAssembly, nothing uploaded): https://qnxport.vercel.app/playground/
- Code: https://github.com/BrawlerXull/qnx
- Install: `curl -fsSL https://raw.githubusercontent.com/BrawlerXull/qnx/main/install.sh | sh`
- Latest release (CLI binaries, VS Code extension): https://github.com/BrawlerXull/qnx/releases/latest
- Codelab: https://github.com/BrawlerXull/qnx/blob/main/docs/CODELAB.md
- Evidence (generated from live runs): https://github.com/BrawlerXull/qnx/blob/main/docs/EVIDENCE.md
- Verification table: https://github.com/BrawlerXull/qnx/blob/main/docs/VERIFIED.md
- Evaluation against 72 qnx-ports projects: https://github.com/BrawlerXull/qnx/blob/main/docs/EVAL.md
- Valkey on QNX 8.0: https://github.com/BrawlerXull/qnx/tree/main/examples/valkey
