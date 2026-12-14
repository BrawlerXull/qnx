"""Ground-truth probes: does an API exist on QNX SDP 8.0?

Each probe is a tiny C program. We compile AND link it with qcc for each target
architecture. A rule that says "X is missing on QNX" is verified when the probe
fails; an API we recommend as the replacement must compile and link.

  expect="missing"  → the Linux construct must NOT build on QNX (validates a rule)
  expect="present"  → the suggested QNX replacement MUST build (validates advice)
"""

def inc(h):
    return f"#include <{h}>\nint main(void){{return 0;}}\n"

def sym(headers, expr):
    hs = "".join(f"#include <{h}>\n" for h in headers)
    return f"{hs}int main(void){{ {expr}; return 0; }}\n"

def macro(headers, name):
    hs = "".join(f"#include <{h}>\n" for h in headers)
    return f"{hs}#ifndef {name}\n#error {name} not defined\n#endif\nint main(void){{return 0;}}\n"

def call(headers, fn):
    # Taking the address forces both a declaration and a definition at link time.
    return sym(headers, f"void *volatile p = (void *)&{fn}; (void)p")

def linked(fn):
    # Declared by us, so only the libraries decide: does any QNX library define this symbol?
    return f"extern int {fn}();\nint main(void){{ void *volatile p = (void *)&{fn}; (void)p; return 0; }}\n"

# Checks run on a live QNX 8.0 target (qnxport target up): (rule, expect, what, shell test that succeeds when present)
TARGET_CHECKS = [
    ("QP040", "missing", "/proc/self/exe", "test -e /proc/self/exe"),
    ("QP040", "missing", "/proc/self/maps", "test -e /proc/self/maps"),
    ("QP040", "missing", "/proc/self/status", "test -e /proc/self/status"),
    ("QP040", "missing", "/proc/self/fd", "test -e /proc/self/fd"),
    ("QP040", "missing", "/proc/meminfo", "test -e /proc/meminfo"),
    ("QP040", "missing", "/proc/cpuinfo", "test -e /proc/cpuinfo"),
    ("QP040", "missing", "/proc/loadavg", "test -e /proc/loadavg"),
    ("QP040", "missing", "/proc/mounts", "test -e /proc/mounts"),
    ("QP040", "present", "/proc/self/exefile (QNX)", "test -e /proc/self/exefile"),
    ("QP040", "present", "/proc/self/cmdline", "test -e /proc/self/cmdline"),
    ("QP041", "missing", "/sys", "test -e /sys"),
    ("QP042", "missing", "/dev/shm", "test -e /dev/shm"),
    ("QP042", "present", "/dev/shmem (QNX)", "test -d /dev/shmem"),
    ("advice", "present", "/dev/mqueue", "test -d /dev/mqueue"),
    ("QP049", "missing", "io-pkt running", "pidin ar | grep -q '[i]o-pkt'"),
    ("QP049", "present", "io-sock running", "pidin ar | grep -q '[i]o-sock'"),
]

# Programs built with qcc and run on the target: each prints 1 when the behaviour is present, 0 when not.
TARGET_PROGRAMS = [
    ("QP091", "missing", "fork() child can unlock a mutex the parent locked",
     '#include <stdio.h>\n#include <pthread.h>\n#include <unistd.h>\n#include <sys/wait.h>\nstatic pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;\n'
     'int main(void){ pthread_mutex_lock(&m); pid_t p = fork(); if (p == 0) _exit(pthread_mutex_unlock(&m) == 0 && pthread_mutex_trylock(&m) == 0 ? 1 : 0);'
     ' int st = 0; waitpid(p, &st, 0); printf("%d", WIFEXITED(st) && WEXITSTATUS(st) == 1); return 0; }\n'),
    ("QP070", "missing", "sysconf(_SC_PHYS_PAGES) > 0 at run time",
     '#include <stdio.h>\n#include <unistd.h>\nint main(void){ printf("%d", sysconf(_SC_PHYS_PAGES) > 0); return 0; }\n'),
    ("QP070", "missing", "sysconf(_SC_AVPHYS_PAGES) > 0 at run time",
     '#include <stdio.h>\n#include <unistd.h>\nint main(void){ printf("%d", sysconf(_SC_AVPHYS_PAGES) > 0); return 0; }\n'),
    ("QP070", "present", "SYSPAGE_ENTRY(asinfo) \"ram\" entries give the RAM size",
     '#include <stdio.h>\n#include <string.h>\n#include <sys/syspage.h>\nint main(void){ const struct asinfo_entry *as = SYSPAGE_ENTRY(asinfo);'
     ' size_t n = _syspage_ptr->asinfo.entry_size / sizeof *as; const char *s = SYSPAGE_ENTRY(strings)->data; unsigned long long t = 0;'
     ' for (size_t i = 0; i < n; i++) if (!strcmp(s + as[i].name, "ram")) t += as[i].end - as[i].start + 1; printf("%d", t > (64ull << 20)); return 0; }\n'),
    ("QP004", "present", "sysconf(_SC_NPROCESSORS_ONLN) > 0 at run time",
     '#include <stdio.h>\n#include <unistd.h>\nint main(void){ printf("%d", sysconf(_SC_NPROCESSORS_ONLN) > 0); return 0; }\n'),
    ("QP040", "present", "_cmdname() returns the executable path",
     '#include <stdio.h>\n#include <process.h>\nint main(void){ char b[512]; printf("%d", _cmdname(b) != NULL && b[0] == \'/\'); return 0; }\n'),
    ("QP020", "present", "gettid() from <process.h>",
     '#include <stdio.h>\n#include <process.h>\nint main(void){ printf("%d", gettid() > 0); return 0; }\n'),
]

PROBES = [
    # ---------------------------------------------------------------- headers (rules QP001–QP011)
    ("QP001", "missing", "<linux/limits.h>", inc("linux/limits.h")),
    ("QP001", "missing", "<asm/types.h>", inc("asm/types.h")),
    ("QP002", "missing", "<sys/epoll.h>", inc("sys/epoll.h")),
    ("QP003", "missing", "<sys/prctl.h>", inc("sys/prctl.h")),
    ("QP004", "missing", "<sys/sysinfo.h>", inc("sys/sysinfo.h")),
    ("QP006", "missing", "<sys/eventfd.h>", inc("sys/eventfd.h")),
    ("QP006", "missing", "<sys/timerfd.h>", inc("sys/timerfd.h")),
    ("QP006", "missing", "<sys/signalfd.h>", inc("sys/signalfd.h")),
    ("QP007", "missing", "<sys/vfs.h>", inc("sys/vfs.h")),
    ("QP007", "missing", "<sys/statfs.h>", inc("sys/statfs.h")),
    ("QP008", "missing", "<sys/sendfile.h>", inc("sys/sendfile.h")),
    ("QP009", "missing", "<execinfo.h>", inc("execinfo.h")),
    ("QP011", "missing", "<features.h>", inc("features.h")),
    ("QP011", "missing", "<gnu/libc-version.h>", inc("gnu/libc-version.h")),
    ("QP012", "missing", "<sys/fanotify.h>", inc("sys/fanotify.h")),
    ("QP013", "missing", "<sys/capability.h>", inc("sys/capability.h")),
    ("QP014", "missing", "<error.h>", inc("error.h")),
    ("QP015", "missing", "<argp.h>", inc("argp.h")),
    ("QP016", "missing", "<liburing.h>", inc("liburing.h")),
    ("QP017", "missing", "<systemd/sd-daemon.h>", inc("systemd/sd-daemon.h")),
    ("QP018", "missing", "<sys/random.h>", inc("sys/random.h")),
    ("QP019", "missing", "<mntent.h>", inc("mntent.h")),
    # things we used to flag — must be checked, not assumed
    ("QP005", "check", "<sys/inotify.h>", inc("sys/inotify.h")),
    ("QP065", "missing", "inotify_init1() without -lfsnotify", call(["sys/inotify.h"], "inotify_init1")),
    ("QP065", "present", "inotify_init1() with -lfsnotify", call(["sys/inotify.h"], "inotify_init1")),
    ("QP010", "check", "<malloc.h>", inc("malloc.h")),
    ("QP025", "check", "mallinfo()", call(["malloc.h"], "mallinfo")),
    ("QP025", "check", "malloc_usable_size()", call(["malloc.h"], "malloc_usable_size")),
    ("QP025", "missing", "malloc_trim()", call(["malloc.h"], "malloc_trim")),
    ("QP025", "check", "mallopt()", call(["malloc.h"], "mallopt")),
    ("QP008", "check", "sendfile() in <sys/socket.h>", call(["sys/types.h", "sys/socket.h"], "sendfile")),
    # ---------------------------------------------------------------- calls (QP020–QP03x)
    ("QP020", "missing", "syscall()", call(["unistd.h"], "syscall")),
    ("QP021", "missing", "epoll_wait()", call(["stddef.h"], "epoll_wait")),
    ("QP022", "missing", "eventfd()", call(["stddef.h"], "eventfd")),
    ("QP022", "missing", "timerfd_create()", call(["stddef.h"], "timerfd_create")),
    ("QP023", "missing", "sched_setaffinity()", call(["sched.h"], "sched_setaffinity")),
    ("QP023", "missing", "pthread_setaffinity_np()", call(["pthread.h"], "pthread_setaffinity_np")),
    ("QP024", "missing", "getrandom()", call(["stdlib.h", "unistd.h"], "getrandom")),
    ("QP024", "missing", "getentropy()", call(["unistd.h"], "getentropy")),
    ("QP026", "missing", "unshare()", call(["sched.h"], "unshare")),
    ("QP026", "missing", "setns()", call(["sched.h"], "setns")),
    ("QP028", "missing", "memfd_create()", call(["sys/mman.h"], "memfd_create")),
    ("QP029", "missing", "fallocate()", call(["fcntl.h"], "fallocate")),
    ("QP030", "missing", "sched_getcpu()", call(["sched.h"], "sched_getcpu")),
    ("QP031", "missing", "getauxval()", call(["sys/auxv.h"], "getauxval")),
    ("QP032", "missing", "splice()", call(["fcntl.h"], "splice")),
    ("QP033", "missing", "pidfd_open()", call(["unistd.h"], "pidfd_open")),
    ("QP034", "missing", "dup3()", call(["unistd.h", "fcntl.h"], "dup3")),
    ("QP035", "missing", "preadv()", call(["sys/uio.h"], "preadv")),
    ("QP035", "missing", "pwritev()", call(["sys/uio.h"], "pwritev")),
    ("QP036", "missing", "syncfs()", call(["unistd.h"], "syncfs")),
    ("QP037", "missing", "readahead()", call(["fcntl.h"], "readahead")),
    ("QP038", "missing", "capset()", call(["unistd.h"], "capset")),
    ("QP039", "missing", "sd_notify()", call(["stddef.h"], "sd_notify")),
    # ---------------------------------------------------------------- flags (QP027)
    *[("QP027", "missing", m, macro(["sys/types.h", "sys/mman.h", "fcntl.h", "sys/socket.h", "netinet/in.h", "netinet/tcp.h", "time.h", "sched.h"], m))
      for m in ["MAP_POPULATE", "MAP_HUGETLB", "MAP_NORESERVE", "MAP_GROWSDOWN", "O_DIRECT", "O_TMPFILE", "O_NOATIME", "O_PATH",
                "MADV_DONTDUMP", "MADV_HUGEPAGE", "MSG_MORE", "TCP_CORK", "SO_BINDTODEVICE", "IP_FREEBIND", "IP_TRANSPARENT",
                "AF_PACKET", "F_GETPIPE_SZ", "CLONE_NEWNS", "CLONE_NEWPID", "CLONE_NEWNET", "MADV_HWPOISON", "SO_PEERCRED", "F_SETPIPE_SZ", "CLOCK_MONOTONIC_RAW", "CLOCK_BOOTTIME", "CLOCK_REALTIME_COARSE",
                "CLOCK_MONOTONIC_COARSE"]],
    *[("QP027", "check", m, macro(["sys/types.h", "sys/mman.h", "fcntl.h", "sys/socket.h", "netinet/in.h", "netinet/tcp.h", "time.h"], m))
      for m in ["TCP_CONGESTION", "MFD_CLOEXEC", "MSG_NOSIGNAL", "SOCK_CLOEXEC", "SOCK_NONBLOCK", "AF_NETLINK", "SO_REUSEPORT", "TCP_FASTOPEN"]],
    # ---------------------------------------------------------------- QNX realities (sizes)
    ("QP045", "check", "FD_SETSIZE == 256", sym(["sys/select.h"], "_Static_assert(FD_SETSIZE == 256, \"FD_SETSIZE\")")),
    ("QP046", "check", "sizeof(sun_path) == 104", sym(["sys/un.h"], "_Static_assert(sizeof(((struct sockaddr_un*)0)->sun_path) == 104, \"sun_path\")")),
    ("QP047", "missing", "struct dirent.d_type", sym(["dirent.h"], "struct dirent d; (void)d.d_type")),
    ("QP048", "missing", "struct utsname.domainname", sym(["sys/utsname.h"], "struct utsname u; (void)u.domainname")),
    # ---------------------------------------------------------------- recommended replacements (must exist)
    ("advice", "present", "poll()", call(["poll.h"], "poll")),
    ("advice", "present", "ionotify()", call(["sys/iomsg.h", "unistd.h"], "ionotify")),
    ("advice", "present", "MsgSendPulse()", call(["sys/neutrino.h"], "MsgSendPulse")),
    ("advice", "present", "timer_create()", call(["time.h", "signal.h"], "timer_create")),
    ("advice", "present", "ThreadCtl()", call(["sys/neutrino.h"], "ThreadCtl")),
    ("advice", "present", "procmgr_ability()", call(["sys/procmgr.h"], "procmgr_ability")),
    ("advice", "present", "pthread_setname_np()", call(["pthread.h"], "pthread_setname_np")),
    ("advice", "present", "statvfs()", call(["sys/statvfs.h"], "statvfs")),
    ("advice", "present", "posix_spawn()", call(["spawn.h"], "posix_spawn")),
    ("advice", "present", "posix_fallocate()", call(["fcntl.h"], "posix_fallocate")),
    ("advice", "present", "shm_open()", call(["sys/mman.h"], "shm_open")),
    ("QP024", "missing", "arc4random_buf()", call(["stdlib.h"], "arc4random_buf")),
    ("advice", "present", "gettid()", call(["process.h"], "gettid")),
    ("advice", "present", "sysconf(_SC_NPROCESSORS_ONLN)", sym(["unistd.h"], "(void)sysconf(_SC_NPROCESSORS_ONLN)")),
    ("advice", "present", "getifaddrs()", call(["ifaddrs.h"], "getifaddrs")),
    ("advice", "present", "slog2f()", call(["sys/slog2.h"], "slog2f")),
    ("advice", "present", "_cmdname() in <process.h>", call(["process.h"], "_cmdname")),
    ("QP065", "present", "inotify_init() with -lfsnotify", call(["sys/inotify.h"], "inotify_init")),
    ("advice", "present", "shm_open(SHM_ANON)", macro(["sys/mman.h"], "SHM_ANON")),
    ("advice", "present", "SYSPAGE_ENTRY (sys/syspage.h)", macro(["sys/syspage.h"], "SYSPAGE_ENTRY")),
    ("advice", "present", "readv()/writev()", call(["sys/uio.h"], "readv")),
    ("advice", "present", "dup2()", call(["unistd.h"], "dup2")),
    ("advice", "present", "slog2 (sys/slog2.h)", inc("sys/slog2.h")),
    ("advice", "present", "TimerTimeout()", call(["sys/neutrino.h"], "TimerTimeout")),
    ("advice", "present", "name_attach()", call(["sys/dispatch.h"], "name_attach")),
    ("advice", "present", "in8() (hw/inout.h)", inc("hw/inout.h")),
    ("advice", "present", "pthread_mutexattr_setprotocol()", call(["pthread.h"], "pthread_mutexattr_setprotocol")),
    ("QP049", "check", "legacy <sys/slog.h> (QNX 7 slogger)", inc("sys/slog.h")),
    ("QP049", "check", "slogf() (QNX 7 slogger)", call(["sys/slog.h"], "slogf")),
    ("QP046", "missing", "UNIX_PATH_MAX", macro(["sys/un.h"], "UNIX_PATH_MAX")),
    ("QP047", "check", "DT_DIR", macro(["dirent.h"], "DT_DIR")),
    ("advice", "present", "backtrace (libbacktrace)", call(["backtrace.h"], "bt_get_backtrace")),
    ("advice", "present", "pipe2()", call(["unistd.h", "fcntl.h"], "pipe2")),
    ("advice", "present", "accept4()", call(["sys/socket.h"], "accept4")),
    ("advice", "present", "clock_nanosleep()", call(["time.h"], "clock_nanosleep")),
    ("advice", "present", "err()/warn()", call(["err.h"], "warn")),
    ("advice", "present", "getopt_long()", call(["getopt.h"], "getopt_long")),
    ("advice", "present", "posix_fadvise()", call(["fcntl.h"], "posix_fadvise")),
    # ---------------------------------------------------------------- older QNX code → QNX 8.0 (QP080–QP082, QP066)
    ("QP080", "missing", "<hw/pci.h> (QNX 6 PCI server API)", inc("hw/pci.h")),
    ("QP080", "missing", "pci_attach_device() in any library", linked("pci_attach_device")),
    ("QP080", "missing", "pci_find_device() in any library", linked("pci_find_device")),
    ("QP080", "missing", "pci_attach() in any library", linked("pci_attach")),
    ("QP080", "present", "pci_device_find() (libpci, <pci/pci.h>)", call(["pci/pci.h"], "pci_device_find"), {"libs": ["-lpci"]}),
    ("QP080", "present", "pci_device_attach() (libpci)", call(["pci/pci.h"], "pci_device_attach"), {"libs": ["-lpci"]}),
    ("QP081", "missing", "<sys/kernel.h> (QNX 4)", inc("sys/kernel.h")),
    ("QP081", "missing", "<sys/proxy.h> (QNX 4)", inc("sys/proxy.h")),
    ("QP081", "missing", "<sys/psinfo.h> (QNX 4)", inc("sys/psinfo.h")),
    ("QP081", "missing", "<sys/osinfo.h> (QNX 4)", inc("sys/osinfo.h")),
    ("QP081", "missing", "<sys/vc.h> (QNX 4)", inc("sys/vc.h")),
    ("QP081", "missing", "<i86.h> (QNX 4 / Watcom)", inc("i86.h")),
    ("QP081", "missing", "qnx_spawn() in any library", linked("qnx_spawn")),
    ("QP081", "missing", "qnx_getclock() in any library", linked("qnx_getclock")),
    ("QP081", "missing", "qnx_osinfo() in any library", linked("qnx_osinfo")),
    ("QP081", "missing", "qnx_proxy_attach() in any library", linked("qnx_proxy_attach")),
    ("QP081", "missing", "qnx_name_attach() in any library", linked("qnx_name_attach")),
    ("QP081", "missing", "getprio() in any library", linked("getprio")),
    ("QP081", "missing", "setprio() in any library", linked("setprio")),
    ("QP082", "missing", "MsgKeyData() in any library", linked("MsgKeyData")),
    ("QP081", "present", "posix_spawn()", call(["spawn.h"], "posix_spawn")),
    ("QP081", "present", "pthread_setschedprio()", call(["pthread.h"], "pthread_setschedprio")),
    ("QP066", "missing", "qcc -Vgcc_ntoarmv7le (32-bit ARM)", inc("stdio.h"), {"variant": "gcc_ntoarmv7le"}),
    ("QP066", "missing", "qcc -Vgcc_ntox86 (32-bit x86)", inc("stdio.h"), {"variant": "gcc_ntox86"}),
    ("QP066", "missing", "qcc -V..._cpp (Dinkum C++ library)", inc("stdio.h"), {"variant": "gcc_nto{arch}_cpp"}),
    ("QP066", "present", "qcc -V..._cxx (LLVM libc++)", inc("stdio.h"), {"variant": "gcc_nto{arch}_cxx"}),
    ("QP066", "check", "qcc -V..._gpp (GNU libstdc++)", inc("stdio.h"), {"variant": "gcc_nto{arch}_gpp"}),
    # ---------------------------------------------------------------- clocks, sockets, link flags
    ("QP043", "missing", "CLOCK_BOOTTIME", macro(["time.h"], "CLOCK_BOOTTIME")),
    ("QP043", "missing", "CLOCK_MONOTONIC_RAW", macro(["time.h"], "CLOCK_MONOTONIC_RAW")),
    ("QP043", "missing", "CLOCK_MONOTONIC_COARSE", macro(["time.h"], "CLOCK_MONOTONIC_COARSE")),
    ("QP043", "missing", "CLOCK_REALTIME_COARSE", macro(["time.h"], "CLOCK_REALTIME_COARSE")),
    ("QP043", "present", "CLOCK_MONOTONIC", macro(["time.h"], "CLOCK_MONOTONIC")),
    ("QP044", "missing", "socket() with only <netinet/in.h>", sym(["netinet/in.h"], "(void)socket(AF_INET, SOCK_STREAM, 0)")),
    ("QP044", "present", "socket() with <sys/socket.h> (-lsocket)", sym(["sys/socket.h"], "(void)socket(AF_INET, SOCK_STREAM, 0)"), {"libs": ["-lsocket"]}),
    ("QP060", "missing", "socket() linked without -lsocket", call(["sys/socket.h"], "socket")),
    ("QP060", "present", "socket() linked with -lsocket", call(["sys/socket.h"], "socket"), {"libs": ["-lsocket"]}),
    ("QP061", "present", "dlopen() without -ldl", call(["dlfcn.h"], "dlopen")),
    ("QP061", "present", "pthread_create() without -lpthread", call(["pthread.h"], "pthread_create")),
    ("QP061", "present", "timer_create() without -lrt", call(["time.h"], "timer_create")),
    ("QP061", "missing", "-lpthread (no libpthread)", inc("stdio.h"), {"libs": ["-lpthread"]}),
    ("QP061", "missing", "-ldl (no libdl)", inc("stdio.h"), {"libs": ["-ldl"]}),
    ("QP061", "missing", "-lrt (no librt)", inc("stdio.h"), {"libs": ["-lrt"]}),
    ("QP061", "missing", "-lutil (no libutil)", inc("stdio.h"), {"libs": ["-lutil"]}),
    ("QP061", "present", "-pthread (accepted and ignored)", call(["pthread.h"], "pthread_create"), {"libs": ["-pthread"]}),
    ("QP061", "present", "forkpty() without -lutil", call(["unix.h"], "forkpty")),
    ("QP064", "missing", "qcc -static-libstdc++", inc("stdio.h"), {"libs": ["-static-libstdc++"]}),
    ("QP064", "missing", "qcc -static-libgcc", inc("stdio.h"), {"libs": ["-static-libgcc"]}),
    # ---------------------------------------------------------------- found while writing the codelab
    ("QP020", "missing", "<sys/syscall.h>", inc("sys/syscall.h")),
    ("QP004", "missing", "sysinfo() in any library", linked("sysinfo")),
    ("QP004", "missing", "get_nprocs() in any library", linked("get_nprocs")),
    ("QP004", "missing", "get_nprocs_conf() in any library", linked("get_nprocs_conf")),
    ("QP004", "missing", "get_phys_pages() in any library", linked("get_phys_pages")),
    ("QP070", "check", "sysconf(_SC_PHYS_PAGES) compiles", sym(["unistd.h"], "(void)sysconf(_SC_PHYS_PAGES)")),
    ("advice", "present", "dprintf()", call(["stdio.h"], "dprintf")),
    # ---------------------------------------------------------------- configure checks that link without libsocket (QP067)
    ("QP067", "missing", "recvmsg() linked without -lsocket", linked("recvmsg")),
    ("QP067", "missing", "getifaddrs() linked without -lsocket", linked("getifaddrs")),
    ("QP067", "missing", "inet_pton() linked without -lsocket", linked("inet_pton")),
    ("QP067", "missing", "getaddrinfo() linked without -lsocket", linked("getaddrinfo")),
    ("QP067", "present", "recvmsg() linked with -lsocket", linked("recvmsg"), {"libs": ["-lsocket"]}),
    ("QP067", "present", "getifaddrs() linked with -lsocket", linked("getifaddrs"), {"libs": ["-lsocket"]}),
    # ---------------------------------------------------------------- found porting Valkey 9.2 (examples/valkey)
    ("QP083", "missing", "#define _XOPEN_SOURCE (no value)", "#define _XOPEN_SOURCE\n" + inc("stdio.h")),
    ("QP083", "missing", "#define _XOPEN_SOURCE 1", "#define _XOPEN_SOURCE 1\n" + inc("stdio.h")),
    ("QP083", "present", "#define _XOPEN_SOURCE 700", "#define _XOPEN_SOURCE 700\n" + inc("stdio.h")),
    ("QP084", "missing", "IOV_MAX", macro(["limits.h", "sys/uio.h"], "IOV_MAX")),
    ("QP084", "present", "UIO_MAXIOV (<sys/uio.h>)", macro(["sys/uio.h"], "UIO_MAXIOV")),
    ("QP085", "missing", "own struct malloc_stats after <stdlib.h>", "#include <stdlib.h>\nstruct malloc_stats { int n; };\nint main(void){return 0;}\n"),
    ("QP085", "missing", "own bswap32() after <netinet/in.h>", "#include <netinet/in.h>\nunsigned bswap32(unsigned x){return x;}\nint main(void){return 0;}\n"),
    ("QP086", "missing", "bzero() declared", call(["string.h", "strings.h"], "bzero")),
    ("QP086", "missing", "bcopy() declared", call(["string.h", "strings.h"], "bcopy")),
    ("QP086", "present", "memset()", call(["string.h"], "memset")),
    ("QP087", "missing", "MIN() from <sys/param.h>", macro(["sys/param.h"], "MIN")),
    ("QP087", "missing", "MAX() from <sys/param.h>", macro(["sys/param.h"], "MAX")),
    ("QP088", "missing", "struct timezone under _XOPEN_SOURCE 700", "#define _XOPEN_SOURCE 700\n" + sym(["sys/time.h"], "(void)sizeof(struct timezone)")),
    ("QP088", "present", "tzset() + timezone global", sym(["time.h"], "tzset(); (void)timezone")),
    ("QP089", "present", "FD_SETSIZE is 256", "#include <sys/select.h>\n#if FD_SETSIZE != 256\n#error\n#endif\nint main(void){return 0;}\n"),
    ("QP089", "present", "-DFD_SETSIZE=4096 is honoured", "#define FD_SETSIZE 4096\n#include <sys/select.h>\n"
     "_Static_assert(sizeof(fd_set) * 8 >= 4096, \"fd_set\");\nint main(void){return 0;}\n"),
    ("QP090", "missing", "asprintf() under _XOPEN_SOURCE 700", "#define _XOPEN_SOURCE 700\n" + call(["stdio.h"], "asprintf")),
    ("QP090", "present", "asprintf() with _QNX_SOURCE too", "#define _XOPEN_SOURCE 700\n#define _QNX_SOURCE\n" + call(["stdio.h"], "asprintf")),
    # ---------------------------------------------------------------- found by the qnx-ports evaluation (docs/EVAL.md)
    ("QP005", "missing", "<pty.h>", inc("pty.h")),
    ("QP005", "missing", "<util.h>", inc("util.h")),
    ("QP005", "missing", "<libutil.h>", inc("libutil.h")),
    ("QP005", "present", "forkpty() from <unix.h>", call(["unix.h"], "forkpty")),
    ("QP005", "present", "openpty() from <unix.h>", call(["unix.h"], "openpty")),
    ("QP010", "missing", "<elf.h>", inc("elf.h")),
    ("QP010", "missing", "<link.h>", inc("link.h")),
    ("QP010", "present", "<sys/elf.h>", inc("sys/elf.h")),
    ("QP010", "present", "<sys/link.h>", inc("sys/link.h")),
    ("QP052", "missing", "<endian.h>", inc("endian.h")),
    ("QP052", "missing", "<byteswap.h>", inc("byteswap.h")),
    ("QP052", "present", "<gulliver.h> ENDIAN_LE32()", sym(["gulliver.h"], "(void)ENDIAN_LE32(1u)")),
    ("QP054", "missing", "struct timeval with only <time.h>", sym(["time.h"], "struct timeval tv = {0}; (void)tv")),
    ("QP054", "missing", "fd_set with only <unistd.h>", sym(["unistd.h"], "fd_set s; (void)s")),
    ("QP054", "present", "struct timeval with <sys/time.h>", sym(["sys/time.h"], "struct timeval tv = {0}; (void)tv")),
    ("QP054", "present", "gettimeofday() with <sys/time.h>", call(["sys/time.h"], "gettimeofday")),
    ("QP069", "missing", "regcomp() linked without -lregex", call(["regex.h"], "regcomp")),
    ("QP069", "present", "regcomp() linked with -lregex", call(["regex.h"], "regcomp"), {"libs": ["-lregex"]}),
    ("QP027", "missing", "SOL_TCP", macro(["netinet/in.h", "netinet/tcp.h"], "SOL_TCP")),
    ("QP027", "missing", "IP_PKTINFO", macro(["netinet/in.h"], "IP_PKTINFO")),
    ("QP027", "present", "IPPROTO_TCP", macro(["netinet/in.h"], "IPPROTO_TCP")),
    ("QP027", "present", "IP_RECVDSTADDR", macro(["netinet/in.h"], "IP_RECVDSTADDR")),
    ("QP071", "missing", "SA_RESTART", macro(["signal.h"], "SA_RESTART")),
    ("QP071", "missing", "SA_RESTART with _QNX_SOURCE", "#define _QNX_SOURCE\n" + macro(["signal.h"], "SA_RESTART")),
    ("QP085", "missing", "C function min() after <stdlib.h>", "#include <stdlib.h>\nint min(int a, int b){return a < b ? a : b;}\nint main(void){return min(0, 1);}\n"),
]
