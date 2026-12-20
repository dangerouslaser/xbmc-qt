/*
 *      Initial code sponsored by: Voddler Inc (voddler.com)
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "OverlayRenderer.h"

#include "OverlayRendererUtil.h"
#include "OverlaySnapshot.h"
#include "ServiceBroker.h"
#include "application/ApplicationComponents.h"
#include "application/ApplicationPlayer.h"
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlay.h"
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlayImage.h"
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlayLibass.h"
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlaySpu.h"
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlayStereoUtils.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIWindowManager.h"
#include "settings/DisplaySettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "windowing/GraphicContext.h"
#include "windowing/WinSystem.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <utility>

using namespace KODI;
using namespace OVERLAY;

COverlay::COverlay()
{
  m_x = 0.0f;
  m_y = 0.0f;
  m_width = 0.0f;
  m_height = 0.0f;
  m_type = TYPE_NONE;
  m_align = ALIGN_SCREEN;
  m_pos = POSITION_RELATIVE;
}

COverlay::~COverlay() = default;

void COverlay::PlaceImage(const CDVDOverlayImage& o, const CRect& rSource)
{
  if (o.source_width > 0 && o.source_height > 0)
  {
    m_pos = POSITION_RELATIVE;
    m_x = (0.5f * o.width + o.x) / o.source_width;
    m_y = (0.5f * o.height + o.y) / o.source_height;

    const float subRatio{static_cast<float>(o.source_width) / o.source_height};
    const float vidRatio{rSource.Width() / rSource.Height()};

    // We always consider aligning 4/3 subtitles to the video,
    // for example SD DVB subtitles (4/3) must be stretched on fullhd video

    if (std::fabs(subRatio - vidRatio) < 0.001f || IsSquareResolution(subRatio))
    {
      m_align = ALIGN_VIDEO;
      m_width = static_cast<float>(o.width) / o.source_width;
      m_height = static_cast<float>(o.height) / o.source_height;
    }
    else
    {
      // We should have a re-encoded/cropped (removed black bars) video source.
      // Then we cannot align to video otherwise the subtitles will be deformed
      // better align to screen by keeping the aspect-ratio.
      m_align = ALIGN_SCREEN_AR;
      m_width = static_cast<float>(o.width);
      m_height = static_cast<float>(o.height);
      m_source_width = static_cast<float>(o.source_width);
      m_source_height = static_cast<float>(o.source_height);
    }
  }
  else
  {
    m_align = ALIGN_VIDEO;
    m_pos = POSITION_ABSOLUTE;
    m_x = static_cast<float>(o.x);
    m_y = static_cast<float>(o.y);
    m_width = static_cast<float>(o.width);
    m_height = static_cast<float>(o.height);
  }
}

void COverlay::PlaceSpu(const CDVDOverlaySpu& o, int min_x, int max_x, int min_y, int max_y)
{
  m_align = ALIGN_VIDEO;
  m_pos = POSITION_ABSOLUTE;
  m_x = static_cast<float>(min_x + o.x);
  m_y = static_cast<float>(min_y + o.y);
  m_width = static_cast<float>(max_x - min_x);
  m_height = static_cast<float>(max_y - min_y);
}

void OVERLAY::MarkDirty()
{
  CServiceBroker::GetGUI()->GetWindowManager().MarkDirty();
}

unsigned int CRenderer::m_textureid = 1;

CRenderer::CRenderer()
{
  CServiceBroker::GetSettingsComponent()->GetSubtitlesSettings()->RegisterObserver(this);
}

CRenderer::~CRenderer()
{
  CServiceBroker::GetSettingsComponent()->GetSubtitlesSettings()->UnregisterObserver(this);
  Flush();
}

void CRenderer::AddOverlay(std::shared_ptr<CDVDOverlay> o, double pts, int index)
{
  std::unique_lock lock(m_section);

  SElement   e;
  e.pts = pts;
  e.overlay_dvd = std::move(o);
  m_buffers[index].push_back(e);
}

void CRenderer::Release(std::vector<SElement>& list)
{
  list.clear();
}

void CRenderer::UnInit()
{
  if (m_saveSubtitlePosition)
  {
    m_saveSubtitlePosition = false;
    CDisplaySettings::GetInstance().UpdateCalibrations();
    CServiceBroker::GetSettingsComponent()->GetSettings()->Save();
  }

  Flush();
}

void CRenderer::Flush()
{
  std::unique_lock lock(m_section);

  for(std::vector<SElement>& buffer : m_buffers)
    Release(buffer);

  Reset();
}

void CRenderer::Reset()
{
  ReleaseCache();
  m_subtitlePosition = 0;
  m_subtitlePosResInfo = -1;
}

void CRenderer::Release(int idx)
{
  std::unique_lock lock(m_section);
  Release(m_buffers[idx]);
}

void CRenderer::ReleaseCache()
{
  m_textureCache.clear();
  m_snapshots.clear();
  m_textureid++;
}

void CRenderer::ReleaseUnused()
{
  for (auto it = m_textureCache.begin(); it != m_textureCache.end(); )
  {
    bool found = false;
    for (auto& buffer : m_buffers)
    {
      for (auto& dvdoverlay : buffer)
      {
        if (dvdoverlay.overlay_dvd && dvdoverlay.overlay_dvd->m_textureid == it->first)
        {
          found = true;
          break;
        }
      }
      if (found)
        break;
    }
    if (!found)
    {
      it = m_textureCache.erase(it);
    }
    else
      ++it;
  }
}

void CRenderer::Render(int idx, float depth)
{
  std::unique_lock lock(m_section);

  // during HDR composite the m_isHDROverlay overlays render via
  // RenderHDROverlays instead, except with native Dolby Vision GUI coverage:
  // there the GUI layer is composited by the engine, so PGS subtitles are drawn
  // into it like other subtitles (palette converted to sRGB)
  const bool hdrComposite = CServiceBroker::GetWinSystem()->IsHdrComposite() &&
                            !CServiceBroker::GetWinSystem()->UsesNativeGuiCoverage();
  const RenderStereoView stereoView =
      CServiceBroker::GetWinSystem()->GetGfxContext().GetStereoView();

  std::vector<SElement>& list = m_buffers[idx];
  for(std::vector<SElement>::iterator it = list.begin(); it != list.end(); ++it)
  {
    if (it->overlay_dvd)
    {
      std::shared_ptr<COverlay> o = Convert(*it);
      if (!o)
        continue;

      if (!KODI::VIDEO::SUBTITLES::ShouldRenderStereoOverlay(it->overlay_dvd->m_stereoView,
                                                             stereoView, m_stereomode))
        continue;

      if (!(hdrComposite && o->m_isHDROverlay))
        Render(o.get());
    }
  }

  ReleaseUnused();
}

// drawn onto the back buffer right after the video, bypassing the GUI
// FBO's sRGB->HDR conversion
void CRenderer::RenderHDROverlays(int idx)
{
  if (!CServiceBroker::GetWinSystem()->IsHdrComposite() ||
      CServiceBroker::GetWinSystem()->UsesNativeGuiCoverage())
    return;

  std::unique_lock lock(m_section);

  const RenderStereoView stereoView =
      CServiceBroker::GetWinSystem()->GetGfxContext().GetStereoView();

  std::vector<SElement>& list = m_buffers[idx];
  for (std::vector<SElement>::iterator it = list.begin(); it != list.end(); ++it)
  {
    if (it->overlay_dvd)
    {
      std::shared_ptr<COverlay> o = Convert(*it);
      if (!o || !o->m_isHDROverlay)
        continue;

      if (!KODI::VIDEO::SUBTITLES::ShouldRenderStereoOverlay(it->overlay_dvd->m_stereoView,
                                                             stereoView, m_stereomode))
        continue;

      Render(o.get());
    }
  }

  ReleaseUnused();
}

void CRenderer::Render(COverlay* o)
{
  SRenderState state = PlaceOverlay(*o);
  o->Render(state);
}

namespace
{
// Larger glyph atlases are split into pages.
constexpr int SNAPSHOT_ATLAS_SIZE = 4096;

uint32_t Premultiply(uint32_t px)
{
  const uint32_t a = (px >> PIXEL_ASHIFT) & 0xff;
  const auto channel = [px, a](int shift)
  { return ((((px >> shift) & 0xff) * a + 127) / 255) << shift; };
  return (a << PIXEL_ASHIFT) | channel(PIXEL_RSHIFT) | channel(PIXEL_GSHIFT) |
         channel(PIXEL_BSHIFT);
}

//! A subtitle's content and its placement, with nothing to draw it.
class COverlayContent : public COverlay
{
public:
  void Render(SRenderState&) override {}

  void Image(const CDVDOverlayImage& o, const CRect& rSource)
  {
    m_isHDROverlay = o.m_isHDROverlay;
    std::vector<uint32_t>& rgba = m_content->rgba;
    if (o.palette.empty())
    {
      rgba.resize(o.width * o.height);
      for (int y = 0; y < o.height; ++y)
      {
        const auto* row = reinterpret_cast<const uint32_t*>(o.pixels.data() + y * o.linesize);
        for (int x = 0; x < o.width; ++x)
          rgba[y * o.width + x] = Premultiply(row[x]);
      }
    }
    else
    {
      std::vector<uint32_t> palette;
      if (ShouldConvertPQPaletteToSRGB(o.m_isHDROverlay))
      {
        palette = o.palette;
        ConvertPQPaletteToSRGB(palette);
      }
      rgba.resize(o.width * o.height);
      convert_rgba(o, true, rgba, palette.empty() ? nullptr : &palette);
    }
    m_content->width = o.width;
    m_content->height = o.height;
    PlaceImage(o, rSource);
  }

  void Spu(const CDVDOverlaySpu& o)
  {
    int min_x, max_x, min_y, max_y;
    std::vector<uint32_t> full(o.width * o.height);
    convert_rgba(o, true, min_x, max_x, min_y, max_y, full);
    const int width = std::max(max_x - min_x, 0);
    const int height = std::max(max_y - min_y, 0);
    std::vector<uint32_t>& rgba = m_content->rgba;
    rgba.resize(width * height);
    for (int y = 0; y < height; ++y)
      std::copy_n(full.begin() + (min_y + y) * o.width + min_x, width,
                  rgba.begin() + y * width);
    m_content->width = width;
    m_content->height = height;
    PlaceSpu(o, min_x, max_x, min_y, max_y);
  }

  bool Glyphs(ASS_Image* images, float width, float height)
  {
    m_align = ALIGN_SCREEN;
    m_pos = POSITION_RELATIVE;
    m_width = 1.0f;
    m_height = 1.0f;
    m_content->width = static_cast<int>(width);
    m_content->height = static_cast<int>(height);
    return m_content->width > 0 && m_content->height > 0 &&
           convert_quad_pages(images, m_content->pages, SNAPSHOT_ATLAS_SIZE);
  }

  std::shared_ptr<SSubtitleContent> m_content{std::make_shared<SSubtitleContent>()};
};
} // namespace

bool CRenderer::Snapshot(int idx, SSubtitleFrame& frame)
{
  frame.items.clear();
  std::unique_lock lock(m_section);

  CWinSystemBase* winSystem = CServiceBroker::GetWinSystem();
  if (winSystem->GetGfxContext().GetStereoMode() != RenderStereoMode::OFF)
    return false;
  const bool hdrComposite = winSystem->IsHdrComposite() && !winSystem->UsesNativeGuiCoverage();

  std::map<const CDVDOverlay*, SSnapshot> kept;
  for (SElement& e : m_buffers[idx])
  {
    if (!e.overlay_dvd)
      continue;
    CDVDOverlay& o = *e.overlay_dvd;
    if (!KODI::VIDEO::SUBTITLES::ShouldRenderStereoOverlay(o.m_stereoView, RenderStereoView::OFF,
                                                           m_stereomode))
      continue;

    const bool libass = o.IsOverlayType(DVDOVERLAY_TYPE_TEXT) || o.IsOverlayType(DVDOVERLAY_TYPE_SSA);
    const bool image = o.IsOverlayType(DVDOVERLAY_TYPE_IMAGE);
    if (libass && !e.renderedImages)
      continue;
    if (!libass && !image && !o.IsOverlayType(DVDOVERLAY_TYPE_SPU))
      continue;
    if (image && hdrComposite && static_cast<const CDVDOverlayImage&>(o).m_isHDROverlay)
    {
      frame.items.clear();
      return false;
    }
    // what the content was made from: libass's output, or how a PQ palette is converted
    const unsigned int generation =
        libass ? m_libassChanges
               : image && ShouldConvertPQPaletteToSRGB(
                              static_cast<const CDVDOverlayImage&>(o).m_isHDROverlay);

    SSnapshot entry;
    if (auto it = m_snapshots.find(&o); it != m_snapshots.end() && it->second.generation == generation)
      entry = it->second;
    else
    {
      auto content = std::make_shared<COverlayContent>();
      if (libass)
      {
        if (!content->Glyphs(e.renderedImages, e.renderedFrameWidth, e.renderedFrameHeight))
          continue;
      }
      else if (image)
        content->Image(static_cast<const CDVDOverlayImage&>(o), m_rs);
      else
        content->Spu(static_cast<const CDVDOverlaySpu&>(o));
      entry = {e.overlay_dvd, generation, content};
    }
    kept[&o] = entry;

    const auto& placed = static_cast<const COverlayContent&>(*entry.content);
    const SSubtitleContent& content = *placed.m_content;
    const SRenderState state = PlaceOverlay(placed);
    SSubtitlePlaced item{placed.m_content, state.x, state.y, state.width, state.height};
    if (libass)
    {
      item.width /= content.width;
      item.height /= content.height;
    }
    else if (placed.m_pos == COverlay::POSITION_RELATIVE)
    {
      item.x -= state.width * 0.5f;
      item.y -= state.height * 0.5f;
    }
    frame.items.push_back(std::move(item));
  }
  m_snapshots.swap(kept);
  return true;
}

SRenderState CRenderer::PlaceOverlay(const COverlay& o) const
{
  SRenderState state;
  state.x = o.m_x;
  state.y = o.m_y;
  state.width = o.m_width;
  state.height = o.m_height;

  COverlay::EPosition pos = o.m_pos;
  COverlay::EAlign align = o.m_align;

  if (pos == COverlay::POSITION_RELATIVE)
  {
    float scale_x = 1.0;
    float scale_y = 1.0;
    float scale_w = 1.0;
    float scale_h = 1.0;

    if (align == COverlay::ALIGN_SCREEN || align == COverlay::ALIGN_SUBTITLE)
    {
      scale_x = m_rv.Width();
      scale_y = m_rv.Height();
      scale_w = scale_x;
      scale_h = scale_y;
    }
    else if (align == COverlay::ALIGN_SCREEN_AR)
    {
      // Align to screen by keeping aspect ratio to fit into the screen area
      float source_width = o.m_source_width > 0 ? o.m_source_width : m_rs.Width();
      float source_height = o.m_source_height > 0 ? o.m_source_height : m_rs.Height();
      float ratio = std::min<float>(m_rv.Width() / source_width, m_rv.Height() / source_height);
      scale_x = m_rv.Width();
      scale_y = m_rv.Height();
      scale_w = ratio;
      scale_h = ratio;
    }
    else if (align == COverlay::ALIGN_VIDEO)
    {
      scale_x = m_rs.Width();
      scale_y = m_rs.Height();
      scale_w = scale_x;
      scale_h = scale_y;
    }

    state.x *= scale_x;
    state.y *= scale_y;
    state.width *= scale_w;
    state.height *= scale_h;

    pos = COverlay::POSITION_ABSOLUTE;
  }

  if (pos == COverlay::POSITION_ABSOLUTE)
  {
    if (align == COverlay::ALIGN_SCREEN || align == COverlay::ALIGN_SCREEN_AR ||
        align == COverlay::ALIGN_SUBTITLE)
    {
      if (align == COverlay::ALIGN_SUBTITLE)
      {
        RESOLUTION_INFO resInfo = CServiceBroker::GetWinSystem()->GetGfxContext().GetResInfo();
        state.x += m_rv.x1 + m_rv.Width() * 0.5f;
        state.y += m_rv.y1 + (resInfo.iSubtitles - resInfo.Overscan.top);
      }
      else
      {
        state.x += m_rv.x1;
        state.y += m_rv.y1;
      }
    }
    else if (align == COverlay::ALIGN_VIDEO)
    {
      float scale_x = m_rd.Width() / m_rs.Width();
      float scale_y = m_rd.Height() / m_rs.Height();

      state.x *= scale_x;
      state.y *= scale_y;
      state.width *= scale_x;
      state.height *= scale_y;

      state.x += m_rd.x1;
      state.y += m_rd.y1;
    }
  }

  state.x += GetStereoscopicDepth();

  return state;
}

bool CRenderer::HasHDROverlay(int idx) const
{
  std::unique_lock lock(m_section);
  if (idx < 0 || idx >= NUM_BUFFERS)
    return false;
  for (const auto& e : m_buffers[idx])
    if (e.overlay_dvd && e.overlay_dvd->IsOverlayType(DVDOVERLAY_TYPE_IMAGE) &&
        static_cast<const CDVDOverlayImage&>(*e.overlay_dvd).m_isHDROverlay)
      return true;
  return false;
}

bool CRenderer::HasVisibleOverlay(int idx) const
{
  std::unique_lock lock(m_section);
  if (idx < 0 || idx >= NUM_BUFFERS)
    return false;

  for (const auto& e : m_buffers[idx])
  {
    if (!e.overlay_dvd)
      continue;

    const CDVDOverlay& o = *e.overlay_dvd;
    // PGS/DVB and DVD SPU: ProcessOverlays inserts these into m_buffers
    // only at PTS values where the bitmap is on screen, so finding one
    // here means it is visible.
    if (o.IsOverlayType(DVDOVERLAY_TYPE_IMAGE) || o.IsOverlayType(DVDOVERLAY_TYPE_SPU))
      return true;

    // libass (TEXT/SSA): the container stays in m_buffers for the whole
    // video (iPTSStopTime=DVD_NOPTS_VALUE). Visibility means
    // ass_render_frame returned images for the current PTS, cached by
    // PrepareOverlays in e.renderedImages.
    if (o.IsOverlayType(DVDOVERLAY_TYPE_TEXT) || o.IsOverlayType(DVDOVERLAY_TYPE_SSA))
    {
      if (e.renderedImages != nullptr)
        return true;
    }
  }
  return false;
}

void CRenderer::SetVideoRect(CRect &source, CRect &dest, CRect &view)
{
  if (m_rv != view) // Screen resolution is changed
  {
    m_rv = view;
    OnViewChange();
  }
  m_rs = source;
  m_rd = dest;
}

void CRenderer::OnViewChange()
{
  m_isSettingsChanged = true;
}

void CRenderer::SetStereoMode(const std::string &stereomode)
{
  m_stereomode = stereomode;
}

void CRenderer::SetSubtitleVerticalPosition(const int value, bool save)
{
  std::unique_lock lock(m_section);
  m_subtitlePosition = value;

  if (save && m_subtitleAlign == SUBTITLES::Align::MANUAL)
  {
    m_subtitlePosResInfo = POSRESINFO_SAVE_CHANGES;
    // We save the value to XML file settings when playback is stopped
    // to avoid saving to disk too many times
    m_saveSubtitlePosition = true;
  }
}

void CRenderer::ResetSubtitlePosition()
{
  // In the 'pos' var the vertical margin has been substracted because
  // we need to know the actual text baseline position on screen
  int pos{0};
  m_saveSubtitlePosition = false;
  RESOLUTION_INFO resInfo = CServiceBroker::GetWinSystem()->GetGfxContext().GetResInfo();

  if (m_subtitleAlign == SUBTITLES::Align::MANUAL)
  {
    // The position must be fixed to match the subtitle calibration bar
    m_subtitleVerticalMargin = static_cast<int>(
        static_cast<float>(resInfo.iHeight) / 100 *
        CServiceBroker::GetSettingsComponent()->GetSubtitlesSettings()->GetVerticalMarginPerc());

    m_subtitlePosResInfo = resInfo.iSubtitles;
    pos = resInfo.iSubtitles - m_subtitleVerticalMargin;
  }
  else
  {
    // The position must be relative to the screen frame
    m_subtitleVerticalMargin = static_cast<int>(
        static_cast<float>(m_rv.Height()) / 100 *
        CServiceBroker::GetSettingsComponent()->GetSubtitlesSettings()->GetVerticalMarginPerc());

    m_subtitlePosResInfo = static_cast<int>(m_rv.Height());
    pos = static_cast<int>(m_rv.Height()) - m_subtitleVerticalMargin + resInfo.Overscan.top;
  }

  // Update player value (and callback to CRenderer::SetSubtitleVerticalPosition)
  auto& components = CServiceBroker::GetAppComponents();
  const auto appPlayer = components.GetComponent<CApplicationPlayer>();
  appPlayer->SetSubtitleVerticalPosition(pos, false);
}

void CRenderer::CreateSubtitlesStyle()
{
  m_overlayStyle = std::make_shared<SUBTITLES::STYLE::style>();
  const auto settings{CServiceBroker::GetSettingsComponent()->GetSubtitlesSettings()};

  m_overlayStyle->fontName = settings->GetFontName();
  m_overlayStyle->fontSize = static_cast<double>(settings->GetFontSize());

  SUBTITLES::FontStyle fontStyle = settings->GetFontStyle();
  if (fontStyle == SUBTITLES::FontStyle::BOLD_ITALIC)
    m_overlayStyle->fontStyle = SUBTITLES::STYLE::FontStyle::BOLD_ITALIC;
  else if (fontStyle == SUBTITLES::FontStyle::BOLD)
    m_overlayStyle->fontStyle = SUBTITLES::STYLE::FontStyle::BOLD;
  else if (fontStyle == SUBTITLES::FontStyle::ITALIC)
    m_overlayStyle->fontStyle = SUBTITLES::STYLE::FontStyle::ITALIC;

  m_overlayStyle->fontColor = settings->GetFontColor();
  m_overlayStyle->fontBorderSize = settings->GetBorderSize();
  m_overlayStyle->fontBorderColor = settings->GetBorderColor();
  m_overlayStyle->fontOpacity = settings->GetFontOpacity();

  SUBTITLES::BackgroundType backgroundType = settings->GetBackgroundType();
  if (backgroundType == SUBTITLES::BackgroundType::NONE)
    m_overlayStyle->borderStyle = SUBTITLES::STYLE::BorderType::OUTLINE_NO_SHADOW;
  else if (backgroundType == SUBTITLES::BackgroundType::SHADOW)
    m_overlayStyle->borderStyle = SUBTITLES::STYLE::BorderType::OUTLINE;
  else if (backgroundType == SUBTITLES::BackgroundType::BOX)
    m_overlayStyle->borderStyle = SUBTITLES::STYLE::BorderType::BOX;
  else if (backgroundType == SUBTITLES::BackgroundType::SQUAREBOX)
    m_overlayStyle->borderStyle = SUBTITLES::STYLE::BorderType::SQUARE_BOX;

  m_overlayStyle->backgroundColor = settings->GetBackgroundColor();
  m_overlayStyle->backgroundOpacity = settings->GetBackgroundOpacity();

  m_overlayStyle->shadowColor = settings->GetShadowColor();
  m_overlayStyle->shadowOpacity = settings->GetShadowOpacity();
  m_overlayStyle->shadowSize = settings->GetShadowSize();

  SUBTITLES::Align subAlign = settings->GetAlignment();
  if (subAlign == SUBTITLES::Align::TOP_INSIDE || subAlign == SUBTITLES::Align::TOP_OUTSIDE)
    m_overlayStyle->alignment = SUBTITLES::STYLE::FontAlign::TOP_CENTER;
  else
    m_overlayStyle->alignment = SUBTITLES::STYLE::FontAlign::SUB_CENTER;

  m_overlayStyle->assOverrideFont = settings->IsOverrideFonts();

  SUBTITLES::OverrideStyles overrideStyles = settings->GetOverrideStyles();
  if (overrideStyles == SUBTITLES::OverrideStyles::POSITIONS)
    m_overlayStyle->assOverrideStyles = SUBTITLES::STYLE::OverrideStyles::POSITIONS;
  else if (overrideStyles == SUBTITLES::OverrideStyles::STYLES)
    m_overlayStyle->assOverrideStyles = SUBTITLES::STYLE::OverrideStyles::STYLES;
  else if (overrideStyles == SUBTITLES::OverrideStyles::STYLES_POSITIONS)
    m_overlayStyle->assOverrideStyles = SUBTITLES::STYLE::OverrideStyles::STYLES_POSITIONS;
  else
    m_overlayStyle->assOverrideStyles = SUBTITLES::STYLE::OverrideStyles::DISABLED;

  // Changing vertical margin while in playback causes side effects when you
  // rewind the video, displaying the previous text position (test Libass 15.2)
  // for now vertical margin setting will be disabled during playback
  m_overlayStyle->marginVertical =
      static_cast<int>(SUBTITLES::STYLE::VIEWPORT_HEIGHT / 100 *
                       static_cast<double>(settings->GetVerticalMarginPerc()));

  m_overlayStyle->blur = settings->GetBlurSize();
  m_overlayStyle->lineSpacing = settings->GetLineSpacing();
}

void CRenderer::PrepareOverlays(int idx)
{
  std::unique_lock lock(m_section);
  if (idx < 0 || idx >= NUM_BUFFERS)
    return;

  UpdateSubtitleStyle();
  SubtitleResolution resolution;
  UpdateSubtitlePosition(resolution);

  bool doMarkDirty = false;
  bool hasImageSpu = false;
  bool hasLibassImages = false;
  std::vector<const CDVDOverlay*> imageSpu;
  for (auto& e : m_buffers[idx])
  {
    // Clear last frame's cached output; libass may have invalidated the
    // pointer on its next ass_render_frame call.
    // (assDetectChange is consumed by ConvertLibass, not here.)
    e.renderedImages = nullptr;

    if (!e.overlay_dvd)
      continue;

    CDVDOverlay& o = *e.overlay_dvd;

    // PGS/DVB and DVD SPU: only added to m_buffers at their visible PTS,
    // so finding one means it is on screen now. m_textureid == 0 is the
    // "new arrival" signal (also true every frame for animated PGS where
    // each frame is a fresh CDVDOverlay). Disappearance is caught after
    // the loop by the hasImageSpu vs m_prevHadImageSpu check.
    if (o.IsOverlayType(DVDOVERLAY_TYPE_IMAGE) || o.IsOverlayType(DVDOVERLAY_TYPE_SPU))
    {
      hasImageSpu = true;
      imageSpu.push_back(&o);
      if (o.m_textureid == 0)
        doMarkDirty = true;
      continue;
    }

    if (!o.IsOverlayType(DVDOVERLAY_TYPE_TEXT) && !o.IsOverlayType(DVDOVERLAY_TYPE_SSA))
      continue;

    CDVDOverlayLibass& ovAss = static_cast<CDVDOverlayLibass&>(o);
    if (!ovAss.GetLibassHandler())
      continue;

    const SUBTITLES::STYLE::renderOpts rOpts{GetRenderOptions(ovAss, *m_overlayStyle, resolution)};
    e.renderedFrameWidth = rOpts.frameWidth;
    e.renderedFrameHeight = rOpts.frameHeight;

    // Pull the libass output for this PTS. Cached on the SElement until
    // ConvertLibass consumes it later in this frame's GUI walk.
    int currentChange = 0;
    e.renderedImages =
        ovAss.GetLibassHandler()->RenderImage(e.pts, rOpts, m_overlayStyle, &currentChange);
    if (e.renderedImages)
      hasLibassImages = true;
    if (currentChange > 0)
    {
      // Persist on the overlay so a skipped GUI render does not drop the change.
      ovAss.m_pendingChange = currentChange;
      ++m_libassChanges;
      doMarkDirty = true;
    }
  }

  // PGS/DVB/SPU disappearance: arrival is caught by m_textureid==0 in
  // the loop above. Without this, a PGS subtitle ending leaves its
  // cached bitmap on the GUI plane until something else dirties.
  // Likewise libass output once its overlay is no longer added.
  if (hasImageSpu != m_prevHadImageSpu || hasLibassImages != m_prevHadLibassImages)
    doMarkDirty = true;

  m_prevHadImageSpu = hasImageSpu;
  m_prevHadLibassImages = hasLibassImages;

  // A disc menu that removes part of its images keeps the rest, already uploaded, so neither
  // check above sees it and the removed images stayed on the GUI plane.
  if (imageSpu != m_prevImageSpu)
  {
    doMarkDirty = true;
    m_prevImageSpu = std::move(imageSpu);
  }

  if (doMarkDirty)
    MarkDirty();
}

std::shared_ptr<COverlay> CRenderer::ConvertLibass(SElement& e)
{
  // If no images not execute the renderer
  if (!e.renderedImages)
    return nullptr;

  CDVDOverlayLibass& o = static_cast<CDVDOverlayLibass&>(*e.overlay_dvd);

  if (o.m_textureid)
  {
    if (o.m_pendingChange == 0)
    {
      std::map<unsigned int, std::shared_ptr<COverlay>>::iterator it =
          m_textureCache.find(o.m_textureid);
      if (it != m_textureCache.end())
        return it->second;
    }
  }

  std::shared_ptr<COverlay> overlay =
      COverlay::Create(e.renderedImages, e.renderedFrameWidth, e.renderedFrameHeight);

  m_textureCache[m_textureid] = overlay;
  o.m_textureid = m_textureid;
  m_textureid++;
  o.m_pendingChange = 0; // consume
  return overlay;
}

std::shared_ptr<COverlay> CRenderer::Convert(SElement& e)
{
  if (!e.overlay_dvd)
    return nullptr;

  CDVDOverlay& o = *e.overlay_dvd;
  std::shared_ptr<COverlay> r = NULL;

  if (o.IsOverlayType(DVDOVERLAY_TYPE_TEXT) || o.IsOverlayType(DVDOVERLAY_TYPE_SSA))
  {
    CDVDOverlayLibass& ovAss = static_cast<CDVDOverlayLibass&>(o);
    if (!ovAss.GetLibassHandler())
      return nullptr;

    // Build the COverlay from libass output PrepareOverlays cached on e
    // earlier this frame; avoids re-entering libass during render.
    r = ConvertLibass(e);

    if (!r)
      return nullptr;
  }
  else if (o.m_textureid)
  {
    std::map<unsigned int, std::shared_ptr<COverlay>>::iterator it =
        m_textureCache.find(o.m_textureid);
    if (it != m_textureCache.end())
      r = it->second;
  }

  if (r)
  {
    return r;
  }

  if (o.IsOverlayType(DVDOVERLAY_TYPE_IMAGE))
    r = COverlay::Create(static_cast<CDVDOverlayImage&>(o), m_rs);
  else if (o.IsOverlayType(DVDOVERLAY_TYPE_SPU))
    r = COverlay::Create(static_cast<CDVDOverlaySpu&>(o));

  m_textureCache[m_textureid] = r;
  o.m_textureid = m_textureid;
  m_textureid++;

  return r;
}

void CRenderer::Notify(const Observable& obs, const ObservableMessage msg)
{
  switch (msg)
  {
    case ObservableMessageSettingsChanged:
    {
      m_isSettingsChanged = true;
      break;
    }
    case ObservableMessagePositionChanged:
    {
      std::unique_lock lock(m_section);
      m_subtitlePosResInfo = POSRESINFO_UNSET;
      break;
    }
    default:
      break;
  }
}

void CRenderer::LoadSettings()
{
  const auto settings{CServiceBroker::GetSettingsComponent()->GetSubtitlesSettings()};
  m_subtitleHorizontalAlign = settings->GetHorizontalAlignment();
  m_subtitleAlign = settings->GetAlignment();
  ResetSubtitlePosition();
}

SUBTITLES::STYLE::renderOpts CRenderer::GetRenderOptions(const CDVDOverlayLibass& overlay,
                                                         const SUBTITLES::STYLE::style& style,
                                                         const SubtitleResolution& resolution) const
{
  SUBTITLES::STYLE::renderOpts rOpts;

  // Three rects: source (subtitle canvas), video (playing size), frame
  // (render target; may exceed video to include letterbox bars so libass
  // can place subtitles in them).
  rOpts.sourceWidth = m_rs.Width();
  rOpts.sourceHeight = m_rs.Height();
  rOpts.videoWidth = m_rd.Width();
  rOpts.videoHeight = m_rd.Height();
  rOpts.frameWidth = m_rv.Width();
  rOpts.frameHeight = m_rv.Height();

  // Render subtitle of half-sbs and half-ou video in full screen, not in half screen
  if (m_stereomode == "left_right" || m_stereomode == "right_left")
  {
    // only half-sbs video, sbs video don't need to change source size
    if (rOpts.sourceWidth / rOpts.sourceHeight < 1.2f)
      rOpts.sourceWidth = m_rs.Width() * 2;
  }
  else if (m_stereomode == "top_bottom" || m_stereomode == "bottom_top")
  {
    // only half-ou video, ou video don't need to change source size
    if (rOpts.sourceWidth / rOpts.sourceHeight > 2.5f)
      rOpts.sourceHeight = m_rs.Height() * 2;
  }

  rOpts.m_par = resolution.pixelRatio;

  // rOpts.position and margins (set to style) can invalidate the text
  // positions to subtitles type that make use of margins to position text on
  // the screen (e.g. ASS/WebVTT) then we allow to set them when position
  // override setting is enabled only
  if (overlay.IsForcedMargins())
  {
    rOpts.marginsMode = SUBTITLES::STYLE::MarginsMode::DISABLED;
  }
  else if (m_subtitleAlign == SUBTITLES::Align::MANUAL)
  {
    // When vertical margins are used Libass apply a displacement in percentage
    // of the height available to line position, this displacement causes
    // problems with subtitle calibration bar on Video Calibration window,
    // so when you moving the subtitle bar of the GUI the text will no longer
    // match the bar, this calculation compensates for the displacement.
    // Note also that the displacement compensation will cause a different
    // default position of the text, different from the other alignment positions
    double posPx = static_cast<double>(m_subtitlePosition - resolution.overscanTop);

    int assPlayResY = overlay.GetLibassHandler()->GetPlayResY();
    double assVertMargin =
        static_cast<double>(style.marginVertical) * (static_cast<double>(assPlayResY) / 720);
    double vertMarginScaled = assVertMargin / assPlayResY * static_cast<double>(rOpts.frameHeight);

    double pos = posPx / (static_cast<double>(rOpts.frameHeight) - vertMarginScaled);
    rOpts.position = 100 - pos * 100;
  }
  else if (m_subtitleAlign == SUBTITLES::Align::BOTTOM_OUTSIDE)
  {
    // To keep consistent the position of text as other alignment positions
    // we avoid apply the displacement compensation
    double posPx =
        static_cast<double>(m_subtitlePosition + m_subtitleVerticalMargin - resolution.overscanTop);
    rOpts.position = 100 - posPx / static_cast<double>(rOpts.frameHeight) * 100;
  }
  else if (m_subtitleAlign == SUBTITLES::Align::BOTTOM_INSIDE ||
           m_subtitleAlign == SUBTITLES::Align::TOP_INSIDE)
  {
    rOpts.marginsMode = SUBTITLES::STYLE::MarginsMode::INSIDE_VIDEO;
  }

  // Set the horizontal text alignment (currently used to improve readability on CC subtitles only)
  // This setting influence style->alignment property
  if (overlay.IsTextAlignEnabled())
  {
    if (m_subtitleHorizontalAlign == SUBTITLES::HorizontalAlign::LEFT)
      rOpts.horizontalAlignment = SUBTITLES::STYLE::HorizontalAlign::LEFT;
    else if (m_subtitleHorizontalAlign == SUBTITLES::HorizontalAlign::RIGHT)
      rOpts.horizontalAlignment = SUBTITLES::STYLE::HorizontalAlign::RIGHT;
    else
      rOpts.horizontalAlignment = SUBTITLES::STYLE::HorizontalAlign::CENTER;
  }

  return rOpts;
}

void CRenderer::UpdateSubtitleStyle()
{
  if (!m_overlayStyle || m_isSettingsChanged)
  {
    m_isSettingsChanged = false;
    LoadSettings();
    CreateSubtitlesStyle();
  }
}

void CRenderer::UpdateSubtitlePosition(SubtitleResolution& resolution)
{
  CWinSystemBase* const winSystem{CServiceBroker::GetWinSystem()};
  RESOLUTION_INFO resInfo = winSystem->GetGfxContext().GetResInfo();
  resolution.pixelRatio = resInfo.fPixelRatio;
  resolution.overscanTop = resInfo.Overscan.top;

  // m_rv is set after this runs on the first frame of a playback.
  if (m_subtitleAlign != SUBTITLES::Align::MANUAL && m_rv.IsEmpty())
    return;

  // Keep track of subtitle position value change,
  // can be changed by GUI Calibration or by window mode/resolution change or
  // by user manual change (e.g. keyboard shortcut).
  // ResetSubtitlePosition() records the calibration line for MANUAL, the frame height
  // otherwise.
  const int posResInfo = m_subtitleAlign == SUBTITLES::Align::MANUAL
                             ? resInfo.iSubtitles
                             : static_cast<int>(m_rv.Height());
  if (m_subtitlePosResInfo != posResInfo)
  {
    if (m_subtitlePosResInfo == POSRESINFO_SAVE_CHANGES)
    {
      // m_subtitlePosition has been changed
      // and has been requested to save the value to resInfo
      resInfo.iSubtitles = m_subtitlePosition + m_subtitleVerticalMargin;
      winSystem->GetGfxContext().SetResInfo(winSystem->GetGfxContext().GetVideoResolution(),
                                            resInfo);
      m_subtitlePosResInfo = m_subtitlePosition + m_subtitleVerticalMargin;
    }
    else
      ResetSubtitlePosition();
  }
}
