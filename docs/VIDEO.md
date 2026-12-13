# Demo video script (about 3 minutes)

Record at 1920×1080 with the terminal font at 18 pt or larger. Before recording, boot the target (`qnxport target up`) so you don't wait on camera. Every command below has been run for real; the outputs are in docs/CODELAB.md and docs/EVIDENCE.md.

| Time | Screen | Say |
|---|---|---|
| 0:00–0:15 | Title card: "qnxport: port C/C++ to QNX 8.0", then the README hero | "Most C and C++ code was only ever built on Linux. On QNX 8.0 it breaks in ways you find one compiler error at a time. qnxport finds them all at once, fixes what it can, builds with qcc, and runs your code on QNX." |
| 0:15–0:40 | Terminal: `qnxport scan examples/codelab/sensor-hub` and scroll the findings | "Here's a small Linux service: epoll, timerfd, sysinfo, /proc/self/exe. Nine errors, nine warnings, each with the QNX replacement and a link to the QNX docs. It reads the preprocessor the way QNX's compiler does, so code under `#ifdef __linux__` isn't an error." |
| 0:40–0:55 | `qnxport fix … ` (diff), then `--write` | "Mechanical fixes come as a diff you can review or `git apply`: the missing socket header, the Linux clock ID, linking libsocket in CMake." |
| 0:55–1:10 | VS Code with `sensor_hub.c` open: squiggles, a faded `#ifdef __linux__` block, the lightbulb quick fix | "The same C++ engine runs in VS Code as WebAssembly. Diagnostics as you type, no server to install." |
| 1:10–1:30 | `qnxport report …` and open `QNX_PORTING.html` (or show docs/img/report-nginx.png) | "For a whole project you get a report and a readiness score. This is nginx: 410 of 411 files are ready, and the one error is real." |
| 1:30–2:05 | `qnxport build` (sped up), then `qnxport target up` (show "up in 3.0s … ready"), then `qnxport run` showing the HTTP responses from QNX | "qnxport cross-compiles with the real QNX SDP in Docker, boots QNX 8.0 in QEMU on this Mac in about ten seconds, and runs the service there. That's the Linux service answering HTTP on the QNX microkernel." |
| 2:05–2:25 | `examples/codelab/qnx-native/sensor_hub.c` (the MsgReceivePulse loop), then the run with `slog2info` output | "The codelab then rewrites it the QNX way: a kernel timer pulse, ionotify from io-sock, one MsgReceivePulse loop, and logging to slog2." |
| 2:25–2:45 | docs/VERIFIED.md scrolling: probe table, then "Run-time checks on a QNX 8.0 target" | "Every rule is checked against the SDP: 233 compile, link and run-time checks. That's how we learned sysconf(_SC_PHYS_PAGES) compiles on QNX but returns minus one, so now qnxport warns about it." |
| 2:45–3:00 | Claude Code (or any MCP client) calling `qnx_scan` / `qnx_target_exec`; end on the GitHub Security tab or the Action summary | "It's also an MCP server for AI agents and a GitHub Action for CI. qnxport: from 'does this build on QNX?' to 'it's running on QNX'." |

**Tips:** use `--no-color` only if colours look washed out in the recording. Speed up the build and SDP waits 4×. Show `uname -a` from the target at least once.
