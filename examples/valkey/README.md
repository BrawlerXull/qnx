# Valkey 9.2.2 on QNX 8.0 (aarch64le)

Date: 2026-12-14. Target: QNX 8.0 aarch64le VM under QEMU (TCG emulation) on an Apple Silicon Mac.

[Valkey](https://github.com/valkey-io/valkey) is the BSD-licensed fork of Redis: an
in-memory key/value server written in C. This example ports the `9.2.2` release tag
to QNX 8.0 and runs `valkey-server`, `valkey-cli` and `valkey-benchmark` on the target.

Files:

- `qnx.patch`: all source changes against tag `9.2.2` (8 files, +62/-5 lines).
- `build.sh`: clones the tag, applies the patch, cross-builds in the QNX SDP container, prints `file` output.
  Run from the repository root: `examples/valkey/build.sh [workdir]` (default `./build/valkey-qnx`).
- `scan-before.txt`, `scan-before-warning.txt`: `qnxport scan` output on the unmodified tag.

## 1. qnxport scan before any change

`qnxport scan` on the unmodified 9.2.2 tree (916 files):
**4 errors, 10 warnings, 139 info**, "QNX readiness 99%".

None of the 4 errors is in code that the default build compiles:

| Finding | Where | Matters for this build? |
|---|---|---|
| QP017 systemd API | `deps/libvalkey/include/valkey/adapters/libsdevent.h` | No: optional adapter header, not included |
| QP051 `#error` RDMA only on Linux | `deps/libvalkey/src/rdma.c`, `tests/rdma/rdma-test.c` | No: RDMA is off by default (`BUILD_RDMA`) |
| QP020 `syscall()` | `deps/jemalloc/.../jemalloc_internal_decls.h` | No: built with `MALLOC=libc` |

Findings that did point at real problems (all at **info** severity):

- QP061 at `src/Makefile:240`: `-ldl -pthread -lrt` in the "all other OSes (notably Linux)" branch. The link fails with `cannot find -ldl` / `cannot find -lrt`.
- QP045 at `src/ae_select.c:68`: select() fd sets are limited to 256 on QNX. This is the event loop that QNX ends up using, and it fails at startup (see change 9).
- QP050 at `src/util.c:1318`: a `__linux__ || __sun` branch with a fallback that does not build on QNX (change 6).
- QP050 at `src/fmacros.h:35` and `src/config.h:40`: Linux-only feature-macro and header branches. These files needed changes, but for reasons the finding does not describe.

`qnxport fix` printed `nothing to fix automatically`. It proposed no diff.

## 2. Changes needed (all in `qnx.patch`)

These are listed in the order the build hit them. "Detected" means a `qnxport scan` finding points at the construct.

| # | Symptom | Change | qnxport |
|---|---|---|---|
| 1 | `src/Makefile` has no QNX branch, so QNX gets the Linux link line: `cannot find -ldl`, `cannot find -lrt`, and no `-lsocket` | Add an `ifeq ($(uname_S),QNX)` branch: `-lsocket`, `-rdynamic`, no `-ldl/-lrt/-pthread` | -ldl/-lrt: detected, QP061 (info then; an error since the evaluation confirmed the libraries do not exist). The missing `-lsocket`: not detected |
| 2 | `src/fmacros.h` does `#define _XOPEN_SOURCE` with no value on non-Linux. QNX `<sys/platform.h>`: `#error This version of XOPEN_SOURCE is not supported` | Use `_XOPEN_SOURCE 700` on `__QNX__` | Not detected |
| 3 | With only `_XOPEN_SOURCE 700`, QNX hides its extensions: `asprintf` is implicitly declared in valkey-benchmark | `#define _QNX_SOURCE` on `__QNX__` (QNX's counterpart of `_GNU_SOURCE`) | Not detected (QP050 on fmacros.h is generic) |
| 4 | `networking.c`: `'IOV_MAX' undeclared`. QNX `<limits.h>` runs `#undef IOV_MAX` | `src/config.h`: on QNX include `<limits.h>` and `<sys/uio.h>`, then `#define IOV_MAX UIO_MAXIOV` (1024, same as Linux) | Not detected |
| 5 | `bgiteration.c`: implicit declaration of `MIN`. QNX `<sys/param.h>` has no `MIN`/`MAX` | `src/config.h`: define `MIN`/`MAX` if missing (QNX only) | Not detected |
| 6 | `util.c getTimeZone()`: `storage size of 'tz' isn't known`. The non-Linux fallback uses `struct timezone`, which is incomplete on QNX | Add `__QNX__` to the branch that uses the POSIX `timezone` global | Detected, QP050 at util.c:1318 (info) |
| 7 | `endianconv.h`: `expected declaration specifiers before '('` on `bswap16/32/64`. QNX `<net/netbyte.h>` (via `<netinet/in.h>`) defines these as macros | On QNX, include `<net/netbyte.h>` first, then `#undef` the three macros | Not detected |
| 8 | `server.h`: `redefinition of 'struct malloc_stats'`. QNX `<malloc.h>` (pulled in by `<stdlib.h>`) defines a struct with this name | Rename Valkey's struct to `valkey_malloc_stats` (2 lines) | Not detected |
| 9 | `script_lua.c`: implicit declaration of `bzero`. No QNX libc header declares `bzero` | Use `memset` | Not detected |
| 10 | Runtime: `Failed creating the event loop. Error message: 'No such process'`. QNX has no epoll or kqueue, so ae uses select(). `FD_SETSIZE` is 256, but the event loop size is maxclients (10000) + 128 | QNX Makefile branch: `-DFD_SETSIZE=16384`. QNX `<sys/select.h>` only defines it `#ifndef FD_SETSIZE` | Partly detected: QP045 on ae_select.c (info). The startup failure is not predicted |
| 11 | Runtime: with `--daemonize yes`, the server prints "Ready to accept connections", then hangs. The main thread sits in `MUTEX` state (`pidin`), blocked on `moduleGIL`. The GIL is locked in `moduleInitModulesSystem()` before `daemonize()` forks. On QNX the forked child is not the mutex owner, so `pthread_mutex_unlock` returns EPERM and the next lock blocks forever. A standalone test on the target confirmed this: lock, fork, unlock in the child gives `1 (Operation not permitted)`, then trylock gives `16 (Resource busy)` | `daemonize()`: on QNX, release the GIL before `fork()` and re-acquire it in the child | Not detected |

### Fed back into qnxport

The table above records what qnxport found **before** this port. Each problem it missed became a rule, checked against
the SDP headers and the live target by `tools/verify` (see [docs/VERIFIED.md](../../docs/VERIFIED.md)):

| # | Rule now | Check behind it |
|---|---|---|
| 2 | QP083 error, `_XOPEN_SOURCE` value QNX does not accept. Fix: `700` | `#define _XOPEN_SOURCE` with no value fails with qcc; `700` builds |
| 3 | QP090 info, strict feature macro hides QNX extensions. Fix (`fix --rule=QP090`): add `#define _QNX_SOURCE` | `asprintf()` missing under `_XOPEN_SOURCE 700`, present with `_QNX_SOURCE` |
| 4 | QP084 error, `IOV_MAX`. Fix: `UIO_MAXIOV` | `IOV_MAX` undefined after `<limits.h>` + `<sys/uio.h>`; `UIO_MAXIOV` defined |
| 5 | QP087 warning, `MIN()`/`MAX()` expected from `<sys/param.h>`. Project-wide: `config.h` includes it, `bgiteration.c` uses `MIN` | `MIN`/`MAX` undefined after `<sys/param.h>` |
| 6 | QP088 warning, `struct timezone` | `sizeof(struct timezone)` fails under `_XOPEN_SOURCE 700`; `tzset()` + `timezone` build |
| 7, 8 | QP085 error, names QNX headers already use (`bswap16/32/64`, `struct malloc_stats`) | Both clash with qcc |
| 9 | QP086 warning, `bzero`/`bcopy`/`bcmp` | Neither is declared by any QNX header |
| 10 | QP089 warning, `FD_SETSIZE` is 256 (on `ae_select.c`'s `setsize >= FD_SETSIZE`) | `FD_SETSIZE == 256`; `-DFD_SETSIZE=4096` is honoured |
| 11 | QP091 warning, `fork()` in a file that locks mutexes | Program run on QNX: the child cannot unlock a mutex the parent held |

`qnxport scan` on the unmodified 9.2.2 tag now reports **24 errors, 16 warnings** (was 4 and 10). Eight of the errors are QP061: `-ldl`, `-lrt` or `-lpthread` on a path QNX takes, including `src/Makefile:240` (problem 1 above) and the CMake build's `elseif (UNIX)` branch. `qnxport fix` proposes 8 edits;
`qnxport fix --rule=QP083,QP090` gives the exact `fmacros.h` change this port made by hand:

```diff
 #elif !defined(__NetBSD__)
-#define _XOPEN_SOURCE
+#define _XOPEN_SOURCE 700
+#define _QNX_SOURCE
 #endif
```

Still not caught: the missing `-lsocket` in a hand-written Makefile (change 1; QP060 covers CMake), and change 11 in Valkey
itself, where the lock (`module.c`) and the `fork()` (`server.c`) are in different files. QP091 fires on `debug.c`, which
does both.

Toolchain note: the plain `aarch64-unknown-nto-qnx8.0.0-gcc` driver does not predefine
`__unix__`. `qcc -Vgcc_ntoaarch64le` does. With the plain driver,
`deps/libvalkey/src/conn.c` hits `#error "No call-once implementation available on this platform"`.
The build uses `qcc`/`q++`, which needs no source change.

Build-flag changes (no patch needed, given on the make command line in `build.sh`):
`uname_S=QNX uname_M=aarch64` (the container's `uname` says Linux),
`CC="qcc -Vgcc_ntoaarch64le"`, `MALLOC=libc` (jemalloc is not built), `BUILD_TLS=no`,
`USE_SYSTEMD=no`, `OPTIMIZATION=-O2` (skips `-flto`).

`make` also prints `Makefile:114: *** googletest not found ... Stop.` from the unit-test
Makefile. That message does not stop the build. One harmless compiler warning remains: `pqsort.c: "min" redefined`. QNX `<stdlib.h>` defines
`min`/`max` macros, and `pqsort.c` redefines `min` locally.

## 3. Result on QNX (captured output)

`build.sh` output (`file`):

```
src/valkey-server:    ELF 64-bit LSB pie executable, ARM aarch64, version 1 (SYSV), dynamically linked, interpreter /usr/lib/ldqnx-64.so.2, ..., with debug_info, not stripped
src/valkey-cli:       ELF 64-bit LSB pie executable, ARM aarch64, ...
src/valkey-benchmark: ELF 64-bit LSB pie executable, ARM aarch64, ...
```

The binaries were stripped (`ntoaarch64-strip`) and copied to `/data/home/root` on the target.

```
$ uname -a
QNX qnxport-target 8.0.0 2026/10/30-09:09:47EDT QEMU_virt aarch64le
$ ./valkey-server --version
Valkey server v=9.2.2 sha=c9494773:1 malloc=libc bits=64 build=eb932d520dcec506
$ ./valkey-server --port 6379 --daemonize yes --save '' --appendonly no --logfile /data/home/root/vk.log
(log)
* Increased maximum number of open files to 10032 (it was originally set to 1000).
* monotonic clock: ARM CNTVCT @ 62 ticks/us
* QoS event prioritization not supported on select multiplexer, falling back to standard event processing
* Running mode=standalone, port=6379.
# WARNING: The TCP backlog setting of 511 cannot be enforced because SOMAXCONN is set to the lower value of 128.
* Static Module 'lua' successfully loaded (version 1)
* Server initialized
* Ready to accept connections tcp
```

Session using `valkey-cli` on QNX:

```
+ ./valkey-cli PING
PONG
+ ./valkey-cli SET greeting hello from QNX
OK
+ ./valkey-cli GET greeting
hello from QNX
+ ./valkey-cli INCR counter
1
+ ./valkey-cli INCR counter
2
+ ./valkey-cli RPUSH l a b c
3
+ ./valkey-cli LRANGE l 0 -1
a
b
c
+ ./valkey-cli EVAL return redis.call("GET", KEYS[1]) 1 greeting
hello from QNX
+ ./valkey-cli DBSIZE
3
+ ./valkey-cli INFO server | grep ...
valkey_version:9.2.2
os:QNX 8.0.0 QEMU_virt
arch_bits:64
multiplexing_api:select
gcc_version:12.2.0
+ ./valkey-cli CONFIG GET maxclients
maxclients
10000
+ ./valkey-cli BGSAVE
Background saving started
+ ./valkey-cli INFO persistence | grep ...
rdb_changes_since_last_save:0
rdb_last_bgsave_status:ok
+ ls -la dump.rdb
-rw-r--r--  1 root root 152 2026-12-13 18:41 dump.rdb
```

`valkey-benchmark -q -n 10000` on the same VM (client and server both on QNX).
**The CPU is emulated by QEMU TCG (no KVM/HVF), so these numbers say nothing about real hardware performance.**

```
PING_INLINE: 2181.98 requests per second, p50=16.591 msec
PING_MBULK: 2088.99 requests per second, p50=16.383 msec
SET: 1596.17 requests per second, p50=20.831 msec
GET: 2134.47 requests per second, p50=17.103 msec
INCR: 2264.49 requests per second, p50=17.327 msec
LPUSH: 2212.39 requests per second, p50=19.231 msec
RPUSH: 2262.44 requests per second, p50=18.479 msec
LPOP: 2088.12 requests per second, p50=19.999 msec
RPOP: 2201.67 requests per second, p50=19.087 msec
SADD: 2210.43 requests per second, p50=18.303 msec
HSET: 2120.44 requests per second, p50=20.031 msec
SPOP: 2055.92 requests per second, p50=18.703 msec
ZADD: 1861.85 requests per second, p50=22.367 msec
ZPOPMIN: 1753.46 requests per second, p50=20.495 msec
LPUSH (needed to benchmark LRANGE): 1865.32 requests per second, p50=22.511 msec
LRANGE_100 (first 100 elements): 1506.48 requests per second, p50=15.039 msec
LRANGE_300 (first 300 elements): 821.96 requests per second, p50=26.831 msec
LRANGE_500 (first 500 elements): 670.15 requests per second, p50=35.295 msec
LRANGE_600 (first 600 elements): 594.28 requests per second, p50=39.999 msec
MSET (10 keys): 1163.47 requests per second, p50=30.943 msec
MGET (10 keys): 1577.04 requests per second, p50=24.799 msec
XADD: 1624.96 requests per second, p50=24.623 msec
FUNCTION LOAD: 848.54 requests per second, p50=57.343 msec
FCALL: 1784.76 requests per second, p50=24.991 msec
```

300 concurrent clients, more than the default QNX `FD_SETSIZE` of 256. This checks change 10:

```
$ ./valkey-benchmark -q -c 300 -n 20000 -t set,get
SET: 1609.01 requests per second, p50=147.583 msec
GET: 1722.65 requests per second, p50=127.551 msec
$ ./valkey-cli INFO stats | grep -E "total_connections_received|rejected_connections"
total_connections_received:1819
rejected_connections:0
```

Not tested: TLS, replication, cluster mode, AOF, modules other than the built-in Lua
engine, and Valkey's own test suite (`runtest` needs tclsh on the target).
