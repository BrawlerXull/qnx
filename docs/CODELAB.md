# Codelab: port a Linux service to QNX 8.0, then make it QNX-native

**Time:** about 45 minutes, plus a one-time 20-minute SDP install.
**You will need:** macOS or Linux, Docker, about 8 GB of disk, and a free QNX licence ([qnx.com/products/everywhere](https://www.qnx.com/products/everywhere/)).

You will take `sensor-hub`, a small Linux service that samples a sensor once a second and serves the latest reading over HTTP, and:

1. find everything in it that will not build or will behave differently on QNX 8.0,
2. fix the mechanical problems automatically and the rest by hand,
3. cross-compile it with the QNX toolchain,
4. boot QNX 8.0 in QEMU on your machine and run the service there,
5. rewrite its event loop the QNX way, with kernel timer pulses, `ionotify()` and slog2.

Every output below was captured from a real run (QNX SDP 8.0, qcc 12.2.0, QNX 8.0 aarch64le in QEMU on an Apple M1). The code for each stage is in [`examples/codelab/`](../examples/codelab/): `sensor-hub/` (start), `solution/` (after step 5), `qnx-native/` (after step 8).

---

## 1. Set up (10 minutes, plus the SDP download)

```sh
git clone https://github.com/BrawlerXull/qnx && cd qnx
make -C native                         # builds native/build/qnxport
export PATH="$PWD/native/build:$PATH"
```

Scanning needs nothing else. To build and run on QNX, install the SDP once. It goes into a Docker volume, so it works the same on macOS and Linux:

```sh
scripts/setup-sdp.sh                   # asks for your myQNX email and password; installs SDP 8.0 + the QEMU target packages
qnxport doctor
```

```console
✔ Docker is running
✔ SDP image qnxport/sdp:8.0
✔ SDP volume qnx-sdp
✔ qcc works with the SDP environment
✘ QNX target at root@localhost:2222
    → boot the QEMU target: qnxport target image && qnxport target up
```

The last line is expected: you will boot the target in step 6.

> On Apple Silicon, `setup-sdp.sh` checks that Docker Desktop has *Use Rosetta for x86_64/amd64 emulation* turned on, because the SDP's host tools are x86_64 Linux binaries.

## 2. Meet sensor-hub (2 minutes)

```sh
cp -R examples/codelab/sensor-hub ~/sensor-hub && cd ~/sensor-hub
```

[`sensor_hub.c`](../examples/codelab/sensor-hub/sensor_hub.c) is about 90 lines of very ordinary Linux code:

- an `epoll` loop that waits on a listening socket and a `timerfd` that fires every second,
- `clock_gettime(CLOCK_BOOTTIME)` for uptime,
- `sysinfo()` and `get_nprocs()` for a start-up banner, `syscall(SYS_gettid)` for the thread id, `readlink("/proc/self/exe")` for its own path,
- a CMake file that links `librt` under `if(UNIX AND NOT APPLE)`.

On Linux it prints its banner and answers `curl localhost:8080` with `uptime=2.6s samples=2 temperature=21.7C`.

## 3. Scan (1 minute)

```sh
qnxport scan .
```

```console
CMakeLists.txt:7:1: warning: `if(UNIX AND NOT APPLE)` is also true on QNX [QP062]
CMakeLists.txt:9:36: error: No libpthread / libdl / librt / libutil on QNX 8.0 [QP061]
sensor_hub.c:11:1: error: Sockets used but libsocket not linked [QP060]
sensor_hub.c:13:11: error: epoll is Linux-only [QP002]
sensor_hub.c:14:11: error: syscall() does not exist on QNX [QP020]
sensor_hub.c:15:11: error: sysinfo() / get_nprocs() are Linux-only [QP004]
sensor_hub.c:16:11: error: eventfd / timerfd / signalfd headers do not exist [QP006]
sensor_hub.c:20:19: error: Linux-only clock id [QP043]
sensor_hub.c:28:13: warning: Socket API used without <sys/socket.h> [QP044]
sensor_hub.c:44:18: warning: Linux /proc layout [QP040]
sensor_hub.c:46:5: error: sysinfo() / get_nprocs() are Linux-only [QP004]
sensor_hub.c:47:79: error: syscall() does not exist on QNX [QP020]
sensor_hub.c:47:100: error: sysinfo() / get_nprocs() are Linux-only [QP004]
sensor_hub.c:52:21: warning: eventfd / timerfd / signalfd call [QP022]
…
1 file · build system: cmake · 9 errors · 9 warnings · 1 info
QNX readiness 0% (0/1 files error-free) · 3 fixable with `qnxport fix`
```

(Each finding also shows the source line, the QNX replacement and a docs link; they are trimmed here.) For example:

```console
sensor_hub.c:13:11: error: epoll is Linux-only [QP002]
 13 | #include <sys/epoll.h>
    |           ^~~~~~~~~~~
  = help: QNX has no epoll. Use poll()/select() for portable code, or ionotify() with pulses delivered to a channel for an event-driven QNX-native design.
  = docs: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/i/ionotify.html
```

How to read this:

- **error**: it will not compile or link for QNX. Every one of these was checked against the SDP 8.0 headers and libraries ([VERIFIED.md](VERIFIED.md)).
- **warning**: it builds, but it is wrong on QNX. `/proc/self/exe` does not exist there, and on QNX the socket API is not pulled in by `<netinet/in.h>`.
- **info**: advice, or code QNX never compiles. If you wrap Linux code in `#ifdef __linux__`, its findings drop to info automatically.

Want a page to share? `qnxport report .` writes `QNX_PORTING.html` (with a readiness score, highlighted source and fix previews) and a Markdown checklist.

## 4. Apply the mechanical fixes (1 minute)

```sh
qnxport fix .            # shows a diff; nothing is changed yet
```

```diff
--- a/CMakeLists.txt
+++ b/CMakeLists.txt
@@ -1,5 +1,8 @@
 cmake_minimum_required(VERSION 3.16)
 project(sensor_hub LANGUAGES C)
+if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
+  link_libraries(socket)
+endif()
--- a/sensor_hub.c
+++ b/sensor_hub.c
@@ -14,10 +14,11 @@
 #include <sys/syscall.h>
 #include <sys/sysinfo.h>
 #include <sys/timerfd.h>
+#include <sys/socket.h>
 
 static double uptime_seconds(void) {
     struct timespec ts;
-    clock_gettime(CLOCK_BOOTTIME, &ts);
+    clock_gettime(CLOCK_MONOTONIC, &ts);
```

```sh
qnxport fix . --write    # or: qnxport fix . | git apply
```

`fix` only makes edits that cannot change behaviour on Linux. It never touches code that QNX compiles out, and running it twice is a no-op.

## 5. Port what needs a decision (15 minutes)

Six things are left. The finished file is [`examples/codelab/solution/sensor_hub.c`](../examples/codelab/solution/sensor_hub.c); here is the reasoning.

**epoll + timerfd → one `poll()` (QP002, QP006, QP021, QP022).** There is one socket and one periodic job, so `poll()` with a timeout to the next sample replaces both, and it still works on Linux:

```c
int timeout_ms = (int)((next_sample - now_seconds()) * 1000.0);
if (timeout_ms < 0) timeout_ms = 0;
struct pollfd pfd = {.fd = lsock, .events = POLLIN};
int n = poll(&pfd, 1, timeout_ms);
while (now_seconds() >= next_sample) { samples++; reading = read_sensor(samples); next_sample += 1.0; }
if (n > 0 && (pfd.revents & POLLIN)) { /* accept and answer */ }
```

**`syscall(SYS_gettid)` → `gettid()` (QP020).** QNX is a microkernel: there is no system-call table, no `syscall()` and no `<sys/syscall.h>`. `gettid()` is in `<process.h>`.

**`readlink("/proc/self/exe")` → `_cmdname()` (QP040).** QNX's `/proc/<pid>/` has `as`, `cmdline`, `exefile`, `mappings` and others, but no `exe`. `_cmdname()` from `<process.h>` gives the executable path.

**`sysinfo()` / `get_nprocs()` → `sysconf()` and the system page (QP004).** The CPU count is `sysconf(_SC_NPROCESSORS_ONLN)`. For memory there is a trap. `sysconf(_SC_PHYS_PAGES)` *compiles* on QNX but returns **-1** at run time, which is why qnxport has a separate rule for it (QP070), verified by running a program on the target. QNX describes physical memory in the system page:

```c
#ifdef __QNX__
#include <sys/syspage.h>
static unsigned long long total_ram(void) {
    const struct asinfo_entry *as = SYSPAGE_ENTRY(asinfo);
    const size_t n = _syspage_ptr->asinfo.entry_size / sizeof *as;
    const char *names = SYSPAGE_ENTRY(strings)->data;
    unsigned long long total = 0;
    for (size_t i = 0; i < n; i++)
        if (strcmp(names + as[i].name, "ram") == 0) total += as[i].end - as[i].start + 1;
    return total;
}
#endif
```

**CMake (QP062, QP061).** `UNIX` is true when cross-compiling for QNX, so `if(UNIX AND NOT APPLE)` sends `-lrt` to qcc, and QNX 8.0 ships no librt: the link fails with `cannot find -lrt`. The same goes for `-lpthread`, `-ldl` and `-lutil`; those functions are in libc. Say what you mean: `if(CMAKE_SYSTEM_NAME STREQUAL "Linux")`.

Scan again:

```console
$ qnxport scan .
…
1 file · build system: cmake · 0 errors · 0 warnings · 3 info
```

The three info findings are the Linux branches you kept under `#else`; QNX never compiles them.

> **Doing this in VS Code?** The extension shows the same findings as you type, because it runs the same engine compiled to WebAssembly. Lines QNX compiles out are faded, and the lightbulb offers the fixes from step 4.

## 6. Cross-compile and boot QNX (10 minutes the first time)

```sh
qnxport init . --arch=aarch64le     # writes .qnxport.json and qnx/toolchain-*.cmake, qnx/meson-*.ini
qnxport build .
```

`build` runs CMake with the generated toolchain file inside the SDP container. The result is a QNX binary:

```console
build-qnx-aarch64le/sensor_hub: ELF 64-bit LSB pie executable, ARM aarch64, version 1 (SYSV), dynamically linked, interpreter /usr/lib/ldqnx-64.so.2, …
```

Now a QNX 8.0 machine to run it on:

```sh
qnxport target image     # mkqnximage in the SDP container: a bootable QNX 8.0 aarch64 disk with sshd and your key
qnxport target up        # QEMU; waits for "Startup complete" and for sshd
```

```console
booting QNX 8.0... up in 3.0s; waiting for sshd. ready (9.5s)
QNX qnxport-target 8.0.0 2026/10/30-09:09:47EDT QEMU_virt aarch64le
```

The first boot takes longer because sshd generates its host keys. `qnxport target ssh` opens a shell on the target; try `pidin info`:

```console
CPU:AARCH64 Release:8.0.0  FreeMem:811MB/1024MB BootTime:Dec 13 18:03:13 UTC 2026
Processes: 26, Threads: 148
Processor1: 1092604016 Cortex-A57 0MHz FPU
```

## 7. Run it on QNX (2 minutes)

Tell qnxport what to copy and how to run it. In `.qnxport.json`:

```json
"artifacts": ["build-qnx-aarch64le/sensor_hub"],
"run": "(./sensor_hub 8080 > hub.log 2>&1 &); sleep 3; cat hub.log; curl -s localhost:8080/; sleep 2; curl -s localhost:8080/; slay -f sensor_hub"
```

```sh
qnxport run .            # build → scp to the target → run
```

```console
/data/home/root/qnxport/./sensor_hub (tid 1): 4 CPUs, 1024 MiB RAM, serving on :8080
uptime=3.1s samples=3 temperature=21.8C
uptime=5.3s samples=5 temperature=22.0C
```

That is your Linux service running on the QNX 8.0 microkernel, and the same source still builds and runs on Linux. (`tid 1`: QNX numbers threads within each process, so the main thread is 1.)

## 8. Going further: make it QNX-native (15 minutes)

`poll()` is portable, but it is not how QNX systems are usually built. On QNX everything a program waits for can arrive as a **pulse**, a small non-blocking message, on a **channel**. The kernel can send a pulse when a timer fires. A resource manager such as `io-sock` can send one when a socket becomes readable, if you ask with `ionotify()`. A single-threaded server then becomes one blocking receive:

```c
enum { PULSE_TICK = _PULSE_CODE_MINAVAIL, PULSE_CLIENT };

int chid = ChannelCreate(_NTO_CHF_PRIVATE);
int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);

/* 1 Hz sampling: a kernel timer that delivers a pulse */
struct sigevent tick;
SIGEV_PULSE_INIT(&tick, coid, SIGEV_PULSE_PRIO_INHERIT, PULSE_TICK, 0);
timer_t timer;
timer_create(CLOCK_MONOTONIC, &tick, &timer);
timer_settime(timer, 0, &(struct itimerspec){{1, 0}, {1, 0}}, NULL);

/* "a client is waiting": a pulse from io-sock. QNX 8 servers only deliver events you registered for them. */
struct sigevent client;
SIGEV_PULSE_INIT(&client, coid, SIGEV_PULSE_PRIO_INHERIT, PULSE_CLIENT, 0);
MsgRegisterEvent(&client, lsock);

for (;;) {
    /* arm; if a client is already waiting, ionotify() says so now instead of sending a pulse */
    if (ionotify(lsock, _NOTIFY_ACTION_POLLARM, _NOTIFY_COND_INPUT, &client) & _NOTIFY_COND_INPUT) { serve_all(lsock); continue; }
    struct _pulse p;
    MsgReceivePulse(chid, &p, sizeof p, NULL);
    if (p.code == PULSE_TICK)   { samples++; reading = read_sensor(samples); }
    if (p.code == PULSE_CLIENT) { serve_all(lsock); }
}
```

There is no timeout arithmetic and no wake-ups when nothing has happened. Because the pulses carry priority (`SIGEV_PULSE_PRIO_INHERIT`), the same pattern scales to the real-time designs QNX is used for. The full program, which also logs to **slog2**, is [`examples/codelab/qnx-native/sensor_hub.c`](../examples/codelab/qnx-native/sensor_hub.c):

```sh
cp -R examples/codelab/qnx-native ~/sensor-hub-native && cd ~/sensor-hub-native
qnxport init . && qnxport scan .       # QNX APIs: nothing to report
# set artifacts/run in .qnxport.json as in step 7 (port 8081, and add: slog2info -b sensor_hub | tail -4)
qnxport run .
```

```console
sensor_hub (QNX-native, pid 3080218): channel 1, serving on :8081
uptime=3.2s samples=3 temperature=21.8C served=1 (QNX pulses)
uptime=3.3s samples=3 temperature=21.8C served=2 (QNX pulses)
uptime=5.6s samples=5 temperature=22.0C served=3 (QNX pulses)
Dec 13 18:34:47.716             sensor_hub.3080218                 main*     0  serving on :8081
Dec 13 18:34:50.902             sensor_hub.3080218                 main      0  served client 1
Dec 13 18:34:51.061             sensor_hub.3080218                 main      0  served client 2
Dec 13 18:34:53.283             sensor_hub.3080218                 main      0  served client 3
```

The last four lines come from slogger2, QNX's system logger, via `slog2info`.

## 9. Keep it ported (5 minutes)

- **In CI:** stop Linux-isms from coming back with the GitHub Action. Findings appear in the repository's Security tab:

  ```yaml
  - uses: BrawlerXull/qnx@main
    with: { path: ., fail-on: error }
  ```

- **In the editor:** install the VS Code extension (README → *VS Code*).
- **With an AI agent:** `qnxport mcp` exposes scan, fix, build, run and target tools. An agent can port a project and check its own work by running it on the QNX target.

## What you learned

- QNX 8.0 is POSIX, but much of what Linux code relies on is Linux, not POSIX: epoll, timerfd, `syscall()`, `/proc/self/exe`, `sysinfo()`, `CLOCK_BOOTTIME`. On QNX the socket API lives in `libsocket`.
- Some differences only show at run time (`sysconf(_SC_PHYS_PAGES)` returns -1, and `/proc` is laid out differently), so the port should end with a run on a real QNX kernel.
- QNX's native model is message passing: channels, pulses, `ionotify()`, and resource managers such as `io-sock`. A small server becomes one `MsgReceivePulse()` loop.

## Troubleshooting

| Symptom | Fix |
|---|---|
| `License key is not activated` during SDP install | `setup-sdp.sh` activates the key for the container's pinned hostname and MAC address. Run qcc through `qnxport` or `scripts/sdp-shell.sh`, which use the same identity. |
| `target up` waits a long time for sshd | The first boot generates SSH host keys under emulation. Later boots are ready in about 9 s. |
| The program crashes on QNX (`Memory fault (core dumped)`) | `qnxport run` notices: it copies the core QNX's `dumper` wrote (`/data/var/dumper`) to `.qnxport/cores/` and prints a backtrace with the SDP's gdb, e.g. `#0 average (n=4, r=0x0) at crashy.c:5`. Build with `-g` for line numbers. |
| `target up --accel=hvf` fails on Apple Silicon | Expected: QNX's startup needs a GIC CPU interface that Apple cores and QEMU's HVF board do not provide. The default (TCG) works. |
| `bind/listen: Address already in use` | A previous run is still up: `qnxport target ssh "slay -f sensor_hub"`. |
