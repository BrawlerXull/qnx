#!/usr/bin/env python3
"""Recall of `qnxport scan` against the files/hunks QNX engineers changed in qnx-ports.

For each case: download the unpatched upstream source at the pinned ref, scan it, and check
whether the files and hunks the QNX diff touches carry an active qnxport finding.
Writes tools/eval/results.json. Run: python3 tools/eval/evaluate.py [name-filter]
"""
import json, re, sys
from collections import defaultdict
from common import HERE, CACHE, classify, fetch_tarball, scan
from cases import load_cases

WINDOW = 3
BASELINE = re.compile(r"^\s*#\s*(?:if|elif|ifdef|ifndef)\b.*__linux__|^\s*#\s*include\s*[<\"]linux/")


def safe(s):
    return re.sub(r"[^A-Za-z0-9._-]+", "_", s)


def evaluate(c):
    src = fetch_tarball(c["repo"], c["ref"], CACHE / "src" / f"{safe(c['repo'])}@{safe(c['ref'])[:40]}")
    root = src / c["subdir"] if c["subdir"] else src
    data = scan(root)
    by_file = defaultdict(list)
    for f in data["findings"]:
        if not f.get("inactive"):
            by_file[f["file"]].append(f)
    res = {"name": c["name"], "kind": c["kind"], "repo": c["repo"], "ref": c.get("tag", c["ref"]),
           "sources": [d["url"] if not d.get("fork") else d["source"] for d in c["diffs"]],
           "files": [], "filesScanned": data["filesScanned"],
           "flaggedFiles": {"ew": len({k for k, v in by_file.items() if any(f["severity"] != "info" for f in v)}),
                            "any": len(by_file)}}
    for d in c["diffs"]:
        for pf in d["files"]:
            path, kind = pf["file"], classify(pf["file"])
            entry = {"file": path, "class": kind, "hunks": len(pf["hunks"])}
            if pf["old_file"] is None:
                entry["status"] = "new"
                res["files"].append(entry)
                continue
            fp = root / pf["old_file"]
            if not fp.is_file():
                entry["status"] = "missing"
                res["files"].append(entry)
                continue
            entry["status"] = "ok"
            fs = by_file.get(pf["old_file"], [])
            entry["flag_ew"] = any(f["severity"] in ("error", "warning") for f in fs)
            entry["flag_any"] = bool(fs)
            entry["rules"] = sorted({f["ruleId"] for f in fs})
            lines = fp.read_text(errors="replace").splitlines()
            base_lines = [i + 1 for i, l in enumerate(lines) if BASELINE.search(l)]
            entry["baseline"] = bool(base_lines)
            hh = []
            for h in pf["hunks"]:
                lo, hi = h["old_start"] - WINDOW, h["old_start"] + max(h["old_len"], 1) - 1 + WINDOW
                near = [f for f in fs if lo <= f["line1"] <= hi]
                hh.append({"old_start": h["old_start"], "ew": any(f["severity"] in ("error", "warning") for f in near), "any": bool(near),
                           "baseline": any(lo <= b <= hi for b in base_lines),
                           "rules": sorted({f["ruleId"] for f in near})})
            entry["hunk_results"] = hh
            res["files"].append(entry)
    return res


def summarize(r, cls="c"):
    fs = [f for f in r["files"] if f["class"] == cls and f["status"] == "ok"]
    hs = [h for f in fs for h in f["hunk_results"]]
    return {"files": len(fs), "f_ew": sum(f["flag_ew"] for f in fs), "f_any": sum(f["flag_any"] for f in fs),
            "f_base": sum(f["baseline"] for f in fs), "hunks": len(hs), "h_ew": sum(h["ew"] for h in hs),
            "h_any": sum(h["any"] for h in hs), "h_base": sum(h["baseline"] for h in hs),
            "new": sum(1 for f in r["files"] if f["class"] == cls and f["status"] == "new"),
            "missing": sum(1 for f in r["files"] if f["class"] == cls and f["status"] == "missing")}


def main():
    flt = sys.argv[1] if len(sys.argv) > 1 else None
    cases, sha = load_cases()
    out = HERE / "results.json"
    prev = {r["name"]: r for r in json.loads(out.read_text())["ports"]} if out.exists() and flt else {}
    results = []
    for c in cases:
        if flt and flt not in c["name"]:
            if c["name"] in prev:
                results.append(prev[c["name"]])
            continue
        try:
            r = evaluate(c)
        except Exception as e:  # network / tarball problems: record and continue
            print(f"!! {c['name']}: {e}", file=sys.stderr)
            continue
        r["c"], r["build"] = summarize(r, "c"), summarize(r, "build")
        print(f"{c['name']:40} {r['c']}", file=sys.stderr)
        results.append(r)
    out.write_text(json.dumps({"build_files_sha": sha, "window": WINDOW, "ports": results}, separators=(",", ":")) + "\n")


if __name__ == "__main__":
    main()
