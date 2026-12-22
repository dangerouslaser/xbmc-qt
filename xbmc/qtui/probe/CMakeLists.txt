# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

cmake_minimum_required(VERSION 3.20)
project(qtui-probe LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Vulkan mode where the toolchain has it, unless chosen with -DQTUI_VULKAN.
if(NOT DEFINED QTUI_VULKAN)
  find_package(Vulkan QUIET)
  set(QTUI_VULKAN ${Vulkan_FOUND})
endif()
# The rigs measure with the host's debug switches.
add_compile_definitions(HAVE_DEBUG_TOOLS=1)
add_subdirectory(../host host)

find_package(PkgConfig REQUIRED)
pkg_check_modules(PROBE_GBM REQUIRED IMPORTED_TARGET gbm egl glesv2)

find_package(Qt6 REQUIRED COMPONENTS Core CorePrivate Qml)

add_executable(qtui-probe main.cpp NativeChecks.cpp NativeChecks.h StateChecks.cpp ItemChecks.cpp TvChecks.cpp
                          ../player/StateStore.cpp ../player/StateStore.h)
target_include_directories(qtui-probe PRIVATE ../player)
target_compile_definitions(qtui-probe PRIVATE QT_NO_KEYWORDS)
target_link_libraries(qtui-probe PRIVATE qtuihost Qt6::Core Qt6::CorePrivate Qt6::Qml PkgConfig::PROBE_GBM)
