# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.22)
find_package(PkgConfig REQUIRED)
pkg_check_modules(DVAvutil REQUIRED IMPORTED_TARGET libavutil>=59.12.100)
pkg_check_modules(DVAvcodec REQUIRED IMPORTED_TARGET libavcodec>=62)
pkg_check_modules(DVGles REQUIRED IMPORTED_TARGET glesv2)
# The DV transport metadata serializer, the menu output's GL packer and the
# FEL decoder pairing; video reconstruction is the Vulkan engine's.
add_library(dvbridge_core STATIC dvbridge_core.c dvbridge_gl_pack.c dvbridge_fel.c)
set_target_properties(dvbridge_core PROPERTIES POSITION_INDEPENDENT_CODE ON C_STANDARD 11)
target_include_directories(dvbridge_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(dvbridge_core PUBLIC PkgConfig::DVAvutil PkgConfig::DVAvcodec
                                         PkgConfig::DVGles m)
