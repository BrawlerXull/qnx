#!/usr/bin/env bash
# Build the analyzer as a single-file WebAssembly module (run inside emscripten/emsdk).
set -euo pipefail
mkdir -p build
em++ -std=c++17 -O3 -Isrc src/lexer.cpp src/analyzer.cpp src/output.cpp src/wasm.cpp -o build/qnxport-wasm.js \
  -sMODULARIZE=1 -sEXPORT_NAME=createQnxport -sENVIRONMENT=node,web -sALLOW_MEMORY_GROWTH=1 -sFILESYSTEM=0 -sSINGLE_FILE=1 \
  "-sEXPORTED_FUNCTIONS=_qp_scan,_qp_rules,_qp_free,_malloc,_free" \
  "-sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToUTF8,lengthBytesUTF8"
ls -la build/qnxport-wasm.js
