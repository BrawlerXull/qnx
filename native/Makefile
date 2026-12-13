# Simple host build (CMake is used for cross-compiling to QNX).
CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter
LDFLAGS ?=
SRC := $(wildcard src/*.cpp)
SRC := $(filter-out src/wasm.cpp,$(SRC))

build/qnxport: $(SRC) $(wildcard src/*.hpp)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -Isrc $(SRC) -o $@ -pthread $(LDFLAGS)

wasm:
	docker run --rm -v "$(CURDIR)":/src -w /src emscripten/emsdk:latest bash scripts/build-wasm.sh
	cp build/qnxport-wasm.js ../docs/playground/qnxport-wasm.js

clean:
	rm -rf build
.PHONY: wasm clean
