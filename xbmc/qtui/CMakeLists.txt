if(ENABLE_QTUI)
  if(NOT APP_RENDER_SYSTEM STREQUAL "gles")
    message(FATAL_ERROR "ENABLE_QTUI needs the OpenGL ES render system")
  endif()

  set(SOURCES EarlyKeys.cpp
              GuilibBackend.cpp
              ItemFields.cpp
              MediaWindowSource.cpp
              QtUi.cpp
              StateTracker.cpp)
  set(HEADERS EarlyKeys.h
              GuilibBackend.h
              ItemFields.h
              MediaWindowSource.h
              QtUi.h
              StateHooks.h
              StateTracker.h
              ViewHooks.h)

  core_add_library(qtui)
endif()
