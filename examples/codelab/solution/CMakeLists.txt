cmake_minimum_required(VERSION 3.16)
project(sensor_hub LANGUAGES C)
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
  link_libraries(socket)
endif()

add_executable(sensor_hub sensor_hub.c)
set_target_properties(sensor_hub PROPERTIES C_STANDARD 11)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
  # older glibc: clock_gettime lived in librt
  target_link_libraries(sensor_hub rt)
endif()
