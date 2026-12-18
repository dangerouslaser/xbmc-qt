if(ENABLE_QTUI)
  if(NOT APP_RENDER_SYSTEM STREQUAL "gles")
    message(FATAL_ERROR "ENABLE_QTUI needs the OpenGL ES render system")
  endif()

  set(SOURCES GUIDialogQtUi.cpp)
  set(HEADERS GUIDialogQtUi.h)

  core_add_library(qtui)
endif()
