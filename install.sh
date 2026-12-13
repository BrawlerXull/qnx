#!/bin/sh
# Install the latest qnxport release:  curl -fsSL https://raw.githubusercontent.com/BrawlerXull/qnx/main/install.sh | sh
# Env: QNXPORT_VERSION=v0.3.0 (default: latest), QNXPORT_PREFIX=~/.local (binary goes to $QNXPORT_PREFIX/bin)
set -eu
repo="BrawlerXull/qnx"
prefix="${QNXPORT_PREFIX:-$HOME/.local}"
case "$(uname -s)" in
  Linux) os=linux ;;
  Darwin) os=macos ;;
  *) echo "qnxport: no prebuilt binary for $(uname -s); build from source: make -C native" >&2; exit 1 ;;
esac
case "$(uname -m)" in
  x86_64|amd64) arch=x86_64 ;;
  arm64|aarch64) arch=$([ "$os" = macos ] && echo arm64 || echo aarch64) ;;
  *) echo "qnxport: no prebuilt binary for $(uname -m); build from source: make -C native" >&2; exit 1 ;;
esac
asset="qnxport-$os-$arch.tar.gz"
if [ -n "${QNXPORT_VERSION:-}" ]; then url="https://github.com/$repo/releases/download/$QNXPORT_VERSION/$asset"
else url="https://github.com/$repo/releases/latest/download/$asset"; fi
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
echo "downloading $url"
curl -fsSL "$url" -o "$tmp/$asset"
curl -fsSL "$url.sha256" -o "$tmp/$asset.sha256"
(cd "$tmp" && shasum -a 256 -c "$asset.sha256" >/dev/null 2>&1 || sha256sum -c "$asset.sha256" >/dev/null) || { echo "qnxport: checksum mismatch" >&2; exit 1; }
tar -C "$tmp" -xzf "$tmp/$asset"
mkdir -p "$prefix/bin"
install -m 0755 "$tmp/qnxport/qnxport" "$prefix/bin/qnxport"
echo "installed $prefix/bin/qnxport ($("$prefix/bin/qnxport" --version 2>/dev/null || echo qnxport))"
case ":$PATH:" in *":$prefix/bin:"*) ;; *) echo "add $prefix/bin to your PATH" ;; esac
