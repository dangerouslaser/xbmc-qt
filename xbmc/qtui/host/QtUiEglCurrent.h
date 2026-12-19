/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <EGL/egl.h>

namespace KODI::QTUI
{

//! Restores the calling thread's current EGL context and surfaces when it goes.
class CEglCurrent
{
public:
  CEglCurrent()
    : m_display(eglGetCurrentDisplay()),
      m_context(eglGetCurrentContext()),
      m_draw(eglGetCurrentSurface(EGL_DRAW)),
      m_read(eglGetCurrentSurface(EGL_READ))
  {
  }
  ~CEglCurrent() { eglMakeCurrent(m_display, m_draw, m_read, m_context); }
  CEglCurrent(const CEglCurrent&) = delete;
  CEglCurrent& operator=(const CEglCurrent&) = delete;

private:
  EGLDisplay m_display;
  EGLContext m_context;
  EGLSurface m_draw;
  EGLSurface m_read;
};

} // namespace KODI::QTUI
