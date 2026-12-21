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
#include "QtUiLog.h"
#include "QtUiMaterial.h"
#include "QtUiModel.h"
#include "QtUiState.h"
#include "QtUiTv.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <cmath>
#include <cstdio>
#include <deque>
#include <list>
#include <mutex>
#include <unordered_map>

#include <QtCore/QRunnable>
#include <QtCore/QThreadPool>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtQml/qqml.h>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGGeometryNode>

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

// Image tones: a grid of cells over each decoded image, so that QML can
// fit what it draws over an image to what is under it.

constexpr int TONE_GRID = 16;
constexpr int TONE_BINS = 64;
constexpr size_t TONES_KEPT = 512;

struct SToneCell
{
  // Mean linear colour, weighted by alpha, the alpha's sum and the samples taken.
  float r{0}, g{0}, b{0}, weight{0}, samples{0};
  // The relative luminance 95% of the cell's opaque pixels are at or under.
  float peak{0};
};

using Tone = std::array<SToneCell, TONE_GRID * TONE_GRID>;

std::mutex g_toneLock;
std::list<std::pair<std::string, Tone>> g_tones; // most recent first
std::unordered_map<std::string, std::list<std::pair<std::string, Tone>>::iterator> g_toneIndex;

float Linear(float v)
{
  return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

float Encoded(float v)
{
  v = std::clamp(v, 0.0f, 1.0f);
  return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}

Tone MeasureTone(const Image& image)
{
  static const std::array<float, 256> linear = []
  {
    std::array<float, 256> table;
    for (int i = 0; i < 256; ++i)
      table[i] = Linear(i / 255.0f);
    return table;
  }();
  // The bin of a linear luminance: binned as encoded, where steps are even to
  // the eye.
  constexpr int LUMINANCE_STEPS = 4096;
  static const std::array<uint8_t, LUMINANCE_STEPS> binOf = []
  {
    std::array<uint8_t, LUMINANCE_STEPS> table;
    for (int i = 0; i < LUMINANCE_STEPS; ++i)
      table[i] = static_cast<uint8_t>(std::min(
          TONE_BINS - 1, static_cast<int>(Encoded((i + 0.5f) / LUMINANCE_STEPS) * TONE_BINS)));
    return table;
  }();

  // About 128 samples along the short side, 8 or more across a cell: decoding
  // workers share the CPU, and on an APU its power and memory, with the GPU.
  const int step = std::max(1, std::min(image.width, image.height) / 128);
  Tone tone;
  std::vector<uint32_t> bins(tone.size() * TONE_BINS, 0);
  std::vector<uint32_t> opaque(tone.size(), 0);
  for (int y = 0; y < image.height; y += step)
  {
    const int row = y * TONE_GRID / image.height;
    const uint8_t* line = image.bgra.data() + static_cast<size_t>(y) * image.width * 4;
    for (int x = 0; x < image.width; x += step)
    {
      const uint8_t* px = line + x * 4;
      const int index = row * TONE_GRID + x * TONE_GRID / image.width;
      SToneCell& cell = tone[index];
      const float a = px[3] / 255.0f;
      const float r = linear[px[2]], g = linear[px[1]], b = linear[px[0]];
      cell.r += r * a;
      cell.g += g * a;
      cell.b += b * a;
      cell.weight += a;
      ++cell.samples;
      if (px[3] < 128)
        continue;
      const float l = 0.2126f * r + 0.7152f * g + 0.0722f * b;
      const int bin = binOf[std::min(LUMINANCE_STEPS - 1, static_cast<int>(l * LUMINANCE_STEPS))];
      ++bins[index * TONE_BINS + bin];
      ++opaque[index];
    }
  }
  for (size_t i = 0; i < tone.size(); ++i)
  {
    SToneCell& cell = tone[i];
    if (cell.weight > 0)
    {
      cell.r /= cell.weight;
      cell.g /= cell.weight;
      cell.b /= cell.weight;
    }
    uint32_t seen = 0;
    for (int bin = 0; bin < TONE_BINS; ++bin)
    {
      seen += bins[i * TONE_BINS + bin];
      if (seen * 20 >= opaque[i] * 19)
      {
        cell.peak = Linear(static_cast<float>(bin + 1) / TONE_BINS);
        break;
      }
    }
  }
  return tone;
}

void RecordTone(const std::string& url, const Image& image)
{
  Tone tone = MeasureTone(image);
  std::lock_guard lock(g_toneLock);
  if (auto it = g_toneIndex.find(url); it != g_toneIndex.end())
    g_tones.erase(it->second);
  g_tones.emplace_front(url, tone);
  g_toneIndex[url] = g_tones.begin();
  if (g_tones.size() > TONES_KEPT)
  {
    g_toneIndex.erase(g_tones.back().first);
    g_tones.pop_back();
  }
}

class CImageJob : public QObject, public QRunnable
{
  Q_OBJECT

public:
  CImageJob(IBackend* backend,
            const QString& url,
            const QSize& size,
            std::shared_ptr<std::atomic<bool>> started)
    : m_backend(backend), m_url(url.toStdString()), m_size(size), m_started(std::move(started))
  {
  }

  void run() override
  {
    *m_started = true;
    QImage result;
    Image image;
    if (m_backend &&
        m_backend->LoadImage(m_url, std::max(0, m_size.width()), std::max(0, m_size.height()),
                             image) &&
        image.width > 0 && image.height > 0 &&
        image.bgra.size() >= static_cast<size_t>(image.width) * image.height * 4)
    {
      RecordTone(m_url, image);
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
  //! Once set, the pool no longer holds the job; it deletes it after run().
  std::shared_ptr<std::atomic<bool>> m_started;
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
    : m_pool(pool), m_url(url)
  {
    ++g_pendingImages;
    m_job = new CImageJob(backend, url, size, m_started);
    // Queued to this response's thread; dropped if the response went first.
    connect(m_job, &CImageJob::Done, this, &CImageResponse::Finish, Qt::QueuedConnection);
    pool->start(m_job);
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

  //! An image no longer wanted is not decoded, unless its decode began, nor uploaded.
  void cancel() override
  {
    std::lock_guard lock(g_admissionLock);
    m_cancelled = true;
    if (m_state == State::DECODING && !*m_started && m_pool->tryTake(m_job))
    {
      delete m_job;
      --g_pendingImages;
    }
    else if (m_state == State::QUEUED)
      g_admission.erase(std::find(g_admission.begin(), g_admission.end(), this));
    else
      return;
    m_job = nullptr;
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
      m_error = QStringLiteral("cannot load ") + m_url;
    Q_EMIT finished();
  }

  QThreadPool* m_pool;
  QString m_url;
  CImageJob* m_job{nullptr}; //!< only while m_started is unset
  std::shared_ptr<std::atomic<bool>> m_started{std::make_shared<std::atomic<bool>>(false)};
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
  qmlRegisterUncreatableType<CMediaLevel>(uri, 1, 0, "MediaLevel",
                                          QStringLiteral("a level of MediaWindow.levels"));
  qmlRegisterType<CWindowItems>(uri, 1, 0, "WindowItems");
  qmlRegisterType<CTvModel>(uri, 1, 0, "TvModel");
  qmlRegisterType<CImageAdmission>(uri, 1, 0, "ImageAdmission");
  qmlRegisterType<CVideoArea>(uri, 1, 0, "VideoArea");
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

// VideoArea

CVideoArea::CVideoArea(QQuickItem* parent) : QQuickItem(parent)
{
}

CVideoArea::~CVideoArea()
{
  if (SHostContext* context = HostContext())
    std::erase(context->videoAreas, this);
}

void CVideoArea::componentComplete()
{
  QQuickItem::componentComplete();
  m_windowId = WindowIdOf(this);
  if (SHostContext* context = HostContext())
    context->videoAreas.push_back(this);
}

void CVideoArea::setActive(bool active)
{
  if (m_active == active)
    return;
  m_active = active;
  Q_EMIT activeChanged();
  // Nothing drawn changes: a polish has the host draw and report it.
  polish();
  // unless it erases
  if (m_erase)
    update();
}

void CVideoArea::setErase(bool erase)
{
  if (m_erase == erase)
    return;
  m_erase = erase;
  Q_EMIT eraseChanged();
  if (erase)
    setFlag(ItemHasContents);
  update();
}

void CVideoArea::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
  QQuickItem::geometryChange(newGeometry, oldGeometry);
  if (m_erase && newGeometry.size() != oldGeometry.size())
    update();
}

QSGNode* CVideoArea::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
  if (!m_erase || !m_active || width() <= 0 || height() <= 0)
  {
    delete old;
    return nullptr;
  }
  auto* node = static_cast<QSGGeometryNode*>(old);
  if (!node)
  {
    node = new QSGGeometryNode;
    node->setGeometry(new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 4));
    node->setFlag(QSGNode::OwnsGeometry);
    node->setMaterial(new CEraseMaterial);
    node->setFlag(QSGNode::OwnsMaterial);
  }
  QSGGeometry::updateRectGeometry(node->geometry(), boundingRect());
  node->markDirty(QSGNode::DirtyGeometry);
  return node;
}

void CVideoArea::Ignored()
{
  if (m_ignored)
    return;
  m_ignored = true;
  Log(LogLevel::WARNING, "window " + std::to_string(m_windowId) +
                             " has more than one VideoArea in effect; one is not used");
}

// ImageAdmission

CImageAdmission::CImageAdmission(QQuickItem* parent) : QQuickItem(parent)
{
}

void CImageAdmission::setLimit(int limit)
{
  limit = std::max(1, limit);
  if (limit == m_limit)
    return;
  m_limit = limit;
  Q_EMIT limitChanged();
}

void CImageAdmission::request(QObject* item)
{
  if (!item || std::find(m_waiting.begin(), m_waiting.end(), item) != m_waiting.end())
    return;
  if (const QString image = item->property("image").toString(); m_seen.contains(image))
  {
    item->setProperty("admittedFor", image);
    item->setProperty("admitted", true);
    return;
  }
  item->setProperty("admitted", false);
  m_waiting.emplace_back(item);
  if (QQuickWindow* frames = window())
    frames->update();
  Q_EMIT waitingChanged();
}

void CImageAdmission::release(QObject* item)
{
  if (!item)
    return;
  withdraw(item);
  item->setProperty("admitted", false);
}

void CImageAdmission::withdraw(QObject* item)
{
  if (const auto it = std::find(m_waiting.begin(), m_waiting.end(), item); it != m_waiting.end())
  {
    m_waiting.erase(it);
    Q_EMIT waitingChanged();
  }
}

void CImageAdmission::itemChange(ItemChange change, const ItemChangeData& data)
{
  if (change == ItemSceneChange)
  {
    disconnect(m_frames);
    if (data.window)
      m_frames = connect(data.window, &QQuickWindow::afterAnimating, this, &CImageAdmission::Admit);
  }
  QQuickItem::itemChange(change, data);
}

void CImageAdmission::Admit()
{
  std::erase_if(m_waiting, [](const QPointer<QObject>& item) { return !item; });
  if (m_waiting.empty())
    return;
  // the frames that bring in the images in flight admit more
  const int room = m_limit - PendingImages() - QueuedImages();
  if (room <= 0)
    return;
  const size_t count = std::min(m_waiting.size(), static_cast<size_t>(room));
  std::vector<std::pair<double, QObject*>> order;
  order.reserve(m_waiting.size());
  for (const QPointer<QObject>& item : m_waiting)
    order.emplace_back(item->property("priority").toDouble(), item.data());
  std::ranges::partial_sort(order, order.begin() + count,
                            [](const auto& a, const auto& b) { return a.first < b.first; });
  for (size_t i = 0; i < count; ++i)
  {
    std::erase(m_waiting, order[i].second);
    const QString image = order[i].second->property("image").toString();
    Remember(image);
    order[i].second->setProperty("admittedFor", image);
    order[i].second->setProperty("admitted", true);
  }
  // the next frame admits more, if the images admitted are not in flight (cached, or none)
  if (!m_waiting.empty() && window())
    window()->update();
  Q_EMIT waitingChanged();
}

void CImageAdmission::Remember(const QString& image)
{
  // about what Qt's pixmap cache keeps of posters
  constexpr size_t SEEN = 512;
  if (image.isEmpty() || m_seen.contains(image))
    return;
  m_seen.insert(image);
  m_seenOrder.push_back(image);
  if (m_seenOrder.size() > SEEN)
  {
    m_seen.remove(m_seenOrder.front());
    m_seenOrder.pop_front();
  }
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

void CKodiNative::SetSettling(bool settling)
{
  if (settling == m_settling)
    return;
  m_settling = settling;
  Q_EMIT settlingChanged();
}

bool CKodiNative::execute(const QString& builtin)
{
  IBackend* backend = Backend();
  return backend && backend->ExecuteBuiltin(g_inputWindow, builtin.toStdString());
}

QString CKodiNative::localize(int id)
{
  auto it = m_strings.constFind(id);
  if (it != m_strings.constEnd())
    return *it;
  if (m_allStrings)
    return {};
  IBackend* backend = Backend();
  if (!backend)
    return {};
  const QString text = QString::fromStdString(backend->Localize(id));
  m_strings.insert(id, text);
  return text;
}

bool CKodiNative::evaluate(const QString& condition)
{
  if (condition.trimmed().isEmpty())
    return true;
  IBackend* backend = Backend();
  if (!backend)
    return false;
  const int handle = BoolHandle(*backend, g_inputWindow, condition, nullptr);
  return backend->GetBool(handle, ItemRef{});
}

QString CKodiNative::image(const QString& url)
{
  if (url.isEmpty())
    return {};
  return QStringLiteral("image://kodi/") + QString::fromLatin1(QUrl::toPercentEncoding(url));
}

QVariant CKodiNative::imageTone(const QString& url, const QRectF& region) const
{
  std::lock_guard lock(g_toneLock);
  const auto it = g_toneIndex.find(url.toStdString());
  if (it == g_toneIndex.end())
    return {};
  const Tone& tone = it->second->second;

  // Every cell the region touches.
  const auto span = [](double from, double size)
  {
    const int first = std::clamp(static_cast<int>(std::floor(from * TONE_GRID)), 0, TONE_GRID - 1);
    const int last = std::clamp(static_cast<int>(std::ceil((from + size) * TONE_GRID)) - 1, first,
                                TONE_GRID - 1);
    return std::pair(first, last);
  };
  const auto [left, right] = span(region.x(), region.width());
  const auto [top, bottom] = span(region.y(), region.height());
  double r = 0, g = 0, b = 0, weight = 0, samples = 0, peak = 0;
  for (int row = top; row <= bottom; ++row)
  {
    for (int column = left; column <= right; ++column)
    {
      const SToneCell& cell = tone[row * TONE_GRID + column];
      r += cell.r * cell.weight;
      g += cell.g * cell.weight;
      b += cell.b * cell.weight;
      weight += cell.weight;
      samples += cell.samples;
      peak = std::max(peak, static_cast<double>(cell.peak));
    }
  }
  if (weight > 0)
  {
    r /= weight;
    g /= weight;
    b /= weight;
  }
  QVariantMap result;
  result[QStringLiteral("color")] =
      QColor::fromRgbF(Encoded(static_cast<float>(r)), Encoded(static_cast<float>(g)),
                       Encoded(static_cast<float>(b)));
  result[QStringLiteral("luminance")] = 0.2126 * r + 0.7152 * g + 0.0722 * b;
  result[QStringLiteral("peak")] = peak;
  result[QStringLiteral("cover")] = samples > 0 ? weight / samples : 0.0;
  return result;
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
