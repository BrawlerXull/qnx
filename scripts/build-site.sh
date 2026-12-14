#!/usr/bin/env bash
# Assembles the website into build/site: the landing page (site/) plus the WebAssembly playground (docs/playground/).
# Used by Vercel (vercel.json) and the GitHub Pages workflow. No toolchain needed: qnxport-wasm.js is committed.
set -euo pipefail
cd "$(dirname "$0")/.."
rm -rf build/site
mkdir -p build/site/playground
cp site/index.html site/404.html site/site.css site/site.js site/favicon.svg build/site/
cp docs/playground/index.html docs/playground/qnxport-wasm.js build/site/playground/
cp site/favicon.svg build/site/playground/
echo "built build/site ($(du -sh build/site | cut -f1))"
