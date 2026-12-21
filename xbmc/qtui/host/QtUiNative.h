/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiTypes.h"

#include <deque>
#include <vector>

#include <QtCore/QMetaMethod>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QRectF>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QVariant>
#include <QtQuick/QQuickImageProvider>
#include <QtQuick/QQuickItem>

class QThreadPool;

namespace KODI::QTUI
{

class IBackend;

//! Registers the native window types of the QML module Kodi.
void RegisterNativeTypes(const char* uri);

//! The window native QML acts for when it calls the backend without a window of its own.
void SetInputWindowId(int windowId);
int InputWindowId();

//! Images of image://kodi/ being decoded, or admitted and not yet handed to Qt.
int PendingImages();

//! Decoded images waiting for a frame to admit them.
int QueuedImages();

struct SAdmitted
{
  int images{0};
  size_t bytes{0};
};

//! Hands decoded images to Qt, to arrive in the next frame: the oldest first,
//! as many as fit in a frame's upload budget, and at least one.
SAdmitted AdmitImages();

//! An action that is not a navigation key, as the singleton Kodi offers it to QML.
class CActionEvent : public QObject
{
  Q_OBJECT
  Q_PROPERTY(int id READ id CONSTANT)
  Q_PROPERTY(QString name READ name CONSTANT)
  Q_PROPERTY(int windowId READ windowId CONSTANT)
  Q_PROPERTY(bool accepted READ accepted WRITE setAccepted)
  Q_PROPERTY(int holdTime READ holdTime CONSTANT)
  Q_PROPERTY(QString text READ text CONSTANT)

public:
  CActionEvent(int id, const QString& name, int windowId, int holdTime, const QString& text)
    : m_id(id), m_name(name), m_windowId(windowId), m_holdTime(holdTime), m_text(text)
  {
  }

  int id() const { return m_id; }
  QString name() const { return m_name; }
  int windowId() const { return m_windowId; }
  //! How long its key has been held, in ms; 0 for a press.
  int holdTime() const { return m_holdTime; }
  //! The character typed, for a typed key's action.
  QString text() const { return m_text; }
  bool accepted() const { return m_accepted; }
  void setAccepted(bool accepted) { m_accepted = accepted; }

private:
  int m_id;
  QString m_name;
  int m_windowId;
  int m_holdTime;
  QString m_text;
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
  //! While a navigation key is delivered: how long it has been held, in ms; 0 for a press.
  Q_PROPERTY(int holdTime READ holdTime)
  //! A window is busy (its busy property): opening, closing or changing level.
  Q_PROPERTY(bool settling READ settling NOTIFY settlingChanged)
  /*!
   * While a key is answered ahead of Kodi's main loop (between rendezvous), for key handlers
   * to read. A move that has to reach Kodi declines the key then: Kodi delivers it again at
   * the next rendezvous, where the call does not wait.
   */
  Q_PROPERTY(bool answeringEarly READ answeringEarly)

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
  //! The tone of a region of an image (url as image() takes it, region in the image's
  //! coordinates 0..1), measured when it was decoded: { color, luminance, peak, cover }, cover
  //! the mean opacity; null before that.
  Q_INVOKABLE QVariant imageTone(const QString& url, const QRectF& region) const;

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

  int holdTime() const { return m_holdTime; }
  void SetHoldTime(unsigned int holdTime) { m_holdTime = static_cast<int>(holdTime); }

  bool answeringEarly() const { return m_answeringEarly; }
  void SetAnsweringEarly(bool early) { m_answeringEarly = early; }

  bool settling() const { return m_settling; }
  void SetSettling(bool settling);
  //! Something is connected to keyArrived; any thread.
  bool IsKeyHeard() const
  {
    return isSignalConnected(QMetaMethod::fromSignal(&CKodiNative::keyArrived));
  }

  //! \return whether a handler accepted the action
  bool TriggerAction(int id, const QString& name, unsigned int holdTime, const QString& text);

Q_SIGNALS:
  void actionTriggered(KODI::QTUI::CActionEvent* action);
  //! A key came in, whichever window takes it.
  void keyArrived();
  void settlingChanged();

private:
  int m_holdTime{0};
  bool m_answeringEarly{false};
  bool m_settling{false};
};

/*!
 * \brief Where a native window shows the playing video (IBackend::SetVideoArea()): its own
 * rectangle while it is active and visible and its window is open. It draws nothing, unless erase
 * is set: then, while active, it clears what is drawn under it (other windows), as much as its
 * opacity, so that the video shows there.
 */
class CVideoArea : public QQuickItem
{
  Q_OBJECT
  Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
  Q_PROPERTY(bool erase READ erase WRITE setErase NOTIFY eraseChanged)

public:
  explicit CVideoArea(QQuickItem* parent = nullptr);
  ~CVideoArea() override;

  bool active() const { return m_active; }
  void setActive(bool active);
  bool erase() const { return m_erase; }
  void setErase(bool erase);

  int WindowId() const { return m_windowId; }
  //! Another area of its window is in effect and used: this one is not, which is said once.
  void Ignored();

Q_SIGNALS:
  void activeChanged();
  void eraseChanged();

protected:
  void componentComplete() override;
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;

private:
  bool m_active{true};
  bool m_erase{false};
  bool m_ignored{false};
  int m_windowId{0};
};

/*!
 * \brief ImageAdmission: lets items start their images while few are in flight, the most
 * wanted first.
 *
 * An item asks with request(); on a coming frame its admitted property is set, in the order of
 * its priority property (lowest first), while fewer than limit images of image://kodi/ are
 * decoding or waiting for their upload (AdmitImages()), and its admittedFor property to the image
 * admitted. release() takes the admission back (admitted unset) or the request; withdraw() only
 * the request. Items that scroll past while they wait never start an image;
 * those that come into view near the focus go first. An item whose image property names an
 * image admitted lately is admitted at once: it is most likely still cached.
 */
class CImageAdmission : public QQuickItem
{
  Q_OBJECT
  Q_PROPERTY(int limit READ limit WRITE setLimit NOTIFY limitChanged)
  Q_PROPERTY(int waiting READ waiting NOTIFY waitingChanged)

public:
  explicit CImageAdmission(QQuickItem* parent = nullptr);

  int limit() const { return m_limit; }
  void setLimit(int limit);
  int waiting() const { return static_cast<int>(m_waiting.size()); }

  Q_INVOKABLE void request(QObject* item);
  Q_INVOKABLE void release(QObject* item);
  Q_INVOKABLE void withdraw(QObject* item);

Q_SIGNALS:
  void limitChanged();
  void waitingChanged();

protected:
  void itemChange(ItemChange change, const ItemChangeData& data) override;

private:
  void Admit();

  void Remember(const QString& image);

  int m_limit{4};
  std::vector<QPointer<QObject>> m_waiting;
  QSet<QString> m_seen;
  std::deque<QString> m_seenOrder;
  QMetaObject::Connection m_frames;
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
