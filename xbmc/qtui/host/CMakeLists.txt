# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

# Qt Quick host: a standalone target so that moc only runs over these sources.
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick)
find_package(Qt6 QUIET COMPONENTS GuiPrivate QuickPrivate)
find_package(PkgConfig REQUIRED)
pkg_check_modules(QTUI_EGL REQUIRED IMPORTED_TARGET egl glesv2)
pkg_check_modules(QTUI_DMABUF REQUIRED IMPORTED_TARGET gbm libdrm)

qt_add_plugin(qtuiplatform STATIC CLASS_NAME KodiQtUiPlatformPlugin PLUGIN_TYPE platforms)
target_sources(qtuiplatform PRIVATE QtUiPlatform.cpp QtUiPlatform.h)
set_target_properties(qtuiplatform PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(qtuiplatform PRIVATE QT_NO_KEYWORDS)
target_link_libraries(qtuiplatform PRIVATE Qt6::Core Qt6::Gui Qt6::GuiPrivate PkgConfig::QTUI_EGL)
# Lets Qt render with Vulkan on an instance the host creates; on if Qt was built with Vulkan.
get_target_property(QTUI_QT_GUI_FEATURES Qt6::Gui QT_ENABLED_PUBLIC_FEATURES)
if("vulkan" IN_LIST QTUI_QT_GUI_FEATURES)
  set(QTUI_VULKAN_DEFAULT ON)
else()
  set(QTUI_VULKAN_DEFAULT OFF)
endif()
option(QTUI_VULKAN "Qt platform plugin provides a Vulkan instance" ${QTUI_VULKAN_DEFAULT})
if(QTUI_VULKAN)
  target_compile_definitions(qtuiplatform PRIVATE QTUI_VULKAN)
endif()

# Material shaders, compiled by the host tool qsb and compiled into the library.
find_program(QTUI_QSB qsb
             HINTS ${QT_HOST_PATH}/bin ${QT_HOST_PATH}/lib/qt6/bin ${QT_HOST_PATH}/libexec
                   ${QT6_INSTALL_PREFIX}/${QT6_INSTALL_BINS}
                   ${QT6_INSTALL_PREFIX}/${QT6_INSTALL_LIBEXECS} /usr/lib/qt6/bin
             NO_CMAKE_FIND_ROOT_PATH)
if(NOT QTUI_QSB)
  message(FATAL_ERROR "qtui: qsb (Qt Shader Tools' shader baker) not found")
endif()

set(QTUI_SHADER_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
set(QTUI_SHADER_HEADER ${QTUI_SHADER_DIR}/QtUiShaders.h)
set(QTUI_SHADERS texture.vert texture.frag erase.vert erase.frag)
set(QTUI_QSB_FILES)
foreach(shader ${QTUI_SHADERS})
  set(out ${QTUI_SHADER_DIR}/${shader}.qsb)
  set(batchable)
  if(shader MATCHES "\\.vert$")
    set(batchable -b)
  endif()
  add_custom_command(OUTPUT ${out}
                     COMMAND ${CMAKE_COMMAND} -E make_directory ${QTUI_SHADER_DIR}
                     COMMAND ${QTUI_QSB} --glsl "100 es,300 es" ${batchable} -o ${out}
                             ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
                     DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
                     VERBATIM)
  list(APPEND QTUI_QSB_FILES ${out})
endforeach()
add_custom_command(OUTPUT ${QTUI_SHADER_HEADER}
                   COMMAND ${CMAKE_COMMAND} -DOUTPUT=${QTUI_SHADER_HEADER}
                           "-DINPUTS=${QTUI_QSB_FILES}"
                           -P ${CMAKE_CURRENT_SOURCE_DIR}/EmbedFiles.cmake
                   DEPENDS ${QTUI_QSB_FILES} ${CMAKE_CURRENT_SOURCE_DIR}/EmbedFiles.cmake
                   VERBATIM)

add_library(qtuihost STATIC
            QtUiHost.cpp QtUiHost.h QtUiBackend.h ListRows.h
            QtUiContext.cpp QtUiContext.h
            QtUiLog.cpp QtUiLog.h
            QtUiTypes.cpp QtUiTypes.h
            QtUiSubtitleLift.cpp QtUiSubtitleLift.h
            QtUiTasks.cpp QtUiTasks.h
            QtUiTexture.cpp QtUiTexture.h QtUiMaterial.h
            QtUiSubtitles.cpp QtUiSubtitles.h
            QtUiNative.cpp QtUiNative.h
            QtUiModel.cpp QtUiModel.h
            QtUiItem.cpp QtUiItem.h
            QtUiTv.cpp QtUiTv.h
            QtUiState.cpp QtUiState.h
            QtUiCondition.cpp QtUiCondition.h
            QtUiRenderer.h QtUiRendererGl.cpp QtUiRendererGlBuffers.cpp QtUiEglCurrent.h
            QtUiBuffer.h QtUiBufferPool.cpp QtUiBufferPool.h
            QtUiDmabuf.cpp QtUiDmabuf.h
            QtUiGlImport.cpp QtUiGlImport.h
            QtUiThread.cpp QtUiThread.h QtUiServedBackend.h
            ${QTUI_SHADER_HEADER})
set_target_properties(qtuihost PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON CXX_STANDARD 20)
target_compile_definitions(qtuihost PRIVATE QT_NO_KEYWORDS)
target_include_directories(qtuihost PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
                                    PRIVATE ${QTUI_SHADER_DIR})
target_link_libraries(qtuihost PRIVATE qtuiplatform Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::Qml
                                       Qt6::Quick Qt6::QuickPrivate PkgConfig::QTUI_EGL
                                       PkgConfig::QTUI_DMABUF)
if(QTUI_VULKAN)
  find_package(Vulkan REQUIRED)
  target_sources(qtuihost PRIVATE QtUiRendererVulkan.cpp
                                  QtUiVulkanDevice.cpp QtUiVulkanDevice.h)
  target_compile_definitions(qtuihost PRIVATE QTUI_VULKAN)
  target_link_libraries(qtuihost PRIVATE Vulkan::Vulkan)
endif()

# Qt binds its own symbols at link time (-Bsymbolic-functions), so code that
# compares addresses of Qt functions, as connect() does, has to stay position
# independent. Link-time code generation for an executable does not keep it so.
target_compile_options(qtuiplatform PRIVATE -fno-lto)
target_compile_options(qtuihost PRIVATE -fno-lto)
