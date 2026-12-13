"""Builds the list of evaluation cases: (upstream source at a pinned ref, QNX diff against it).

Two sources:
  * patch  - .patch files in qnx-ports/build-files (hand map in patch_ports.json + ROS 2 Jazzy auto map)
  * fork   - qnx-ports forks: QNX branch diffed against the upstream release tag (forks.json)
"""
import json, re, subprocess
from common import HERE, CACHE, build_files, parse_patch

MAX_AHEAD = 20


def gh_json(path):
    r = subprocess.run(["gh", "api", path], capture_output=True, text=True)
    return json.loads(r.stdout) if r.returncode == 0 else None


def resolve_submodule(parent, ref, path):
    key = CACHE / "submodules.json"
    memo = json.loads(key.read_text()) if key.exists() else {}
    k = f"{parent}@{ref}:{path}"
    if k not in memo:
        d = gh_json(f"repos/{parent}/contents/{path}?ref={ref}")
        if not d or d.get("type") != "submodule":
            memo[k] = None
        else:
            url = d["submodule_git_url"]
            m = re.search(r"github\.com[:/]([^/]+/[^/]+?)(?:\.git)?$", url)
            memo[k] = [m[1], d["sha"]] if m else None
        CACHE.mkdir(parents=True, exist_ok=True)
        key.write_text(json.dumps(memo, indent=1))
    return memo[k]


def parse_repos(path):
    """Minimal parser for vcstool .repos files -> {key: (url, version)}."""
    out, key, cur = {}, None, {}
    for line in open(path):
        m = re.match(r"^  (\S[^:]*):\s*$", line)
        if m:
            key = m[1]
            cur = out.setdefault(key, {})
            continue
        m = re.match(r"^\s{4}(url|version):\s*(\S+)", line)
        if m and key:
            cur[m[1]] = m[2]
    return out


def ros2_cases(bf):
    root = bf / "ports/ros2/ros2-jazzy"
    repos = {}
    for f in ("ros2.repos", "ros2-extra.repos"):
        if (root / f).exists():
            repos.update(parse_repos(root / f))
    cases = {}
    for line in open(root / "scripts/patch.sh"):
        m = re.match(r"\s*qnx_patch \./src/(\S+) (\S+\.patch)", line)
        if not m:
            continue
        path, patch = m[1], m[2]
        parts = path.split("/")
        key, sub = "/".join(parts[:2]), "/".join(parts[2:])
        info = repos.get(key)
        if not info or "github.com" not in info.get("url", ""):
            continue
        repo = re.search(r"github\.com/([^/]+/[^/]+?)(?:\.git)?$", info["url"])[1]
        c = cases.setdefault(path, {"name": "ros2/" + parts[1] + (("/" + sub) if sub else ""), "kind": "patch", "repo": repo,
                                    "ref": info["version"], "subdir": "", "patches": []})
        c["patches"].append(f"ports/ros2/ros2-jazzy/qnx_patches/{patch}")
    return list(cases.values())


def load_cases():
    bf, sha = build_files()
    cases = []
    for p in json.loads((HERE / "patch_ports.json").read_text())["ports"]:
        c = {"kind": "patch", "subdir": "", **p}
        if "submodule" in p:
            r = resolve_submodule(*p["submodule"])
            if not r:
                continue
            c["repo"], c["ref"] = r
        cases.append(c)
    cases += ros2_cases(bf)
    for c in cases:
        c["diffs"] = []
        for rel in c["patches"]:
            text = (bf / rel).read_text(errors="replace")
            files = parse_patch(text)
            for f in files:
                for p in ("file", "old_file"):
                    if f[p] and c.get("strip_extra"):
                        f[p] = f[p].split("/", c["strip_extra"])[-1]
            c["diffs"].append({"source": rel, "url": f"https://github.com/qnx-ports/build-files/blob/{sha}/{rel}", "files": files})
    forks = json.loads((HERE / "forks.json").read_text()) if (HERE / "forks.json").exists() else []
    for f in forks:
        if f["ahead_by"] > MAX_AHEAD:  # long branches mix in unrelated upstream work
            continue
        d = CACHE / "diffs" / f"{f['name']}.diff"
        if not d.exists():
            d.parent.mkdir(parents=True, exist_ok=True)
            r = subprocess.run(["gh", "api", "-H", "Accept: application/vnd.github.diff",
                                f"repos/qnx-ports/{f['name']}/compare/{f['base_sha']}...{f['head_sha']}"],
                               capture_output=True)
            d.write_bytes(r.stdout if r.returncode == 0 else b"")
        files = parse_patch(d.read_text(errors="replace"))
        cases.append({"name": f["name"], "kind": "fork", "repo": f["upstream"], "ref": f["base_sha"], "tag": f["base"],
                      "subdir": "", "head": f["head"], "head_sha": f["head_sha"],
                      "diffs": [{"source": f"qnx-ports/{f['name']}@{f['head']}",
                                 "url": f"https://github.com/qnx-ports/{f['name']}/blob/{f['head_sha']}/",
                                 "fork": True, "files": files}]})
    return cases, sha
