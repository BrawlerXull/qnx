#!/usr/bin/env bash
# Install QNX Software Center + QNX SDP 8.0 into the `qnx-sdp` Docker volume.
#
#   scripts/setup-sdp.sh [path/to/qnx-setup-*-linux.run]
#
# Works on macOS (Apple Silicon or Intel) and Linux. Your myQNX password is read
# from the terminal and passed only to QNX's own installer inside the container;
# it is never written to disk by this script.
set -euo pipefail
cd "$(dirname "$0")/.."

IMAGE=qnxport/sdp:8.0
# QNX licence activation is bound to the machine identity; keep it stable across container runs.
IDENTITY=(--hostname qnxport-sdp --mac-address 02:42:ac:11:00:42)
VOLUME=qnx-sdp
INSTALLER="${1:-$(ls ~/Downloads/qnx-setup-*-linux.run 2>/dev/null | sort | tail -1)}"
[ -f "$INSTALLER" ] || { echo "Download QNX Software Center for Linux from myQNX, then: $0 path/to/qnx-setup-*-linux.run"; exit 1; }

bold() { printf '\033[1m%s\033[0m\n' "$*"; }

# Rosetta makes x86 containers ~5-10x faster on Apple Silicon.
if [ "$(uname -s)" = Darwin ] && [ "$(uname -m)" = arm64 ]; then
  if ! docker run --rm --privileged --platform linux/arm64 alpine sh -c \
      'mount -t binfmt_misc none /proc/sys/fs/binfmt_misc 2>/dev/null; grep -q rosetta /proc/sys/fs/binfmt_misc/* 2>/dev/null' ; then
    echo "⚠️  Docker is emulating x86 with QEMU (slow). Enable: Docker Desktop → Settings → General →"
    echo "   'Use Rosetta for x86_64/amd64 emulation on Apple Silicon' → Apply & restart. Continuing anyway."
  fi
fi

bold "==> 1/4 Building the build-host image ($IMAGE)"
docker image inspect $IMAGE >/dev/null 2>&1 || docker build --platform linux/amd64 -t $IMAGE docker

bold "==> 2/4 Installing QNX Software Center into volume '$VOLUME'"
docker volume create $VOLUME >/dev/null
docker run --rm --platform linux/amd64 "${IDENTITY[@]}" -v $VOLUME:/root -v "$(cd "$(dirname "$INSTALLER")" && pwd)":/dl:ro $IMAGE bash -c "
  set -e
  if [ -x /root/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt ]; then echo 'already installed'; exit 0; fi
  cp '/dl/$(basename "$INSTALLER")' /tmp/i.run && chmod +x /tmp/i.run
  /tmp/i.run force-override disable-auto-start agree-to-license-terms /root/qnx >/dev/null
  echo installed: /root/qnx/qnxsoftwarecenter"

bold "==> 3/4 Signing in to myQNX to fetch your licence"
read -rp "myQNX email: " QNX_USER
read -rsp "myQNX password (not shown): " QNX_PASS; echo

bold "==> 4/4 Installing QNX SDP 8.0 (several GB — this takes a while)"
export QNX_USER QNX_PASS   # passed by name, so the password never appears in a process list
docker run --rm -i --platform linux/amd64 "${IDENTITY[@]}" -v $VOLUME:/root -e QNX_USER -e QNX_PASS $IMAGE bash -c '
  set -e
  CLT=/root/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt
  auth=(-myqnx.user "$QNX_USER" -myqnx.password "$QNX_PASS")
  $CLT "${auth[@]}" -syncLicenseKeys
  $CLT -listLicenseKeys
  if [ -f /root/qnx800/qnxsdp-env.sh ]; then echo "SDP already installed"; exit 0; fi
  # Download the package catalogue for SDP 8.0 first (install fails with an empty local repo).
  $CLT "${auth[@]}" -mirrorBaseline qnx800
  install() { $CLT "${auth[@]}" -installBaseline com.qnx.qnx800 -destination /root/qnx800 2>&1 | tee /tmp/install.log; }
  install
  # A licence fetched from myQNX must be activated on this (container) machine once.
  key=$(grep -oE "[A-Z0-9]{4}(-[A-Z0-9]{4}){4}: License key is not activated" /tmp/install.log | cut -d: -f1 | head -1 || true)
  if [ -n "$key" ]; then
    echo "Activating your licence key for this build host…"
    $CLT "${auth[@]}" -addLicenseKey "$key"
    install
  fi
  if [ ! -f /root/qnx800/qnxsdp-env.sh ]; then
    echo "Baseline install failed. SDP 8.0 baselines your licence can see:"
    $CLT "${auth[@]}" -listAccessible | grep -E "^com\.qnx\.qnx800=" | head
    exit 1
  fi
  test -f /root/qnx800/qnxsdp-env.sh
  # Board support + virtio drivers for the QEMU target (qnxport target image)
  $CLT "${auth[@]}" -installPackage com.qnx.qnx800.target.qemuvirt,com.qnx.qnx800.target.driver.virtio.devb,com.qnx.qnx800.target.net.devsvirtio -destination /root/qnx800
  source /root/qnx800/qnxsdp-env.sh && qcc -V 2>&1 | head -5
'
unset QNX_PASS
bold "✅ QNX SDP 8.0 is ready. Next: native/build/qnxport target image && native/build/qnxport target up"
