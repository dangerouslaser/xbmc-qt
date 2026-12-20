/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiSubtitles.h"

#include "QtUiMaterial.h"

#include <algorithm>

#include <QtGui/QImage>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGGeometryNode>

using namespace KODI::QTUI;

namespace
{

// Quads of one texture.
class CQuadsNode : public QSGGeometryNode
{
public:
  CQuadsNode(QSGTexture* texture, int quads)
    : m_geometry(TextureVertexAttributes(), quads * 4, quads * 6, QSGGeometry::UnsignedIntType)
  {
    m_geometry.setDrawingMode(QSGGeometry::DrawTriangles);
    m_material.texture = texture;
    setGeometry(&m_geometry);
    setMaterial(&m_material);
  }

  //! Quad \p i, from x0, y0 to x1, y1, of the texture's u0, v0 to u1, v1 (0 to 1), in a
  //! premultiplied colour.
  void Quad(int i, QRectF rect, QRectF texture, const uint8_t (&color)[4])
  {
    auto* vertex = static_cast<STextureVertex*>(m_geometry.vertexData()) + i * 4;
    const float xs[2] = {static_cast<float>(rect.left()), static_cast<float>(rect.right())};
    const float ys[2] = {static_cast<float>(rect.top()), static_cast<float>(rect.bottom())};
    const float us[2] = {static_cast<float>(texture.left()), static_cast<float>(texture.right())};
    const float vs[2] = {static_cast<float>(texture.top()), static_cast<float>(texture.bottom())};
    for (int corner = 0; corner < 4; ++corner)
      vertex[corner] = {xs[corner & 1], ys[corner >> 1], us[corner & 1], vs[corner >> 1],
                        color[0],       color[1],        color[2],       color[3]};
    auto* index = m_geometry.indexDataAsUInt() + i * 6;
    const uint32_t first = i * 4;
    for (const uint32_t corner : {0, 1, 2, 2, 1, 3})
      *index++ = first + corner;
  }

private:
  CTextureMaterial m_material;
  QSGGeometry m_geometry;
};

} // namespace

CSubtitleItem::CSubtitleItem()
{
  setFlag(ItemHasContents);
  setVisible(false);
}

CSubtitleItem::~CSubtitleItem()
{
  DropTextures();
}

void CSubtitleItem::Follow(const SubtitleState& state, uint32_t sequence, QQuickItem* window)
{
  if (window != parentItem())
  {
    setParentItem(window);
    if (window && window->childItems().first() != this)
      stackBefore(window->childItems().first());
  }
  if (window)
    setSize(window->size());
  if (m_followed && sequence == m_sequence)
    return;
  m_followed = true;
  m_sequence = sequence;
  m_state = state;
  setVisible(m_state.drawn && !m_state.items.empty());
  update();
}

const std::vector<QSGTexture*>& CSubtitleItem::Textures(
    const std::shared_ptr<const SubtitleLook>& look)
{
  SLookTextures& entry = m_textures[look.get()];
  if (entry.look)
    return entry.textures;
  entry.look = look;
  if (look->argb)
  {
    // wraps the pixels; the upload is their only copy
    const QImage image(reinterpret_cast<const uchar*>(look->argb), look->width, look->height,
                       look->width * 4, QImage::Format_ARGB32_Premultiplied);
    entry.textures.push_back(window()->createTextureFromImage(image));
  }
  for (const SubtitleLook::Atlas& atlas : look->atlases)
  {
    // white at the glyphs' coverage, which the quads' colour tints
    QImage image(atlas.width, atlas.height, QImage::Format_RGBA8888_Premultiplied);
    for (int y = 0; y < atlas.height; ++y)
    {
      const uint8_t* alpha = atlas.alpha + y * atlas.width;
      auto* line = reinterpret_cast<uint32_t*>(image.scanLine(y));
      for (int x = 0; x < atlas.width; ++x)
        line[x] = alpha[x] * 0x01010101u;
    }
    entry.textures.push_back(window()->createTextureFromImage(image));
  }
  for (QSGTexture* texture : entry.textures)
    texture->setFiltering(QSGTexture::Linear);
  return entry.textures;
}

QSGNode* CSubtitleItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
  QSGNode* root = old ? old : new QSGNode;
  while (QSGNode* child = root->firstChild())
  {
    root->removeChildNode(child);
    delete child;
  }
  if (m_state.screenWidth <= 0 || m_state.screenHeight <= 0)
    return root;

  // screen pixels to the window's
  const double sx = width() / m_state.screenWidth;
  const double sy = height() / m_state.screenHeight;
  for (const SubtitleState::Placed& placed : m_state.items)
  {
    const std::vector<QSGTexture*>& textures = Textures(placed.look);
    const SubtitleLook& look = *placed.look;
    if (look.argb)
    {
      auto* node = new CQuadsNode(textures.front(), 1);
      node->Quad(0,
                 QRectF(placed.x * sx, placed.y * sy, placed.width * sx, placed.height * sy),
                 QRectF(0, 0, 1, 1), {255, 255, 255, 255});
      root->appendChildNode(node);
      continue;
    }
    for (size_t page = 0; page < look.atlases.size(); ++page)
    {
      const SubtitleLook::Atlas& atlas = look.atlases[page];
      if (atlas.glyphs.empty())
        continue;
      auto* node = new CQuadsNode(textures[page], static_cast<int>(atlas.glyphs.size()));
      for (size_t i = 0; i < atlas.glyphs.size(); ++i)
      {
        const SubtitleLook::Glyph& g = atlas.glyphs[i];
        const auto premultiplied = [&g](uint8_t c)
        { return static_cast<uint8_t>((c * g.a + 127) / 255); };
        node->Quad(static_cast<int>(i),
                   QRectF((placed.x + placed.width * g.x) * sx, (placed.y + placed.height * g.y) * sy,
                          placed.width * g.width * sx, placed.height * g.height * sy),
                   QRectF(static_cast<double>(g.u) / atlas.width,
                          static_cast<double>(g.v) / atlas.height,
                          static_cast<double>(g.width) / atlas.width,
                          static_cast<double>(g.height) / atlas.height),
                   {premultiplied(g.r), premultiplied(g.g), premultiplied(g.b), g.a});
      }
      root->appendChildNode(node);
    }
  }

  // the looks no longer shown
  std::erase_if(m_textures,
                [this](auto& entry)
                {
                  if (std::ranges::any_of(m_state.items, [&entry](const auto& placed)
                                          { return placed.look.get() == entry.first; }))
                    return false;
                  for (QSGTexture* texture : entry.second.textures)
                    delete texture;
                  return true;
                });
  return root;
}

void CSubtitleItem::releaseResources()
{
  DropTextures();
}

void CSubtitleItem::DropTextures()
{
  for (auto& [look, entry] : m_textures)
  {
    for (QSGTexture* texture : entry.textures)
      delete texture;
  }
  m_textures.clear();
}
