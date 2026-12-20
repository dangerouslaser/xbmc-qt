/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBackend.h"

#include <map>
#include <memory>
#include <vector>

#include <QtQuick/QQuickItem>

class QSGTexture;

namespace KODI::QTUI
{

/*!
 * \brief The subtitles over full-screen video, when the scene draws them: first in the
 * full-screen window, under that window's own content, as guilib draws them at the video's
 * depth. Textures are made only for a look not shown before.
 */
class CSubtitleItem : public QQuickItem
{
public:
  CSubtitleItem();
  ~CSubtitleItem() override;

  //! Show \p state, which changes with \p sequence, in \p window (the full-screen window's
  //! root, or nothing).
  void Follow(const SubtitleState& state, uint32_t sequence, QQuickItem* window);

protected:
  QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
  void releaseResources() override;

private:
  struct SLookTextures
  {
    std::shared_ptr<const SubtitleLook> look; //!< keeps the key's address from being reused
    std::vector<QSGTexture*> textures; //!< one per atlas, or the image's
  };

  const std::vector<QSGTexture*>& Textures(const std::shared_ptr<const SubtitleLook>& look);
  void DropTextures();

  SubtitleState m_state;
  uint32_t m_sequence{0};
  bool m_followed{false};
  std::map<const SubtitleLook*, SLookTextures> m_textures;
};

} // namespace KODI::QTUI
