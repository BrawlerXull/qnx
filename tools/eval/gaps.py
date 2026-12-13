#!/usr/bin/env python3
"""Count, across all QNX diffs, how many independent ports changed each candidate construct, and
check with `qnxport scan --stdin` whether qnxport reports it. Writes tools/eval/gaps.json.

The candidate list below was compiled by reading the small C/C++ and build hunks of every diff
(mine.py gives the unsupervised identifier counts in mined.json). Each entry:
  id, group, label, regex, where, replacement-by-porters, probe snippet (None = not checkable).
`where` selects the hunk lines a regex is tried on:
  removed - '-' lines; added - '+' lines; guarded - unchanged lines a new QNX #if now encloses;
  cond - a '-' #if/#elif line in a hunk whose '+' side adds a QNX condition.
Run: python3 tools/eval/gaps.py
"""
import json, re, subprocess
from collections import defaultdict
from common import HERE, QNXPORT, classify
from mine import all_diffs, port_key, hunk_lines, link, QNX_COND

OTHER_OS = r"(__APPLE__|__FreeBSD__|__NetBSD__|__OpenBSD__|__DragonFly__|\bBSD\b|_IS_BSD|__sun|_AIX|__CYGWIN__|__HAIKU__|__MVS__|__PASE__|__GNU__|\bANDROID\b|__ANDROID__|HOST_OS_\w+|PLATFORM_(MAC|LINUX|FREEBSD)\w*|_WIN32|MACOSX|DARWIN)"

C = [
    # ---- constructs a scanner could have pointed at (Linux / other-OS assumptions)
    ("G01", "os", "Platform allow-list `#if` naming BSD/macOS/Solaris/AIX/Cygwin but not Linux-only, without QNX",
     OTHER_OS, ("cond",), "added `|| defined(__QNX__)` (QNX takes the BSD/macOS path) or `&& !defined(__QNX__)` to an exclusion list",
     "#if defined(__APPLE__) || defined(__FreeBSD__)\nint q;\n#endif\n"),
    ("G02", "os", "Linux allow-list `#if defined(__linux__) || ...` that QNX should join",
     r"__linux|\bLINUX\b|_LINUX\b|OS_LINUX", ("cond",), "added `|| defined(__QNX__)` to the existing Linux branch",
     "int a;\n#if defined(__linux__) || defined(__CYGWIN__)\nint x;\n#endif\n"),
    ("G03", "c", "`struct timeval` / `gettimeofday()` without `#include <sys/time.h>`",
     r"#\s*include\s*<sys/time\.h>", ("added",), "added `#include <sys/time.h>` (glibc pulls it in transitively, QNX does not)",
     "#include <sys/socket.h>\nstruct timeval tv;\nint f(void){return gettimeofday(&tv,0);}\n"),
    ("G04", "c", "`select()` / `fd_set` without `#include <sys/select.h>`",
     r"#\s*include\s*<sys/select\.h>", ("added",), "added `#include <sys/select.h>`",
     "#include <unistd.h>\nfd_set s;\nint f(void){return select(1,&s,0,0,0);}\n"),
    ("G05", "c", "Directory opened with `open()`/`openat()` without `O_DIRECTORY`, then used as a dirfd",
     r"\bO_DIRECTORY\b", ("added",), "added `O_DIRECTORY` to the open flags (QNX needs it for a directory fd used with *at() calls)",
     "#include <fcntl.h>\nint f(void){int d=open(\".\", O_RDONLY); return openat(d,\"x\",O_RDONLY);}\n"),
    ("G06", "c", "`<pty.h>` / `<util.h>` / `<libutil.h>` for forkpty/openpty/login_tty/setlinebuf",
     r"#\s*include\s*[<\"]unix\.h[>\"]", ("added",), "`#include <unix.h>` under `__QNX__`",
     "#include <pty.h>\nint f(void){return forkpty(0,0,0,0);}\n"),
    ("G07", "c", "`<endian.h>` / `<byteswap.h>` / `BYTE_ORDER` probing",
     r"gulliver\.h|net/netbyte\.h|<endian\.h>|<byteswap\.h>", ("added", "removed", "guarded"),
     "`<gulliver.h>` or `<net/netbyte.h>` (ENDIAN_* / htole32 etc.), or `<sys/param.h>` for BYTE_ORDER",
     "#include <endian.h>\nunsigned f(unsigned x){return htole32(x);}\n"),
    ("G08", "c", "`<elf.h>` / `<link.h>` at the top level",
     r"<sys/elf\.h>|<sys/link\.h>|<elf\.h>|<link\.h>", ("added", "removed", "guarded"), "`<sys/elf.h>` / `<sys/link.h>`",
     "#include <elf.h>\n#include <link.h>\n"),
    ("G09", "c", "`SA_RESTART` relied on for automatic syscall restart",
     r"\bSA_RESTART\b|not every system has SA_RESTART", ("added", "removed", "guarded"),
     "dropped the flag on QNX and retried on EINTR in a loop", "#include <signal.h>\nint x = SA_RESTART;\n"),
    ("G10", "c", "TCP keepalive tuning with `SOL_TCP` / `TCP_KEEPIDLE` / `TCP_KEEPINTVL` / `TCP_KEEPCNT`",
     r"\bSOL_TCP\b|\bTCP_KEEP(IDLE|INTVL|CNT|ALIVE)\b|TCPCTL_KEEP", ("added", "removed", "guarded"),
     "`IPPROTO_TCP` instead of `SOL_TCP`; QNX 7 needed TCP_KEEPALIVE / ENOSYS fallbacks, QNX 8 has TCP_KEEPIDLE",
     "#include <netinet/tcp.h>\nint x = SOL_TCP + TCP_KEEPINTVL;\n"),
    ("G11", "c", "Interface enumeration via `AF_PACKET`/`sockaddr_ll` (no `AF_LINK` path)",
     r"net/if_dl\.h|\bAF_LINK\b|sockaddr_dl|PF_ROUTE", ("added",), "BSD path: `<net/if_dl.h>`, `AF_LINK`, `struct sockaddr_dl`, `PF_ROUTE` sockets",
     "#include <ifaddrs.h>\nint x = AF_PACKET;\n"),
    ("G12", "c", "Peer credentials: `SO_PASSCRED` / `SCM_CREDENTIALS` / `struct ucred`",
     r"\bSO_PASSCRED\b|\bSCM_CREDENTIALS\b|struct\s+ucred|\bSCM_CREDS\b|sockcred", ("added", "removed", "guarded"),
     "`SCM_CREDS` with `struct sockcred` (BSD style), or skipped the credential check", "int x = SO_PASSCRED;\nstruct ucred c;\n"),
    ("G13", "c", "Destination address of UDP packets via `IP_PKTINFO` / `struct in_pktinfo`",
     r"\bIP_PKTINFO\b|in_pktinfo|IP_RECVDSTADDR", ("added", "removed", "guarded"), "`IP_RECVDSTADDR` (BSD) on QNX 8",
     "#include <netinet/in.h>\nint x = IP_PKTINFO;\n"),
    ("G14", "c", "`getaddrinfo()` hints `AI_V4MAPPED` / `AI_ADDRCONFIG`",
     r"\bAI_V4MAPPED\b|\bAI_ADDRCONFIG\b|ai_flags\s*=\s*0", ("added", "removed", "guarded"),
     "cleared `ai_flags` on QNX < 8 / io-pkt", "#include <netdb.h>\nint x = AI_V4MAPPED|AI_ADDRCONFIG;\n"),
    ("G15", "c", "Real-time thread priority assumptions (`sched_get_priority_max`, fixed `sched_priority` values)",
     r"sched_get_priority_m(ax|in)|sched_priority", ("added", "guarded", "removed"),
     "clamped priorities for QNX (1..255; io-snd rejects >= 49 for clients)", None),
    ("G16", "c", "`POLLRDHUP`", r"\bPOLLRDHUP\b", ("added", "removed", "guarded"), "defined to 0 on QNX",
     "#include <poll.h>\nshort x = POLLRDHUP;\n"),
    ("G17", "c", "`memrchr()` behind `_GNU_SOURCE`", r"\bmemrchr\b", ("added", "removed", "guarded"),
     "`&& !defined(__QNX__)` to take the portable loop", "#define _GNU_SOURCE\n#include <string.h>\nvoid*p(const char*a){return memrchr(a,0,3);}\n"),
    ("G18", "c", "Process priority `setpriority()` / `getpriority()`",
     r"\b[sg]etpriority\s*\(|PRIO_PROCESS|process-based", ("added", "removed", "guarded"), "return ENOSYS on QNX",
     "#include <sys/resource.h>\nint f(void){return setpriority(PRIO_PROCESS,0,1);}\n"),
    ("G19", "c", "Macro / identifier names QNX headers already define (`min`, `max`, `_INT32`, `_UINT32`, `STATE_STOPPED`)",
     r"#\s*(undef|ifndef|ifdef)\s+(min|max|_U?INT32|STATE_STOPPED)\b", ("added",), "`#undef` after the QNX includes",
     "#include <stdlib.h>\n#define _INT32 int\nstatic int max(int a,int b){return a>b?a:b;}\n"),
    ("G20", "c", "C++17-removed constructs (`register`, `std::auto_ptr`, `std::ptr_fun`, `std::mem_fun_ref`)",
     r"\bregister\s+[A-Za-z_]|auto_ptr|ptr_fun|mem_fun_ref|bind1st|bind2nd|random_shuffle", ("removed",),
     "dropped `register`, `std::unique_ptr`, lambdas, `std::mem_fn` (qcc in QNX 8 is GCC 12, C++17 by default)",
     "#include <memory>\nstd::auto_ptr<int> p;\nvoid f(){ register int i = 0; (void)i; }\n"),
    ("G21", "c", "Headers that glibc includes transitively (`<unistd.h>`, `<fcntl.h>`, `<netinet/in.h>`, `<sys/types.h>`, `<cstring>`, `<climits>`)",
     r"#\s*include\s*<(unistd\.h|fcntl\.h|netinet/in\.h|sys/types\.h|cstring|climits|cctype|string\.h|limits\.h|stddef\.h|inttypes\.h)>",
     ("added",), "added the include explicitly", None),
    ("G22", "c", "Executable path from `/proc/self/exe`",
     r"/proc/self/exefile|_cmdname\s*\(", ("added",), "read `/proc/self/exefile` (a regular file) or call `_cmdname()`",
     "#include <unistd.h>\nchar b[64];\nint f(void){return readlink(\"/proc/self/exe\",b,64);}\n"),
    ("G23", "c", "Thread id via `syscall(SYS_gettid)` / `pthread_getthreadid_np`",
     r"\bgettid\s*\(|<process\.h>", ("added",), "`gettid()` from `<process.h>`",
     "#include <sys/syscall.h>\n#include <unistd.h>\nlong f(void){return syscall(SYS_gettid);}\n"),
    ("G24", "c", "CPU count / topology from `/proc/cpuinfo`, `sysconf` or `get_nprocs`",
     r"_syspage_ptr|SYSPAGE_ENTRY|sys/syspage\.h|num_cpu", ("added",), "`_syspage_ptr->num_cpu`, `SYSPAGE_ENTRY(cpuinfo)`",
     "#include <unistd.h>\nlong f(void){return sysconf(_SC_NPROCESSORS_ONLN);}\n"),
    ("G25", "c", "`getloadavg()` and load-average displays", r"\bgetloadavg\b|has_loadavg|load_avg", ("added", "removed"),
     "feature flag, shown as unavailable on QNX", "#include <stdlib.h>\ndouble a[3];\nint f(void){return getloadavg(a,3);}\n"),
    ("G26", "c", "BSD/glibc `sig_t` typedef", r"\bsig_t\b", ("added", "removed", "guarded", "cond"), "own typedef / AIX branch",
     "#include <signal.h>\nsig_t h;\n"),
    ("G27", "c", "`CRTSCTS` hardware flow control", r"\bCRTSCTS\b", ("added",), "`#define CRTSCTS 0`",
     "#include <termios.h>\nint x = CRTSCTS;\n"),
    ("G28", "c", "`O_BINARY` taken as a Windows marker", r"\bO_BINARY\b", ("removed", "cond"),
     "`&& !defined(__QNX__)` (QNX defines O_BINARY)", "#include <fcntl.h>\n#if defined(O_BINARY)\nint win;\n#endif\n"),
    ("G29", "c", "Stack unwinding through `ucontext_t.uc_mcontext` register names",
     r"uc_mcontext", ("added", "removed", "guarded"), "QNX register layout or disabled", None),
    # ---- build system
    ("B01", "build", "`CMAKE_SYSTEM_NAME MATCHES \"^(Linux|Darwin|Android...)$\"` allow-lists without QNX",
     r"CMAKE_SYSTEM_NAME\s+(MATCHES|STREQUAL)", ("removed",), "added `QNX` to the list",
     ("CMakeLists.txt", "project(p C)\nif(CMAKE_SYSTEM_NAME MATCHES \"^(Linux|Darwin|Android)$\")\n  add_definitions(-DHAVE_CPUINFO)\nendif()\nadd_executable(p main.c)\n")),
    ("B02", "build", "`-latomic` / `find_library(atomic)` required", r"\batomic\b", ("removed", "added"),
     "made optional (`required: false`) or dropped: QNX has no libatomic",
     ("CMakeLists.txt", "project(p C)\nadd_executable(p main.c)\ntarget_link_libraries(p atomic)\n")),
    ("B03", "build", "POSIX `regcomp()` used, `libregex` not linked", r"\bregex\b", ("added",),
     "`target_link_libraries(... regex)` on QNX",
     ("CMakeLists.txt", "project(p C)\nadd_executable(p main.c)\n", "main.c", "#include <regex.h>\nint main(void){regex_t r; return regcomp(&r,\"a\",0);}\n")),
    ("B04", "build", "`-Werror` builds hitting GCC 12 warnings", r"-Wno-[\w=-]+", ("added",),
     "added `-Wno-maybe-uninitialized`, `-Wno-stringop-overflow`, `-Wno-error=...` for QNX",
     ("CMakeLists.txt", "project(p C)\nset(CMAKE_C_FLAGS \"-Wall -Werror\")\nadd_executable(p main.c)\n")),
    ("B05", "build", "`check_include_file(sys/epoll.h)` / `HAVE_SYS_EPOLL_H` taken as Linux", r"EPOLL", ("removed", "added"),
     "`AND NOT QNX`, or an ionotify / qnx-ports epoll backend",
     ("CMakeLists.txt", "project(p C)\ninclude(CheckIncludeFile)\ncheck_include_file(sys/epoll.h HAVE_SYS_EPOLL_H)\nadd_executable(p main.c)\n")),
    ("B06", "build", "`<filesystem>` needing `stdc++fs` / `c++fs`", r"c\+\+fs|stdc\+\+fs", ("added", "removed"),
     "link `c++fs` on QNX 7.1 only",
     ("CMakeLists.txt", "project(p CXX)\nadd_executable(p main.cpp)\ntarget_link_libraries(p stdc++fs)\n")),
    # ---- QNX-specific code no scanner can predict (reported for context)
    ("Q01", "qnx", "QNX version gates `__QNX__ >= 800` / `_NTO_VERSION`", r"__QNX__\s*[<>=]=?\s*\d|_NTO_VERSION", ("added",), "", None),
    ("Q02", "qnx", "Screen graphics API (`screen_*`, `<screen/screen.h>`)", r"\bscreen_\w+\s*\(|screen/screen\.h", ("added",), "", None),
    ("Q03", "qnx", "Neutrino IPC (`ChannelCreate`, `ConnectAttach`, pulses, `MsgSend`)", r"\b(ChannelCreate\w*|ConnectAttach\w*|ConnectDetach|SIGEV_PULSE_INIT|MsgSend\w*|MsgReceive\w*|_pulse)\b", ("added",), "", None),
    ("Q04", "qnx", "`ionotify()` event backend", r"\bionotify\b|IONOTIFY", ("added",), "", None),
    ("Q05", "qnx", "QNX test skips / expectations (`#ifndef __QNX__` around tests)", r"RETURN_SKIP|GTEST_SKIP|#\s*ifn?def\s+__QNX", ("added",), "", None),
    ("Q06", "qnx", "`EOK`, `slog2`, `confstr(_CS_*)` and other Neutrino libc extras", r"\bEOK\b|slog2\w*|_CS_(RESOLVE|DOMAIN|HOSTNAME)", ("added",), "", None),
    ("Q07", "qnx", "QNX target paths in builds (`QNX_TARGET`, `CPUVARDIR`, `/data/var/etc/ssl`)", r"QNX_TARGET|CPUVARDIR|/data/var/etc", ("added",), "", None),
]


def probe(snippet):
    """Rules qnxport reports on the probe: a C++ snippet (scanned from stdin) or (name, text, ...) files (a project)."""
    if snippet is None:
        return None
    if isinstance(snippet, tuple):
        import tempfile, pathlib
        with tempfile.TemporaryDirectory() as td:
            files = dict(zip(snippet[::2], snippet[1::2]))
            files.setdefault("main.c", "int main(void){return 0;}\n")
            for name, text in files.items():
                (pathlib.Path(td) / name).write_text(text)
            r = subprocess.run([str(QNXPORT), "scan", td, "--format=json"], capture_output=True, text=True)
    else:
        r = subprocess.run([str(QNXPORT), "scan", "--stdin", "--filename=probe.cpp", "--format=json"],
                           input=snippet, capture_output=True, text=True)
    return sorted({f["ruleId"] for f in json.loads(r.stdout)["findings"] if not f.get("inactive")})


def main():
    diffs, sha = all_diffs()
    hits = defaultdict(lambda: defaultdict(list))
    for d in diffs:
        port = port_key(d["source"])
        for f in d["files"]:
            cls = classify(f["file"])
            if cls == "other":
                continue
            new_file = f["old_file"] is None
            for h in f["hunks"]:
                lines = hunk_lines(h, cls)
                plus_qnx = any(t == "+" and (QNX_COND.match(x) or re.search(r"\bQNX\b", x)) for t, _, _, x, _ in lines)
                for cid, group, label, pat, where, repl, snip in C:
                    if (group == "build") != (cls == "build") and group != "qnx":
                        continue
                    if new_file and group != "qnx":  # a file the porters wrote from scratch shows no upstream construct
                        continue
                    for t, pl, nl, x, g in lines:
                        kind = {"-": "removed", "+": "added"}.get(t, "guarded" if g else None)
                        is_cond = t == "-" and plus_qnx and re.match(r"^\s*#\s*(if|elif|ifdef|ifndef)\b", x)
                        ok = (kind in where) or ("cond" in where and is_cond)
                        if cid == "G01" and is_cond and re.search(r"__linux|LINUX", x):
                            ok = False  # counted under G02
                        if cid == "G01" and not is_cond:
                            ok = False
                        if cid == "B01" and not plus_qnx:
                            ok = False
                        if cid == "Q05" and "test" not in f["file"].lower():
                            ok = False
                        if ok and re.search(pat, x):
                            hits[cid][port].append((link(d, f, pl, nl), x.strip()[:140]))
                            break
    out = []
    for cid, group, label, pat, where, repl, snip in C:
        ports = hits[cid]
        out.append({"id": cid, "group": group, "label": label, "ports": len(ports), "port_names": sorted(ports),
                    "replacement": repl, "qnxport_rules_on_probe": probe(snip),
                    "examples": [{"port": p, "url": v[0][0]} for p, v in sorted(ports.items())[:3]]})
    (HERE / "gaps.json").write_text(json.dumps({"build_files_sha": sha, "candidates": out}, indent=1) + "\n")
    for o in sorted(out, key=lambda o: -o["ports"]):
        print(f"{o['id']} {o['ports']:3} {o['qnxport_rules_on_probe']} {o['label'][:80]}")
    render(out, sha, len({port_key(d["source"]) for d in diffs}), len(diffs))


def render(out, sha, nports, ndiffs):
    def cell(t):
        return t.replace("|", "\\|")

    def ex(o):
        return "<br>".join(f"[{e['port']}]({e['url']})" for e in o["examples"][:2])

    def status(o):
        r = o["qnxport_rules_on_probe"]
        return "not checkable" if r is None else ("no finding" if not r else "partly: " + ", ".join(r))

    L = [GAPS_HEAD.format(sha=sha, sha12=sha[:12], nports=nports, ndiffs=ndiffs)]
    groups = [("Linux / other-OS constructs a scanner could have pointed at", ("os", "c")),
              ("Build-system constructs", ("build",))]
    for title, gs in groups:
        rows = sorted([o for o in out if o["group"] in gs and o["ports"] >= 2], key=lambda o: -o["ports"])
        L.append(f"\n## {title}\n")
        L.append("| id | construct | ports | qnxport on a probe | what porters did | examples |")
        L.append("|---|---|--:|---|---|---|")
        for o in rows:
            L.append(f"| {o['id']} | {cell(o['label'])} | {o['ports']} | {status(o)} | {cell(o['replacement'])} | {ex(o)} |")
    single = sorted([o for o in out if o["group"] in ("os", "c", "build") and o["ports"] < 2], key=lambda o: o["id"])
    if single:
        L.append("\nSeen in one port only (not counted above): " + "; ".join(
            f"{cell(o['label'])} ([{o['examples'][0]['port']}]({o['examples'][0]['url']}))" for o in single if o["examples"]) + ".\n")
    L.append("\n## QNX-specific additions (no scanner could predict these)\n")
    L.append("| id | what porters added | ports | examples |")
    L.append("|---|---|--:|---|")
    for o in sorted([o for o in out if o["group"] == "qnx"], key=lambda o: -o["ports"]):
        L.append(f"| {o['id']} | {cell(o['label'])} | {o['ports']} | {ex(o)} |")
    mined = json.loads((HERE / "mined.json").read_text())
    rows = [r for r in mined["constructs"] if not r["known"] and r["linux_side"] >= 2]
    rows.sort(key=lambda r: (-r["linux_side"], -r["ports"]))
    L.append(MINED_HEAD)
    L.append("| construct | ports (any change) | removed | newly QNX-guarded | in an edited `#if` | example |")
    L.append("|---|--:|--:|--:|--:|---|")
    for r in rows[:40]:
        e = r["examples"][0]
        L.append(f"| `{cell(r['key'])}` | {r['ports']} | {r['removed']} | {r['guarded']} | {r['cond']} | [{e['port']}]({e['url']}) |")
    (HERE / "gaps.md").write_text("\n".join(L) + "\n")


GAPS_HEAD = """# What QNX porters changed that qnxport does not flag

Generated by `python3 tools/eval/gaps.py` from {ndiffs} QNX diffs ({nports} independent ports): every `.patch` in
[qnx-ports/build-files@{sha12}](https://github.com/qnx-ports/build-files/tree/{sha}) plus the QNX branches of the
qnx-ports forks listed in `tools/eval/forks.json`, diffed against their upstream release tag. Patch links are pinned
to that build-files commit; fork links are pinned to the QNX branch commit in `forks.json`.

**Ports** counts independent projects (ROS 2 Humble and Jazzy patches for the same package, pytorch patch versions,
and a fork plus a build-files patch for the same project each count once; a Chromium-style tree such as WebRTC counts once).
A port counts for a construct when one of its hunks matches the construct on a changed line, on an unchanged line
that a newly added QNX `#if` now encloses, or (for `#if` allow-lists) on the `-` side of a preprocessor line whose
replacement adds QNX. Files the porters created from scratch are ignored for the first two tables.

**qnxport on a probe** is the result of `qnxport scan --stdin` on a few lines that contain the construct
(the probes are in `tools/eval/gaps.py`): "no finding" means qnxport says nothing about it today.
"""

MINED_HEAD = """
## Unsupervised identifier counts (top 40)

`tools/eval/mine.py` extracts identifiers, macros, headers and flags from every hunk without a curated list.
These are the constructs on the Linux side of a change (removed, newly enclosed by a QNX guard, or named in an
`#if` the porters edited to add QNX) in at least two ports, and not present as a string in qnxport's rule
tables. This list is noisy (project identifiers, test macros); the curated tables above were built by reading
these hunks.
"""


if __name__ == "__main__":
    main()
