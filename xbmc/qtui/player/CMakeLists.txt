# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

cmake_minimum_required(VERSION 3.20)
project(qtui-player LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Vulkan mode where the toolchain has it, unless chosen with -DQTUI_VULKAN.
if(NOT DEFINED QTUI_VULKAN)
  find_package(Vulkan QUIET)
  set(QTUI_VULKAN ${Vulkan_FOUND})
endif()
# The rigs measure with the host's debug switches.
add_compile_definitions(HAVE_DEBUG_TOOLS=1)
# The host exactly as Kodi links it.
add_subdirectory(../host host)
add_subdirectory(../native native)

find_package(Qt6 REQUIRED COMPONENTS Core Gui)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PLAYER_GBM REQUIRED IMPORTED_TARGET gbm egl glesv2)

add_library(qtuifixture STATIC FixtureBackend.cpp FixtureBackend.h StateStore.cpp StateStore.h)
target_include_directories(qtuifixture PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(qtuifixture PUBLIC qtuihost Qt6::Core Qt6::Gui)

add_executable(qtui-player main.cpp)
target_link_libraries(qtui-player PRIVATE qtuifixture qtuihost Qt6::Gui PkgConfig::PLAYER_GBM)
