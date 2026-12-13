#!/usr/bin/env python3
"""Mine every QNX diff (build-files patches + fork diffs) for the constructs porters changed.

For each diff hunk it records:
  removed  - identifiers/headers/libs/flags on '-' lines that do not survive on '+' lines
  added    - the same on '+' lines that were not on '-' lines
  guarded  - identifiers on lines that a newly added QNX preprocessor conditional now encloses
Counts are per independent port (a project counted once even if several patches/versions touch it).
Whether qnxport already knows a construct is decided by looking for it as a string literal in
native/src/*.cpp (the rule tables), so the result is approximate.

Writes tools/eval/mined.json and tools/eval/precedents.json. Run: python3 tools/eval/mine.py
"""
import json, re
from collections import defaultdict
from common import HERE, REPO, CACHE, build_files, parse_patch, classify, rules
from cases import load_cases

KEYWORDS = set("""auto break case char const continue default do double else enum extern float for goto if inline int long
register restrict return short signed sizeof static struct switch typedef union unsigned void volatile while bool true false
nullptr class public private protected template typename namespace using new delete this virtual override final constexpr
noexcept operator friend explicit mutable static_cast reinterpret_cast const_cast dynamic_cast try catch throw std include
define undef ifdef ifndef endif elif defined pragma error warning NULL size_t ssize_t uint8_t uint16_t uint32_t uint64_t
int8_t int16_t int32_t int64_t uintptr_t intptr_t string vector set if_ endif_ else_ TRUE FALSE char_t self PRIVATE PUBLIC
INTERFACE ON OFF AND OR NOT STATUS FATAL_ERROR WARNING MESSAGE CMAKE_CURRENT_SOURCE_DIR CMAKE_CURRENT_LIST_DIR
PROJECT_SOURCE_DIR PROJECT_NAME message endif else set_target_properties target_link_libraries target_compile_options
target_compile_definitions target_include_directories add_compile_options add_definitions add_executable add_library
option list find_package APPEND REQUIRED COMPONENTS EXISTS TARGET MATCHES STREQUAL VERSION_LESS VERSION_GREATER
CACHE BOOL STRING PATH FILEPATH INTERNAL FORCE the a an to of in is and or not for with on at by be this that it as
from are was we you if_else ifeq ifneq endef""".split())
QNX_COND = re.compile(r"^\s*#\s*(if|ifdef|ifndef|elif)\b.*(__QNX__|__QNXNTO__|QNX)")
PP_IF = re.compile(r"^\s*#\s*(if|ifdef|ifndef)\b")
PP_ELSE = re.compile(r"^\s*#\s*(else|elif)\b")
PP_END = re.compile(r"^\s*#\s*endif\b")
INCLUDE = re.compile(r"^\s*#\s*include\s*[<\"]([^>\"]+)[>\"]")
IDENT = re.compile(r"\b[A-Za-z_][A-Za-z0-9_]{2,}\b")
LIBFLAG = re.compile(r"(?<![\w-])-l([A-Za-z][\w+.-]*)")
CFLAG = re.compile(r"(?<![\w-])(-(?:f|m|W[la],?|W|D|std=|pthread|rdynamic|static|shared|no-)[A-Za-z0-9_=+.,-]*)")
CMAKE_CALL = re.compile(r"\b(find_library|find_package|pkg_check_modules|check_function_exists|check_symbol_exists|check_include_file|cc\.find_library|dependency)\s*\(\s*['\"]?([\w+.-]+)")


def strip_comments(s):
    s = re.sub(r"//.*$", "", s)
    s = re.sub(r"/\*.*?\*/", "", s)
    s = re.sub(r"\"(?:\\.|[^\"\\])*\"", lambda m: m[0] if "/" in m[0] and len(m[0]) < 40 else '""', s)
    return s


def constructs(line, cls):
    """Set of construct keys in one source line."""
    out = set()
    m = INCLUDE.match(line)
    if m:
        out.add("include:" + m[1])
        return out
    code = strip_comments(line)
    if cls == "build":
        for l in LIBFLAG.findall(code):
            out.add("lib:-l" + l)
        for f in CFLAG.findall(code):
            if len(f) > 2:
                out.add("flag:" + f.split("=")[0] if f.startswith("-D") else "flag:" + f)
        for fn, arg in CMAKE_CALL.findall(code):
            out.add(f"build:{fn}({arg})")
        for w in re.findall(r"\b(CMAKE_SYSTEM_NAME|CMAKE_HOST_SYSTEM_NAME|UNIX|APPLE|LINUX|QNX|WIN32|ANDROID|MSVC)\b", code):
            out.add("cmake:" + w)
        return out
    pp = re.match(r"^\s*#", code)
    for m in IDENT.finditer(code):
        w = m[0]
        if w in KEYWORDS:
            continue
        call = re.match(r"\s*\(", code[m.end():]) and not pp
        const = w.isupper() and ("_" in w or len(w) >= 4)
        struct = re.search(r"\b(?:struct|union)\s+$", code[:m.start()])
        if w.startswith("__") or (pp and const):
            out.add("macro:" + w)
        elif call:
            out.add("call:" + w)
        elif const:
            out.add("const:" + w)
        elif struct:
            out.add("struct:" + w)
    return out


def walk_hunk(h, cls):
    """Yield (category, key, patch_line, new_line, line_text) for one hunk."""
    minus = defaultdict(list)
    plus = defaultdict(list)
    guard_depth = 0
    depth_stack = []
    new_line = h["new_start"]
    guarded = defaultdict(list)
    in_comment = False
    for tag, text, pl in h["lines"]:
        nl = new_line if tag != "-" else None
        if tag != "-":
            new_line += 1
        raw = text
        if in_comment:
            if "*/" not in raw:
                continue
            raw = raw.split("*/", 1)[1]
            in_comment = False
        if "/*" in raw and "*/" not in raw.split("/*", 1)[1]:
            raw = raw.split("/*", 1)[0]
            in_comment = True
        if re.match(r"^\s*(\*|//)", raw) or (cls == "build" and re.match(r"^\s*#", raw)):
            continue
        text = raw
        cs = constructs(text, cls)
        if tag == "-":
            for k in cs:
                minus[k].append((pl, nl, text))
        elif tag == "+":
            for k in cs:
                plus[k].append((pl, nl, text))
        if cls == "c" and tag != "-":
            if PP_IF.match(text):
                depth_stack.append(tag == "+" and bool(QNX_COND.match(text)))
                if depth_stack[-1]:
                    guard_depth += 1
                continue
            if PP_END.match(text) and depth_stack:
                if depth_stack.pop():
                    guard_depth -= 1
                continue
            if PP_ELSE.match(text):
                continue
            if guard_depth > 0 and tag == " ":
                for k in cs:
                    guarded[k].append((pl, nl, text))
    # conditions porters edited to add QNX: macros on a '-' #if line whose '+' replacement mentions QNX
    minus_pp = [(pl, t) for tg, t, pl in h["lines"] if tg == "-" and re.match(r"^\s*#\s*(if|elif|ifdef|ifndef)\b", t)]
    plus_qnx = [t for tg, t, pl in h["lines"] if tg == "+" and QNX_COND.match(t)]
    if minus_pp and plus_qnx:
        for pl, t in minus_pp:
            for w in set(re.findall(r"\b[A-Za-z_]\w{2,}\b", t)) - {"if", "ifdef", "ifndef", "elif", "defined"}:
                yield ("cond", "cond:" + w, (pl, None, t))
    for k, v in minus.items():
        if k not in plus:
            yield ("removed", k, v[0])
    for k, v in plus.items():
        if k not in minus:
            yield ("added", k, v[0])
    for k, v in guarded.items():
        if k not in minus and k not in plus:
            yield ("guarded", k, v[0])


def port_key(source):
    """Project identity so the same upstream is counted once (ROS 2 Humble+Jazzy, pytorch versions...)."""
    alias = {"s2n": "s2n-tls", "fastcdr": "fast-cdr", "fastrtps": "fast-dds", "c-utility": "azure-iot-sdk-c",
             "azure-ctest": "azure-iot-sdk-c", "utpm": "azure-iot-sdk-c", "memory": "foonathan_memory"}
    if source.startswith("qnx-ports/"):
        k = source.split("/")[1].split("@")[0].lower()
        return alias.get(k, k)
    return alias.get(_port_key(source), _port_key(source))


def _port_key(source):
    p = source.split("/")
    if p[0] == "conan":  # conan/recipes/<name>/...
        return p[2].lower()
    name = p[-1][:-6].lower()
    if p[1] in ("ros2", "pytorch", "tensorflow", "aws-crt-cpp", "azure-iot-sdk-c", "METIS"):
        return re.sub(r"^qnx-|-strndup-memchr$", "", name)
    if p[1] in ("webrtc", "pdfium"):  # Chromium-style trees: count each tree once (V8 separately)
        return "v8" if "v8" in p else p[1]
    if p[1] == "ros2" or "modules" in p:
        return name
    return p[1].lower()


def known_tokens():
    text = ""
    for f in (REPO / "native/src").glob("*.cpp"):
        text += f.read_text(errors="replace")
    return set(re.findall(r"\"([^\"\n]{2,80})\"", text)) | set(re.findall(r"\b[A-Za-z_][A-Za-z0-9_]{2,}\b", " ".join(re.findall(r"\"([^\"\n]{2,200})\"", text))))


def all_diffs():
    """Every diff: all build-files patches (not only the evaluated ones) + fork diffs."""
    bf, sha = build_files()
    out = []
    for p in sorted(list(bf.glob("ports/**/*.patch")) + list(bf.glob("conan/**/*.patch"))):
        rel = str(p.relative_to(bf))
        out.append({"source": rel, "url": f"https://github.com/qnx-ports/build-files/blob/{sha}/{rel}", "fork": False,
                    "files": parse_patch(p.read_text(errors="replace"))})
    cases, _ = load_cases()
    for c in cases:
        for d in c["diffs"]:
            if d.get("fork"):
                out.append(d)
    return out, sha


def link(d, f, pl, nl):
    if d.get("fork"):
        return f"{d['url']}{f['file']}#L{nl}" if nl else f"{d['url']}{f['file']}"
    return f"{d['url']}#L{pl}"


def main():
    diffs, sha = all_diffs()
    known = known_tokens()
    stats = defaultdict(lambda: {"removed": set(), "added": set(), "guarded": set(), "cond": set(), "examples": [], "with": defaultdict(int)})
    for d in diffs:
        port = port_key(d["source"])
        for f in d["files"]:
            cls = classify(f["file"])
            if cls == "other":
                continue
            for h in f["hunks"]:
                items = list(walk_hunk(h, cls))
                added = {k for cat, k, _ in items if cat == "added"}
                for cat, k, (pl, nl, text) in items:
                    s = stats[k]
                    s[cat].add(port)
                    if cat != "added":
                        for a in added:
                            s["with"][a] += 1
                    if len(s["examples"]) < 6 and port not in {e["port"] for e in s["examples"]}:
                        s["examples"].append({"port": port, "cat": cat, "file": f["file"], "url": link(d, f, pl, nl)})
    rows = []
    for k, s in stats.items():
        ports = s["removed"] | s["added"] | s["guarded"] | s["cond"]
        name = k.split(":", 1)[1]
        bare = name.lstrip("-").split("(")[-1].rstrip(")")
        rows.append({"key": k, "ports": len(ports), "removed": len(s["removed"]), "added": len(s["added"]),
                     "guarded": len(s["guarded"]), "cond": len(s["cond"]),
                     "linux_side": len(s["removed"] | s["guarded"] | s["cond"]), "known": name in known or bare in known,
                     "with": [w for w, _ in sorted(s["with"].items(), key=lambda x: -x[1])[:6]],
                     "examples": s["examples"]})
    rows.sort(key=lambda r: (-r["ports"], r["key"]))
    (HERE / "mined.json").write_text(json.dumps({"build_files_sha": sha, "diffs": len(diffs),
                                                  "ports": len({port_key(d["source"]) for d in diffs}),
                                                  "constructs": [dict(r, examples=r["examples"][:2]) for r in rows if r["ports"] >= 2]},
                                                 separators=(",", ":")) + "\n")
    precedents(diffs)
    print(f"{len(diffs)} diffs, {len(rows)} constructs, {sum(r['ports'] >= 2 for r in rows)} changed by >=2 ports")


# ---------------------------------------------------------------- precedents for existing rules
# Construct patterns per rule, matched on changed lines ('-'/'+') and on lines a new QNX guard encloses.
# Used only when `qnxport scan --stdin` on the hunk itself gives no finding for the rule.
RULE_PATTERNS = {
    "QP001": ("c", r"#\s*include\s*<(linux|asm)/"), "QP002": ("c", r"sys/epoll\.h"), "QP003": ("c", r"\bprctl\b"),
    "QP004": ("c", r"\b(sysinfo|get_nprocs(_conf)?)\s*\("), "QP006": ("c", r"sys/(eventfd|timerfd|signalfd)\.h"),
    "QP007": ("c", r"sys/(statfs|vfs)\.h"), "QP008": ("c", r"sys/sendfile\.h"), "QP009": ("c", r"execinfo\.h|\bbacktrace(_symbols)?\s*\("),
    "QP014": ("c", r"<error\.h>"), "QP015": ("c", r"argp\.h"), "QP017": ("c", r"systemd/"), "QP018": ("c", r"sys/random\.h"),
    "QP019": ("c", r"mntent\.h"), "QP020": ("c", r"\bsyscall\s*\(|\bSYS_\w+|__NR_\w+"), "QP021": ("c", r"\bepoll_\w+\s*\("),
    "QP022": ("c", r"\b(eventfd|timerfd_\w+|signalfd)\s*\("),
    "QP023": ("c", r"\b(sched_[sg]etaffinity|pthread_[sg]etaffinity_np|cpu_set_t|CPU_SET)\b"),
    "QP024": ("c", r"\b(getrandom|getentropy|arc4random\w*)\s*\("), "QP025": ("c", r"\b(malloc_usable_size|mallinfo2?|malloc_trim)\b"),
    "QP026": ("c", r"\b(unshare|setns|clone)\s*\("), "QP028": ("c", r"\bmemfd_create\b"), "QP029": ("c", r"\bfallocate\s*\("),
    "QP030": ("c", r"\bsched_getcpu\b"), "QP031": ("c", r"\bgetauxval\b"), "QP032": ("c", r"\b(splice|vmsplice|copy_file_range)\s*\("),
    "QP034": ("c", r"\bdup3\s*\("), "QP035": ("c", r"\b(preadv|pwritev)\d?\s*\("), "QP037": ("c", r"\breadahead\s*\("),
    "QP045": ("c", r"\bselect\s*\(|sys/select\.h"),
    "QP027": ("c", r"\b(MAP_POPULATE|MAP_NORESERVE|O_DIRECT|O_TMPFILE|O_NOATIME|O_PATH|MSG_MORE|TCP_CORK|SO_BINDTODEVICE|SO_PEERCRED|AF_PACKET|PF_PACKET|MFD_CLOEXEC|MADV_(DONTDUMP|HUGEPAGE|HWPOISON)|F_[SG]ETPIPE_SZ|IP_FREEBIND|IP_TRANSPARENT|CLONE_NEW\w+)\b"),
    "QP043": ("c", r"\bCLOCK_(MONOTONIC_RAW|BOOTTIME|\w+_COARSE)\b"), "QP046": ("c", r"\bUNIX_PATH_MAX\b"),
    "QP047": ("c", r"\bd_type\b|\bDT_(DIR|REG|LNK|UNKNOWN)\b"), "QP048": ("c", r"\bdomainname\b"),
    "QP040": ("c", r"\"/proc/"), "QP041": ("c", r"\"/sys/"), "QP042": ("c", r"/dev/shm"), "QP049": ("any", r"io-pkt|QNX_IOPKT|IOPKT"),
    "QP050": ("c", r"^\s*#\s*(el)?if.*__linux"), "QP051": ("c", r"^\s*#\s*error"), "QP044": ("c", r"sys/socket\.h"),
    "QP060": ("build", r"\bsocket\b"), "QP061": ("build", r"-l(pthread|dl|rt)\b|\b(pthread|dl|rt)\b"),
    "QP062": ("build", r"UNIX\s+AND\s+NOT\s+APPLE"), "QP063": ("any", r"config\.sub\b"), "QP064": ("build", r"(^|\s)-(pthread|rdynamic|march=native|Wl,--as-needed)\b"),
    "QP065": ("any", r"fsnotify|inotify"), "QP070": ("c", r"_SC_PHYS_PAGES"), "QP083": ("any", r"_XOPEN_SOURCE\s*=?\s*\d"),
    "QP084": ("c", r"\bIOV_MAX\b"), "QP085": ("c", r"malloc_stats|net/netbyte\.h"), "QP086": ("c", r"\b(bzero|bcopy|bcmp)\s*\("),
    "QP087": ("c", r"#\s*define\s+(MIN|MAX)\s*\("), "QP088": ("c", r"struct\s+timezone"), "QP089": ("c", r"\bFD_SETSIZE\b"),
    "QP090": ("any", r"_POSIX_C_SOURCE|_XOPEN_SOURCE|_QNX_SOURCE"), "QP091": ("c", r"\bfork\s*\("),
}


# rules whose fix is to add something (a header, a library, a definition): an added line is a precedent
ADD_OK = {"QP044", "QP060", "QP065", "QP087"}


def hunk_lines(h, cls):
    """(tag, patch_line, new_line, text, guarded) for every line of a hunk; '-' lines carry the new-side position."""
    out, nl, depth, stack = [], h["new_start"], 0, []
    for tag, text, pl in h["lines"]:
        if tag != "-" and PP_IF.match(text):
            stack.append(tag == "+" and bool(QNX_COND.match(text)))
            depth += stack[-1]
        elif tag != "-" and PP_END.match(text) and stack:
            depth -= stack.pop()
        out.append((tag, pl, nl, text, depth > 0 and tag == " "))
        if tag != "-":
            nl += 1
    return out


def precedents(diffs):
    """For each rule, up to 3 ports whose QNX diff changed (or newly QNX-guarded) code the rule is about.

    First choice: `qnxport scan --stdin` on the hunk's old side reports the rule on a changed or newly
    guarded line. Otherwise: the rule's construct pattern (RULE_PATTERNS) matches such a line."""
    import subprocess
    from common import QNXPORT
    scan_hits, pat_hits = defaultdict(list), defaultdict(list)
    for d in diffs:
        port = port_key(d["source"])
        for f in d["files"]:
            cls = classify(f["file"])
            if cls == "other":
                continue
            fname = f["file"].split("/")[-1]
            for h in f["hunks"]:
                lines = hunk_lines(h, cls)
                interesting = [x for x in lines if x[0] != " " or x[4]]
                if not interesting:
                    continue
                for rid, (pcls, pat) in RULE_PATTERNS.items():
                    if pcls not in ("any", cls):
                        continue
                    for tag, pl, nl, text, g in interesting:
                        code = re.sub(r"/\*.*?\*/", "", re.sub(r"(^|\s)//.*$", "", text))
                        if re.match(r"^\s*(\*|//|/\*)", text) or (cls == "build" and re.match(r"^\s*#", text)):
                            continue
                        if tag == "+" and rid not in ADD_OK and not re.match(r"^\s*#\s*(ifn?def|if|define|undef)\b", code):
                            continue
                        if tag == "+" and rid in ("QP051", "QP001"):
                            continue
                        m = re.search(pat, code)
                        if m:
                            what = {"-": "changed", "+": "added", " ": "put under a QNX guard"}[tag]
                            pat_hits[rid].append((port, link(d, f, pl, nl), f"{what} `{m[0].strip()}` in {f['file']}"))
                            break
                old = [x for x in lines if x[0] != "+"]
                if not any(x[0] == "-" or x[4] for x in old):
                    continue
                r = subprocess.run([str(QNXPORT), "scan", "--stdin", f"--filename={fname}", "--format=json"],
                                   input="\n".join(x[3] for x in old) + "\n", capture_output=True, text=True)
                try:
                    fs = json.loads(r.stdout)["findings"]
                except Exception:
                    continue
                for fd in fs:
                    # QP044 depends on the whole file's includes, which a lone hunk does not have
                    if fd.get("inactive") or fd["line"] >= len(old) or fd["ruleId"] == "QP044":
                        continue
                    tag, pl, nl, text, g = old[fd["line"]]
                    if tag == " " and not g:
                        continue
                    what = "changed" if tag == "-" else "put under a QNX guard"
                    tok = text[fd.get("col", 0):fd.get("endCol", 0)].strip()[:60]
                    tok = f" `{tok}`" if tok and "`" not in tok else ""
                    scan_hits[fd["ruleId"]].append((port, link(d, f, pl, nl), f"{what}{tok} in {f['file']} (qnxport: {fd['title']})"))
    out = {}
    for rid in [r["id"] for r in rules()]:
        picked, seen = [], set()
        for src, hits in (("qnxport", scan_hits[rid]), ("pattern", pat_hits[rid])):
            for port, url, what in hits:
                if port in seen or len(picked) >= 3:
                    continue
                seen.add(port)
                picked.append({"port": port, "url": url, "what": what, "evidence": src})
        if picked:
            out[rid] = picked
    (HERE / "precedents.json").write_text(json.dumps(out, indent=1) + "\n")


if __name__ == "__main__":
    main()
