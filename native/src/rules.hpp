// qnxport — portability rules for QNX Neutrino (SDP 8.0).
// This file is the single source of truth: the CLI, the VS Code extension (via WebAssembly)
// and the generated docs (`qnxport rules --json`) all read these definitions.
#pragma once
#include <string_view>

namespace qnxport {

enum class Severity { Info = 0, Warning = 1, Error = 2 };

inline const char* severityName(Severity s) {
  switch (s) { case Severity::Error: return "error"; case Severity::Warning: return "warning"; default: return "info"; }
}

enum class Kind { Include, Call, Flag, Path, Preprocessor, Build };

inline const char* kindName(Kind k) {
  switch (k) {
    case Kind::Include: return "include"; case Kind::Call: return "call"; case Kind::Flag: return "flag";
    case Kind::Path: return "path"; case Kind::Preprocessor: return "preprocessor"; default: return "build";
  }
}

struct Rule {
  const char* id;
  Kind kind;
  Severity severity;
  const char* title;
  const char* suggestion;
  const char* docs;  // empty when there is no good reference page
};

#define QDOCS "https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic"

// clang-format off
inline constexpr Rule RULES[] = {
  // ---- headers ----
  {"QP001", Kind::Include, Severity::Error, "Linux kernel UAPI header",
   "Kernel headers under <linux/...> do not exist on QNX. Find the POSIX equivalent, or move this code behind `#if defined(__linux__)` and add a `__QNX__` branch.", ""},
  {"QP002", Kind::Include, Severity::Error, "epoll is Linux-only",
   "QNX has no epoll. Use poll()/select() for portable code, or ionotify() with pulses delivered to a channel for an event-driven QNX-native design.", QDOCS "/i/ionotify.html"},
  {"QP003", Kind::Include, Severity::Error, "prctl() is Linux-only",
   "For thread names use pthread_setname_np(); for process-level controls look at procmgr_ability() and the procmgr_* APIs.", QDOCS "/p/procmgr_ability.html"},
  {"QP004", Kind::Include, Severity::Error, "sysinfo() is Linux-only",
   "Use sysconf(_SC_NPROCESSORS_ONLN) for the CPU count; memory statistics come from the QNX system page or /proc, whose format differs from Linux.", ""},
  {"QP005", Kind::Include, Severity::Warning, "inotify support differs",
   "File-change notification on QNX is provided by the filesystem event manager (fsevmgr) and may not behave like Linux inotify. Verify on target or fall back to polling stat().", ""},
  {"QP006", Kind::Include, Severity::Warning, "Linux fd-based event primitive",
   "eventfd/timerfd/signalfd are Linux APIs. On QNX use pipe() or MsgSendPulse() for wake-ups, timer_create() with SIGEV_PULSE for timers, and sigwaitinfo() for signals.", QDOCS "/t/timer_create.html"},
  {"QP007", Kind::Include, Severity::Warning, "statfs is non-POSIX",
   "Use <sys/statvfs.h> and statvfs(), which is POSIX and available on QNX.", ""},
  {"QP008", Kind::Include, Severity::Warning, "Linux sendfile() signature",
   "Linux sendfile() is not portable. Use a read()/write() loop, or guard with __linux__.", ""},
  {"QP009", Kind::Include, Severity::Warning, "glibc backtrace()",
   "backtrace()/backtrace_symbols() come from glibc. On QNX use the backtrace library (<backtrace.h>, link -lbacktrace) or guard this code.", ""},
  {"QP010", Kind::Include, Severity::Warning, "glibc malloc extensions",
   "mallinfo()/malloc_usable_size()/malloc_trim() are glibc extensions. Use <stdlib.h> unless the extensions are guarded.", ""},
  {"QP011", Kind::Include, Severity::Warning, "glibc internal header",
   "glibc internal headers are not part of QNX libc. Include the public POSIX header instead.", ""},
  // ---- calls ----
  {"QP020", Kind::Call, Severity::Error, "Raw Linux syscall",
   "Linux syscall numbers mean nothing on the QNX microkernel. Call the libc wrapper instead (gettid → gettid()/pthread_self(), getrandom → arc4random_buf()).", ""},
  {"QP021", Kind::Call, Severity::Warning, "epoll call",
   "Replace with poll()/select(), or ionotify() + MsgReceive() for a QNX-native event loop.", QDOCS "/i/ionotify.html"},
  {"QP022", Kind::Call, Severity::Warning, "Linux fd-based event call",
   "Use pipe() for wake-ups, timer_create() + SIGEV_PULSE for timers, sigwaitinfo() for signals.", QDOCS "/t/timer_create.html"},
  {"QP023", Kind::Call, Severity::Warning, "Linux CPU affinity API",
   "On QNX set thread runmasks with ThreadCtl(_NTO_TCTL_RUNMASK, ...) or _NTO_TCTL_RUNMASK_GET_AND_SET_INHERIT.", QDOCS "/t/threadctl.html"},
  {"QP024", Kind::Call, Severity::Warning, "Linux random API",
   "Use arc4random_buf() (available on QNX) or read /dev/urandom.", ""},
  {"QP025", Kind::Call, Severity::Info, "glibc malloc extension",
   "Not portable; guard with __GLIBC__ or remove.", ""},
  {"QP026", Kind::Call, Severity::Warning, "Linux namespace/process API",
   "Linux namespaces do not exist on QNX. Use posix_spawn()/fork(); for isolation look at QNX security policies and procmgr abilities.", ""},
  // ---- flags ----
  {"QP027", Kind::Flag, Severity::Warning, "Linux-specific flag",
   "This flag is Linux-specific. Guard its use with `#ifdef <FLAG>` so the code still builds on QNX.", ""},
  // ---- paths ----
  {"QP040", Kind::Path, Severity::Warning, "Linux /proc layout",
   "QNX has a /proc, but its layout differs (e.g. /proc/<pid>/as, devctl(DCMD_PROC_*)). For the executable path use _cmdname() or argv[0].", ""},
  {"QP041", Kind::Path, Severity::Warning, "Linux sysfs path",
   "There is no sysfs on QNX. Hardware is exposed by resource managers under /dev — talk to them with open()/devctl().", ""},
  {"QP042", Kind::Path, Severity::Info, "Hard-coded /dev/shm path",
   "Use shm_open()/mq_open() with a name instead of a filesystem path; QNX implements them natively.", ""},
  // ---- preprocessor ----
  {"QP050", Kind::Preprocessor, Severity::Info, "Linux-only branch without a QNX branch",
   "This file has a __linux__ branch but never mentions __QNX__. Check that the fallback path builds on QNX, or add an explicit `#elif defined(__QNX__)` branch.", ""},
  {"QP051", Kind::Preprocessor, Severity::Error, "#error reached when building for QNX",
   "This platform check falls through to #error on QNX (__QNX__ is defined; __linux__, __APPLE__, _WIN32 are not). Add a `defined(__QNX__)` branch to the platform detection.", ""},
  // ---- build system ----
  {"QP060", Kind::Build, Severity::Error, "Sockets used but libsocket not linked",
   "On QNX the BSD socket API lives in libsocket. Add `-lsocket` (CMake: `if(CMAKE_SYSTEM_NAME STREQUAL \"QNX\") target_link_libraries(<tgt> socket) endif()`).", ""},
  {"QP061", Kind::Build, Severity::Info, "Explicit pthread / dl / rt library",
   "On QNX threads, dlopen and realtime functions are in libc. These libraries are usually unnecessary; prefer CMake `find_package(Threads)` + `Threads::Threads`.", ""},
  {"QP062", Kind::Build, Severity::Warning, "`if(UNIX AND NOT APPLE)` is also true on QNX",
   "This CMake branch is usually meant for Linux, but CMake sets UNIX on QNX too. Test `CMAKE_SYSTEM_NAME STREQUAL \"Linux\"` instead, or add a `CMAKE_SYSTEM_NAME STREQUAL \"QNX\"` branch first.", ""},
  {"QP063", Kind::Build, Severity::Error, "config.sub does not recognise QNX",
   "This autotools config.sub predates QNX support, so ./configure --host=aarch64-unknown-nto-qnx8.0.0 will fail. Replace config.sub and config.guess with current copies from GNU config (https://git.savannah.gnu.org/cgit/config.git).", ""},
};
// clang-format on

inline const Rule* ruleById(std::string_view id) {
  for (const auto& r : RULES) if (id == r.id) return &r;
  return nullptr;
}

}  // namespace qnxport
