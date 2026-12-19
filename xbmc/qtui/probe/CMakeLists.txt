cmake_minimum_required(VERSION 3.20)
project(qtui-probe LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(../host host)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PROBE_GBM REQUIRED IMPORTED_TARGET gbm egl glesv2)

add_executable(qtui-probe main.cpp NativeChecks.cpp NativeChecks.h)
target_link_libraries(qtui-probe PRIVATE qtuihost PkgConfig::PROBE_GBM)
