/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiGlImport.h"

#include "QtUiBufferPool.h"

#include <algorithm>
#include <vector>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

using namespace KODI::QTUI;

namespace
{

constexpr EGLint PLANE_ATTRIBS[4][5] = {
    {EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE0_PITCH_EXT,
     EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT},
    {EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT,
     EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT},
    {EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT,
     EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT},
    {EGL_DMA_BUF_PLANE3_FD_EXT, EGL_DMA_BUF_PLANE3_OFFSET_EXT, EGL_DMA_BUF_PLANE3_PITCH_EXT,
     EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT},
};

} // namespace

CQtUiGlImport::CQtUiGlImport(void* eglDisplay) : m_display(eglDisplay)
{
}

CQtUiGlImport::~CQtUiGlImport()
{
  for (SEntry& entry : m_entries)
    Delete(entry);
}

void CQtUiGlImport::Delete(SEntry& entry)
{
  static const auto destroy =
      reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
  glDeleteTextures(1, &entry.texture);
  destroy(static_cast<EGLDisplay>(m_display), static_cast<EGLImageKHR>(entry.image));
}

void* KODI::QTUI::CreateEglImage(void* eglDisplay, const BufferInfo& info)
{
  static const auto create =
      reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
  std::vector<EGLint> attribs{EGL_WIDTH,
                              static_cast<EGLint>(info.width),
                              EGL_HEIGHT,
                              static_cast<EGLint>(info.height),
                              EGL_LINUX_DRM_FOURCC_EXT,
                              static_cast<EGLint>(info.format)};
  for (uint32_t i = 0; i < info.planeCount && i < 4; ++i)
  {
    const EGLint values[5] = {info.planes[i].fd, static_cast<EGLint>(info.planes[i].offset),
                              static_cast<EGLint>(info.planes[i].stride),
                              static_cast<EGLint>(info.modifier & 0xffffffff),
                              static_cast<EGLint>(info.modifier >> 32)};
    for (int k = 0; k < 5; ++k)
    {
      attribs.push_back(PLANE_ATTRIBS[i][k]);
      attribs.push_back(values[k]);
    }
  }
  attribs.push_back(EGL_NONE);
  return create(static_cast<EGLDisplay>(eglDisplay), EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT,
                nullptr, attribs.data());
}

unsigned int KODI::QTUI::CreateImageTexture(void* eglImage)
{
  static const auto target = reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(
      eglGetProcAddress("glEGLImageTargetTexture2DOES"));
  GLint bound = 0;
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
  GLuint texture = 0;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);
  while (glGetError() != GL_NO_ERROR)
    ;
  target(GL_TEXTURE_2D, static_cast<GLeglImageOES>(eglImage));
  const bool ok = glGetError() == GL_NO_ERROR;
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(bound));
  if (!ok)
  {
    glDeleteTextures(1, &texture);
    return 0;
  }
  return texture;
}

void KODI::QTUI::FreeDriverBuffer()
{
  GLint bound = 0;
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
  GLuint texture = 0;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1024, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(bound));
  glDeleteTextures(1, &texture);
}

unsigned int CQtUiGlImport::Texture(const CQtUiBuffer& buffer)
{
  auto stale = std::remove_if(m_entries.begin(), m_entries.end(), [this](SEntry& entry) {
    if (!entry.memory.expired())
      return false;
    Delete(entry);
    return true;
  });
  m_entries.erase(stale, m_entries.end());

  if (!buffer)
    return 0;
  const std::shared_ptr<SBufferMemory>& memory = buffer.m_hold->memory;
  for (const SEntry& entry : m_entries)
  {
    if (entry.memory.lock() == memory)
      return entry.texture;
  }

  EGLImageKHR image = CreateEglImage(m_display, memory->info);
  if (image == EGL_NO_IMAGE_KHR)
    return 0;
  const GLuint texture = CreateImageTexture(image);
  SEntry entry{memory, image, texture};
  if (texture == 0)
  {
    Delete(entry);
    return 0;
  }
  m_entries.push_back(entry);
  return texture;
}
