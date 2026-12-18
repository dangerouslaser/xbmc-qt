/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <vector>

#include <QtCore/QHash>
#include <QtCore/QString>

class QObject;

namespace KODI::QTUI
{

class IBackend;
class CTextureCache;

//! An object that follows application state and is asked for it once per frame.
class IPollable
{
public:
  virtual void Poll(IBackend& backend) = 0;

protected:
  ~IPollable() = default;

private:
  friend class CPollRegistry;
  int m_pollIndex{-1};
};

class CPollRegistry
{
public:
  void Add(IPollable* object);
  void Remove(IPollable* object);
  //! Objects added or removed by the change notifications of a poll are handled.
  void PollAll(IBackend& backend);
  size_t Size() const { return m_objects.size() - m_holes; }

private:
  std::vector<IPollable*> m_objects;
  size_t m_holes{0};
};

//! What the QML types share with the host. One host exists per process.
struct SHostContext
{
  IBackend* backend{nullptr};
  CPollRegistry registry;
  CTextureCache* textures{nullptr};
  QString skinDir;
  //! path of a font file -> its family; fonts stay loaded for the process
  QHash<QString, QString> fontFamilies;
};

//! null while no host exists
SHostContext* HostContext();
void SetHostContext(SHostContext* context);

//! The window an object of a window's scene belongs to: its context's kodiWindowId.
int WindowIdOf(const QObject* object);

//! Load a font of the skin's fonts directory, once. \return its family, or empty
QString LoadSkinFont(SHostContext& context, const QString& fileName);

} // namespace KODI::QTUI
