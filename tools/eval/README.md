# tools/eval: qnxport against real QNX ports

Measures `qnxport scan` against what QNX engineers changed in [qnx-ports](https://github.com/qnx-ports) and mines
those changes for missing rules. Results and method: [docs/EVAL.md](../../docs/EVAL.md). Python 3 standard library
only, plus `git` and the GitHub CLI (`gh`, authenticated) for the API calls.

Rerun (from the repository root, after building `native/build/qnxport`):

```sh
export QNXPORT_EVAL_CACHE=/tmp/qnxport-eval    # optional; default tools/eval/cache/ (gitignored)
python3 tools/eval/evaluate.py   # download upstream sources, scan, write results.json   (about 2.5 GB extracted)
python3 tools/eval/report.py     # per-port table + aggregate recall, as Markdown
python3 tools/eval/mine.py       # mined.json (identifier counts) + precedents.json
python3 tools/eval/gaps.py       # gaps.json + gaps.md
```

| file | what |
|---|---|
| `forks.json` | pinned input: qnx-ports forks, upstream tag + commit, QNX branch + commit. `discover_forks.py` regenerates it (newer branch tips change the numbers) |
| `patch_ports.json` | hand map of build-files patches to upstream repo + ref (ROS 2 Jazzy is mapped from `scripts/patch.sh` + `*.repos`) |
| `cases.py`, `common.py` | case list, patch parser, tarball download, scanner wrapper |
| `results.json` | per port, per changed file and hunk: qnxport findings and baseline hits (no source text) |
| `gaps.md`, `gaps.json` | constructs porters changed that qnxport does not flag, with pinned links |
| `precedents.json` | for each existing rule, up to 3 links where a port changed that construct |

The build-files commit is the clone's `HEAD`; set `BF_SHA` only if you check out a specific commit in the cache.
