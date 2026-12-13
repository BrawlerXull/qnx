#!/usr/bin/env python3
"""Print the per-port table and aggregate recall from tools/eval/results.json as Markdown.

Run: python3 tools/eval/report.py > /tmp/table.md   (the numbers in docs/EVAL.md come from this)
"""
import hashlib, json
from collections import Counter
from common import HERE


def pct(a, b):
    return f"{100 * a / b:.0f}%" if b else "–"


def split(name):
    """Fixed dev/test assignment by project name: tune new rules on 'dev' only, report 'test' as held out."""
    return "test" if hashlib.sha1(name.split("/")[-1].lower().encode()).digest()[0] % 2 else "dev"


def main():
    data = json.loads((HERE / "results.json").read_text())
    ports = [p for p in data["ports"] if p["c"]["files"] or p["build"]["files"]]
    # a project evaluated both from a fork and from a build-files patch is counted once (the fork)
    forks = {p["name"].split("/")[-1].lower() for p in ports if p["kind"] == "fork"}
    dropped = [p["name"] for p in ports if p["kind"] == "patch" and p["name"].split("/")[-1].lower() in forks]
    ports = [p for p in ports if not (p["kind"] == "patch" and p["name"] in dropped)]
    rows, tot, btot = [], Counter(), Counter()
    for p in ports:
        c, b = p["c"], p["build"]
        tot.update({k: v for k, v in c.items()})
        btot.update({k: v for k, v in b.items()})
        b_any = sum(1 for f in p["files"] if f["class"] == "build" and f["status"] == "ok" and f["flag_any"])
        btot["f_any_b"] += b_any
        ref = p["ref"][:12] if len(p["ref"]) == 40 else p["ref"]
        rows.append(f"| {p['name']} | {split(p['name'])} | {p['kind']} | `{p['repo']}@{ref}` | {c['files']} | {c['f_ew']} | {c['f_any']} | {c['f_base']} "
                    f"| {c['hunks']} | {c['h_ew']} | {c['h_any']} | {c['h_base']} | {b['files']} | {b_any} |")
    print("| port | split | source | upstream@ref | C files | flagged E/W | flagged any | baseline | C hunks | ±3 E/W | ±3 any | ±3 baseline | build files | build flagged |")
    print("|---|---|---|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|")
    print("\n".join(rows))
    print()
    n_c = sum(1 for p in ports if p["c"]["files"])
    print(f"dropped as duplicates of a fork case: {', '.join(dropped)}")
    print(f"ports with any modified existing file: {len(ports)}; with modified C/C++ files: {n_c}")
    print(f"C/C++ files: {tot['files']}  flagged E/W {tot['f_ew']} ({pct(tot['f_ew'], tot['files'])})  "
          f"any {tot['f_any']} ({pct(tot['f_any'], tot['files'])})  baseline {tot['f_base']} ({pct(tot['f_base'], tot['files'])})")
    print(f"C/C++ hunks: {tot['hunks']}  ±3 E/W {tot['h_ew']} ({pct(tot['h_ew'], tot['hunks'])})  "
          f"any {tot['h_any']} ({pct(tot['h_any'], tot['hunks'])})  baseline {tot['h_base']} ({pct(tot['h_base'], tot['hunks'])})")
    print(f"new C/C++ files added by porters (not scorable): {tot['new']}; patch targets missing in source: {tot['missing']}")
    print(f"build files: {btot['files']}  with any finding {btot['f_any_b']} ({pct(btot['f_any_b'], btot['files'])})")
    # macro-average over ports that touched C files
    per = [p["c"] for p in ports if p["c"]["files"]]
    for k, lab in (("f_ew", "files E/W"), ("f_any", "files any"), ("f_base", "files baseline")):
        print(f"macro-avg {lab}: {pct(sum(c[k] / c['files'] for c in per), len(per))}")
    # union: qnxport-any OR baseline
    fs = [f for p in ports for f in p["files"] if f["class"] == "c" and f["status"] == "ok"]
    print(f"files flagged by qnxport(any) but not baseline: {sum(f['flag_any'] and not f['baseline'] for f in fs)}; "
          f"baseline but not qnxport(any): {sum(f['baseline'] and not f['flag_any'] for f in fs)}")
    hs = [h for f in fs for h in f["hunk_results"]]
    print(f"hunks qnxport(any) not baseline: {sum(h['any'] and not h['baseline'] for h in hs)}; baseline not qnxport(any): "
          f"{sum(h['baseline'] and not h['any'] for h in hs)}")
    rules = Counter(r for h in hs for r in h["rules"])
    print("rules hit within ±3 of a hunk:", ", ".join(f"{r} {n}" for r, n in rules.most_common()))
    ex = [f for p in ports if p["name"] != "SuiteSparse" for f in p["files"] if f["class"] == "c" and f["status"] == "ok"]
    print(f"without SuiteSparse: {len(ex)} files  E/W {sum(f['flag_ew'] for f in ex)} ({pct(sum(f['flag_ew'] for f in ex), len(ex))})  "
          f"any {sum(f['flag_any'] for f in ex)} ({pct(sum(f['flag_any'] for f in ex), len(ex))})  "
          f"baseline {sum(f['baseline'] for f in ex)} ({pct(sum(f['baseline'] for f in ex), len(ex))})")
    exh = [h for f in ex for h in f["hunk_results"]]
    print(f"without SuiteSparse: {len(exh)} hunks  E/W {sum(h['ew'] for h in exh)} ({pct(sum(h['ew'] for h in exh), len(exh))})  "
          f"any {sum(h['any'] for h in exh)} ({pct(sum(h['any'] for h in exh), len(exh))})  "
          f"baseline {sum(h['baseline'] for h in exh)} ({pct(sum(h['baseline'] for h in exh), len(exh))})")
    # port level: did qnxport flag at least one file the porters changed?
    pc = [p for p in ports if p["c"]["files"]]
    print(f"ports (C changes) where >=1 changed file is flagged: E/W {sum(p['c']['f_ew'] > 0 for p in pc)}/{len(pc)}  "
          f"any {sum(p['c']['f_any'] > 0 for p in pc)}/{len(pc)}  baseline {sum(p['c']['f_base'] > 0 for p in pc)}/{len(pc)}")
    # how many of the files qnxport flags did the porters touch (a rough precision proxy; most flagged code may
    # legitimately stay untouched because it is already compiled out on QNX)
    fe = sum(p["flaggedFiles"]["ew"] for p in pc)
    fa = sum(p["flaggedFiles"]["any"] for p in pc)
    print(f"files with an active E/W finding in those ports: {fe}; touched by porters: {tot['f_ew']} ({pct(tot['f_ew'], fe)}); "
          f"any severity: {fa}; touched: {tot['f_any']} ({pct(tot['f_any'], fa)})")
    frules = Counter(r for f in fs for r in f["rules"])
    print("rules on changed C/C++ files:", ", ".join(f"{r} {n}" for r, n in frules.most_common()))
    for part in ("dev", "test"):
        sel = [f for p in ports if split(p["name"]) == part for f in p["files"] if f["class"] == "c" and f["status"] == "ok"]
        np_ = sum(1 for p in ports if split(p["name"]) == part and p["c"]["files"])
        print(f"{part} split ({np_} ports): {len(sel)} files  E/W {pct(sum(f['flag_ew'] for f in sel), len(sel))}  "
              f"any {pct(sum(f['flag_any'] for f in sel), len(sel))}  baseline {pct(sum(f['baseline'] for f in sel), len(sel))}")
    # exclude test files
    nt = [f for f in fs if "test" not in f["file"].lower()]
    print(f"non-test C/C++ files: {len(nt)}  E/W {sum(f['flag_ew'] for f in nt)} ({pct(sum(f['flag_ew'] for f in nt), len(nt))})  "
          f"any {sum(f['flag_any'] for f in nt)} ({pct(sum(f['flag_any'] for f in nt), len(nt))})  "
          f"baseline {sum(f['baseline'] for f in nt)} ({pct(sum(f['baseline'] for f in nt), len(nt))})")
    nth = [h for f in nt for h in f["hunk_results"]]
    print(f"non-test hunks: {len(nth)}  E/W {sum(h['ew'] for h in nth)} ({pct(sum(h['ew'] for h in nth), len(nth))})  "
          f"any {sum(h['any'] for h in nth)} ({pct(sum(h['any'] for h in nth), len(nth))})  "
          f"baseline {sum(h['baseline'] for h in nth)} ({pct(sum(h['baseline'] for h in nth), len(nth))})")


if __name__ == "__main__":
    main()
