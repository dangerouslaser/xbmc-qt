/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiTexture.h"

#include "QtUiBackend.h"
#include "QtUiContext.h"
#include "QtUiMaterial.h"
#include "QtUiShaders.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <QtCore/QVariantAnimation>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGGeometry>
#include <QtQuick/QSGGeometryNode>
#include <QtQuick/QSGMaterial>
#include <QtQuick/QSGMaterialShader>
#include <QtQuick/QSGTexture>
#include <rhi/qshader.h>

using namespace KODI::QTUI;

namespace
{

// Unused failures are kept too, so that a missing texture is not looked for every frame.
constexpr size_t MAX_UNUSED_ENTRIES = 512;

using Vertex = STextureVertex;

QShader EmbeddedShader(const unsigned char* data, size_t size)
{
  return QShader::fromSerialized(
      QByteArray::fromRawData(reinterpret_cast<const char*>(data), static_cast<qsizetype>(size)));
}

class CTextureShader : public QSGMaterialShader
{
public:
  CTextureShader()
  {
    static const QShader vertex = EmbeddedShader(texture_vert_qsb, sizeof(texture_vert_qsb));
    static const QShader fragment = EmbeddedShader(texture_frag_qsb, sizeof(texture_frag_qsb));
    setShader(VertexStage, vertex);
    setShader(FragmentStage, fragment);
  }

  bool updateUniformData(RenderState& state, QSGMaterial*, QSGMaterial*) override
  {
    QByteArray* buffer = state.uniformData();
    bool changed = false;
    if (state.isMatrixDirty())
    {
      std::memcpy(buffer->data(), state.combinedMatrix().constData(), 64);
      changed = true;
    }
    if (state.isOpacityDirty())
    {
      const float opacity = state.opacity();
      std::memcpy(buffer->data() + 64, &opacity, 4);
      changed = true;
    }
    return changed;
  }

  void updateSampledImage(RenderState& state,
                          int,
                          QSGTexture** texture,
                          QSGMaterial* newMaterial,
                          QSGMaterial*) override
  {
    QSGTexture* t = static_cast<CTextureMaterial*>(newMaterial)->texture;
    t->commitTextureOperations(state.rhi(), state.resourceUpdateBatch());
    *texture = t;
  }
};

class CEraseShader : public QSGMaterialShader
{
public:
  CEraseShader()
  {
    static const QShader vertex = EmbeddedShader(erase_vert_qsb, sizeof(erase_vert_qsb));
    static const QShader fragment = EmbeddedShader(erase_frag_qsb, sizeof(erase_frag_qsb));
    setShader(VertexStage, vertex);
    setShader(FragmentStage, fragment);
    setFlag(UpdatesGraphicsPipelineState);
  }

  bool updateUniformData(RenderState& state, QSGMaterial*, QSGMaterial*) override
  {
    QByteArray* buffer = state.uniformData();
    bool changed = false;
    if (state.isMatrixDirty())
    {
      std::memcpy(buffer->data(), state.combinedMatrix().constData(), 64);
      changed = true;
    }
    if (state.isOpacityDirty())
    {
      const float opacity = state.opacity();
      std::memcpy(buffer->data() + 64, &opacity, 4);
      changed = true;
    }
    return changed;
  }

  bool updateGraphicsPipelineState(RenderState&,
                                   GraphicsPipelineState* ps,
                                   QSGMaterial*,
                                   QSGMaterial*) override
  {
    // destination times (1 - alpha), colour and alpha alike
    ps->blendEnable = true;
    ps->srcColor = GraphicsPipelineState::Zero;
    ps->dstColor = GraphicsPipelineState::OneMinusSrcAlpha;
    ps->separateBlendFactors = false;
    return true;
  }
};

} // namespace

QSGMaterialType* CEraseMaterial::type() const
{
  static QSGMaterialType type;
  return &type;
}

QSGMaterialShader* CEraseMaterial::createShader(QSGRendererInterface::RenderMode) const
{
  return new CEraseShader;
}

const QSGGeometry::AttributeSet& KODI::QTUI::TextureVertexAttributes()
{
  static const QSGGeometry::Attribute attributes[] = {
      QSGGeometry::Attribute::createWithAttributeType(0, 2, QSGGeometry::FloatType,
                                                      QSGGeometry::PositionAttribute),
      QSGGeometry::Attribute::createWithAttributeType(1, 2, QSGGeometry::FloatType,
                                                      QSGGeometry::TexCoordAttribute),
      QSGGeometry::Attribute::createWithAttributeType(2, 4, QSGGeometry::UnsignedByteType,
                                                      QSGGeometry::ColorAttribute),
  };
  static const QSGGeometry::AttributeSet set = {3, sizeof(STextureVertex), attributes};
  return set;
}

QSGMaterialType* CTextureMaterial::type() const
{
  static QSGMaterialType type;
  return &type;
}

QSGMaterialShader* CTextureMaterial::createShader(QSGRendererInterface::RenderMode) const
{
  return new CTextureShader;
}

int CTextureMaterial::compare(const QSGMaterial* other) const
{
  const qint64 a = texture->comparisonKey();
  const qint64 b = static_cast<const CTextureMaterial*>(other)->texture->comparisonKey();
  return a < b ? -1 : (a > b ? 1 : 0);
}

namespace
{

// One texture drawn by a Texture item; a second one is drawn under it while crossfading.
class CLayerNode : public QSGGeometryNode
{
public:
  CLayerNode()
  {
    m_geometry.setDrawingMode(QSGGeometry::DrawTriangles);
    setMaterial(&m_material);
    setGeometry(&m_geometry);
  }

  void SetTexture(QSGTexture* texture)
  {
    if (m_material.texture == texture)
      return;
    m_material.texture = texture;
    markDirty(DirtyMaterial);
  }

  QSGGeometry& Geometry() { return m_geometry; }

private:
  CTextureMaterial m_material;
  QSGGeometry m_geometry{TextureVertexAttributes(), 0, 0, QSGGeometry::UnsignedShortType};
};

class CTextureNode : public QSGNode
{
public:
  CLayerNode* layers[2]{};

  CLayerNode* Layer(int index)
  {
    if (!layers[index])
    {
      layers[index] = new CLayerNode;
      if (index == 0)
        prependChildNode(layers[index]);
      else
        appendChildNode(layers[index]);
    }
    return layers[index];
  }

  void RemoveLayer(int index)
  {
    if (!layers[index])
      return;
    removeChildNode(layers[index]);
    delete layers[index];
    layers[index] = nullptr;
  }
};

double Align(double space, int align)
{
  return align < 0 ? 0.0 : (align > 0 ? space : space / 2);
}

struct SDrawParams
{
  double width;
  double height;
  CTextureItem::Aspect aspect;
  int alignX;
  int alignY;
  const qreal* borders;
  bool flipX;
  bool flipY;
  QColor diffuse;
  float alpha;
};

/*!
 * Lay a texture of \p textureSize out in the item as Kodi does: place the whole
 * image for the aspect ratio, clip it to the item, then split it in nine where
 * it has borders. Borders keep their size in texture pixels.
 */
bool BuildGeometry(QSGGeometry& geometry,
                   const SDrawParams& p,
                   const QSize& textureSize,
                   const QRectF& subRect)
{
  const double tw = textureSize.width();
  const double th = textureSize.height();
  if (tw <= 0 || th <= 0 || p.width <= 0 || p.height <= 0)
    return false;

  double dx = 0;
  double dy = 0;
  double dw = p.width;
  double dh = p.height;
  switch (p.aspect)
  {
    case CTextureItem::Stretch:
      break;
    case CTextureItem::Keep:
    case CTextureItem::Scale:
    {
      const double sx = p.width / tw;
      const double sy = p.height / th;
      const double s = p.aspect == CTextureItem::Keep ? std::min(sx, sy) : std::max(sx, sy);
      dw = tw * s;
      dh = th * s;
      dx = Align(p.width - dw, p.alignX);
      dy = Align(p.height - dh, p.alignY);
      break;
    }
    case CTextureItem::Center:
      dw = tw;
      dh = th;
      dx = Align(p.width - dw, p.alignX);
      dy = Align(p.height - dh, p.alignY);
      break;
  }

  const double x0 = std::max(dx, 0.0);
  const double x1 = std::min(dx + dw, p.width);
  const double y0 = std::max(dy, 0.0);
  const double y1 = std::min(dy + dh, p.height);
  if (x1 <= x0 || y1 <= y0)
    return false;
  const double s0 = (x0 - dx) / dw * tw;
  const double s1 = (x1 - dx) / dw * tw;
  const double t0 = (y0 - dy) / dh * th;
  const double t1 = (y1 - dy) / dh * th;

  const bool nine = p.borders[0] > 0 || p.borders[1] > 0 || p.borders[2] > 0 || p.borders[3] > 0;
  const int n = nine ? 4 : 2;

  // Positions and texture coordinates along each axis, in item units and texture pixels.
  double xs[4];
  double ys[4];
  double us[4];
  double vs[4];
  auto axis = [nine](double* pos, double* tex, double p0, double p1, double t0, double t1,
                     double b0, double b1) {
    pos[0] = p0;
    tex[0] = t0;
    if (nine)
    {
      // As CGUITexture, borders keep their size: in an item smaller than them they overlap,
      // and the middle is drawn reversed between them.
      const double fitTex = std::min(1.0, b0 + b1 > 0 ? (t1 - t0) / (b0 + b1) : 1.0);
      pos[1] = p0 + b0;
      pos[2] = p1 - b1;
      tex[1] = t0 + b0 * fitTex;
      tex[2] = t1 - b1 * fitTex;
      pos[3] = p1;
      tex[3] = t1;
    }
    else
    {
      pos[1] = p1;
      tex[1] = t1;
    }
  };
  axis(xs, us, x0, x1, s0, s1, p.borders[0], p.borders[2]);
  axis(ys, vs, y0, y1, t0, t1, p.borders[1], p.borders[3]);

  const int vertexCount = n * n;
  const int indexCount = (n - 1) * (n - 1) * 6;
  if (geometry.vertexCount() != vertexCount || geometry.indexCount() != indexCount)
  {
    geometry.allocate(vertexCount, indexCount);
    quint16* index = geometry.indexDataAsUShort();
    for (int row = 0; row < n - 1; ++row)
    {
      for (int col = 0; col < n - 1; ++col)
      {
        const quint16 i = static_cast<quint16>(row * n + col);
        const quint16 quad[6] = {i,
                                 static_cast<quint16>(i + 1),
                                 static_cast<quint16>(i + n),
                                 static_cast<quint16>(i + 1),
                                 static_cast<quint16>(i + n + 1),
                                 static_cast<quint16>(i + n)};
        std::memcpy(index, quad, sizeof(quad));
        index += 6;
      }
    }
  }

  const float a = static_cast<float>(p.diffuse.alphaF()) * p.alpha;
  const auto channel = [a](float c) {
    return static_cast<unsigned char>(std::lround(std::clamp(c * a, 0.0f, 1.0f) * 255.0f));
  };
  const unsigned char r = channel(static_cast<float>(p.diffuse.redF()));
  const unsigned char g = channel(static_cast<float>(p.diffuse.greenF()));
  const unsigned char b = channel(static_cast<float>(p.diffuse.blueF()));
  const unsigned char alpha = channel(1.0f);

  Vertex* vertex = static_cast<Vertex*>(geometry.vertexData());
  for (int row = 0; row < n; ++row)
  {
    double v = vs[row] / th;
    if (p.flipY)
      v = 1.0 - v;
    v = subRect.y() + v * subRect.height();
    for (int col = 0; col < n; ++col)
    {
      double u = us[col] / tw;
      if (p.flipX)
        u = 1.0 - u;
      u = subRect.x() + u * subRect.width();
      *vertex++ = {static_cast<float>(xs[col]),
                   static_cast<float>(ys[row]),
                   static_cast<float>(u),
                   static_cast<float>(v),
                   r,
                   g,
                   b,
                   alpha};
    }
  }
  return true;
}

CTextureCache* Cache()
{
  SHostContext* context = HostContext();
  return context ? context->textures : nullptr;
}

} // namespace

// Cache

CTextureCache::CTextureCache(IBackend* backend, size_t budgetBytes)
  : m_backend(backend), m_budget(budgetBytes)
{
  m_pool.setMaxThreadCount(2);
}

CTextureCache::~CTextureCache()
{
  m_pool.clear();
  m_pool.waitForDone();
  Clear();
}

STextureEntry* CTextureCache::Acquire(const QString& source,
                                      const QSize& request,
                                      CTextureItem* client)
{
  STextureEntry* exact = nullptr;
  STextureEntry* larger = nullptr;
  for (auto it = m_bySource.constFind(source); it != m_bySource.constEnd() && it.key() == source;
       ++it)
  {
    STextureEntry* e = *it;
    // Failures do not depend on size, and an image loaded at its own size fits every request.
    if (e->state == STextureEntry::State::Failed ||
        (e->state == STextureEntry::State::Ready && !e->reduced))
    {
      exact = e;
      break;
    }
    if (e->request == request)
      exact = e;
    else if (e->state == STextureEntry::State::Ready && !request.isEmpty() &&
             e->request.width() >= request.width() && e->request.height() >= request.height())
      larger = e;
  }

  STextureEntry* entry = exact ? exact : larger;
  if (!entry)
  {
    auto owned = std::make_unique<STextureEntry>();
    entry = owned.get();
    entry->id = m_nextId++;
    entry->source = source;
    entry->request = request;
    m_entries.emplace(entry->id, std::move(owned));
    m_bySource.insert(source, entry);
    ++m_unused;
    StartLoad(entry);
  }

  if (entry->refs++ == 0)
    --m_unused;
  if (entry->state == STextureEntry::State::Loading && client)
    entry->waiting.push_back(client);
  return entry;
}

void CTextureCache::StartLoad(STextureEntry* entry)
{
  ++m_loading;
  if (m_backend)
  {
    const uint64_t id = entry->id;
    m_pool.start(
        [this, id, url = entry->source.toStdString(), request = entry->request,
         backend = m_backend] {
        Image image;
        QImage result;
        if (backend->LoadImage(url, request.width(), request.height(), image) &&
            image.width > 0 && image.height > 0 &&
            image.bgra.size() >= static_cast<size_t>(image.width) * image.height * 4)
        {
          const QImage straight(image.bgra.data(), image.width, image.height, image.width * 4,
                                QImage::Format_ARGB32);
          result = straight.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
        }
        QMetaObject::invokeMethod(
            this, [this, id, result] { Loaded(id, result); }, Qt::QueuedConnection);
        });
  }
  else
  {
    QMetaObject::invokeMethod(
        this, [this, id = entry->id] { Loaded(id, QImage()); }, Qt::QueuedConnection);
  }
}

void CTextureCache::Release(STextureEntry* entry, CTextureItem* client)
{
  auto& waiting = entry->waiting;
  auto it = std::find(waiting.begin(), waiting.end(), client);
  if (it != waiting.end())
    waiting.erase(it);
  entry->lastUse = m_frame;
  if (--entry->refs == 0)
    ++m_unused;
}

QSGTexture* CTextureCache::Texture(STextureEntry* entry, QQuickWindow* window)
{
  if (entry->state != STextureEntry::State::Ready)
    return nullptr;
  if (!entry->texture && window)
  {
    entry->texture = window->createTextureFromImage(entry->image, QQuickWindow::TextureCanUseAtlas);
    if (entry->texture)
    {
      ++m_uploads;
      m_uploadBytes += entry->image.sizeInBytes();
      entry->texture->setFiltering(QSGTexture::Linear);
      entry->image = QImage();
    }
  }
  return entry->texture;
}

void CTextureCache::Loaded(uint64_t id, const QImage& image)
{
  --m_loading;
  auto found = m_entries.find(id);
  if (found == m_entries.end())
    return;

  STextureEntry* entry = found->second.get();
  if (image.isNull())
  {
    entry->state = STextureEntry::State::Failed;
  }
  else
  {
    entry->state = STextureEntry::State::Ready;
    entry->image = image;
    entry->size = image.size();
    entry->reduced = (entry->request.width() > 0 && image.width() >= entry->request.width()) ||
                     (entry->request.height() > 0 && image.height() >= entry->request.height());
    m_bytes += static_cast<size_t>(image.width()) * image.height() * 4;
  }

  const std::vector<CTextureItem*> waiting = std::move(entry->waiting);
  entry->waiting.clear();
  for (CTextureItem* client : waiting)
    client->TextureReady(entry);
}

void CTextureCache::Erase(STextureEntry* entry)
{
  if (entry->state == STextureEntry::State::Ready)
    m_bytes -= static_cast<size_t>(entry->size.width()) * entry->size.height() * 4;
  if (entry->refs == 0)
    --m_unused;
  delete entry->texture;
  m_bySource.remove(entry->source, entry);
  m_entries.erase(entry->id);
}

void CTextureCache::Collect()
{
  ++m_frame;
  if (m_bytes <= m_budget && m_unused <= MAX_UNUSED_ENTRIES)
    return;

  // Entries released this frame may still be drawn by nodes not yet synced.
  std::vector<STextureEntry*> unused;
  for (auto& [id, entry] : m_entries)
  {
    if (entry->refs == 0 && entry->state != STextureEntry::State::Loading &&
        entry->lastUse + 1 < m_frame)
      unused.push_back(entry.get());
  }
  std::sort(unused.begin(), unused.end(),
            [](const STextureEntry* a, const STextureEntry* b) { return a->lastUse < b->lastUse; });
  for (STextureEntry* entry : unused)
  {
    if (m_bytes <= m_budget && m_unused <= MAX_UNUSED_ENTRIES)
      break;
    Erase(entry);
  }
}

void CTextureCache::ReleaseTextures()
{
  std::vector<STextureEntry*> unused;
  for (auto& [id, entry] : m_entries)
  {
    if (!entry->texture)
      continue;
    if (entry->refs == 0)
    {
      unused.push_back(entry.get());
      continue;
    }
    delete entry->texture;
    entry->texture = nullptr;
    // Only the device had its pixels.
    m_bytes -= static_cast<size_t>(entry->size.width()) * entry->size.height() * 4;
    entry->state = STextureEntry::State::Loading;
    StartLoad(entry.get());
  }
  for (STextureEntry* entry : unused)
    Erase(entry);
}

void CTextureCache::Wait(STextureEntry* entry, CTextureItem* client)
{
  auto& waiting = entry->waiting;
  if (std::find(waiting.begin(), waiting.end(), client) == waiting.end())
    waiting.push_back(client);
}

void CTextureCache::Clear()
{
  for (auto& [id, entry] : m_entries)
    delete entry->texture;
  m_entries.clear();
  m_bySource.clear();
  m_bytes = 0;
  m_unused = 0;
}

// Item

CTextureItem::CTextureItem(QQuickItem* parent) : QQuickItem(parent)
{
  setFlag(ItemHasContents, true);
}

CTextureItem::~CTextureItem()
{
  ReleaseEntry(m_pending);
  ReleaseEntry(m_current);
  ReleaseEntry(m_previous);
}

void CTextureItem::ReleaseEntry(STextureEntry*& entry)
{
  if (!entry)
    return;
  if (CTextureCache* cache = Cache())
    cache->Release(entry, this);
  entry = nullptr;
}

void CTextureItem::setSource(const QString& source)
{
  if (m_source == source)
    return;
  m_source = source;
  Q_EMIT sourceChanged();

  ReleaseEntry(m_pending);
  m_upgrade = false;
  if (m_source.isEmpty())
  {
    m_loadRequested = false;
    if (m_current)
    {
      if (m_fadeTime > 0 && m_current->state == STextureEntry::State::Ready)
      {
        ReleaseEntry(m_previous);
        std::swap(m_previous, m_current);
        StartFade();
      }
      else
      {
        ReleaseEntry(m_current);
      }
    }
    SetStatus(Null);
    SetSourceSize(QSize());
    update();
    return;
  }
  RequestLoad();
}

void CTextureItem::SetBorder(int index, qreal value)
{
  if (m_borders[index] == value)
    return;
  m_borders[index] = value;
  Q_EMIT bordersChanged();
  update();
}

void CTextureItem::setAspect(Aspect aspect)
{
  if (m_aspect == aspect)
    return;
  m_aspect = aspect;
  Q_EMIT aspectChanged();
  update();
}

void CTextureItem::setAlignX(int align)
{
  if (m_alignX == align)
    return;
  m_alignX = align;
  Q_EMIT alignChanged();
  update();
}

void CTextureItem::setAlignY(int align)
{
  if (m_alignY == align)
    return;
  m_alignY = align;
  Q_EMIT alignChanged();
  update();
}

void CTextureItem::setDiffuse(const QColor& color)
{
  if (m_diffuse == color)
    return;
  m_diffuse = color;
  Q_EMIT diffuseChanged();
  update();
}

void CTextureItem::setFadeTime(int ms)
{
  if (m_fadeTime == ms)
    return;
  m_fadeTime = ms;
  Q_EMIT fadeTimeChanged();
}

void CTextureItem::setFlipX(bool flip)
{
  if (m_flipX == flip)
    return;
  m_flipX = flip;
  Q_EMIT flipChanged();
  update();
}

void CTextureItem::setFlipY(bool flip)
{
  if (m_flipY == flip)
    return;
  m_flipY = flip;
  Q_EMIT flipChanged();
  update();
}

void CTextureItem::RequestLoad()
{
  m_loadRequested = true;
  if (m_pending == nullptr && m_current == nullptr)
    SetStatus(Loading);
  polish();
}

void CTextureItem::componentComplete()
{
  QQuickItem::componentComplete();
  if (m_loadRequested)
    polish();
}

void CTextureItem::itemChange(ItemChange change, const ItemChangeData& data)
{
  if (m_loadRequested && ((change == ItemSceneChange && data.window) ||
                          (change == ItemVisibleHasChanged && data.boolValue)))
    polish();
  QQuickItem::itemChange(change, data);
}

void CTextureItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry)
{
  QQuickItem::geometryChange(newGeometry, oldGeometry);
  if (newGeometry.size() == oldGeometry.size())
    return;
  update();

  // A texture loaded smaller than the file is loaded again when the item grows past it.
  if (m_current && m_current->reduced && !m_loadRequested)
  {
    const QSize wanted = RequestSize();
    const QSize& have = m_current->request;
    if (wanted.width() > have.width() * 5 / 4 || wanted.height() > have.height() * 5 / 4)
    {
      m_upgrade = true;
      RequestLoad();
    }
  }
}

QSize CTextureItem::RequestSize() const
{
  const bool nine = m_borders[0] > 0 || m_borders[1] > 0 || m_borders[2] > 0 || m_borders[3] > 0;
  if (nine || m_aspect == Center)
    return QSize();

  const QRectF scene = mapRectToScene(QRectF(0, 0, width(), height()));
  const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
  int w = static_cast<int>(std::ceil(scene.width() * dpr));
  int h = static_cast<int>(std::ceil(scene.height() * dpr));
  if (w <= 0 || h <= 0)
    return QSize();
  // Fill and crop need the image to cover the item whatever its aspect.
  if (m_aspect != Keep)
    w = h = std::max(w, h);
  const auto bucket = [](int v) { return (v + 63) / 64 * 64; };
  return QSize(bucket(w), bucket(h));
}

void CTextureItem::updatePolish()
{
  // Hidden items load when they are shown.
  if (!m_loadRequested || !isVisible())
    return;
  m_loadRequested = false;
  CTextureCache* cache = Cache();
  if (!cache || m_source.isEmpty())
    return;

  STextureEntry* entry = cache->Acquire(m_source, RequestSize(), this);
  ReleaseEntry(m_pending);
  m_pending = entry;
  if (entry->state != STextureEntry::State::Loading)
    Apply(entry);
}

void CTextureItem::TextureReady(STextureEntry* entry)
{
  if (entry == m_pending)
    Apply(entry);
  else
    update();
}

void CTextureItem::Apply(STextureEntry* entry)
{
  m_pending = nullptr;
  if (entry == m_current)
  {
    ReleaseEntry(entry);
    return;
  }

  const bool fade = m_fadeTime > 0 && !m_upgrade && entry->state == STextureEntry::State::Ready;
  if (fade && m_current && m_current->state == STextureEntry::State::Ready)
  {
    ReleaseEntry(m_previous);
    m_previous = m_current;
    m_current = nullptr;
  }
  ReleaseEntry(m_current);
  m_current = entry;
  m_upgrade = false;
  if (fade)
    StartFade();

  if (entry->state == STextureEntry::State::Ready)
  {
    SetSourceSize(entry->size);
    SetStatus(Ready);
  }
  else
  {
    SetSourceSize(QSize());
    SetStatus(Error);
  }
  update();
}

void CTextureItem::StartFade()
{
  if (!m_fade)
  {
    m_fade = new QVariantAnimation(this);
    m_fade->setStartValue(0.0f);
    m_fade->setEndValue(1.0f);
    connect(m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
      m_fadeProgress = value.toFloat();
      update();
    });
    connect(m_fade, &QVariantAnimation::finished, this, [this] {
      m_fadeProgress = 1.0f;
      ReleaseEntry(m_previous);
      update();
    });
  }
  m_fade->stop();
  m_fade->setDuration(m_fadeTime);
  m_fadeProgress = 0.0f;
  m_fade->start();
}

void CTextureItem::SetStatus(Status status)
{
  if (m_status == status)
    return;
  m_status = status;
  Q_EMIT statusChanged();
}

void CTextureItem::SetSourceSize(const QSize& size)
{
  if (m_sourceSize == size)
    return;
  m_sourceSize = size;
  setImplicitSize(size.width(), size.height());
  Q_EMIT sourceSizeChanged();
}

QSGNode* CTextureItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
{
  auto* node = static_cast<CTextureNode*>(oldNode);
  CTextureCache* cache = Cache();
  const bool fading = m_fade && m_fade->state() == QAbstractAnimation::Running;

  STextureEntry* entries[2] = {fading ? m_previous : nullptr, m_current};
  const float alphas[2] = {1.0f - m_fadeProgress, fading ? m_fadeProgress : 1.0f};
  SDrawParams params{width(), height(), m_aspect, m_alignX, m_alignY, m_borders,
                     m_flipX,  m_flipY,  m_diffuse, 1.0f};

  bool any = false;
  for (int i = 0; i < 2; ++i)
  {
    QSGTexture* texture =
        cache && entries[i] ? cache->Texture(entries[i], window()) : nullptr;
    if (!texture && cache && entries[i] &&
        entries[i]->state == STextureEntry::State::Loading)
      cache->Wait(entries[i], this);
    if (!texture || alphas[i] <= 0.0f || m_diffuse.alpha() == 0)
    {
      if (node)
        node->RemoveLayer(i);
      continue;
    }
    if (!node)
      node = new CTextureNode;
    CLayerNode* layer = node->Layer(i);
    params.alpha = alphas[i];
    if (!BuildGeometry(layer->Geometry(), params, entries[i]->size,
                       texture->normalizedTextureSubRect()))
    {
      node->RemoveLayer(i);
      continue;
    }
    layer->SetTexture(texture);
    layer->markDirty(QSGNode::DirtyGeometry);
    any = true;
  }

  if (!any)
  {
    delete node;
    return nullptr;
  }
  return node;
}
