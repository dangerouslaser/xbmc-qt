/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <memory>
#include <vector>

namespace KODI::QTUI
{

class CQtUiBuffer;
struct BufferInfo;
struct SBufferMemory;

//! An EGLImage of the buffer's planes; null if EGL cannot import them.
void* CreateEglImage(void* eglDisplay, const BufferInfo& info);
//! A GL_TEXTURE_2D of the current context bound to \p eglImage; 0 on failure.
unsigned int CreateImageTexture(void* eglImage);
//! Makes and deletes a 2 MiB texture of the current context; see the caller in CQtUi.
void FreeDriverBuffer();

/*!
 * \brief The host's Vulkan-mode buffers as OpenGL ES textures of the caller's context, for
 * frames that GL composes: an EGLImage and a GL_TEXTURE_2D per buffer, made once and kept by
 * the buffer's id.
 *
 * Use it on the thread and with the context it was made with, current. Textures sample
 * premultiplied RGBA with row 0 at the top of the scene (t = 0), so a quad drawn into a
 * framebuffer whose row 0 is the bottom samples them with t flipped. GL waits for the frame
 * through the dma-buf's implicit write fence; nothing else is needed before drawing.
 */
class CQtUiGlImport
{
public:
  //! \param eglDisplay the display of the context the textures are for
  explicit CQtUiGlImport(void* eglDisplay);
  //! Deletes the textures and images: the context must be current.
  ~CQtUiGlImport();
  CQtUiGlImport(const CQtUiGlImport&) = delete;
  CQtUiGlImport& operator=(const CQtUiGlImport&) = delete;

  /*!
   * \brief The buffer's texture, imported on first use. Textures of buffers the host has freed
   * since (after a resize or a device loss) are deleted here.
   * \return 0 if the buffer is empty or EGL cannot import it
   */
  unsigned int Texture(const CQtUiBuffer& buffer);

private:
  struct SEntry
  {
    std::weak_ptr<SBufferMemory> memory;
    void* image;
    unsigned int texture;
  };
  void Delete(SEntry& entry);

  void* m_display;
  std::vector<SEntry> m_entries;
};

} // namespace KODI::QTUI
