# Evaluation against real QNX ports

This page measures `qnxport scan` (version 0.2.0) against changes QNX engineers made when porting open-source
projects in [qnx-ports](https://github.com/qnx-ports). The scripts are in [`tools/eval/`](../tools/eval/README.md);
every number below comes from `tools/eval/report.py` and can be regenerated.

## Data

* **build-files patches.** All 216 `.patch` files in
  [qnx-ports/build-files@445c4026dfc3](https://github.com/qnx-ports/build-files/tree/445c4026dfc3abe0b2314355bb974073829e0484)
  (187 under `ports/`, 29 under `conan/`). For the evaluation, 52 of them were mapped to an upstream repository
  and ref: ROS 2 Jazzy packages from `ports/ros2/ros2-jazzy/scripts/patch.sh` and `ros2.repos`, the pytorch
  submodules at pytorch `v2.3.1`, the aws-crt-cpp and azure-iot-sdk-c submodules at the commits the qnx-ports forks
  pin, and a hand map for the rest (`tools/eval/patch_ports.json`). WebRTC, PDFium/V8 and TensorFlow patches were
  not evaluated (Chromium-style trees, version pinning not recorded in the port); they are used for gap mining.
* **qnx-ports forks.** Of the 228 forks in the organisation, 87 have a QNX branch whose version resolves to an
  upstream release tag (`tools/eval/discover_forks.py`; Rust crates, Python packages and very large trees such as
  LLVM, OpenCV and ICU were skipped). The diff is the QNX branch against the tag's merge base, pinned by commit in
  `tools/eval/forks.json`. 84 forks are used; 3 (gflags, up-cpp, dnsmasq) are more than 20 commits ahead of the tag
  and were dropped because the branch mixes in unrelated upstream work.

A project that appears both as a fork and as a build-files patch (aws-c-io, aws-c-common, s2n-tls, Fast-CDR, the
pytorch copies of benchmark and googletest) is counted once, from the fork. That leaves **126 ports** whose QNX
diff modifies at least one existing file, **72** of which modify C/C++ sources or headers (474 files, 980 hunks).
47 C/C++ files that the porters created from scratch (for example `src/unix/qnx.c`) cannot be predicted by a
scanner and are not scored.

## Method

For each port, the unpatched upstream source at the pinned ref is downloaded (GitHub codeload tarball) and
scanned with `qnxport scan --format=json`. Only active findings count (`inactive: false`).

* **File recall:** of the C/C++ files the QNX diff modifies, the share with at least one finding of severity
  error or warning (E/W), and with a finding of any severity (any, which adds `info`).
* **Hunk recall:** of the diff hunks in those files, the share with a finding within ±3 lines of the hunk's
  old-side range.
* **Baseline:** a grep for `__linux__` on `#if/#ifdef/#ifndef/#elif` lines plus `#include <linux/...>`, scored
  the same way.
* Build files (CMakeLists.txt, `*.cmake`, Makefiles, meson.build, GN, …) are reported separately.

## Results

| | qnxport E/W | qnxport any | baseline grep |
|---|--:|--:|--:|
| C/C++ files modified by porters (474) | 59 (12%) | 123 (26%) | 68 (14%) |
| same, without SuiteSparse (309) | 59 (19%) | 122 (39%) | 67 (22%) |
| same, non-test files only (367) | 58 (16%) | 115 (31%) | 62 (17%) |
| per-port average of file recall (72 ports) | 17% | 38% | 22% |
| ports where at least one modified file is flagged (72) | 27 | 47 | 34 |
| hunks with a finding within ±3 lines (980) | 21 (2%) | 42 (4%) | 44 (4%) |
| hunks, without SuiteSparse (660) | 21 (3%) | 41 (6%) | 43 (7%) |
| build files modified by porters (239) | | 25 (10%) | |

The table above is qnxport **before** this evaluation (rules as of 0.3.1). The evaluation's gap list then became nine rules
(released in 0.3.2), each checked with qcc first (QP005 `<pty.h>`→`<unix.h>`, QP010 `<elf.h>`/`<link.h>`→`<sys/…>`, QP052 `<endian.h>`/`<byteswap.h>`,
QP053 Unix `#if` lists without QNX, QP054 `struct timeval`/`fd_set` without `<sys/time.h>`, QP068 CMake system-name lists,
QP069 `regcomp` without libregex, QP071 `SA_RESTART`, `min`/`max` C functions under QP085, plus `SOL_TCP`/`IP_PKTINFO`
under QP027). Rerun with those rules:

| | before E/W | after E/W | before any | after any | baseline |
|---|--:|--:|--:|--:|--:|
| C/C++ files modified by porters (474) | 59 (12%) | 69 (15%) | 123 (26%) | 151 (32%) | 68 (14%) |
| same, without SuiteSparse (309) | 59 (19%) | 69 (22%) | 122 (39%) | 150 (49%) | 67 (22%) |
| per-port average of file recall (72 ports) | 17% | 23% | 38% | 47% | 22% |
| ports where at least one modified file is flagged (72) | 27 | 32 | 47 | 53 | 34 |
| hunks with a finding within ±3 lines (980) | 21 (2%) | 29 (3%) | 42 (4%) | 68 (7%) | 44 (4%) |
| hunks, without SuiteSparse (660) | 21 (3%) | 29 (4%) | 41 (6%) | 67 (10%) | 43 (7%) |

After: qnxport flags 88 modified files the baseline misses and the baseline 5 that qnxport misses; at hunk level 37 only qnxport, 13 only the baseline. Dev split (32 ports) 22% any, test split (40 ports) 47% any.
Build files modified by porters (239) with a finding: 28 (12%), against 25 before. Two files that had matched QP061 earlier only mention `-lpthread` in comments; the rule now skips comments.

**These "after" numbers are not a blind test.** The new rules were chosen from constructs that porters changed in
this same data (both the dev and the test half), so they measure how much of the mined gap the rules now cover,
not how well qnxport generalises. The blind figure is the "before" table. Same corpus, unchanged false-positive
check: the error/warning counts on curl, libuv and nginx did not change, and the new rules' hits on systemd are
true QNX failures (`<elf.h>`, `<endian.h>`, `SA_RESTART`).

* qnxport flags 62 modified files the baseline misses; the baseline flags 7 that qnxport misses. At hunk level
  the two are even (18 hunks only qnxport, 20 only the baseline).
* Rules found on modified files: QP050 54, QP087 28, QP045 14, QP044 14, QP051 10, QP027 7, QP090 5, QP040 5,
  then 18 rules with 1–2 files each. Rules within ±3 lines of a hunk: QP050 20, QP044 5, QP027 4, QP051 4,
  QP047 3, QP020 2, QP040 2, QP009 2, and 1 each for QP083, QP090, QP043, QP024, QP018.
* SuiteSparse is one port but 165 of the 474 files: its QNX branch adds `#undef _INT32` / `#undef _UINT32` to
  every file because QNX headers define those names. qnxport does not know that clash (see gap G19), so the
  pooled numbers are shown with and without it.
* Precision was not measured. As a rough indication only: in the 72 ports, 565 files carry an active E/W finding
  and the porters modified 59 of them (10%). Many of the others are Linux-only files the QNX build never compiles,
  so this is not a false-positive rate.

**Reading the hunk numbers.** Hunk recall is low for qnxport and for the baseline. Most hunks are additions no
scanner can anticipate (QNX test expectations, `__QNX__ >= 800` version gates, Screen/syspage/ionotify code, QNX
certificate paths; see the third table in [gaps.md](../tools/eval/gaps.md)). Some rules also report at a
different place than the fix: QP087 reports the first `MIN()`/`MAX()` use while the s2n-tls porters added the
`#define` at the top of each file (27 of 31 s2n-tls files are flagged, 0 hunks), and QP050 reports only the first
Linux-only `#if` per file.

### Dev/test split

The rule set was written before this data was examined, but not blind to it: the authors knew qnx-ports
existed, `native/src/ports_index.hpp` lists the build-files ports, and the QP002 text cites the qnx-ports epoll
library. None of these diffs were used to write or tune rules. Rules added from [gaps.md](../tools/eval/gaps.md)
will be tuned on this data, so later runs on the same ports are no longer a held-out test. `report.py` assigns
each project to `dev` or `test` by a hash of its name (column *split*); tune on `dev` only and quote `test`.
Today: dev 32 ports, 287 files (E/W 7%, any 17%, baseline 10%; includes SuiteSparse); test 40 ports, 187 files
(E/W 21%, any 40%, baseline 21%).

## Per-port results

C files / hunks: modified existing C/C++ files and their hunks. Flagged: files with an active finding (E/W, or any
severity). ±3: hunks with a finding within three lines. Baseline: the `__linux__`/`<linux/…>` grep. Build:
modified build files and how many carry any finding. Patch refs are tags or commits; fork refs are the upstream
tag the QNX branch was diffed against.

| port | split | source | upstream@ref | C files | flagged E/W | flagged any | baseline | C hunks | ±3 E/W | ±3 any | ±3 baseline | build files | build flagged |
|---|---|---|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| picocom | test | patch | `npat-efault/picocom@3.1` | 2 | 0 | 2 | 1 | 2 | 0 | 0 | 1 | 0 | 0 |
| boost-asio | test | patch | `boostorg/asio@boost-1.82.0` | 1 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 0 | 0 |
| boost-interprocess | dev | patch | `boostorg/interprocess@boost-1.78.0` | 1 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 0 | 0 |
| GKlib | dev | patch | `KarypisLab/GKlib@8bd6bad750b2` | 1 | 1 | 1 | 0 | 1 | 1 | 1 | 0 | 2 | 0 |
| pytorch/cpuinfo | test | patch | `pytorch/cpuinfo@d6860c477c99` | 3 | 0 | 3 | 3 | 22 | 0 | 1 | 1 | 1 | 0 |
| pytorch/kineto | dev | patch | `pytorch/kineto@3f30237e868c` | 1 | 1 | 1 | 1 | 2 | 2 | 2 | 0 | 0 | 0 |
| pytorch/QNNPACK | test | patch | `pytorch/QNNPACK@7d2a4e9931a8` | 1 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 1 | 0 |
| azure-c-utility | dev | patch | `Azure/azure-c-shared-utility@51d6f3f72468` | 1 | 1 | 1 | 0 | 5 | 0 | 0 | 0 | 4 | 0 |
| azure-ctest | test | patch | `Azure/azure-ctest@4aa84c45236e` | 1 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 0 | 0 |
| ros2/cyclonedds | test | patch | `eclipse-cyclonedds/cyclonedds@0.10.5` | 1 | 0 | 1 | 1 | 1 | 0 | 0 | 0 | 3 | 0 |
| ros2/rosbag2 | test | patch | `ros2/rosbag2@0.26.6` | 3 | 0 | 0 | 0 | 6 | 0 | 0 | 0 | 2 | 0 |
| ros2/rcutils | test | patch | `ros2/rcutils@6.7.2` | 2 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 0 | 0 |
| tinyxml2 | dev | fork | `leethomason/tinyxml2@10.0.0` | 2 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 0 | 0 |
| benchmark | dev | fork | `google/benchmark@v1.8.3` | 2 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 3 | 1 |
| abseil-cpp | test | fork | `abseil/abseil-cpp@20250814.1` | 4 | 0 | 3 | 3 | 5 | 0 | 1 | 1 | 2 | 1 |
| googletest | test | fork | `google/googletest@v1.14.0` | 2 | 0 | 1 | 0 | 3 | 0 | 0 | 0 | 0 | 0 |
| vsomeip | test | fork | `COVESA/vsomeip@3.5.5` | 13 | 4 | 7 | 6 | 36 | 4 | 5 | 8 | 11 | 0 |
| Fast-CDR | test | fork | `eProsima/Fast-CDR@2.2.3` | 2 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 5 | 0 |
| c-ares | test | fork | `c-ares/c-ares@v1.34` | 9 | 0 | 0 | 0 | 16 | 0 | 0 | 0 | 4 | 0 |
| gtsam | test | fork | `borglab/gtsam@4.1.1` | 8 | 0 | 0 | 0 | 15 | 0 | 0 | 0 | 29 | 0 |
| glog | dev | fork | `google/glog@v0.6.0` | 8 | 1 | 3 | 1 | 24 | 1 | 1 | 0 | 3 | 0 |
| SuiteSparse | dev | fork | `DrTimothyAldenDavis/SuiteSparse@v7.11.0` | 165 | 0 | 1 | 1 | 320 | 0 | 1 | 1 | 3 | 0 |
| OpenBLAS | test | fork | `OpenMathLib/OpenBLAS@v0.3.28` | 4 | 0 | 0 | 1 | 12 | 0 | 0 | 0 | 5 | 1 |
| dlt-daemon | dev | fork | `COVESA/dlt-daemon@v3.0.0` | 3 | 0 | 0 | 0 | 3 | 0 | 0 | 0 | 2 | 0 |
| nghttp2 | dev | fork | `nghttp2/nghttp2@v1.64.0` | 1 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 1 | 0 |
| graphene | test | fork | `ebassi/graphene@1.10.8` | 2 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 1 | 0 |
| Catch2 | test | fork | `catchorg/Catch2@v3.6.0` | 4 | 0 | 1 | 1 | 4 | 0 | 1 | 1 | 2 | 0 |
| SDL | dev | fork | `libsdl-org/SDL@release-3.4.18` | 12 | 1 | 1 | 1 | 37 | 1 | 1 | 0 | 1 | 1 |
| pistache | dev | fork | `pistacheio/pistache@v0.4.26` | 11 | 3 | 9 | 7 | 19 | 2 | 8 | 7 | 2 | 1 |
| libuv | test | fork | `libuv/libuv@v1.51.0` | 15 | 0 | 6 | 7 | 38 | 0 | 0 | 1 | 1 | 0 |
| restbed | test | fork | `Corvusoft/restbed@4.8` | 1 | 0 | 1 | 0 | 1 | 0 | 1 | 0 | 5 | 1 |
| zenoh-pico | test | fork | `eclipse-zenoh/zenoh-pico@1.5.0` | 3 | 0 | 1 | 0 | 9 | 0 | 0 | 0 | 1 | 0 |
| libxml2 | dev | fork | `GNOME/libxml2@v2.14.4` | 2 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 0 | 0 |
| lldpd | dev | fork | `lldpd/lldpd@1.0.22` | 7 | 2 | 2 | 0 | 28 | 1 | 1 | 0 | 3 | 0 |
| gnutls | dev | fork | `gnutls/gnutls@3.6.15` | 1 | 0 | 0 | 0 | 4 | 0 | 0 | 0 | 0 | 0 |
| g3log | test | fork | `KjellKod/g3log@2.6` | 2 | 1 | 1 | 0 | 4 | 1 | 1 | 0 | 3 | 2 |
| s2n-tls | test | fork | `aws/s2n-tls@v1.5.25` | 31 | 27 | 27 | 0 | 32 | 0 | 0 | 0 | 1 | 1 |
| aws-c-io | test | fork | `awslabs/aws-c-io@v0.26.1` | 4 | 1 | 1 | 1 | 11 | 0 | 0 | 0 | 1 | 0 |
| open-amp | test | fork | `OpenAMP/open-amp@v2025.04.0` | 3 | 0 | 0 | 0 | 3 | 0 | 0 | 0 | 0 | 0 |
| unbound | dev | fork | `NLnetLabs/unbound@release-1.24.1` | 10 | 1 | 1 | 1 | 20 | 1 | 1 | 2 | 0 | 0 |
| AMQP-CPP | test | fork | `CopernicaMarketingSoftware/AMQP-CPP@v4.3.27` | 1 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 1 | 1 |
| rtl-sdr | test | fork | `osmocom/rtl-sdr@v2.0.2` | 1 | 0 | 1 | 1 | 1 | 0 | 0 | 0 | 2 | 1 |
| mimalloc | dev | fork | `microsoft/mimalloc@v3.1.5` | 2 | 1 | 1 | 1 | 2 | 0 | 0 | 0 | 0 | 0 |
| sdl2-compat | test | fork | `libsdl-org/sdl2-compat@release-2.32.60` | 3 | 1 | 1 | 1 | 6 | 0 | 1 | 1 | 1 | 1 |
| apk-tools | dev | fork | `alpinelinux/apk-tools@v3.0.0` | 6 | 1 | 3 | 1 | 11 | 1 | 1 | 0 | 0 | 0 |
| libssh2 | dev | fork | `libssh2/libssh2@libssh2-1.11.1` | 7 | 0 | 6 | 0 | 7 | 0 | 0 | 0 | 1 | 0 |
| neovim | test | fork | `neovim/neovim@v0.11.4` | 1 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 2 | 1 |
| libusb | dev | fork | `libusb/libusb@v1.0.23` | 4 | 0 | 0 | 0 | 4 | 0 | 0 | 0 | 3 | 0 |
| xtl | test | fork | `xtensor-stack/xtl@0.7.7` | 1 | 0 | 1 | 1 | 2 | 0 | 1 | 1 | 0 | 0 |
| mosh | test | fork | `mobile-shell/mosh@mosh-1.4.0` | 4 | 0 | 0 | 0 | 4 | 0 | 0 | 0 | 0 | 0 |
| btop | dev | fork | `aristocratos/btop@v1.4.6` | 9 | 0 | 3 | 3 | 12 | 0 | 0 | 0 | 2 | 2 |
| MPItrampoline | dev | fork | `eschnett/MPItrampoline@v5.3.1` | 1 | 1 | 1 | 1 | 1 | 0 | 0 | 1 | 0 | 0 |
| sscep | test | fork | `certnanny/sscep@v0.10.0` | 2 | 0 | 1 | 0 | 2 | 0 | 0 | 0 | 1 | 0 |
| ggml | test | fork | `ggml-org/ggml@v0.14.0` | 5 | 0 | 2 | 2 | 35 | 0 | 1 | 1 | 4 | 1 |
| strongswan | test | fork | `strongswan/strongswan@6.1.0` | 7 | 1 | 3 | 2 | 21 | 0 | 1 | 3 | 7 | 1 |
| openrc | test | fork | `OpenRC/openrc@0.63.1` | 6 | 1 | 3 | 3 | 11 | 0 | 3 | 3 | 4 | 0 |
| c-blosc | dev | fork | `Blosc/c-blosc@v1.21.6` | 1 | 1 | 1 | 0 | 1 | 0 | 0 | 0 | 0 | 0 |
| sudo | test | fork | `sudo-project/sudo@v1.9.17p2` | 13 | 0 | 3 | 3 | 17 | 0 | 0 | 1 | 2 | 0 |
| libwebsockets | dev | fork | `warmcat/libwebsockets@v4.5.8` | 3 | 1 | 2 | 2 | 5 | 0 | 0 | 1 | 1 | 0 |
| libffi | dev | fork | `libffi/libffi@v3.8.0` | 2 | 1 | 2 | 2 | 10 | 0 | 1 | 8 | 1 | 0 |
| labwc | dev | fork | `labwc/labwc@0.20.2` | 4 | 0 | 2 | 0 | 13 | 0 | 0 | 0 | 1 | 0 |
| iperf3 | dev | fork | `esnet/iperf@3.7` | 3 | 0 | 1 | 0 | 4 | 0 | 0 | 0 | 0 | 0 |
| ode | dev | fork | `odedevs/ode@0.16.2` | 1 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 1 | 0 |
| gdal | test | fork | `OSGeo/gdal@v3.5.3` | 6 | 1 | 1 | 1 | 8 | 3 | 3 | 0 | 1 | 0 |
| OpenSceneGraph | test | fork | `openscenegraph/OpenSceneGraph@OpenSceneGraph-3.6.5` | 7 | 1 | 1 | 1 | 24 | 1 | 1 | 0 | 1 | 0 |
| dart | test | fork | `dartsim/dart@v6.20.2` | 5 | 1 | 1 | 1 | 15 | 1 | 1 | 0 | 2 | 0 |
| dhcpcd | dev | fork | `NetworkConfiguration/dhcpcd@v10.2.4` | 8 | 1 | 4 | 3 | 16 | 0 | 1 | 1 | 1 | 0 |
| VulkanSceneGraph | test | fork | `vsg-dev/VulkanSceneGraph@v1.1.16` | 1 | 1 | 1 | 0 | 1 | 0 | 0 | 0 | 2 | 0 |
| vsgExamples | dev | fork | `vsg-dev/vsgExamples@v1.1.15` | 2 | 1 | 2 | 1 | 2 | 1 | 1 | 0 | 0 | 0 |
| libarchive | dev | fork | `libarchive/libarchive@v3.8.11` | 4 | 0 | 1 | 2 | 26 | 0 | 0 | 0 | 0 | 0 |
| patchelf | test | fork | `NixOS/patchelf@0.19.3` | 3 | 0 | 0 | 0 | 5 | 0 | 0 | 0 | 2 | 0 |
| libadwaita | dev | fork | `GNOME/libadwaita@1.5.8` | 2 | 0 | 0 | 0 | 10 | 0 | 0 | 0 | 2 | 0 |

Ports whose QNX diff modifies only build or other files (no C/C++): foonathan-memory, boost-build, glib,
pytorch/XNNPACK, pytorch/foxi, pytorch/fbgemm, azure-utpm, 26 ROS 2 Jazzy packages, lighttpd1.4, mosquitto, cJSON,
clapack, METIS, aws-crt-cpp, jansson, rapidjson, fribidi, libmetal, zenoh-cpp, check, aws-c-common, onnx, SDL_ttf,
flatbuffers, skalibs, htop, libyaml, osg2vsg. Their numbers are in `tools/eval/results.json`.

## Gaps and precedents

* [tools/eval/gaps.md](../tools/eval/gaps.md): constructs porters changed in at least two ports, with what they
  did and pinned example links, split into constructs a scanner could have pointed at, build-system constructs,
  and QNX-specific additions. The most common unflagged ones: platform allow-lists that name BSD/macOS/Solaris/AIX
  but not QNX (24 ports), headers that glibc includes transitively (16), `struct timeval` without `<sys/time.h>`
  (7), CMake `CMAKE_SYSTEM_NAME MATCHES "^(Linux|Darwin|…)$"` lists (7), `-Werror` builds hitting GCC 12 warnings
  (9), directories opened without `O_DIRECTORY` (6), `<pty.h>`/`<util.h>` instead of `<unix.h>` (6).
* [tools/eval/precedents.json](../tools/eval/precedents.json): for 20 existing rules, up to three links to a hunk
  where a port changed the construct the rule is about. `evidence: "qnxport"` means `qnxport scan --stdin` on the
  hunk reports the rule on a changed or newly QNX-guarded line; `"pattern"` means a construct pattern matched.

## Where qnxport's advice and the porters differ

* **QP061 (`-lpthread`/`-ldl`/`-lrt`).** The suggestion was "prefer `find_package(Threads)` + `Threads::Threads`",
  and two ports did the opposite: benchmark wrapped `target_link_libraries(benchmark PRIVATE Threads::Threads)`
  in `if(NOT QNX)`, and Fast-DDS patched its `FindThreads.cmake` so that `-pthread` is not used on QNX (the port
  notes that qcc has no `-pthread` option). Checking with SDP 8.0 settled it, and the rule changed:
  `qcc -pthread` and `q++ -pthread` build (with "ignoring '-pthread' as it is unnecessary for qnx"), and
  `Threads::Threads` and `${CMAKE_DL_LIBS}` resolve to nothing and build. But `-lpthread`, `-ldl`, `-lrt` and
  `-lutil` fail with "cannot find -l…" on both architectures, as `target_link_libraries(t pthread)` does. QP061 was
  info ("unnecessary"); it is now an error that also covers `-lutil`. It is downgraded inside `if(APPLE)`,
  `ifeq ($(uname_S),Linux)`, automake `if LINUX`, Make targets named after an OS and `if(NOT QNX)` branches, and in
  configure scripts. On the corpus that leaves 5 errors, all real link failures, among them redis's
  "all other OSes (notably Linux)" branch, which is the branch QNX takes and which broke the Valkey port.
* **QP050 is silent where porters edited `__linux__` conditions.** QP050 fires only when the file never mentions
  `__QNX__`, and only once per file. In 12 ports the porters added `|| defined(__QNX__)` to an existing Linux
  condition, often in files that already had a QNX branch elsewhere; and in 24 ports they edited conditions that
  name BSD, macOS, Solaris, AIX or Cygwin but not Linux, which QP050 never looks at. Porters mostly joined QNX to
  an existing BSD or Linux branch rather than writing the separate `#elif defined(__QNX__)` branch QP050 suggests.
* **QP002 (epoll).** aws-c-io kept its epoll backend through the qnx-ports epoll library, as the rule text
  suggests, and added a fallback `#define EPOLLET`, so code that uses edge-triggered mode needs more than the
  library.
* **QP024 (getrandom/arc4random).** The suggestion is to read `/dev/urandom`. unbound's QNX branch does that
  (and exits if it fails); zenoh-pico's QNX branch uses `random()` instead, which is not a cryptographic source.
* Agreements: QP040 recommends `/proc/self/exefile` or `_cmdname()`, which is what ggml, xtl, SDL, PDFium and
  WebRTC used; QP020 recommends `gettid()` from `<process.h>`, which kineto, glog and SDL used; QP087 recommends
  defining `MIN`/`MAX`, which s2n-tls did in nearly every file it touched; QP090 recommends `_QNX_SOURCE`, which
  the benchmark, neovim and netifaces ports add and many build-files `common.mk` files define.

## Limits

* Recall only. A diff is what one engineer changed, not the minimum set of required changes: it includes test
  adjustments, QNX features, QNX 7 compatibility (`__QNX__ < 800`), and some unrelated fixes (C++17 removals in
  OpenSceneGraph, a libxml2 API change in GDAL).
* Upstream refs for patches come from the port's scripts or README. The scorer checks that every file a patch
  modifies exists at that ref (all did) but does not apply the patches.
* A fork diff is taken against the merge base with the release tag; branches whose version did not map to a tag
  were skipped, and apk-tools' `qnx_3.0.0_rc5` branch was diffed against `v3.0.0`.
* The ±3-line window and the file-level test are coarse. File recall credits a finding anywhere in the file, even
  if it is unrelated to the porters' change.
* Port counts in gaps.md use a small alias table to merge projects that appear under two names; WebRTC and
  PDFium patch sets are each counted as one port.
* Upstream source is downloaded into a cache outside the repository; only links, file paths and counts are
  stored here.
