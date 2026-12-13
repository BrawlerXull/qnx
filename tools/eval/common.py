"""Shared helpers for the qnx-ports evaluation (Python 3 stdlib only)."""
import json, os, pathlib, re, subprocess, tarfile, urllib.request

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent.parent
CACHE = pathlib.Path(os.environ.get("QNXPORT_EVAL_CACHE", HERE / "cache")).resolve()
QNXPORT = pathlib.Path(os.environ.get("QNXPORT_BIN", REPO / "native/build/qnxport"))
BF_URL = "https://github.com/qnx-ports/build-files.git"

C_EXT = {".c", ".cc", ".cpp", ".cxx", ".c++", ".h", ".hh", ".hpp", ".hxx", ".inl", ".ipp", ".tcc", ".m", ".mm"}
BUILD_NAMES = {"cmakelists.txt", "makefile", "meson.build", "meson_options.txt", "configure.ac", "configure.in",
               "configure", "build.gn", "build", "build.bazel", "workspace", "setup.py", "jamfile", "jamroot",
               "makefile.am", "makefile.in", "config.sub", "config.guess", "package.xml", "pyproject.toml"}
BUILD_EXT = {".cmake", ".mk", ".gn", ".gni", ".jam", ".bzl", ".am", ".ac", ".m4", ".in", ".bazel"}


def classify(path):
    p = pathlib.PurePosixPath(path.lower())
    if p.suffix in C_EXT:
        return "c"
    if p.name in BUILD_NAMES or p.suffix in BUILD_EXT or p.name.startswith("makefile"):
        return "build"
    return "other"


def sh(*args, cwd=None, check=True):
    return subprocess.run(args, cwd=cwd, check=check, capture_output=True, text=True).stdout


def build_files():
    """Shallow clone of qnx-ports/build-files in the cache; returns (path, sha)."""
    d = CACHE / "build-files"
    if not d.exists():
        CACHE.mkdir(parents=True, exist_ok=True)
        sh("git", "clone", "-q", "--depth", "1", BF_URL, str(d))
    sha = os.environ.get("BF_SHA") or sh("git", "rev-parse", "HEAD", cwd=d).strip()
    return d, sha


def strip_path(p):
    p = p.split("\t")[0].strip()
    if p == "/dev/null":
        return None
    if p.startswith(("a/", "b/")):
        return p[2:]
    return p


def parse_patch(text):
    """Unified diff -> list of {file, old_file, hunks:[{old_start, old_len, new_start, new_len, lines:[(tag, text, patch_line)]}]}.

    patch_line is the 1-based line number inside the .patch file (for linking)."""
    files, cur, hunk = [], None, None
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        ln = lines[i]
        if ln.startswith("--- ") and i + 1 < len(lines) and lines[i + 1].startswith("+++ "):
            old, new = strip_path(ln[4:]), strip_path(lines[i + 1][4:])
            cur = {"file": new or old, "old_file": old, "hunks": []}
            files.append(cur)
            hunk = None
            i += 2
            continue
        m = re.match(r"@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@", ln)
        if m and cur is not None:
            hunk = {"old_start": int(m[1]), "old_len": int(m[2] or 1), "new_start": int(m[3]),
                    "new_len": int(m[4] or 1), "patch_line": i + 1, "lines": []}
            cur["hunks"].append(hunk)
        elif hunk is not None and ln[:1] in ("+", "-", " ") and not ln.startswith(("+++ ", "--- ")):
            hunk["lines"].append((ln[0], ln[1:], i + 1))
        elif ln.startswith("diff ") or ln.startswith("Index: "):
            hunk = None
        i += 1
    return files


def fetch_tarball(owner_repo, ref, dest):
    """Download and extract github codeload tarball into dest (top dir stripped). Returns dest."""
    dest = pathlib.Path(dest)
    if (dest / ".ok").exists():
        return dest
    dest.mkdir(parents=True, exist_ok=True)
    url = f"https://codeload.github.com/{owner_repo}/tar.gz/{ref}"
    tgz = dest.with_suffix(".tar.gz")
    with urllib.request.urlopen(url, timeout=600) as r, open(tgz, "wb") as f:
        while chunk := r.read(1 << 20):
            f.write(chunk)
    with tarfile.open(tgz) as t:
        for m in t.getmembers():
            parts = m.name.split("/", 1)
            if len(parts) < 2 or not parts[1] or m.issym() or m.islnk() or m.isdev():
                continue
            if ".." in pathlib.PurePosixPath(parts[1]).parts:
                continue
            m.name = parts[1]
            t.extract(m, dest)
    tgz.unlink()
    (dest / ".ok").write_text(url)
    return dest


def scan(src):
    """Run qnxport scan; returns findings list (line converted to 1-based)."""
    out = subprocess.run([str(QNXPORT), "scan", str(src), "--format=json"], capture_output=True, text=True).stdout
    data = json.loads(out)
    for f in data["findings"]:
        f["line1"] = f["line"] + 1
    return data


def rules():
    return json.loads(sh(str(QNXPORT), "rules", "--json"))
