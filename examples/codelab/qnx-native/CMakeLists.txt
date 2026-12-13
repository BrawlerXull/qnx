cmake_minimum_required(VERSION 3.16)
project(sensor_hub_qnx LANGUAGES C)
# QNX-only: channels, pulses, ionotify and slog2 are QNX APIs.
add_executable(sensor_hub sensor_hub.c)
set_target_properties(sensor_hub PROPERTIES C_STANDARD 11)
target_link_libraries(sensor_hub socket slog2)
