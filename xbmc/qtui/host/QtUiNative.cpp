/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiNative.h"

#include "QtUiBackend.h"
#include "QtUiContext.h"
#include "QtUiModel.h"
#include "QtUiState.h"

#include <algorithm>
#include <atomic>

#include <QtCore/QRunnable>
#include <QtCore/QThreadPool>
#include <QtCore/QUrl>
#include <QtGui/QImage>
#include <QtQml/qqml.h>

using namespace KODI::QTUI;

namespace
{

int g_inputWindow = 0;
std::atomic<int> g_pendingImages{0};
CKodiNative* g_native = nullptr;

IBackend* Backend()
{
  SHostContext* context = HostContext();
  return context ? context->backend : nullptr;
}

class CImageJob : public QObject, public QRunnable
{
  Q_OBJECT

public:
  CImageJob(IBackend* backend, const QString& url, const QSize& size)
    : m_backend(backend), m_url(url.toStdString()), m_size(size)
  {
  }

  void run() override
  {
    QImage result;
    Image image;
    if (m_backend &&
        m_backend->LoadImage(m_url, std::max(0, m_size.width()), std::max(0, m_size.height()),
                             image) &&
        image.width > 0 && image.height > 0 &&
        image.bgra.size() >= static_cast<size_t>(image.width) * image.height * 4)
    {
      const QImage straight(image.bgra.data(), image.width, image.height, image.width * 4,
                            QImage::Format_ARGB32);
      result = straight.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    Q_EMIT Done(result);
  }

Q_SIGNALS:
  void Done(const QImage& image);

private:
  IBackend* m_backend;
  std::string m_url;
  QSize m_size;
};

class CImageResponse : public QQuickImageResponse
{
public:
  CImageResponse(IBackend* backend, QThreadPool* pool, const QString& url, const QSize& size)
  {
    ++g_pendingImages;
    auto* job = new CImageJob(backend, url, size);
    // Queued to this response's thread; dropped if the response went first.
    connect(job, &CImageJob::Done, this, &CImageResponse::Finish, Qt::QueuedConnection);
    pool->start(job);
  }

  QQuickTextureFactory* textureFactory() const override
  {
    return QQuickTextureFactory::textureFactoryForImage(m_image);
  }

  ~CImageResponse() override
  {
    if (!m_done)
      --g_pendingImages;
  }

  QString errorString() const override { return m_error; }

private:
  void Finish(const QImage& image)
  {
    m_image = image;
    if (image.isNull())
      m_error = QStringLiteral("cannot load the image");
    Q_EMIT finished();
    m_done = true;
    --g_pendingImages;
  }

  QImage m_image;
  QString m_error;
  bool m_done{false};
};

} // namespace

void KODI::QTUI::RegisterNativeTypes(const char* uri)
{
  qmlRegisterType<CDirectoryModel>(uri, 1, 0, "DirectoryModel");
  qmlRegisterType<CMediaWindow>(uri, 1, 0, "MediaWindow");
  qmlRegisterUncreatableType<CActionEvent>(uri, 1, 0, "ActionEvent",
                                           QStringLiteral("delivered by Kodi.actionTriggered"));
}

void KODI::QTUI::SetInputWindowId(int windowId)
{
  g_inputWindow = windowId;
}

int KODI::QTUI::InputWindowId()
{
  return g_inputWindow;
}

int KODI::QTUI::PendingImages()
{
  return g_pendingImages;
}

// Kodi

CKodiNative::CKodiNative(QObject* parent) : CKodiSingleton(parent)
{
  g_native = this;
}

CKodiNative::~CKodiNative()
{
  if (g_native == this)
    g_native = nullptr;
}

CKodiNative* CKodiNative::Instance()
{
  return g_native;
}

bool CKodiNative::execute(const QString& builtin)
{
  IBackend* backend = Backend();
  return backend && backend->ExecuteBuiltin(g_inputWindow, builtin.toStdString());
}

QString CKodiNative::localize(int id)
{
  IBackend* backend = Backend();
  return backend ? QString::fromStdString(backend->Localize(id)) : QString();
}

bool CKodiNative::evaluate(const QString& condition)
{
  if (condition.trimmed().isEmpty())
    return true;
  IBackend* backend = Backend();
  if (!backend)
    return false;
  const int handle = backend->RegisterBool(g_inputWindow, condition.toStdString());
  return backend->GetBool(handle, ItemRef{});
}

QString CKodiNative::image(const QString& url)
{
  if (url.isEmpty())
    return {};
  return QStringLiteral("image://kodi/") + QString::fromLatin1(QUrl::toPercentEncoding(url));
}

#define QTUI_STATE_OBJECT(name, Getter) \
  QObject* CKodiNative::name() const \
  { \
    CStateHub* hub = CStateHub::Instance(); \
    return hub ? hub->Getter() : nullptr; \
  }
QTUI_STATE_OBJECT(windows, Windows)
QTUI_STATE_OBJECT(skin, Skin)
QTUI_STATE_OBJECT(library, Library)
QTUI_STATE_OBJECT(clock, Clock)
QTUI_STATE_OBJECT(weather, Weather)
QTUI_STATE_OBJECT(system, System)
QTUI_STATE_OBJECT(addons, Addons)
QTUI_STATE_OBJECT(volume, Volume)
QTUI_STATE_OBJECT(player, Player)
QTUI_STATE_OBJECT(settings, Settings)
#undef QTUI_STATE_OBJECT

bool CKodiNative::TriggerAction(int id,
                                const QString& name,
                                unsigned int holdTime,
                                const QString& text)
{
  CActionEvent action(id, name, g_inputWindow, static_cast<int>(holdTime), text);
  Q_EMIT actionTriggered(&action);
  return action.accepted();
}

// Image provider

CKodiImageProvider::CKodiImageProvider(IBackend* backend)
  : m_backend(backend), m_pool(new QThreadPool)
{
  m_pool->setMaxThreadCount(2);
}

CKodiImageProvider::~CKodiImageProvider()
{
  m_pool->clear();
  m_pool->waitForDone();
  delete m_pool;
}

QQuickImageResponse* CKodiImageProvider::requestImageResponse(const QString& id,
                                                              const QSize& requestedSize)
{
  // Qt hands the id over partly decoded; it never decodes %25, so decoding the rest is exact.
  const QString url = QUrl::fromPercentEncoding(id.toUtf8());
  return new CImageResponse(m_backend, m_pool, url, requestedSize);
}

#include "QtUiNative.moc"
