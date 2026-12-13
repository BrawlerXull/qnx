#!/usr/bin/env python3
"""Compile + link every probe with qcc (inside the SDP container) for each target arch.

Usage (on the host):  python3 tools/verify/run.py          → writes docs/VERIFIED.md and tools/verify/results.json
Inside the container this script is re-invoked with --inside.
"""
import json, os, subprocess, sys, tempfile, datetime, pathlib

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
ARCHES = ["aarch64le", "x86_64"]


def inside():
    sys.path.insert(0, str(HERE))
    from probes import PROBES
    libs = {"slog2f()": ["-lslog2"], "backtrace (libbacktrace)": ["-lbacktrace"], "accept4()": ["-lsocket"],
            "getifaddrs()": ["-lsocket"], "sendfile() in <sys/socket.h>": ["-lsocket"],
            "inotify_init1() with -lfsnotify": ["-lfsnotify"], "inotify_init() with -lfsnotify": ["-lfsnotify"]}
    ver = subprocess.run(["bash", "-lc", "qcc -V 2>&1 | head -3"], capture_output=True, text=True).stdout.strip()
    out = []
    with tempfile.TemporaryDirectory() as d:
        for i, (rule, expect, what, code, *rest) in enumerate(PROBES):
            opts = rest[0] if rest else {}
            src = os.path.join(d, f"p{i}.c")
            open(src, "w").write(code)
            res = {}
            for arch in ARCHES:
                variant = opts.get("variant", "gcc_nto{arch}").format(arch=arch)
                cmd = ["qcc", f"-V{variant}", "-std=gnu11", "-Werror=implicit-function-declaration", src, "-o", os.path.join(d, f"p{i}_{arch}")]
                cmd += libs.get(what, []) + opts.get("libs", [])
                r = subprocess.run(cmd, capture_output=True, text=True)
                err = (r.stderr or r.stdout).strip().splitlines()
                res[arch] = {"builds": r.returncode == 0, "why": next((l for l in err if "error" in l.lower()), err[-1] if err else "")[:200]}
            out.append({"rule": rule, "expect": expect, "what": what, "results": res})
    json.dump({"qcc": ver, "probes": out}, sys.stdout, indent=1)


def on_target():
    """Run TARGET_CHECKS on a live QNX target through `qnxport target ssh`, if one is up."""
    sys.path.insert(0, str(HERE))
    from probes import TARGET_CHECKS
    q = str(ROOT / "native/build/qnxport")
    if subprocess.run([q, "target", "status"], capture_output=True).returncode != 0:
        print("(no QNX target running: skipping run-time checks — `qnxport target up` to include them)", file=sys.stderr)
        return None
    script = "uname -a; " + "; ".join(f"if {t}; then echo {i} 1; else echo {i} 0; fi" for i, (_, _, _, t) in enumerate(TARGET_CHECKS))
    lines = subprocess.run([q, "target", "ssh", script], capture_output=True, text=True).stdout.strip().splitlines()
    got = dict(l.split() for l in lines[1:] if len(l.split()) == 2)
    checks = [{"rule": r, "expect": e, "what": w, "present": got.get(str(i)) == "1"} for i, (r, e, w, _) in enumerate(TARGET_CHECKS)]
    checks += run_programs(q)
    return {"uname": lines[0] if lines else "", "checks": checks}


def run_programs(q):
    """Build TARGET_PROGRAMS with qcc for aarch64le, copy them to the target and run them: behaviour, not just declarations."""
    from probes import TARGET_PROGRAMS
    import tempfile, shutil
    d = pathlib.Path(tempfile.mkdtemp(prefix="qnxport-verify-"))
    try:
        for i, (_, _, _, code) in enumerate(TARGET_PROGRAMS):
            (d / f"t{i}.c").write_text(code)
        build = " && ".join(f"qcc -Vgcc_ntoaarch64le -std=gnu11 t{i}.c -o t{i}" for i in range(len(TARGET_PROGRAMS)))
        subprocess.run(["docker", "run", "--rm", "--platform", "linux/amd64", "--hostname", "qnxport-sdp", "--mac-address", "02:42:ac:11:00:42",
                        "-v", "qnx-sdp:/root", "-v", f"{d}:/w", "-w", "/w", "qnxport/sdp:8.0", "bash", "-lc",
                        f"source /root/qnx800/qnxsdp-env.sh >/dev/null && {build}"], check=True, capture_output=True)
        key = pathlib.Path(os.environ.get("QNXPORT_HOME", pathlib.Path.home() / ".qnxport/target")) / "id_ed25519"
        bins = [str(d / f"t{i}") for i in range(len(TARGET_PROGRAMS))]
        subprocess.run(["ssh", "-p", "2222", "-i", str(key), "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null", "-o",
                        "LogLevel=ERROR", "root@localhost", "mkdir -p /tmp/qnxport-verify"], check=True)
        subprocess.run(["scp", "-q", "-P", "2222", "-i", str(key), "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                        "-o", "LogLevel=ERROR", *bins, "root@localhost:/tmp/qnxport-verify/"], check=True)
        script = "; ".join(f"echo {i} $(/tmp/qnxport-verify/t{i})" for i in range(len(TARGET_PROGRAMS))) + "; rm -rf /tmp/qnxport-verify"
        out = subprocess.run([q, "target", "ssh", script], capture_output=True, text=True).stdout.split("\n")
        got = dict(l.split() for l in out if len(l.split()) == 2)
        return [{"rule": r, "expect": e, "what": w + " (program run on QNX)", "present": got.get(str(i)) == "1"}
                for i, (r, e, w, _) in enumerate(TARGET_PROGRAMS)]
    finally:
        shutil.rmtree(d, ignore_errors=True)


def host():
    cmd = ["docker", "run", "--rm", "--platform", "linux/amd64", "--hostname", "qnxport-sdp", "--mac-address", "02:42:ac:11:00:42",
           "-v", "qnx-sdp:/root", "-v", f"{HERE}:/verify:ro", "qnxport/sdp:8.0", "bash", "-lc",
           "source /root/qnx800/qnxsdp-env.sh >/dev/null && python3 /verify/run.py --inside"]
    data = json.loads(subprocess.run(cmd, capture_output=True, text=True, check=True).stdout)
    data["date"] = datetime.date.today().isoformat()
    data["target"] = on_target()
    (HERE / "results.json").write_text(json.dumps(data, indent=1) + "\n")

    rows, bad = [], []
    for p in data["probes"]:
        builds = [p["results"][a]["builds"] for a in ARCHES]
        b = builds[0] if len(set(builds)) == 1 else None
        if p["expect"] == "missing": ok = b is False; verdict = "✅ absent on QNX" if ok else "❌ EXISTS on QNX — rule is wrong"
        elif p["expect"] == "present": ok = b is True; verdict = "✅ available" if ok else "❌ NOT available — advice is wrong"
        else: ok = True; verdict = "ℹ️ exists" if b else "ℹ️ absent"
        if b is None: verdict += " (differs by arch)"
        if not ok: bad.append(p)
        rows.append(f"| {p['rule']} | `{p['what']}` | {verdict} |")
    md = [
        "# Rules verified against QNX SDP 8.0",
        "",
        f"Every claim qnxport makes about QNX was checked by compiling **and linking** a probe program with `qcc` "
        f"for {', '.join(ARCHES)} on {data['date']}. Generated by `tools/verify/run.py` — rerun it any time.",
        "",
        "```", data["qcc"], "```",
        "",
        f"**{len(data['probes']) - len(bad)} / {len(data['probes'])} probes match the rules.**",
        "",
        "| Rule | Probe | Result on QNX 8.0 |", "|---|---|---|", *rows, "",
    ]
    if data.get("target"):
        trows = []
        for c in data["target"]["checks"]:
            ok = (c["expect"] == "missing") != c["present"]
            if not ok: bad.append({"rule": c["rule"], "what": c["what"], "results": {a: {"why": "run-time check on the target"} for a in ARCHES}})
            trows.append(f"| {c['rule']} | `{c['what']}` | {'✅' if ok else '❌'} {'present' if c['present'] else 'absent'} on the target |")
        md += ["## Run-time checks on a QNX 8.0 target", "",
               "Paths and services cannot be checked by compiling. These run on a live target booted with `qnxport target up`:", "",
               "```", data["target"]["uname"], "```", "",
               "| Rule | Check | Result |", "|---|---|---|", *trows, ""]
    (ROOT / "docs").mkdir(exist_ok=True)
    (ROOT / "docs" / "VERIFIED.md").write_text("\n".join(md))
    print("\n".join(rows))
    print(f"\n{len(bad)} mismatches")
    for p in bad:
        print(" ", p["rule"], p["what"], {a: p["results"][a]["why"] for a in ARCHES})


if __name__ == "__main__":
    inside() if "--inside" in sys.argv else host()
