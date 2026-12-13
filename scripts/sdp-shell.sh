#!/usr/bin/env bash
# Interactive shell with the QNX SDP volume mounted and the current folder at /work.
docker run --rm -it --platform linux/amd64 -v qnx-sdp:/root -v "$PWD":/work -w /work qnxport/sdp:8.0 \
  bash -c '[ -f /root/qnx800/qnxsdp-env.sh ] && source /root/qnx800/qnxsdp-env.sh; exec bash'
