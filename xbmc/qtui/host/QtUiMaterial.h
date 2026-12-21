/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <QtQuick/QSGGeometry>
#include <QtQuick/QSGMaterial>
#include <QtQuick/QSGTexture>

namespace KODI::QTUI
{

struct STextureVertex
{
  float x;
  float y;
  float u;
  float v;
  unsigned char r;
  unsigned char g;
  unsigned char b;
  unsigned char a;
};

//! The attributes of STextureVertex, for geometry drawn with CTextureMaterial.
const QSGGeometry::AttributeSet& TextureVertexAttributes();

//! A premultiplied texture times each vertex's premultiplied colour.
class CTextureMaterial : public QSGMaterial
{
public:
  CTextureMaterial() { setFlag(Blending); }

  QSGMaterialType* type() const override;
  QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override;
  int compare(const QSGMaterial* other) const override;

  QSGTexture* texture{nullptr};
};

//! Clears what is drawn under it, as much as its opacity: drawn with QSGGeometry's Point2D.
class CEraseMaterial : public QSGMaterial
{
public:
  CEraseMaterial() { setFlag(Blending); }

  QSGMaterialType* type() const override;
  QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override;
};

} // namespace KODI::QTUI
