/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include <QtCore/QMultiHash>
#include <QtCore/QObject>
#include <QtCore/QSize>
#include <QtCore/QThreadPool>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtQuick/QQuickItem>

class QQuickWindow;
class QSGTexture;
class QVariantAnimation;

namespace KODI::QTUI
{

class IBackend;
class CTextureItem;

struct STextureEntry
{
  enum class State
  {
    Loading,
    Ready,
    Failed,
  };

  uint64_t id{0};
  QString source;
  QSize request; //!< the bounds the image was loaded for; empty for its own size
  State state{State::Loading};
  QImage image; //!< premultiplied, until a scene graph texture is made of it
  QSize size;
  bool reduced{false}; //!< may have been loaded smaller than the file
  QSGTexture* texture{nullptr};
  int refs{0};
  uint64_t lastUse{0};
  std::vector<CTextureItem*> waiting;
};

/*!
 * \brief Textures of the scene, shared by source and size and loaded on worker threads.
 *
 * Unused textures stay until the cache exceeds its budget.
 */
class CTextureCache : public QObject
{
  Q_OBJECT

public:
  CTextureCache(IBackend* backend, size_t budgetBytes);
  ~CTextureCache() override;

  //! \param client told through TextureReady() when a loading entry is done
  STextureEntry* Acquire(const QString& source, const QSize& request, CTextureItem* client);
  void Release(STextureEntry* entry, CTextureItem* client);

  //! The entry's texture for the scene graph; made on first use.
  QSGTexture* Texture(STextureEntry* entry, QQuickWindow* window);

  //! Free unused textures over the budget. The scene's context must be current.
  void Collect();
  //! Free every texture. The scene's context must be current.
  void Clear();
  /*!
   * \brief Drop every scene graph texture, for a new graphics device; textures in use load
   * again, and the items waiting for them (Wait()) are updated when they are ready.
   */
  void ReleaseTextures();
  //! Tell \p client through TextureReady() when \p entry has loaded.
  void Wait(STextureEntry* entry, CTextureItem* client);

  bool IsLoading() const { return m_loading > 0; }
  size_t Bytes() const { return m_bytes; }
  size_t Count() const { return m_entries.size(); }
  size_t Unused() const { return m_unused; }
  //! Textures made since the last call and their bytes.
  std::pair<int, size_t> TakeUploads() { return {std::exchange(m_uploads, 0), std::exchange(m_uploadBytes, 0)}; }

private:
  void StartLoad(STextureEntry* entry);
  void Loaded(uint64_t id, const QImage& image);
  void Erase(STextureEntry* entry);

  IBackend* m_backend;
  size_t m_budget;
  QThreadPool m_pool;
  std::unordered_map<uint64_t, std::unique_ptr<STextureEntry>> m_entries;
  QMultiHash<QString, STextureEntry*> m_bySource;
  uint64_t m_nextId{1};
  uint64_t m_frame{0};
  int m_loading{0};
  size_t m_bytes{0};
  size_t m_unused{0};
  int m_uploads{0};
  size_t m_uploadBytes{0};
};

//! QML type Texture: a skin texture with Kodi's aspect ratios, borders and colour diffuse.
class CTextureItem : public QQuickItem
{
  Q_OBJECT
  Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
  Q_PROPERTY(qreal borderLeft READ borderLeft WRITE setBorderLeft NOTIFY bordersChanged)
  Q_PROPERTY(qreal borderTop READ borderTop WRITE setBorderTop NOTIFY bordersChanged)
  Q_PROPERTY(qreal borderRight READ borderRight WRITE setBorderRight NOTIFY bordersChanged)
  Q_PROPERTY(qreal borderBottom READ borderBottom WRITE setBorderBottom NOTIFY bordersChanged)
  Q_PROPERTY(Aspect aspect READ aspect WRITE setAspect NOTIFY aspectChanged)
  Q_PROPERTY(int alignX READ alignX WRITE setAlignX NOTIFY alignChanged)
  Q_PROPERTY(int alignY READ alignY WRITE setAlignY NOTIFY alignChanged)
  Q_PROPERTY(QColor diffuse READ diffuse WRITE setDiffuse NOTIFY diffuseChanged)
  Q_PROPERTY(int fadeTime READ fadeTime WRITE setFadeTime NOTIFY fadeTimeChanged)
  Q_PROPERTY(bool flipX READ flipX WRITE setFlipX NOTIFY flipChanged)
  Q_PROPERTY(bool flipY READ flipY WRITE setFlipY NOTIFY flipChanged)
  Q_PROPERTY(Status status READ status NOTIFY statusChanged)
  Q_PROPERTY(int sourceWidth READ sourceWidth NOTIFY sourceSizeChanged)
  Q_PROPERTY(int sourceHeight READ sourceHeight NOTIFY sourceSizeChanged)

public:
  enum Aspect
  {
    Stretch,
    Scale,
    Keep,
    Center,
  };
  Q_ENUM(Aspect)

  enum Status
  {
    Null,
    Ready,
    Loading,
    Error,
  };
  Q_ENUM(Status)

  explicit CTextureItem(QQuickItem* parent = nullptr);
  ~CTextureItem() override;

  QString source() const { return m_source; }
  void setSource(const QString& source);
  qreal borderLeft() const { return m_borders[0]; }
  void setBorderLeft(qreal value) { SetBorder(0, value); }
  qreal borderTop() const { return m_borders[1]; }
  void setBorderTop(qreal value) { SetBorder(1, value); }
  qreal borderRight() const { return m_borders[2]; }
  void setBorderRight(qreal value) { SetBorder(2, value); }
  qreal borderBottom() const { return m_borders[3]; }
  void setBorderBottom(qreal value) { SetBorder(3, value); }
  Aspect aspect() const { return m_aspect; }
  void setAspect(Aspect aspect);
  int alignX() const { return m_alignX; }
  void setAlignX(int align);
  int alignY() const { return m_alignY; }
  void setAlignY(int align);
  QColor diffuse() const { return m_diffuse; }
  void setDiffuse(const QColor& color);
  int fadeTime() const { return m_fadeTime; }
  void setFadeTime(int ms);
  bool flipX() const { return m_flipX; }
  void setFlipX(bool flip);
  bool flipY() const { return m_flipY; }
  void setFlipY(bool flip);
  Status status() const { return m_status; }
  int sourceWidth() const { return m_sourceSize.width(); }
  int sourceHeight() const { return m_sourceSize.height(); }

  //! A loading entry this item acquired or waits for is done.
  void TextureReady(STextureEntry* entry);

Q_SIGNALS:
  void sourceChanged();
  void bordersChanged();
  void aspectChanged();
  void alignChanged();
  void diffuseChanged();
  void fadeTimeChanged();
  void flipChanged();
  void statusChanged();
  void sourceSizeChanged();

protected:
  void componentComplete() override;
  void itemChange(ItemChange change, const ItemChangeData& data) override;
  void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
  void updatePolish() override;
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) override;

private:
  void SetBorder(int index, qreal value);
  void RequestLoad();
  QSize RequestSize() const;
  void Apply(STextureEntry* entry);
  void StartFade();
  void SetStatus(Status status);
  void SetSourceSize(const QSize& size);
  void ReleaseEntry(STextureEntry*& entry);

  QString m_source;
  qreal m_borders[4]{};
  Aspect m_aspect{Stretch};
  int m_alignX{0};
  int m_alignY{0};
  QColor m_diffuse{Qt::white};
  int m_fadeTime{0};
  bool m_flipX{false};
  bool m_flipY{false};
  Status m_status{Null};
  QSize m_sourceSize;

  STextureEntry* m_current{nullptr};
  STextureEntry* m_pending{nullptr};
  STextureEntry* m_previous{nullptr}; //!< fading out
  QVariantAnimation* m_fade{nullptr};
  float m_fadeProgress{1.0f};
  bool m_loadRequested{false};
  bool m_upgrade{false};
};

} // namespace KODI::QTUI
