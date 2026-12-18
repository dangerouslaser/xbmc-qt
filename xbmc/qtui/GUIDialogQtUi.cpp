/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GUIDialogQtUi.h"

#include "ServiceBroker.h"
#include "guilib/WindowIDs.h"
#include "input/actions/Action.h"
#include "input/actions/ActionIDs.h"
#include "qtui/host/QtUiHost.h"
#include "rendering/gles/RenderSystemGLES.h"
#include "utils/log.h"
#include "windowing/GraphicContext.h"
#include "windowing/WinSystem.h"

#include <algorithm>
#include <cstdlib>

#include <EGL/egl.h>

#include "system_gl.h"

namespace
{

// Qt::Key values; this file is built without Qt's headers.
constexpr int QT_KEY_ESCAPE = 0x01000000;
constexpr int QT_KEY_RETURN = 0x01000004;
constexpr int QT_KEY_LEFT = 0x01000012;
constexpr int QT_KEY_UP = 0x01000013;
constexpr int QT_KEY_RIGHT = 0x01000014;
constexpr int QT_KEY_DOWN = 0x01000015;

constexpr unsigned int STATISTICS_FRAMES = 600;

// Shown unless the environment variable QTUI_SCENE names a QML file.
constexpr const char* DEFAULT_SCENE = R"(
import QtQuick

Item {
    id: root
    focus: true
    property int selected: 0
    readonly property real u: height / 2160

    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 760 * root.u
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#00000000" }
            GradientStop { position: 1.0; color: "#e6000000" }
        }
    }

    Text {
        x: 200 * root.u; y: 1500 * root.u
        text: "Qt Quick in Kodi"
        color: "white"
        font.pixelSize: 110 * root.u
    }

    Text {
        x: 200 * root.u; y: 1640 * root.u
        text: "left / right: move, select: pulse, back: close"
        color: "#c0ffffff"
        font.pixelSize: 52 * root.u
    }

    Row {
        x: 200 * root.u; y: 1760 * root.u
        spacing: 40 * root.u
        Repeater {
            model: 6
            Rectangle {
                id: tile
                required property int index
                width: 300 * root.u; height: 170 * root.u; radius: 20 * root.u
                color: Qt.hsla(index / 6, 0.5, 0.35, 0.85)
                border { width: 6 * root.u; color: root.selected === index ? "white" : "transparent" }
                scale: root.selected === index ? 1.12 : 1.0
                Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                Text {
                    anchors.centerIn: parent
                    text: "Tile " + (tile.index + 1)
                    color: "white"
                    font.pixelSize: 48 * root.u
                }
            }
        }
    }

    Rectangle {
        x: 200 * root.u; y: 1990 * root.u
        width: parent.width - 400 * root.u; height: 12 * root.u; radius: height / 2
        color: "#50ffffff"
        Rectangle {
            id: marker
            width: 160 * root.u; height: parent.height; radius: height / 2
            color: "white"
            SequentialAnimation on x {
                id: sweep
                running: false
                loops: 3
                NumberAnimation { from: 0; to: marker.parent.width - marker.width; duration: 2000 }
                NumberAnimation { to: 0; duration: 2000 }
            }
        }
    }

    Keys.onLeftPressed: selected = Math.max(0, selected - 1)
    Keys.onRightPressed: selected = Math.min(5, selected + 1)
    Keys.onReturnPressed: sweep.restart()
}
)";

} // namespace

CGUIDialogQtUi::CGUIDialogQtUi() : CGUIDialog(WINDOW_DIALOG_QTUI, "", DialogModalityType::MODAL)
{
  m_needsScaling = false;
  m_loadType = KEEP_IN_MEMORY;
}

CGUIDialogQtUi::~CGUIDialogQtUi() = default;

void CGUIDialogQtUi::OnInitWindow()
{
  CGUIDialog::OnInitWindow();

  if (m_host || m_failed)
    return;

  const RESOLUTION_INFO res = CServiceBroker::GetWinSystem()->GetGfxContext().GetResInfo();
  m_width = res.iWidth;
  m_height = res.iHeight;

  auto host = std::make_unique<KODI::QTUI::CQtUiHost>();
  const char* scene = std::getenv("QTUI_SCENE");
  if (!host->Initialize(eglGetCurrentDisplay(), eglGetCurrentContext(), m_width, m_height) ||
      !(scene ? host->LoadFile(scene) : host->LoadData(DEFAULT_SCENE, "qtui-default.qml")))
  {
    CLog::Log(LOGERROR, "QtUi: {}", host->GetError());
    m_failed = true;
    // Qt's application object cannot be created a second time; keep what exists.
    m_host = std::move(host);
    return;
  }

  CLog::Log(LOGINFO, "QtUi: scene {} at {}x{}", scene ? scene : "(built in)", m_width, m_height);
  m_host = std::move(host);
}

void CGUIDialogQtUi::Process(unsigned int currentTime, CDirtyRegionList& dirtyregions)
{
  if (m_host && !m_failed)
  {
    const auto start = std::chrono::steady_clock::now();
    const bool drew = m_host->Frame(currentTime);
    const auto spent = std::chrono::steady_clock::now() - start;

    ++m_frames;
    if (drew)
    {
      ++m_draws;
      m_drawTime += spent;
      m_drawTimeMax = std::max(m_drawTimeMax, spent);
      MarkDirtyRegion();
    }
    else
      m_idleTime += spent;

    if (m_frames >= STATISTICS_FRAMES)
      LogStatistics();
  }

  m_renderRegion.SetRect(0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height));
}

void CGUIDialogQtUi::LogStatistics()
{
  using FloatMs = std::chrono::duration<double, std::milli>;
  const unsigned int idle = m_frames - m_draws;
  CLog::Log(LOGINFO, "QtUi: frames={} drawn={} draw_ms_avg={:.3f} draw_ms_max={:.3f} idle_ms_avg={:.4f}",
            m_frames, m_draws, m_draws ? FloatMs(m_drawTime).count() / m_draws : 0.0,
            FloatMs(m_drawTimeMax).count(), idle ? FloatMs(m_idleTime).count() / idle : 0.0);
  m_frames = 0;
  m_draws = 0;
  m_drawTime = {};
  m_drawTimeMax = {};
  m_idleTime = {};
}

void CGUIDialogQtUi::Render()
{
  if (!m_host || m_failed)
    return;

  CGraphicContext& gfx = CServiceBroker::GetWinSystem()->GetGfxContext();
  // The scene has transparent parts, so it belongs to the back-to-front pass only.
  if (gfx.GetRenderOrder() == RENDER_ORDER_FRONT_TO_BACK)
    return;

  CRenderSystemGLES* renderSystem =
      dynamic_cast<CRenderSystemGLES*>(CServiceBroker::GetRenderSystem());
  if (!renderSystem)
    return;

  gfx.SetRenderingResolution(gfx.GetResInfo(), false);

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

  const GLfloat width = static_cast<GLfloat>(m_width);
  const GLfloat height = static_cast<GLfloat>(m_height);
  const GLfloat ver[4][2] = {{0.0f, 0.0f}, {width, 0.0f}, {width, height}, {0.0f, height}};
  // The texture's rows are bottom first.
  const GLfloat tex[4][2] = {{0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f}};
  const GLubyte idx[4] = {0, 1, 3, 2};

  glVertexAttribPointer(posLoc, 2, GL_FLOAT, GL_FALSE, 0, ver);
  glVertexAttribPointer(tex0Loc, 2, GL_FLOAT, GL_FALSE, 0, tex);
  glEnableVertexAttribArray(posLoc);
  glEnableVertexAttribArray(tex0Loc);

  glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_BYTE, idx);
  CRenderSystemBase::m_GUIElementCount++;

  glDisableVertexAttribArray(posLoc);
  glDisableVertexAttribArray(tex0Loc);
  renderSystem->DisableGUIShader();
  glDisable(GL_BLEND);
  glBindTexture(GL_TEXTURE_2D, 0);
}

bool CGUIDialogQtUi::OnAction(const CAction& action)
{
  int key = 0;
  switch (action.GetID())
  {
    case ACTION_MOVE_LEFT:
      key = QT_KEY_LEFT;
      break;
    case ACTION_MOVE_RIGHT:
      key = QT_KEY_RIGHT;
      break;
    case ACTION_MOVE_UP:
      key = QT_KEY_UP;
      break;
    case ACTION_MOVE_DOWN:
      key = QT_KEY_DOWN;
      break;
    case ACTION_SELECT_ITEM:
      key = QT_KEY_RETURN;
      break;
    case ACTION_PREVIOUS_MENU:
    case ACTION_NAV_BACK:
      // The scene may handle Escape; otherwise the dialog closes.
      if (!m_host || m_failed || !m_host->SendKey(QT_KEY_ESCAPE, ""))
        Close();
      return true;
    default:
      return CGUIDialog::OnAction(action);
  }

  if (m_host && !m_failed)
    m_host->SendKey(key, "");
  return true;
}
