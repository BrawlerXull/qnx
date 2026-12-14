// qnxport — portability rules for QNX Neutrino (SDP 8.0).
//
// Single source of truth: the CLI, the VS Code extension (WebAssembly) and the generated docs
// (`qnxport rules --json`) all read these definitions. Every "missing on QNX" claim and every
// recommended replacement is checked by compiling and linking a probe with qcc — see
// tools/verify/ and docs/VERIFIED.md.
#pragma once
#include <string_view>

namespace qnxport {

enum class Severity { Info = 0, Warning = 1, Error = 2 };

inline const char* severityName(Severity s) {
  switch (s) { case Severity::Error: return "error"; case Severity::Warning: return "warning"; default: return "info"; }
}

enum class Kind { Include, Call, Flag, Path, Member, Preprocessor, Build };

inline const char* kindName(Kind k) {
  switch (k) {
    case Kind::Include: return "include"; case Kind::Call: return "call"; case Kind::Flag: return "flag";
    case Kind::Path: return "path"; case Kind::Member: return "member"; case Kind::Preprocessor: return "preprocessor";
    default: return "build";
  }
}

struct Rule {
  const char* id;
  Kind kind;
  Severity severity;
  const char* title;
  const char* suggestion;
  const char* docs;  // empty when there is no good reference page
  bool fixable;      // `qnxport fix` can rewrite this mechanically
};

#define QDOCS "https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic"

// clang-format off
inline constexpr Rule RULES[] = {
  // ---------------------------------------------------------------- headers that do not exist on QNX 8.0
  {"QP001", Kind::Include, Severity::Error, "Linux kernel header (<linux/…>, <asm/…>)",
   "Kernel UAPI headers do not exist on QNX. Find the POSIX equivalent, or keep this code behind `#if defined(__linux__)` and add a `__QNX__` branch.", "", false},
  {"QP002", Kind::Include, Severity::Error, "epoll is Linux-only",
   "QNX has no epoll in libc. Use poll()/select() for portable code, or ionotify() with pulses delivered to a channel for an event-driven QNX-native design. "
   "To keep an epoll backend unchanged, the qnx-ports epoll library (github.com/qnx-ports/epoll, link -lepoll) is what the QNX redis port uses.", QDOCS "/i/ionotify.html", false},
  {"QP003", Kind::Include, Severity::Error, "prctl() is Linux-only",
   "Thread names: pthread_setname_np(). Privileges: procmgr_ability().", QDOCS "/p/procmgr_ability.html", false},
  {"QP004", Kind::Include, Severity::Error, "sysinfo() / get_nprocs() are Linux-only",
   "CPU count: sysconf(_SC_NPROCESSORS_ONLN). Total RAM: sum the \"ram\" entries of SYSPAGE_ENTRY(asinfo) (<sys/syspage.h>) — "
   "sysconf(_SC_PHYS_PAGES) returns -1 on QNX. Free memory: st_size of stat(\"/proc\").", "", false},
  {"QP005", Kind::Include, Severity::Error, "<pty.h> / <util.h> / <libutil.h> do not exist on QNX",
   "QNX declares forkpty(), openpty() and login_tty() in <unix.h>.", "", true},
  {"QP006", Kind::Include, Severity::Error, "eventfd / timerfd / signalfd headers do not exist",
   "Wake-ups: pipe() or MsgSendPulse(). Timers: timer_create() with SIGEV_PULSE (or TimerTimeout()). Signals: sigwaitinfo() in a dedicated thread.", QDOCS "/t/timer_create.html", false},
  {"QP007", Kind::Include, Severity::Error, "statfs headers do not exist",
   "Use <sys/statvfs.h> and statvfs() — POSIX, and available on QNX.", "", true},
  {"QP008", Kind::Include, Severity::Error, "<sys/sendfile.h> does not exist",
   "QNX's sendfile() is the 7-argument BSD form in <sys/socket.h> (socket-only). Use a read()/write() loop for the Linux semantics.", "", false},
  {"QP009", Kind::Include, Severity::Error, "<execinfo.h> (glibc backtrace) does not exist",
   "Use QNX's backtrace library: <backtrace.h>, bt_get_backtrace(), link -lbacktrace.", "", false},
  {"QP010", Kind::Include, Severity::Error, "<elf.h> / <link.h> are under sys/ on QNX",
   "QNX ships them as <sys/elf.h> and <sys/link.h> (dl_iterate_phdr() is in <sys/link.h>).", "", true},
  {"QP011", Kind::Include, Severity::Error, "glibc internal header",
   "<features.h>, <gnu/…> and <bits/…> are glibc internals. Include the public POSIX header instead.", "", false},
  {"QP012", Kind::Include, Severity::Error, "fanotify is Linux-only",
   "Use inotify (present on QNX 8.0 in <sys/inotify.h>; link -lfsnotify).", "", false},
  {"QP013", Kind::Include, Severity::Error, "Linux capabilities (<sys/capability.h>)",
   "QNX uses procmgr abilities: procmgr_ability() to grant or drop PROCMGR_AID_* abilities.", QDOCS "/p/procmgr_ability.html", false},
  {"QP014", Kind::Include, Severity::Error, "glibc <error.h>",
   "Use <err.h>: err(), errx(), warn(), warnx().", "", false},
  {"QP015", Kind::Include, Severity::Error, "glibc argp",
   "Use getopt_long() from <getopt.h>.", "", false},
  {"QP016", Kind::Include, Severity::Error, "io_uring is Linux-only",
   "Use POSIX AIO, worker threads, or QNX message passing for asynchronous I/O.", "", false},
  {"QP017", Kind::Include, Severity::Error, "systemd API",
   "Log with slog2 (<sys/slog2.h>, slog2f()); let the System Launch and Monitor (SLM) manage start-up and restarts.", "", false},
  {"QP018", Kind::Include, Severity::Error, "<sys/random.h> does not exist",
   "QNX 8.0 has no getrandom()/getentropy()/arc4random(). Read /dev/urandom (served by the `random` service).", "", false},
  {"QP019", Kind::Include, Severity::Error, "<mntent.h> does not exist",
   "QNX has no mtab/getmntent(). Query file systems with statvfs() on known mount points.", "", false},
  // ---------------------------------------------------------------- calls
  {"QP020", Kind::Call, Severity::Error, "syscall() does not exist on QNX",
   "QNX is a microkernel with no Linux syscall table: no syscall() and no <sys/syscall.h>. Call the libc function instead (e.g. gettid() "
   "from <process.h> for SYS_gettid).", "", false},
  {"QP021", Kind::Call, Severity::Warning, "epoll call",
   "Replace with poll()/select(), or ionotify() + MsgReceive() for a QNX-native event loop, or link the qnx-ports epoll library (-lepoll).", QDOCS "/i/ionotify.html", false},
  {"QP022", Kind::Call, Severity::Warning, "eventfd / timerfd / signalfd call",
   "pipe() or MsgSendPulse() for wake-ups, timer_create() + SIGEV_PULSE for timers, sigwaitinfo() for signals.", QDOCS "/t/timer_create.html", false},
  {"QP023", Kind::Call, Severity::Warning, "Linux CPU-affinity API",
   "Set a thread's runmask with ThreadCtl(_NTO_TCTL_RUNMASK, …) or _NTO_TCTL_RUNMASK_GET_AND_SET_INHERIT.", QDOCS "/t/threadctl.html", false},
  {"QP024", Kind::Call, Severity::Warning, "Random-bytes API missing on QNX 8.0",
   "getrandom(), getentropy() and arc4random*() are not available. Read /dev/urandom.", "", false},
  {"QP025", Kind::Call, Severity::Info, "glibc malloc extension",
   "malloc_trim()/malloc_info()/malloc_stats() are glibc-only (mallinfo() and malloc_usable_size() do exist). Guard with __GLIBC__.", "", false},
  {"QP026", Kind::Call, Severity::Warning, "Linux namespace / clone API",
   "Namespaces do not exist on QNX. Use posix_spawn()/fork(); isolate with security policies, procmgr abilities and adaptive partitioning.", "", false},
  {"QP028", Kind::Call, Severity::Warning, "memfd_create() is Linux-only",
   "Use anonymous shared memory: shm_open(SHM_ANON, O_RDWR | O_CREAT, 0600).", "", false},
  {"QP029", Kind::Call, Severity::Warning, "fallocate() is Linux-only",
   "Use posix_fallocate().", "", false},
  {"QP030", Kind::Call, Severity::Warning, "sched_getcpu()/getcpu() do not exist",
   "Pin the thread with ThreadCtl(_NTO_TCTL_RUNMASK, …) if you need to know where it runs.", QDOCS "/t/threadctl.html", false},
  {"QP031", Kind::Call, Severity::Warning, "getauxval() does not exist",
   "Read CPU/hardware details from the system page (SYSPAGE_ENTRY in <sys/syspage.h>) or sysconf().", "", false},
  {"QP032", Kind::Call, Severity::Warning, "Zero-copy pipe API (splice/vmsplice/copy_file_range)",
   "Not available on QNX. Use a read()/write() loop, or shared memory for zero-copy between processes.", "", false},
  {"QP033", Kind::Call, Severity::Warning, "pidfd API is Linux-only",
   "Use waitpid()/kill(), or get a pulse on child death with procmgr_event_notify().", "", false},
  {"QP034", Kind::Call, Severity::Warning, "dup3() does not exist",
   "Use dup2() followed by fcntl(fd, F_SETFD, FD_CLOEXEC).", "", false},
  {"QP035", Kind::Call, Severity::Warning, "preadv()/pwritev() do not exist",
   "Use readv()/writev() after lseek(), or a pread()/pwrite() loop.", "", false},
  {"QP036", Kind::Call, Severity::Warning, "syncfs() does not exist",
   "Use fsync() on the files you care about, or sync().", "", false},
  {"QP037", Kind::Call, Severity::Warning, "readahead() is Linux-only",
   "Use posix_fadvise(fd, off, len, POSIX_FADV_WILLNEED).", "", false},
  {"QP038", Kind::Call, Severity::Warning, "Linux capability call",
   "Use procmgr_ability() with PROCMGR_AID_* abilities.", QDOCS "/p/procmgr_ability.html", false},
  {"QP039", Kind::Call, Severity::Warning, "systemd call",
   "Log with slog2f(); report readiness/health to SLM or your own supervisor instead of sd_notify().", "", false},
  {"QP045", Kind::Call, Severity::Info, "select() fd set limited to 256 on QNX",
   "QNX's FD_SETSIZE is 256 (Linux: 1024). FD_SET() on a larger fd corrupts memory. Prefer poll(), or bounds-check fds.", "", false},
  // ---------------------------------------------------------------- flags / constants
  {"QP027", Kind::Flag, Severity::Error, "Linux-only flag or constant",
   "This constant is not defined on QNX 8.0. Guard its use with `#ifdef <NAME>` so the code still builds. "
   "SOL_TCP: use IPPROTO_TCP. IP_PKTINFO: QNX has IP_RECVDSTADDR (BSD style).", "", false},
  {"QP043", Kind::Flag, Severity::Error, "Linux-only clock id",
   "CLOCK_BOOTTIME / CLOCK_MONOTONIC_RAW / *_COARSE do not exist on QNX. Use CLOCK_MONOTONIC (or CLOCK_REALTIME for *_REALTIME_COARSE).", "", true},
  {"QP046", Kind::Flag, Severity::Warning, "Linux sun_path size assumption",
   "sockaddr_un.sun_path is 104 bytes on QNX (108 on Linux) and UNIX_PATH_MAX does not exist. Use sizeof(addr.sun_path) and leave room for the NUL.", "", false},
  {"QP047", Kind::Member, Severity::Error, "struct dirent has no d_type on QNX",
   "QNX's dirent has no d_type (and no DT_* constants). Call lstat()/fstatat() and test S_ISDIR()/S_ISREG().", "", false},
  {"QP048", Kind::Member, Severity::Error, "struct utsname has no domainname on QNX",
   "domainname is a GNU extension. Use getdomainname() or drop it.", "", false},
  // ---------------------------------------------------------------- paths & strings
  {"QP040", Kind::Path, Severity::Warning, "Linux /proc layout",
   "QNX has /proc, but a process directory holds as, cmdline, ctl, exefile, mappings, pmap and vmstat: no exe, maps, status or fd, and "
   "there is no /proc/meminfo or /proc/cpuinfo. Executable path: read /proc/self/exefile (a text file) or call _cmdname(NULL) from "
   "<process.h>. System details: the system page (SYSPAGE_ENTRY) and devctl(DCMD_PROC_*).", "", false},
  {"QP041", Kind::Path, Severity::Warning, "Linux sysfs path",
   "There is no sysfs on QNX. Hardware is exposed by resource managers under /dev — talk to them with open()/devctl().", "", false},
  {"QP042", Kind::Path, Severity::Info, "Hard-coded /dev/shm path",
   "Use shm_open()/mq_open() with a name instead of a filesystem path (QNX keeps shared memory under /dev/shmem).", "", false},
  {"QP049", Kind::Path, Severity::Warning, "QNX 7 network stack name (io-pkt)",
   "QNX 8.0 replaced io-pkt with io-sock: update service names and scripts. io-pkt drivers (devnp-*.so, devn-*.so) become io-sock drivers "
   "(devs-*.so).", "", false},
  // ---------------------------------------------------------------- preprocessor
  {"QP050", Kind::Preprocessor, Severity::Info, "Linux-only branch without a QNX branch",
   "This file has a __linux__ branch but never mentions __QNX__. Check that the fallback path builds on QNX, or add an explicit `#elif defined(__QNX__)` branch.", "", false},
  {"QP051", Kind::Preprocessor, Severity::Error, "#error reached when building for QNX",
   "This platform check falls through to #error on QNX (__QNX__ is defined; __linux__, __APPLE__, _WIN32 are not). Add a `defined(__QNX__)` branch.", "", false},
  {"QP044", Kind::Preprocessor, Severity::Warning, "Socket API used without <sys/socket.h>",
   "glibc pulls <sys/socket.h> in through other headers; QNX does not, so socket()/send()/recv() become implicit declarations. Include <sys/socket.h> directly.", "", true},
  // ---------------------------------------------------------------- build system
  {"QP052", Kind::Include, Severity::Error, "<endian.h> / <byteswap.h> do not exist on QNX",
   "Use <gulliver.h> (ENDIAN_LE32(), ENDIAN_BE16(), ENDIAN_RET32() ...) or <net/netbyte.h> (bswap16/32/64, htobe32 ...); "
   "for byte-order tests, __LITTLEENDIAN__ / __BIGENDIAN__ are predefined by qcc.", "", false},
  {"QP053", Kind::Preprocessor, Severity::Info, "Platform list without QNX",
   "This #if names several Unix systems but not QNX, so QNX takes the other branch. Ports of real projects usually add "
   "`|| defined(__QNX__)` here (QNX behaves like the BSDs for most of these choices) or `&& !defined(__QNX__)` to an exclusion list.", "", false},
  {"QP054", Kind::Flag, Severity::Warning, "struct timeval / fd_set without the header that declares them",
   "glibc pulls struct timeval, gettimeofday() and fd_set in through <time.h>, <unistd.h> or <sys/types.h>; QNX does not. "
   "Include <sys/time.h> (or <sys/select.h>).", "", true},
  {"QP060", Kind::Build, Severity::Error, "Sockets used but libsocket not linked",
   "On QNX the BSD socket API lives in libsocket. Add -lsocket (CMake: `if(CMAKE_SYSTEM_NAME STREQUAL \"QNX\") target_link_libraries(<tgt> socket) endif()`).", "", true},
  {"QP061", Kind::Build, Severity::Error, "No libpthread / libdl / librt / libutil on QNX 8.0",
   "QNX 8.0 keeps threads, dlopen, realtime and forkpty functions in libc and ships no libpthread, libdl, librt or libutil, so `-lpthread` fails with \"cannot find -lpthread\". In CMake use `find_package(Threads)` + `Threads::Threads` and `${CMAKE_DL_LIBS}` (both empty on QNX); in Makefiles drop the flag for QNX or use `-pthread`, which qcc accepts and ignores.", "", false},
  {"QP062", Kind::Build, Severity::Warning, "`if(UNIX AND NOT APPLE)` is also true on QNX",
   "This CMake branch is usually meant for Linux, but CMake sets UNIX on QNX too. Test `CMAKE_SYSTEM_NAME STREQUAL \"Linux\"`, or add a QNX branch first.", "", false},
  {"QP063", Kind::Build, Severity::Error, "config.sub does not recognise QNX",
   "This autotools config.sub predates QNX support, so ./configure --host=aarch64-unknown-nto-qnx8.0.0 fails. Replace config.sub and config.guess with current copies from GNU config.", "", false},
  {"QP064", Kind::Build, Severity::Error, "GCC driver option that qcc rejects",
   "qcc/q++ is not the gcc driver: it fails with `unknown option` on -static-libstdc++ and -static-libgcc. Guard the flag with `if(NOT CMAKE_SYSTEM_NAME STREQUAL \"QNX\")`.", "", false},
  {"QP065", Kind::Build, Severity::Error, "inotify used but libfsnotify not linked",
   "QNX 8.0 has inotify, but it lives in libfsnotify (and needs the fsevmgr service). Link -lfsnotify on QNX.", "", true},
  {"QP066", Kind::Build, Severity::Error, "Target or C++ variant that QNX 8.0 dropped",
   "QNX 8.0 builds for aarch64le and x86_64 only (qcc -Vgcc_ntoaarch64le / -Vgcc_ntox86_64): the 32-bit targets (armv7, x86) are gone, "
   "and so is the Dinkum C++ library (_cpp variants). Use _cxx (LLVM libc++) or _gpp (GNU libstdc++).", "", false},
  {"QP067", Kind::Build, Severity::Warning, "Configure check fails on QNX: the function is in libsocket",
   "On QNX the socket API (recvmsg, getaddrinfo, inet_pton, getifaddrs, ...) is in libsocket, not libc. A configure check that "
   "links without it fails, and the feature behind it is silently switched off. CMake: `list(APPEND CMAKE_REQUIRED_LIBRARIES socket)` "
   "on QNX before the checks; autotools: `AC_SEARCH_LIBS([socket], [socket])` first; meson: pass `dependencies: cc.find_library('socket')`.",
   "", true},
  {"QP068", Kind::Build, Severity::Warning, "CMake platform list without QNX",
   "`CMAKE_SYSTEM_NAME MATCHES \"Linux|Darwin|...\"` leaves QNX out, so QNX gets the fallback branch. Add QNX to the list "
   "if it should take this path (ports of real projects usually do).", "", false},
  {"QP069", Kind::Build, Severity::Error, "regcomp() used but libregex not linked",
   "QNX keeps the POSIX regex functions (regcomp, regexec, regfree) in libregex. Link -lregex on QNX.", "", true},
  // ---------------------------------------------------------------- builds, but behaves differently at run time
  {"QP070", Kind::Flag, Severity::Warning, "sysconf(_SC_PHYS_PAGES) returns -1 on QNX",
   "_SC_PHYS_PAGES and _SC_AVPHYS_PAGES compile on QNX 8.0, but sysconf() returns -1 for them. Total RAM: sum the \"ram\" entries of "
   "SYSPAGE_ENTRY(asinfo) (<sys/syspage.h>). Free memory: st_size of stat(\"/proc\").", "", false},
  {"QP071", Kind::Flag, Severity::Error, "SA_RESTART is not supported on QNX 8.0",
   "QNX's <signal.h> lists SA_RESTART as \"not supported yet\": interrupted calls return EINTR. Drop the flag and retry the call "
   "on EINTR (a loop around read/write/accept/poll).", "", false},
  // ---------------------------------------------------------------- older QNX code moving to 8.0
  {"QP080", Kind::Call, Severity::Error, "QNX 6 PCI server API was removed",
   "<hw/pci.h>, pci_attach(), pci_attach_device() and pci_find_device() are gone. Use libpci: <pci/pci.h> with pci_device_find(), "
   "pci_device_attach(), pci_device_read_ba() and pci_device_cfg_rd32(); link -lpci.", "", false},
  {"QP081", Kind::Call, Severity::Error, "QNX 4 API",
   "QNX 4 interfaces do not exist on QNX 8.0. qnx_spawn() → posix_spawn(); qnx_getclock() → clock_gettime(); getprio()/setprio() → "
   "pthread_getschedparam()/pthread_setschedprio(); qnx_name_attach()/Send()/proxies → name_attach(), MsgSend() and pulses (MsgSendPulse()).",
   "", false},
  {"QP082", Kind::Call, Severity::Error, "MsgKeyData() was removed",
   "MsgKeyData() does not exist on QNX 8.0. If you used it to check message integrity, carry a checksum in your message protocol instead.", "",
   false},
  // ---------------------------------------------------------------- QNX headers and libc behave differently (found porting Valkey)
  {"QP083", Kind::Preprocessor, Severity::Error, "_XOPEN_SOURCE value QNX does not accept",
   "QNX <sys/platform.h> accepts _XOPEN_SOURCE 500, 600 or 700 only; an empty `#define _XOPEN_SOURCE` stops the build with "
   "`#error This version of XOPEN_SOURCE is not supported`. Define it as 700.", "", true},
  {"QP084", Kind::Flag, Severity::Error, "IOV_MAX is not defined on QNX",
   "QNX <limits.h> #undefs IOV_MAX. The iovec limit is UIO_MAXIOV (1024) from <sys/uio.h>.", "", true},
  {"QP085", Kind::Flag, Severity::Error, "Name clashes with a QNX system header",
   "QNX headers already use this name: bswap16/bswap32/bswap64 are macros in <net/netbyte.h> (pulled in by <netinet/in.h>), and "
   "struct malloc_stats is defined by <malloc.h> (pulled in by <stdlib.h>). Rename yours, e.g. with a project prefix.", "", false},
  {"QP086", Kind::Call, Severity::Warning, "bzero/bcopy/bcmp are not declared on QNX",
   "No QNX 8.0 header declares bzero(), bcopy() or bcmp(): the call is an implicit declaration (an error with GCC 14 and C99 rules). "
   "Use memset(p, 0, n), memmove(dst, src, n) and memcmp().", "", false},
  {"QP087", Kind::Flag, Severity::Warning, "MIN()/MAX() are not in QNX <sys/param.h>",
   "glibc and the BSDs define MIN() and MAX() in <sys/param.h>; QNX does not. Define them in the project (#ifndef MIN ...).", "", false},
  {"QP088", Kind::Flag, Severity::Warning, "struct timezone is incomplete without QNX extensions",
   "QNX declares struct timezone fully only when QNX extensions are visible (_QNX_SOURCE, or no strict feature macro). "
   "gettimeofday()'s timezone argument is obsolete: call tzset() and read the `timezone` and `daylight` globals.", "", false},
  {"QP089", Kind::Flag, Severity::Warning, "FD_SETSIZE is 256 on QNX",
   "QNX's FD_SETSIZE is 256 (Linux: 1024), so limits sized or checked against it are four times lower; a select() event loop that "
   "checks `setsize >= FD_SETSIZE` refuses to start. QNX <sys/select.h> honours a predefined value: build with -DFD_SETSIZE=<n>, or use poll().", "", false},
  {"QP090", Kind::Preprocessor, Severity::Info, "Strict feature macro hides QNX extensions",
   "Defining _XOPEN_SOURCE or _POSIX_C_SOURCE limits QNX headers to that standard: asprintf(), struct timezone and other extensions "
   "disappear. Also define _QNX_SOURCE, the QNX counterpart of _GNU_SOURCE (`qnxport fix --rule=QP090 --write`).", "", true},
  {"QP091", Kind::Call, Severity::Warning, "fork() child cannot unlock mutexes the parent held",
   "QNX mutexes check ownership: in a fork() child, pthread_mutex_unlock() of a mutex locked before the fork fails with EPERM and the "
   "next lock blocks forever (Linux lets it through). Release locks before fork() or re-initialise them with pthread_atfork().", "", false},
};
// clang-format on

inline const Rule* ruleById(std::string_view id) {
  for (const auto& r : RULES) if (id == r.id) return &r;
  return nullptr;
}

}  // namespace qnxport
