# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

# Native windows' shaders, baked by qsb (found by ../host) into
# ${CMAKE_CURRENT_BINARY_DIR}/shaders. They are deployed with the QML files
# of this directory, to <skin dir>/native/shaders/. The GLSL versions are
# those of ShaderEffect's default vertex shader, which they are linked with.
set(QTUI_NATIVE_SHADERS artwork.frag backdrop.frag frost.frag glow.frag logo.frag)
set(QTUI_NATIVE_QSB_FILES)
foreach(shader ${QTUI_NATIVE_SHADERS})
  set(out ${CMAKE_CURRENT_BINARY_DIR}/shaders/${shader}.qsb)
  add_custom_command(OUTPUT ${out}
                     COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/shaders
                     COMMAND ${QTUI_QSB} --glsl "100 es,120,150" -o ${out}
                             ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
                     DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
                     VERBATIM)
  list(APPEND QTUI_NATIVE_QSB_FILES ${out})
endforeach()
add_custom_target(qtui-native-shaders ALL DEPENDS ${QTUI_NATIVE_QSB_FILES})

# In Kodi's build: installed as Kodi's native windows for Estuary YBLOD, the skin they are written
# for (special://xbmc/qtui/native/<skin id>).
if(DEFINED APP_NAME_LC)
  set(QTUI_NATIVE_DEST ${datarootdir}/${APP_NAME_LC}/qtui/native/skin.estuary.yblod)
  file(GLOB QTUI_NATIVE_FILES ${CMAKE_CURRENT_SOURCE_DIR}/*.qml ${CMAKE_CURRENT_SOURCE_DIR}/*.js)
  install(FILES ${QTUI_NATIVE_FILES} ${CMAKE_CURRENT_SOURCE_DIR}/qmldir
          DESTINATION ${QTUI_NATIVE_DEST}
          COMPONENT kodi)
  install(FILES ${QTUI_NATIVE_QSB_FILES}
          DESTINATION ${QTUI_NATIVE_DEST}/shaders
          COMPONENT kodi)
endif()
