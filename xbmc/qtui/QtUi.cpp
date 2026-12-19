/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUi.h"

#include "GUIInfoManager.h"
#include "GuilibBackend.h"
#include "ServiceBroker.h"
#include "addons/Skin.h"
#include "filesystem/SpecialProtocol.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIControl.h"
#include "guilib/GUIWindow.h"
#include "guilib/WindowIDs.h"
#include "interfaces/info/Info.h"
#include "interfaces/info/InfoBool.h"
#include "qtui/host/QtUiHost.h"
#include "rendering/gles/RenderSystemGLES.h"
#include "settings/AdvancedSettings.h"
#include "settings/SettingsComponent.h"
#include "utils/StringUtils.h"
#include "utils/URIUtils.h"
#include "utils/log.h"
#include "windowing/GraphicContext.h"
#include "windowing/WinSystem.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>

#include <EGL/egl.h>

#include "system_gl.h"

using namespace KODI::QTUI;

namespace
{
constexpr unsigned int STATISTICS_FRAMES = 600;
}

CQtUi::CQtUi(CGUIWindowManager& windowManager)
  : m_backend(std::make_unique<CGuilibBackend>(windowManager))
{
}

CQtUi::~CQtUi() = default;

void CQtUi::LoadSkin()
{
  m_skinDir.clear();
  m_qmlNames.clear();

  const char* env = std::getenv("QTUI_SKIN_DIR");
  const std::string dir =
      env && *env ? env : CSpecialProtocol::TranslatePath("special://skin/qml");

  std::error_code error;
  for (const auto& entry : std::filesystem::directory_iterator(dir, error))
  {
    if (entry.path().extension() != ".qml" || !entry.is_regular_file(error))
      continue;
    const std::string name = entry.path().stem().string();
    m_qmlNames.emplace(StringUtils::ToLower(name), name);
  }
  if (m_qmlNames.empty())
    return;

  CLog::Log(LOGINFO, "QtUi: {} windows in {}", m_qmlNames.size(), dir);
  m_skinDir = dir;
  m_backend->LoadSkin();
  if (m_host && !m_hostFailed)
    m_host->SetSkinDir(m_skinDir);
}

void CQtUi::UnloadSkin()
{
  if (m_host && !m_hostFailed)
  {
    m_backend->BeginFrame();
    m_host->DestroyAllWindows();
  }
  m_windows.clear();
  m_order.clear();
  m_failedNames.clear();
  // the reloaded skin numbers its settings anew
  m_offCondition.reset();
  m_backend->UnloadSkin();
  m_skinDir.clear();
  m_qmlNames.clear();
}

void CQtUi::Destroy()
{
  UnloadSkin();
  m_host.reset();
}

bool CQtUi::CreateHost()
{
  if (m_host)
    return !m_hostFailed;

  const RESOLUTION_INFO res = CServiceBroker::GetWinSystem()->GetGfxContext().GetResInfo();
  m_host = std::make_unique<CQtUiHost>();
  if (!m_host->Initialize(eglGetCurrentDisplay(), eglGetCurrentContext(), res.iWidth,
                          res.iHeight, m_backend.get()))
  {
    CLog::Log(LOGERROR, "QtUi: {}", m_host->GetError());
    // Qt's application object cannot be created a second time; keep what exists.
    m_hostFailed = true;
    return false;
  }

  CLog::Log(LOGINFO, "QtUi: scene at {}x{}", res.iWidth, res.iHeight);
  m_host->SetSkinDir(m_skinDir);
  return true;
}

std::string CQtUi::FindQmlName(const CGUIWindow& window) const
{
  // the pointer has to follow the mouse without the scene's latency
  if (window.GetID() == WINDOW_DIALOG_POINTER)
    return {};

  const std::string xmlFile = window.GetProperty("xmlfile").asString();
  // add-on windows name their XML by path, which is the skin's only if the skin provides it
  if (xmlFile.find('/') != std::string::npos)
  {
    const auto skin = CServiceBroker::GetGUI()->GetSkinInfo();
    if (!skin || !URIUtils::PathHasParent(xmlFile, skin->Path()))
      return {};
  }

  std::string name = URIUtils::GetFileName(xmlFile);
  URIUtils::RemoveExtension(name);
  // guilib finds a window's XML file in lower case too
  StringUtils::ToLower(name);
  const auto it = m_qmlNames.find(name);
  if (it == m_qmlNames.end() || m_failedNames.contains(it->second))
    return {};
  return it->second;
}

bool CQtUi::IsOff()
{
  // a skin setting hands every window back to guilib, to compare the two
  if (!m_offCondition)
    m_offCondition =
        CServiceBroker::GetGUI()->GetInfoManager().Register("Skin.HasSetting(QtUiOff)");
  return m_offCondition->Get(INFO::DEFAULT_CONTEXT);
}

bool CQtUi::DrawsWindow(const CGUIWindow& window)
{
  if (m_skinDir.empty() || m_hostFailed || IsOff())
    return false;
  const auto it = std::ranges::find(m_windows, &window, &Window::window);
  if (it != m_windows.end() && it->id == window.GetID())
    return !it->name.empty();
  return !FindQmlName(window).empty();
}

bool CQtUi::Process(CGUIWindow* activeWindow,
                    const std::vector<std::shared_ptr<CGUIWindow>>& dialogs,
                    unsigned int currentTime)
{
  if (m_skinDir.empty() || m_hostFailed)
    return false;

  if (IsOff())
  {
    if (m_windows.empty())
      return false;
    if (m_host)
    {
      m_backend->BeginFrame();
      m_host->DestroyAllWindows();
    }
    m_windows.clear();
    m_order.clear();
    return true;
  }

  if (m_host && !m_hostFailed)
  {
    const RESOLUTION_INFO res = CServiceBroker::GetWinSystem()->GetGfxContext().GetResInfo();
    if (m_host->Resize(res.iWidth, res.iHeight))
    {
      CLog::Log(LOGINFO, "QtUi: scene at {}x{}", res.iWidth, res.iHeight);
      // windows are placed for the output size when they open
      m_host->DestroyAllWindows();
      m_windows.clear();
      m_order.clear();
    }
  }

  m_rendered.clear();
  if (activeWindow)
    m_rendered.push_back(activeWindow);
  for (const auto& dialog : dialogs)
  {
    if (dialog->IsDialogRunning())
      m_rendered.push_back(dialog.get());
  }

  m_backend->BeginFrame();
  bool changed = false;

  std::erase_if(m_windows,
                [this, &changed](const Window& entry)
                {
                  if (std::ranges::find(m_rendered, entry.window) != m_rendered.end())
                    return false;
                  if (entry.open)
                  {
                    m_host->DestroyWindow(entry.id);
                    changed = true;
                  }
                  return true;
                });

  std::vector<int>& order = m_nextOrder;
  order.clear();
  for (CGUIWindow* window : m_rendered)
  {
    auto it = std::ranges::find(m_windows, window, &Window::window);
    if (it == m_windows.end())
      it = m_windows.insert(it, {window, window->GetID(), FindQmlName(*window)});
    Window& entry = *it;
    if (entry.name.empty())
      continue;

    const bool closing = window->IsAnimating(ANIM_TYPE_WINDOW_CLOSE);
    if (entry.open && entry.closing && !closing)
    {
      // opened again before its close animation ended
      m_host->DestroyWindow(entry.id);
      entry.open = false;
    }
    if (!entry.open)
    {
      if (!CreateHost())
        return false;
      if (!m_host->HasWindow(entry.name))
      {
        entry.name.clear();
        continue;
      }
      if (!m_host->OpenWindow(entry.id, entry.name))
      {
        CLog::Log(LOGERROR, "QtUi: {}: {}", entry.name, m_host->GetError());
        m_failedNames.insert(entry.name);
        entry.name.clear();
        continue;
      }
      entry.open = true;
      entry.closing = false;
      changed = true;
    }
    if (closing && !entry.closing)
    {
      m_host->CloseWindow(entry.id);
      entry.closing = true;
    }
    order.push_back(entry.id);
  }

  if (order != m_order)
  {
    m_host->SetWindowOrder(order);
    m_order.swap(order);
    changed = true;
  }

  if (!m_host || (m_order.empty() && !changed))
    return changed;

  const auto start = std::chrono::steady_clock::now();
  const bool drew = m_host->Frame(currentTime);
  const auto spent = std::chrono::steady_clock::now() - start;

  ++m_frames;
  if (drew)
  {
    ++m_draws;
    m_drawTime += spent;
    m_drawTimeMax = std::max(m_drawTimeMax, spent);
  }
  else
    m_idleTime += spent;
  if (m_frames >= STATISTICS_FRAMES)
    LogStatistics();

  return drew || changed;
}

void CQtUi::LogStatistics()
{
  using FloatMs = std::chrono::duration<double, std::milli>;
  const unsigned int idle = m_frames - m_draws;
  CLog::Log(LOGINFO,
            "QtUi: frames={} drawn={} draw_ms_avg={:.3f} draw_ms_max={:.3f} idle_ms_avg={:.4f} "
            "windows={}",
            m_frames, m_draws, m_draws ? FloatMs(m_drawTime).count() / m_draws : 0.0,
            FloatMs(m_drawTimeMax).count(), idle ? FloatMs(m_idleTime).count() / idle : 0.0,
            m_order.size());
  m_frames = 0;
  m_draws = 0;
  m_drawTime = {};
  m_drawTimeMax = {};
  m_idleTime = {};
}

bool CQtUi::IsPresented(const CGUIWindow* window) const
{
  return std::ranges::any_of(m_windows, [window](const Window& entry)
                             { return entry.window == window && entry.open; });
}

void CQtUi::RenderWindow(CGUIWindow& window) const
{
  CGUIControl::s_qtPresented = IsPresented(&window);
  window.DoRender();
  CGUIControl::s_qtPresented = false;
}

void CQtUi::RenderPass(CGUIWindow* activeWindow,
                       const std::vector<std::shared_ptr<CGUIWindow>>& dialogs) const
{
  // as CGUIWindowManager::RenderPassSingle() and RenderPassDual()
  auto renderList = dialogs;
  std::ranges::stable_sort(renderList, {},
                           [](const std::shared_ptr<CGUIWindow>& window)
                           { return window->GetRenderOrder(); });

  if (activeWindow)
    activeWindow->ClearBackground();

  CGraphicContext& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
  if (CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_guiFrontToBackRendering)
  {
    gfx.SetRenderOrder(RENDER_ORDER_FRONT_TO_BACK);
    for (auto it = renderList.rbegin(); it != renderList.rend(); ++it)
    {
      if ((*it)->IsDialogRunning())
        RenderWindow(**it);
    }
    if (activeWindow)
      RenderWindow(*activeWindow);
    gfx.SetRenderOrder(RENDER_ORDER_BACK_TO_FRONT);
  }

  // the scene goes above the windows it shows, and below the first other dialog above them
  bool presentedBelow = false;
  bool drawn = false;
  if (activeWindow)
  {
    presentedBelow = IsPresented(activeWindow);
    RenderWindow(*activeWindow);
  }
  for (const auto& window : renderList)
  {
    if (!window->IsDialogRunning())
      continue;
    const bool presented = IsPresented(window.get());
    if (presentedBelow && !presented && !drawn)
    {
      DrawScene();
      drawn = true;
    }
    presentedBelow |= presented;
    RenderWindow(*window);
  }
  if (!drawn)
    DrawScene();
}

void CQtUi::DrawScene() const
{
  CRenderSystemGLES* renderSystem =
      dynamic_cast<CRenderSystemGLES*>(CServiceBroker::GetRenderSystem());
  if (!renderSystem)
    return;

  CGraphicContext& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
  const RESOLUTION_INFO res = gfx.GetResInfo();
  gfx.SetRenderingResolution(res, false);

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, m_host->GetTexture());
  glEnable(GL_BLEND);
  glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

  renderSystem->EnableGUIShader(ShaderMethodGLES::SM_TEXTURE_NOBLEND);
  const GLint posLoc = renderSystem->GUIShaderGetPos();
  const GLint tex0Loc = renderSystem->GUIShaderGetCoord0();
  // Qt's output is premultiplied; the shader's limited-range offset has to follow alpha.
  glUniform1f(renderSystem->GUIShaderGetPma(), 1.0f);
  glUniform1f(renderSystem->GUIShaderGetDepth(), 1.0f);

  const GLfloat width = static_cast<GLfloat>(res.iWidth);
  const GLfloat height = static_cast<GLfloat>(res.iHeight);
  const GLfloat ver[4][2] = {{0.0f, 0.0f}, {width, 0.0f}, {width, height}, {0.0f, height}};
  // The texture's rows are bottom first.
  const GLfloat tex[4][2] = {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}};
  const GLubyte idx[4] = {0, 1, 3, 2};

  glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, ver);
  glVertexAttribPointer(tex0Loc, 2, GL_FLOAT, GL_FALSE, 0, tex);
  glEnableVertexAttribArray(posLoc);
  glEnableVertexAttribArray(tex0Loc);

  glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_BYTE, idx);
  // the Dolby Vision engine treats a GUI pass that drew nothing as empty
  CRenderSystemBase::m_GUIElementCount++;

  glDisableVertexAttribArray(posLoc);
  glDisableVertexAttribArray(tex0Loc);
  renderSystem->DisableGUIShader();
  glDisable(GL_BLEND);
  glBindTexture(GL_TEXTURE_2D, 0);
}
