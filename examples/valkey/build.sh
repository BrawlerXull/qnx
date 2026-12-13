#!/usr/bin/env bash
# Cross-build Valkey 9.2.2 for QNX 8.0 aarch64le with the QNX SDP in Docker.
# Run from the repository root:  examples/valkey/build.sh [workdir]
# Output: <workdir>/valkey/src/valkey-server, valkey-cli, valkey-benchmark
set -euo pipefail

TAG=9.2.2
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK="${1:-$PWD/build/valkey-qnx}"
SRC="$WORK/valkey"

mkdir -p "$WORK"
if [ ! -d "$SRC/.git" ]; then
  git clone --depth 1 --branch "$TAG" https://github.com/valkey-io/valkey "$SRC"
  git -C "$SRC" apply "$HERE/qnx.patch"
fi

# The SDP licence is bound to this hostname and MAC address.
docker run --rm --platform linux/amd64 \
  --hostname qnxport-sdp --mac-address 02:42:ac:11:00:42 \
  -v qnx-sdp:/root -v "$SRC":/work -w /work qnxport/sdp:8.0 \
  bash -lc 'source /root/qnx800/qnxsdp-env.sh >/dev/null && \
    make -j8 -C src valkey-server valkey-cli valkey-benchmark \
      uname_S=QNX uname_M=aarch64 \
      CC="qcc -Vgcc_ntoaarch64le" CXX="q++ -Vgcc_ntoaarch64le_cxx" \
      AR=ntoaarch64-ar RANLIB=ntoaarch64-ranlib \
      MALLOC=libc BUILD_TLS=no USE_SYSTEMD=no OPTIMIZATION=-O2 && \
    file src/valkey-server src/valkey-cli src/valkey-benchmark'
