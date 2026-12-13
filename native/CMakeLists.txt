cmake_minimum_required(VERSION 3.16)
project(qnxport VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# The analysis core is pure C++ (no I/O, no threads) so it also builds for WebAssembly.
add_library(qnxport_core STATIC src/lexer.cpp src/analyzer.cpp src/output.cpp)
target_include_directories(qnxport_core PUBLIC src)

if(EMSCRIPTEN)
  add_executable(qnxport_wasm src/wasm.cpp)
  target_link_libraries(qnxport_wasm PRIVATE qnxport_core)
  set_target_properties(qnxport_wasm PROPERTIES OUTPUT_NAME qnxport)
  target_link_options(qnxport_wasm PRIVATE
    -sMODULARIZE=1 -sEXPORT_NAME=createQnxport -sENVIRONMENT=node,web -sALLOW_MEMORY_GROWTH=1
    -sEXPORTED_FUNCTIONS=_qp_scan,_qp_rules,_qp_free,_malloc,_free -sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToUTF8,lengthBytesUTF8
    -sSINGLE_FILE=1 -O3)
  return()
endif()

find_package(Threads REQUIRED)
add_executable(qnxport src/main.cpp src/project.cpp src/toolchain.cpp)
target_link_libraries(qnxport PRIVATE qnxport_core Threads::Threads)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
  # QNX: sockets are not used, but keep the binary self-contained
  target_link_options(qnxport PRIVATE -static-libstdc++)
endif()
if(NOT MSVC)
  target_compile_options(qnxport_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
  target_compile_options(qnxport PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
install(TARGETS qnxport RUNTIME DESTINATION bin)
