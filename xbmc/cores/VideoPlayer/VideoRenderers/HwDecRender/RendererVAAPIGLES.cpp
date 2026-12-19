/*
 *  Copyright (C) 2007-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "RendererVAAPIGLES.h"

#include "../RenderFactory.h"
#include "cores/VideoPlayer/DVDCodecs/DVDCodecUtils.h"
#include "cores/VideoPlayer/DVDCodecs/Video/VAAPI.h"
#ifdef HAVE_DVBRIDGE
#include "../DVPresenterFrame.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"
#endif
#include "settings/AdvancedSettings.h"
#include "settings/Settings.h"
#include "utils/EGLFence.h"
#include "utils/GLUtils.h"
#include "utils/log.h"
#ifdef HAVE_DVBRIDGE
#include "ServiceBroker.h"
#include "windowing/gbm/WinSystemGbmGLESContext.h"
#include <algorithm>
#include <cmath>
#include <dv-engine-vk/dv_engine_vk.h>
#endif

#include <memory>

using namespace VAAPI;
using namespace KODI::UTILS::EGL;

IVaapiWinSystem* CRendererVAAPIGLES::m_pWinSystem = nullptr;

CBaseRenderer* CRendererVAAPIGLES::Create(CVideoBuffer* buffer)
{
  CVaapiRenderPicture *vb = dynamic_cast<CVaapiRenderPicture*>(buffer);
  if (vb)
    return new CRendererVAAPIGLES();

  return nullptr;
}

void CRendererVAAPIGLES::Register(IVaapiWinSystem* winSystem,
                                  VADisplay vaDpy,
                                  EGLDisplay eglDisplay,
                                  bool& general,
                                  bool& deepColor)
{
  general = deepColor = false;

  int major_version, minor_version;
  if (vaInitialize(vaDpy, &major_version, &minor_version) != VA_STATUS_SUCCESS)
  {
    vaTerminate(vaDpy);
    return;
  }

  // Probe importable surface formats via vaExportSurfaceHandle.
  CCapabilities& caps = CDecoder::GetCaps();
  CVaapi2Texture::TestInteropFormats(vaDpy, eglDisplay, caps);

  CLog::Log(LOGDEBUG, "VAAPI EGL interop: {}", caps.ToString());

  // Bool out-params are views over caps for the OptionalsReg / WinSystem
  // boundary that still expresses capability as the general/deepColor pair.
  general = caps.Supports(AV_PIX_FMT_NV12);
  deepColor = caps.Supports(AV_PIX_FMT_P010);

  vaTerminate(vaDpy);

  if (general)
  {
    VIDEOPLAYER::CRendererFactory::RegisterRenderer("vaapi", CRendererVAAPIGLES::Create);
    m_pWinSystem = winSystem;
  }
}

CRendererVAAPIGLES::CRendererVAAPIGLES() = default;

CRendererVAAPIGLES::~CRendererVAAPIGLES()
{
  for (int i = 0; i < NUM_BUFFERS; ++i)
  {
    DeleteTexture(i);
  }
  // renderer destruction runs on the render thread with the GL context current
  m_texturePool.ReleaseAll();
}

bool CRendererVAAPIGLES::Configure(const VideoPicture& picture, float fps, unsigned int orientation)
{
  CVaapiRenderPicture *pic = dynamic_cast<CVaapiRenderPicture*>(picture.videoBuffer);
  if (pic->procPic.videoSurface != VA_INVALID_ID)
    m_isVAAPIBuffer = true;
  else
    m_isVAAPIBuffer = false;

  m_vaapiFourcc = pic->procPic.fourcc;

  if (m_isVAAPIBuffer)
  {
    InteropInfo interop;
    interop.textureTarget = GL_TEXTURE_2D;
    interop.eglCreateImageKHR = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
    interop.eglDestroyImageKHR = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
    interop.glEGLImageTargetTexture2DOES =
        (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
    interop.eglDisplay = m_pWinSystem->GetEGLDisplay();

    m_texturePool.ReleaseAll();
    m_texturePool.Init(interop);
    for (auto& tex : m_vaapiTextures)
      tex = nullptr;

    for (auto& fence : m_fences)
    {
      fence = std::make_unique<CEGLFence>(CRendererVAAPIGLES::m_pWinSystem->GetEGLDisplay());
    }
  }

#ifdef HAVE_DVBRIDGE
  m_dvEngineVideo = picture.doviPlain == DVBRIDGE::PLAIN_SDR ||
                    picture.doviPlain == DVBRIDGE::PLAIN_HDR10;
#endif
  return CLinuxRendererGLES::Configure(picture, fps, orientation);
}

bool CRendererVAAPIGLES::ConfigChanged(const VideoPicture& picture)
{
  CVaapiRenderPicture *pic = dynamic_cast<CVaapiRenderPicture*>(picture.videoBuffer);
  if ((pic->procPic.videoSurface != VA_INVALID_ID && !m_isVAAPIBuffer) ||
      (pic->procPic.videoSurface == VA_INVALID_ID && m_isVAAPIBuffer))
    return true;

  return false;
}

EShaderFormat CRendererVAAPIGLES::GetShaderFormat()
{
  if (!m_isVAAPIBuffer)
    return SHADER_NV12;

  // Per-fourcc sampling path. Semi-planar 4:2:0 surfaces (NV12 / P010 /
  // P012 / P016) all share SHADER_NV12_RRG; Mesa imports their DMA-BUF as
  // GL_R16 / GL_RG16 textures whose normalized 0..1 sampled floats span
  // the full range regardless of underlying bit depth, so one shader
  // covers all 4:2:0 bit depths. Packed 4:2:2 and 4:4:4 each have their
  // own shader because their channel layouts differ.
  switch (m_vaapiFourcc)
  {
    case VA_FOURCC_NV12:
    case VA_FOURCC_P010:
    case VA_FOURCC_P012:
    case VA_FOURCC_P016:
      return SHADER_NV12_RRG;
    case VA_FOURCC_Y210:
    case VA_FOURCC_Y212:
    case VA_FOURCC_Y216:
      return SHADER_Y210;
    case VA_FOURCC_AYUV:
    case VA_FOURCC_XYUV:
      return SHADER_AYUV;
    case VA_FOURCC_Y410:
      return SHADER_Y410;
    case VA_FOURCC_Y412:
    case VA_FOURCC_Y416:
      return SHADER_Y412;
    default:
      CLog::Log(LOGDEBUG, "CRendererVAAPIGLES::GetShaderFormat - unrecognized fourcc: {:#x}",
                m_vaapiFourcc);
      return SHADER_NV12_RRG;
  }
}

bool CRendererVAAPIGLES::LoadShadersHook()
{
  return false;
}

bool CRendererVAAPIGLES::RenderHook(int idx)
{
  return false;
}

#ifdef HAVE_DVBRIDGE
bool CRendererVAAPIGLES::GetDVPicture(int idx, DVPresenterFrame& frame)
{
  // Native decoder surfaces only. Postprocessed/cropped/rotated images need
  // their own explicit metadata/geometry mapping and must not fall back here.
  if (!m_dvRequested || !m_isVAAPIBuffer || m_textureTarget != GL_TEXTURE_2D ||
      m_renderOrientation != 0)
    return false;
  auto& buffer = m_buffers[idx];
  auto* picture = dynamic_cast<CVaapiRenderPicture*>(buffer.videoBuffer);
  if (!picture || !picture->valid || !buffer.doviMetadata.Data() ||
      buffer.doviPts == DVD_NOPTS_VALUE)
    return false;
  CDVBridgeGLES::Layer& layer = frame.layer;
  switch (m_vaapiFourcc)
  {
    case VA_FOURCC_NV12: layer.format = CDVBridgeGLES::Format::NV12; break;
    case VA_FOURCC_P010: layer.format = CDVBridgeGLES::Format::P010; break;
    default: layer.format = CDVBridgeGLES::Format::Other; break;
  }
  layer.width = m_sourceWidth;
  layer.height = m_sourceHeight;
  layer.pts = buffer.doviPts;
  layer.vaDisplay = picture->vadsp;
  layer.vaSurface = picture->procPic.videoSurface;
  picture->Acquire();
  layer.vaOwner = picture;
  layer.chromaPosition = picture->DVDPic.chroma_position;
  layer.pairedSiting = picture->DVDPic.doviElSkipped;
  layer.sequence = buffer.doviSequence;
  layer.hlg = picture->DVDPic.doviPlain == DVBRIDGE::PLAIN_HLG;
  layer.sdr = picture->DVDPic.doviPlain == DVBRIDGE::PLAIN_SDR;
  frame.enhancement = buffer.doviEnhancement;
  frame.metadata = buffer.doviMetadata;
  return true;
}

namespace
{
// Kodi's scaling methods as the engine's upscalers (it has bilinear and FSR 1): -1 the YBLOD
// upscaler settings; the soft cubics bilinear; the sharp ones FSR 1; the sharpest FSR 1 with
// RCAS.
int EngineScaler(ESCALINGMETHOD method)
{
  switch (method)
  {
    case VS_SCALINGMETHOD_NEAREST:
    case VS_SCALINGMETHOD_CUBIC_B_SPLINE:
    case VS_SCALINGMETHOD_CUBIC_MITCHELL:
      return DVVK_SCALER_BILINEAR;
    case VS_SCALINGMETHOD_CUBIC_CATMULL:
    case VS_SCALINGMETHOD_CUBIC_0_075:
    case VS_SCALINGMETHOD_CUBIC_0_1:
    case VS_SCALINGMETHOD_LANCZOS2:
    case VS_SCALINGMETHOD_LANCZOS3_FAST:
    case VS_SCALINGMETHOD_SPLINE36_FAST:
      return DVVK_SCALER_FSR1_EASU;
    case VS_SCALINGMETHOD_LANCZOS3:
    case VS_SCALINGMETHOD_SPLINE36:
    case VS_SCALINGMETHOD_SINC8:
      return DVVK_SCALER_FSR1_RCAS;
    default:
      return -1;
  }
}
} // namespace

bool CRendererVAAPIGLES::DVGeometry(dvbridge_geometry& geometry, DVPictureView& view) const
{
  view = {};
  if (m_dvEngineVideo)
  {
    view.brightness = m_videoSettings.m_Brightness * 0.01f - 0.5f;
    view.contrast = m_videoSettings.m_Contrast * 0.02f;
    view.scaler = EngineScaler(m_videoSettings.m_ScalingMethod);
  }
  const CRect& source = m_sourceRect;
  const CRect& dest = m_destRect;
  if (source.IsEmpty() || dest.IsEmpty())
    return false;
  const auto& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
  const float width = static_cast<float>(gfx.GetWidth()), height = static_cast<float>(gfx.GetHeight());
  if (source.x1 == 0 && source.y1 == 0 && source.Width() == m_sourceWidth &&
      source.Height() == m_sourceHeight && dest.x1 >= 0 && dest.y1 >= 0 && dest.x2 <= width &&
      dest.y2 <= height)
  {
    geometry = {static_cast<int>(m_sourceWidth), static_cast<int>(m_sourceHeight),
        static_cast<int>(std::lround(dest.x1)), static_cast<int>(std::lround(dest.y1)),
        static_cast<int>(std::lround(dest.Width())), static_cast<int>(std::lround(dest.Height()))};
    return true;
  }
  // A part of the picture (a zoom, a shift, a rectangle beyond the screen): the rectangle on
  // the screen, from even pixels in multiples of 4 within it, and exactly the source's part
  // that falls there.
  const int x = (static_cast<int>(std::ceil(std::max(dest.x1, 0.0f))) + 1) & ~1;
  const int y = (static_cast<int>(std::ceil(std::max(dest.y1, 0.0f))) + 1) & ~1;
  const int w = (static_cast<int>(std::floor(std::min(dest.x2, width))) - x) & ~3;
  const int h = (static_cast<int>(std::floor(std::min(dest.y2, height))) - y) & ~3;
  if (w <= 0 || h <= 0)
    return false;
  const float sx = source.Width() / dest.Width(), sy = source.Height() / dest.Height();
  view.crop[0] = source.x1 + (x - dest.x1) * sx;
  view.crop[1] = source.y1 + (y - dest.y1) * sy;
  view.crop[2] = w * sx;
  view.crop[3] = h * sy;
  geometry = {static_cast<int>(m_sourceWidth), static_cast<int>(m_sourceHeight), x, y, w, h};
  return true;
}

void CRendererVAAPIGLES::CheckEngineVideo() const
{
  if (!m_dvEngineVideo)
    return;
  if (const char* reason = DVBRIDGE::EngineVideoRefuses(m_videoSettings))
    DVBRIDGE::DeclineEngineVideo(reason);
}

void CRendererVAAPIGLES::PlaceDVPicture()
{
  auto* window = dynamic_cast<KODI::WINDOWING::GBM::CWinSystemGbmGLESContext*>(
      CServiceBroker::GetWinSystem());
  if (!window || !m_bConfigured)
    return;
  CheckEngineVideo();
  ManageRenderArea();
  dvbridge_geometry geometry;
  DVPictureView view;
  window->PlaceDVPicture(DVGeometry(geometry, view) ? &geometry : nullptr, view);
}

bool CRendererVAAPIGLES::RenderDVBridge(int idx)
{
  auto* window = dynamic_cast<KODI::WINDOWING::GBM::CWinSystemGbmGLESContext*>(
      CServiceBroker::GetWinSystem());
  DVPresenterFrame frame;
  dvbridge_geometry geometry;
  DVPictureView view;
  CheckEngineVideo();
  if (!window || !GetDVPicture(idx, frame) || !DVGeometry(geometry, view))
    return false;
  return window->RenderDVBridge(frame.layer, frame.enhancement.get(), frame.metadata, geometry,
                                view);
}
#endif

bool CRendererVAAPIGLES::CreateTexture(int index)
{
  if (!m_isVAAPIBuffer)
  {
    DeleteTexture(index);

    if (!CreateNV12Texture(index))
      return false;

    // Allocate backing memory for NV12 plane copy (base class leaves planes null).
    // CFFmpegPostproc AVFrame data may be recycled before upload, so we copy into
    // stable buffers — matching the GL renderer's approach.
    YuvImage& im = m_buffers[index].image;
    for (int i = 0; i < 2; i++)
      im.plane[i] = new uint8_t[im.planesize[i]];

    m_nv12Allocated[index] = true;
    return true;
  }

  CPictureBuffer &buf = m_buffers[index];
  YuvImage &im = buf.image;
  CYuvPlane (&planes)[YuvImage::MAX_PLANES] = buf.fields[0];

  DeleteTexture(index);

  im = {};
  std::fill(std::begin(planes), std::end(planes), CYuvPlane{});
  im.height = m_sourceHeight;
  im.width  = m_sourceWidth;
  im.cshift_x = 1;
  im.cshift_y = 1;

  planes[0].id = 1;

  return true;
}

void CRendererVAAPIGLES::DeleteTexture(int index)
{
  ReleaseBuffer(index);

  if (!m_isVAAPIBuffer)
  {
    if (m_nv12Allocated[index])
    {
      YuvImage& im = m_buffers[index].image;
      for (int i = 0; i < 2; i++)
      {
        delete[] im.plane[i];
        im.plane[i] = nullptr;
      }
      m_nv12Allocated[index] = false;
    }
    DeleteNV12Texture(index);
    return;
  }

  CPictureBuffer &buf = m_buffers[index];
  buf.fields[FIELD_FULL][0].id = 0;
  buf.fields[FIELD_FULL][1].id = 0;
  buf.fields[FIELD_FULL][2].id = 0;
}

bool CRendererVAAPIGLES::UploadTexture(int index)
{
  if (!m_isVAAPIBuffer)
  {
    CPictureBuffer& buf = m_buffers[index];
    CVaapiRenderPicture* pic = dynamic_cast<CVaapiRenderPicture*>(buf.videoBuffer);
    if (!pic || !pic->valid)
      return false;

    if (!buf.loaded)
    {
      YuvImage& dst = buf.image;
      YuvImage src;
      pic->GetPlanes(src.plane);
      pic->GetStrides(src.stride);
      CVideoBuffer::CopyNV12Picture(&dst, &src);
    }
    CalculateTextureSourceRects(index, 3);
    return UploadNV12Texture(index);
  }

  CPictureBuffer &buf = m_buffers[index];

  CVaapiRenderPicture *pic = dynamic_cast<CVaapiRenderPicture*>(buf.videoBuffer);

  if (!pic || !pic->valid)
  {
    return false;
  }

  m_vaapiTextures[index] = m_texturePool.Get(pic, m_vaapiTextures);
  if (!m_vaapiTextures[index])
    return false;

  YuvImage &im = buf.image;
  CYuvPlane (&planes)[3] = buf.fields[0];

  auto size = m_vaapiTextures[index]->GetTextureSize();
  planes[0].texwidth  = size.Width();
  planes[0].texheight = size.Height();

  // Packed 4:2:2 fourccs (YUY2 / Y210 / Y212 / Y216) hold two luma per
  // texel, so the GL texture covers half the source width with each texel
  // representing a (Y0, Cb, Y1, Cr) macropixel. Match the LinuxRendererGLES
  // YUYV path: halve texwidth (ceiling for odd widths) and tell the shader
  // pixpertex_x = 2.
  const bool packed422 = (m_vaapiFourcc == VA_FOURCC_Y210 || m_vaapiFourcc == VA_FOURCC_Y212 ||
                          m_vaapiFourcc == VA_FOURCC_Y216);
  if (packed422)
    planes[0].texwidth = (planes[0].texwidth + 1) / 2;

  planes[1].texwidth  = planes[0].texwidth  >> im.cshift_x;
  planes[1].texheight = planes[0].texheight >> im.cshift_y;
  planes[2].texwidth  = planes[1].texwidth;
  planes[2].texheight = planes[1].texheight;

  for (int p = 0; p < 3; p++)
  {
    planes[p].pixpertex_x = packed422 ? 2 : 1;
    planes[p].pixpertex_y = 1;
  }

  // set textures
  planes[0].id = m_vaapiTextures[index]->GetTextureY();
  planes[1].id = m_vaapiTextures[index]->GetTextureVU();
  planes[2].id = m_vaapiTextures[index]->GetTextureVU();

  for (int p=0; p<2; p++)
  {
    glBindTexture(m_textureTarget, planes[p].id);
    glTexParameteri(m_textureTarget, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(m_textureTarget, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(m_textureTarget, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(m_textureTarget, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindTexture(m_textureTarget, 0);
    VerifyGLState();
  }

  CalculateTextureSourceRects(index, 3);
  return true;
}

void CRendererVAAPIGLES::AfterRenderHook(int index)
{
  if (m_fences[index])
  {
    m_fences[index]->DestroyFence();
    m_fences[index]->CreateFence();
  }
}

bool CRendererVAAPIGLES::NeedBuffer(int index)
{
  if (m_fences[index])
    return !m_fences[index]->IsSignaled();

  return false;
}

void CRendererVAAPIGLES::ReleaseBuffer(int index)
{
  if (m_fences[index])
    m_fences[index]->DestroyFence();

  if (m_isVAAPIBuffer)
    m_vaapiTextures[index] = nullptr;

  CLinuxRendererGLES::ReleaseBuffer(index);
}
