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
#include <deque>
#include <mutex>

#include <QtCore/QRunnable>
#include <QtCore/QThreadPool>
#include <QtCore/QUrl>
#include <QtGui/QImage>
#include <QtQml/qqml.h>
#include <QtQuick/QQuickWindow>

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

// Uploaded as a texture of its own: the artwork's shader and mipmaps would
// copy it out of the atlas again.
class CImageTexture : public QQuickTextureFactory
{
public:
  explicit CImageTexture(const QImage& image) : m_image(image) {}

  QSGTexture* createTexture(QQuickWindow* window) const override
  {
    return window->createTextureFromImage(m_image);
  }
  QSize textureSize() const override { return m_image.size(); }
  int textureByteCount() const override { return static_cast<int>(m_image.sizeInBytes()); }
  QImage image() const override { return m_image; }

private:
  QImage m_image;
};

class CImageResponse;

// Uploads are what an image costs a frame, so decoded images wait here for
// AdmitImages(). The lock also keeps a response alive while it is admitted.
std::mutex g_admissionLock;
std::deque<CImageResponse*> g_admission;

// Enough for a poster, an episode thumbnail or a few icons in one frame.
constexpr size_t ADMISSION_BYTES = 1600 * 1024;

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

  ~CImageResponse() override
  {
    std::lock_guard lock(g_admissionLock);
    if (m_state == State::QUEUED)
      g_admission.erase(std::find(g_admission.begin(), g_admission.end(), this));
    else if (m_state != State::DONE)
      --g_pendingImages;
  }

  QQuickTextureFactory* textureFactory() const override
  {
    std::lock_guard lock(g_admissionLock);
    if (m_state == State::ADMITTED)
    {
      m_state = State::DONE;
      --g_pendingImages;
    }
    return m_image.isNull() ? nullptr : new CImageTexture(m_image);
  }

  QString errorString() const override { return m_error; }

  void cancel() override
  {
    std::lock_guard lock(g_admissionLock);
    m_cancelled = true;
    if (m_state != State::QUEUED)
      return;
    g_admission.erase(std::find(g_admission.begin(), g_admission.end(), this));
    m_state = State::DONE;
    m_image = QImage();
    QMetaObject::invokeMethod(this, [this] { Q_EMIT finished(); }, Qt::QueuedConnection);
  }

  size_t Bytes() const { return static_cast<size_t>(m_image.sizeInBytes()); }

  //! Called with g_admissionLock held.
  void Admit()
  {
    m_state = State::ADMITTED;
    ++g_pendingImages;
    Q_EMIT finished();
  }

private:
  enum class State
  {
    DECODING,
    QUEUED,
    ADMITTED,
    DONE
  };

  void Finish(const QImage& image)
  {
    {
      std::lock_guard lock(g_admissionLock);
      --g_pendingImages;
      if (!image.isNull() && !m_cancelled)
      {
        m_image = image;
        m_state = State::QUEUED;
        g_admission.push_back(this);
        return;
      }
      m_state = State::DONE;
    }
    if (image.isNull())
      m_error = QStringLiteral("cannot load the image");
    Q_EMIT finished();
  }

  QImage m_image;
  QString m_error;
  mutable State m_state{State::DECODING};
  bool m_cancelled{false};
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

int KODI::QTUI::QueuedImages()
{
  std::lock_guard lock(g_admissionLock);
  return static_cast<int>(g_admission.size());
}

SAdmitted KODI::QTUI::AdmitImages()
{
  SAdmitted admitted;
  std::lock_guard lock(g_admissionLock);
  while (!g_admission.empty())
  {
    CImageResponse* response = g_admission.front();
    if (admitted.images > 0 && admitted.bytes + response->Bytes() > ADMISSION_BYTES)
      break;
    g_admission.pop_front();
    ++admitted.images;
    admitted.bytes += response->Bytes();
    response->Admit();
  }
  return admitted;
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
