# Build host for QNX SDP 8.0. The SDP itself is installed into the `qnx-sdp`
# volume (mounted at /root) by scripts/setup-sdp.sh, so your licence and the
# ~GBs of SDP never end up inside an image layer.
FROM --platform=linux/amd64 ubuntu:22.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      bash ca-certificates curl wget unzip xz-utils file git make cmake ninja-build \
      meson pkg-config autoconf automake libtool python3 python3-pip openssh-client \
      openjdk-17-jre-headless libgtk-3-0 libxtst6 libwebkit2gtk-4.0-37 \
      qemu-system-x86 qemu-system-arm qemu-utils \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /work
CMD ["bash"]
