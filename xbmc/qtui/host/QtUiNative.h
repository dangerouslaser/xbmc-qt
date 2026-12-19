/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiTypes.h"

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtQuick/QQuickImageProvider>

class QThreadPool;

namespace KODI::QTUI
{

class IBackend;

//! Registers the native window types of the QML module Kodi.
void RegisterNativeTypes(const char* uri);

//! The window native QML acts for when it calls the backend without a window of its own.
void SetInputWindowId(int windowId);
int InputWindowId();

//! Images of image://kodi/ requested and not yet handed to Qt.
int PendingImages();

//! An action that is not a navigation key, as the singleton Kodi offers it to QML.
class CActionEvent : public QObject
{
  Q_OBJECT
  Q_PROPERTY(int id READ id CONSTANT)
  Q_PROPERTY(QString name READ name CONSTANT)
  Q_PROPERTY(int windowId READ windowId CONSTANT)
  Q_PROPERTY(bool accepted READ accepted WRITE setAccepted)

public:
  CActionEvent(int id, const QString& name, int windowId)
    : m_id(id), m_name(name), m_windowId(windowId)
  {
  }

  int id() const { return m_id; }
  QString name() const { return m_name; }
  int windowId() const { return m_windowId; }
  bool accepted() const { return m_accepted; }
  void setAccepted(bool accepted) { m_accepted = accepted; }

private:
  int m_id;
  QString m_name;
  int m_windowId;
  bool m_accepted{false};
};

//! The singleton Kodi, with what native windows use.
class CKodiNative : public CKodiSingleton
{
  Q_OBJECT
  // The state model's objects; see QtUiState.h.
  Q_PROPERTY(QObject* windows READ windows CONSTANT)
  Q_PROPERTY(QObject* skin READ skin CONSTANT)
  Q_PROPERTY(QObject* library READ library CONSTANT)
  Q_PROPERTY(QObject* clock READ clock CONSTANT)
  Q_PROPERTY(QObject* weather READ weather CONSTANT)
  Q_PROPERTY(QObject* system READ system CONSTANT)
  Q_PROPERTY(QObject* addons READ addons CONSTANT)
  Q_PROPERTY(QObject* volume READ volume CONSTANT)
  Q_PROPERTY(QObject* player READ player CONSTANT)
  Q_PROPERTY(QObject* settings READ settings CONSTANT)

public:
  explicit CKodiNative(QObject* parent = nullptr);
  ~CKodiNative() override;
  //! null before the QML types are registered
  static CKodiNative* Instance();

  //! Run a built-in, e.g. "ActivateWindow(Videos,videodb://movies/titles/,return)".
  Q_INVOKABLE bool execute(const QString& builtin);
  //! A string of the application's or the skin's language files.
  Q_INVOKABLE QString localize(int id);
  //! Evaluate a condition once, e.g. "Library.HasContent(movies)"; InfoBool follows one.
  Q_INVOKABLE bool evaluate(const QString& condition);
  //! The source for Image of an image as LoadImage() takes it; empty for an empty url.
  Q_INVOKABLE QString image(const QString& url);

  QObject* windows() const;
  QObject* skin() const;
  QObject* library() const;
  QObject* clock() const;
  QObject* weather() const;
  QObject* system() const;
  QObject* addons() const;
  QObject* volume() const;
  QObject* player() const;
  QObject* settings() const;

  //! \return whether a handler accepted the action
  bool TriggerAction(int id, const QString& name);

Q_SIGNALS:
  void actionTriggered(KODI::QTUI::CActionEvent* action);
};

/*!
 * \brief image://kodi/<percent-encoded url>: IBackend::LoadImage() on worker threads.
 *
 * The requested size, sourceSize times the scene's device pixel ratio, bounds the
 * decoded image.
 */
class CKodiImageProvider : public QQuickAsyncImageProvider
{
public:
  explicit CKodiImageProvider(IBackend* backend);
  ~CKodiImageProvider() override;

  QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

private:
  IBackend* m_backend;
  QThreadPool* m_pool;
};

} // namespace KODI::QTUI
