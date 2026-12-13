cmake_minimum_required(VERSION 3.16)
project(sensor_hub LANGUAGES C)

add_executable(sensor_hub sensor_hub.c)
set_target_properties(sensor_hub PROPERTIES C_STANDARD 11)

if(UNIX AND NOT APPLE)
  # Linux: clock_gettime and timerfd used to need librt
  target_link_libraries(sensor_hub rt)
endif()
