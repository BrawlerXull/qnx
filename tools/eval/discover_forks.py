#!/usr/bin/env python3
"""Find qnx-ports forks whose QNX branch can be diffed against an upstream release tag.

Writes tools/eval/forks.json: one entry per fork with the upstream repo, the upstream tag (base),
the QNX branch (head) and both commit SHAs, so later runs are pinned. Needs `gh` (GitHub API).
Run: python3 tools/eval/discover_forks.py      (about 450 GitHub API calls)
"""
import json, re, subprocess, sys
from common import HERE

# Not C/C++ (Rust crates, Python packages, tools), or too large to scan in a reasonable time.
SKIP = {
    "libc-rs", "cc-rs", "filetime", "gitoxide", "nix", "socket2-rs", "tokio", "getrandom-rs", "rustix",
    "rust_libloading", "rust-ctrlc", "rust-errno", "memmap2-rs", "mio", "signal-hook", "ripgrep", "cargo",
    "cap-std", "ring-rs", "maturin", "jiter", "pydantic", "hypothesis", "uv", "aws-lc-rs", "cryptography",
    "gtk-llm-chat", "tera_renderer", "xet-core", "target-lexicon", "platform-info", "scikit-build", "openpi",
    "pandas", "numpy", "mason.nvim", "gyp-next", "abuild", "up-conan-recipes", "bazel", "jdk25u", "node",
    "llvm-project", "rust", "mame", "xla", "mediapipe", "chipStar", "HIPCC", "ROCm-Device-Libs", "icu",
    "opencv", "gtk", "boringssl", "perl-cross", "psutil", "pygame", "piper1-gpl", "gloo", "nss", "busybox",
    "OpenTTD", "RetroArch", "EmulationStation", "ComputeLibrary", "XNNPACK", "gz-msgs", "librealsense",
}
PREFIX = re.compile(r"^(?:[\w.]+/)?(?:qnx[-_](?:release[-_])?|qnx[-_]v)", re.I)


def gh(path, accept=None):
    cmd = ["gh", "api", path] + (["-H", f"Accept: {accept}"] if accept else [])
    r = subprocess.run(cmd, capture_output=True, text=True)
    return json.loads(r.stdout) if r.returncode == 0 else None


def version_of(branch):
    if not re.search(r"qnx", branch, re.I):
        return None
    m = re.search(r"(\d+(?:[._]\d+)+[a-z0-9]*)", branch)
    return m[1] if m else None


def candidates(name, ver):
    vs = [ver, ver.replace("_", ".")]
    out = []
    for v in dict.fromkeys(vs):
        out += [v, "v" + v, "release-" + v, f"{name}-{v}", f"{name.lower()}-{v}", f"{name}_{v.replace('.', '_')}",
                f"{name}-{v.replace('.', '_')}", f"{name.upper()}_{v.replace('.', '_')}", f"R_{v.replace('.', '_')}",
                f"{name}-v{v}", f"{name.lower()}-v{v}", f"lighttpd-{v}", f"curl-{v.replace('.', '_')}"]
    return list(dict.fromkeys(out))


def list_forks():
    """(name, upstream, comma-separated QNX branches) for every fork in the qnx-ports organisation."""
    r = subprocess.run(["gh", "api", "--paginate", "orgs/qnx-ports/repos?per_page=100", "--jq",
                        '.[] | select(.fork) | .name'], capture_output=True, text=True, check=True)
    for name in r.stdout.split():
        if name in SKIP:
            continue
        info = gh(f"repos/qnx-ports/{name}") or {}
        brs = gh(f"repos/qnx-ports/{name}/branches?per_page=100") or []
        qnx = [b["name"] for b in brs if re.search("qnx", b["name"], re.I)]
        if info.get("parent"):
            yield name, info["parent"]["full_name"], ",".join(qnx)


def main(forks_tsv=None):
    res = []
    rows = ([(line.rstrip("\n").split("\t") + ["", ""])[:3] for line in open(forks_tsv)] if forks_tsv else list_forks())
    for name, parent, branches in rows:
        if not branches or name in SKIP:
            continue
        upstream = parent.split()[0]
        brs = [b for b in branches.split(",") if version_of(b) and "old" not in b and "broken" not in b
               and "/" not in b and "mediapipe" not in b and "pr" not in b.split("-")]
        if not brs:
            continue
        # newest version branch
        brs.sort(key=lambda b: [int(x) if x.isdigit() else 0 for x in re.split(r"[._]", version_of(b))], reverse=True)
        found = None
        for br in brs[:2]:
            for tag in candidates(name, version_of(br)):
                c = gh(f"repos/{upstream}/compare/{tag}...qnx-ports:{br}")
                if c and c.get("status") in ("ahead", "diverged") and c.get("ahead_by", 0) <= 80:
                    found = {"name": name, "upstream": upstream, "base": tag, "head": br,
                             "base_sha": c["merge_base_commit"]["sha"], "head_sha": c["commits"][-1]["sha"] if c["commits"] else None,
                             "ahead_by": c["ahead_by"], "files_changed": len(c.get("files", []))}
                    break
            if found:
                break
        print(name, found and (found["base"], found["head"], found["ahead_by"], found["files_changed"]), file=sys.stderr)
        if found and found["head_sha"]:
            res.append(found)
    (HERE / "forks.json").write_text(json.dumps(res, indent=1) + "\n")
    print(f"{len(res)} forks resolved", file=sys.stderr)


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else None)
