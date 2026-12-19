/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiTypes.h"

#include "QtUiNative.h"
#include "QtUiTexture.h"

#include <utility>

#include <QtQml/QQmlEngine>
#include <QtQml/qqml.h>
#include <QtQuick/QQuickItem>

using namespace KODI::QTUI;

namespace
{

//! The nearest item an object belongs to.
const QQuickItem* AnchorOf(const QObject* object)
{
  for (const QObject* p = object->parent(); p; p = p->parent())
  {
    if (const auto* item = qobject_cast<const QQuickItem*>(p))
      return item;
  }
  return nullptr;
}

IBackend* Backend()
{
  SHostContext* context = HostContext();
  return context ? context->backend : nullptr;
}

CKodiSingleton* g_singleton = nullptr;

} // namespace

void KODI::QTUI::RegisterQmlTypes()
{
  static bool registered = false;
  if (registered)
    return;
  registered = true;

  const char* uri = "Kodi";
  qmlRegisterType<CInfoBool>(uri, 1, 0, "InfoBool");
  qmlRegisterType<CInfoLabel>(uri, 1, 0, "InfoLabel");
  qmlRegisterType<CControlState>(uri, 1, 0, "ControlState");
  qmlRegisterType<CContainerState>(uri, 1, 0, "ContainerState");
  qmlRegisterType<CWindowState>(uri, 1, 0, "WindowState");
  qmlRegisterType<CGroupState>(uri, 1, 0, "GroupState");
  qmlRegisterType<CTextureItem>(uri, 1, 0, "Texture");
  RegisterNativeTypes(uri);
  g_singleton = new CKodiNative;
  qmlRegisterSingletonInstance(uri, 1, 0, "Kodi", g_singleton);
}

void KODI::QTUI::ResetQmlSingleton()
{
  if (g_singleton)
    g_singleton->Reset();
}

CBackendObject::~CBackendObject()
{
  SetPolled(false);
}

void CBackendObject::componentComplete()
{
  m_windowId = WindowIdOf(this);
  m_complete = true;
  Refresh(Backend());
}

void CBackendObject::NoteChange()
{
  if (SHostContext* context = HostContext())
    context->registry.NoteChange();
}

void CBackendObject::InputsChanged()
{
  if (m_complete)
    Refresh(Backend());
}

void CBackendObject::SetPolled(bool polled)
{
  SHostContext* context = HostContext();
  if (!context)
    return;
  if (polled)
    context->registry.Add(this, AnchorOf(this), DrivesVisibility());
  else
    context->registry.Remove(this);
}

// InfoBool

void CInfoBool::setExpression(const QString& expression)
{
  if (m_expression == expression)
    return;
  m_expression = expression;
  Q_EMIT expressionChanged();
  m_handle = -1;
  InputsChanged();
}

void CInfoBool::setContainerId(int id)
{
  if (m_item.containerId == id)
    return;
  m_item.containerId = id;
  Q_EMIT containerIdChanged();
  InputsChanged();
}

void CInfoBool::setItemIndex(int index)
{
  if (m_item.index == index)
    return;
  m_item.index = index;
  Q_EMIT itemIndexChanged();
  InputsChanged();
}

void CInfoBool::Refresh(IBackend* backend)
{
  if (m_expression.isEmpty() || !backend)
  {
    SetPolled(false);
    SetValue(m_expression.isEmpty());
    return;
  }
  if (m_handle < 0)
    m_handle = backend->RegisterBool(m_windowId, m_expression.toStdString());
  SetPolled(true);
  Poll(*backend);
}

void CInfoBool::Poll(IBackend& backend)
{
  SetValue(backend.GetBool(m_handle, m_item));
}

void CInfoBool::SetValue(bool value)
{
  if (m_value == value)
    return;
  m_value = value;
  NoteChange();
  Q_EMIT valueChanged();
}

// InfoLabel

void CInfoLabel::setText(const QString& text)
{
  if (m_text == text)
    return;
  m_text = text;
  Q_EMIT textChanged();
  m_handle = -1;
  InputsChanged();
}

void CInfoLabel::setFallback(const QString& fallback)
{
  if (m_fallback == fallback)
    return;
  m_fallback = fallback;
  Q_EMIT fallbackChanged();
  m_handle = -1;
  InputsChanged();
}

void CInfoLabel::setContainerId(int id)
{
  if (m_item.containerId == id)
    return;
  m_item.containerId = id;
  Q_EMIT containerIdChanged();
  InputsChanged();
}

void CInfoLabel::setItemIndex(int index)
{
  if (m_item.index == index)
    return;
  m_item.index = index;
  Q_EMIT itemIndexChanged();
  InputsChanged();
}

void CInfoLabel::setImage(bool image)
{
  if (m_image == image)
    return;
  m_image = image;
  Q_EMIT imageChanged();
  m_handle = -1;
  InputsChanged();
}

void CInfoLabel::setInfoUpdate(int ms)
{
  if (m_infoUpdate == ms)
    return;
  m_infoUpdate = ms;
  Q_EMIT infoUpdateChanged();
}

void CInfoLabel::Refresh(IBackend* backend)
{
  const QChar dollar('$');
  const bool dynamic =
      m_text.contains(dollar) || (m_text.isEmpty() && m_fallback.contains(dollar));
  if (!dynamic || !backend)
  {
    SetPolled(false);
    m_raw.clear();
    m_stamp = 0;
    SetValue(m_text.isEmpty() ? m_fallback : m_text);
    return;
  }
  if (m_handle < 0)
    m_handle = m_image ? backend->RegisterImage(m_windowId, m_text.toStdString(),
                                                m_fallback.toStdString())
                       : backend->RegisterLabel(m_windowId, m_text.toStdString(),
                                                m_fallback.toStdString());
  SetPolled(true);
  m_stamp = 0;
  backend->UpdateLabel(m_handle, m_item, m_raw, m_stamp);
  SetValue(QString::fromStdString(m_raw));
}

void CInfoLabel::Poll(IBackend& backend)
{
  if (m_infoUpdate > 0)
  {
    const int64_t now = HostContext()->registry.Now();
    if (now - m_updated >= m_infoUpdate)
    {
      m_updated = now;
      m_stamp = 0;
    }
  }
  if (backend.UpdateLabel(m_handle, m_item, m_raw, m_stamp))
    SetValue(QString::fromStdString(m_raw));
}

void CInfoLabel::SetValue(const QString& value)
{
  if (m_value == value)
    return;
  m_value = value;
  NoteChange();
  Q_EMIT valueChanged();
}

// ControlState

void CControlState::setControlId(int id)
{
  if (m_controlId == id)
    return;
  m_controlId = id;
  Q_EMIT controlIdChanged();
  InputsChanged();
}

void CControlState::Refresh(IBackend* backend)
{
  const bool polled = backend && m_controlId != 0;
  SetPolled(polled);
  if (polled)
    Poll(*backend);
  else
    SetState(ControlState{});
}

void CControlState::Poll(IBackend& backend)
{
  SetState(backend.GetControl(m_windowId, m_controlId));
}

void CControlState::SetState(const ControlState& state)
{
  if (state == m_state)
    return;
  const ControlState old = std::exchange(m_state, state);
  NoteChange();
  if (old.exists != state.exists)
    Q_EMIT existsChanged();
  if (old.visible != state.visible)
    Q_EMIT visibleChanged();
  if (old.focused != state.focused)
    Q_EMIT focusedChanged();
  if (old.enabled != state.enabled)
    Q_EMIT enabledChanged();
  if (old.selected != state.selected)
    Q_EMIT selectedChanged();
  if (old.type != state.type)
    Q_EMIT typeChanged();
  if (old.label != state.label)
    Q_EMIT labelChanged();
  if (old.label2 != state.label2)
    Q_EMIT label2Changed();
  if (old.texture != state.texture)
    Q_EMIT textureChanged();
  if (old.value != state.value)
    Q_EMIT valueChanged();
  if (old.scroll != state.scroll)
    Q_EMIT scrollChanged();
  if (old.x != state.x)
    Q_EMIT xChanged();
  if (old.y != state.y)
    Q_EMIT yChanged();
  if (old.width != state.width)
    Q_EMIT widthChanged();
  if (old.height != state.height)
    Q_EMIT heightChanged();
  if (old.cursor != state.cursor)
    Q_EMIT cursorChanged();
  if (old.cursorShown != state.cursorShown)
    Q_EMIT cursorShownChanged();
  if (old.hint != state.hint)
    Q_EMIT hintChanged();
}

// WindowState

void CWindowState::Refresh(IBackend* backend)
{
  SetPolled(backend != nullptr);
  if (backend)
    Poll(*backend);
  else
    SetState(WindowState{});
}

void CWindowState::Poll(IBackend& backend)
{
  SetState(backend.GetWindow(m_windowId));
}

void CWindowState::SetState(const WindowState& state)
{
  if (state == m_state)
    return;
  const WindowState old = std::exchange(m_state, state);
  NoteChange();
  if (old.exists != state.exists)
    Q_EMIT existsChanged();
  if (old.x != state.x)
    Q_EMIT xChanged();
  if (old.y != state.y)
    Q_EMIT yChanged();
  if (old.width != state.width)
    Q_EMIT widthChanged();
  if (old.height != state.height)
    Q_EMIT heightChanged();
}

// ContainerState

void CContainerState::setControlId(int id)
{
  if (m_controlId == id)
    return;
  m_controlId = id;
  Q_EMIT controlIdChanged();
  InputsChanged();
}

void CContainerState::Refresh(IBackend* backend)
{
  const bool polled = backend && m_controlId != 0;
  SetPolled(polled);
  if (polled)
    Poll(*backend);
  else
    SetState(ContainerState{});
}

void CContainerState::Poll(IBackend& backend)
{
  SetState(backend.GetContainer(m_windowId, m_controlId));
}

void CContainerState::SetState(const ContainerState& state)
{
  if (state == m_state)
    return;
  const ContainerState old = std::exchange(m_state, state);
  NoteChange();
  if (old.exists != state.exists)
    Q_EMIT existsChanged();
  if (old.focused != state.focused)
    Q_EMIT focusedChanged();
  if (old.itemCount != state.itemCount)
    Q_EMIT itemCountChanged();
  if (old.offset != state.offset)
    Q_EMIT offsetChanged();
  if (old.cursor != state.cursor)
    Q_EMIT cursorChanged();
  if (old.scroll != state.scroll)
    Q_EMIT scrollChanged();
  if (old.generation != state.generation)
    Q_EMIT generationChanged();
}

// GroupState

void CGroupState::setControlId(int id)
{
  if (m_controlId == id)
    return;
  m_controlId = id;
  Q_EMIT controlIdChanged();
  InputsChanged();
}

QVariantList CGroupState::children() const
{
  QVariantList list;
  list.reserve(static_cast<qsizetype>(m_children.size()));
  for (const ChildInfo& child : m_children)
    list.append(QVariantMap{{QStringLiteral("id"), child.id},
                            {QStringLiteral("type"), QString::fromStdString(child.type)}});
  return list;
}

void CGroupState::Refresh(IBackend* backend)
{
  const bool polled = backend && m_controlId != 0;
  SetPolled(polled);
  if (polled)
    Poll(*backend);
  else
    SetChildren({});
}

void CGroupState::Poll(IBackend& backend)
{
  SetChildren(backend.GetChildren(m_windowId, m_controlId));
}

void CGroupState::SetChildren(std::vector<ChildInfo>&& children)
{
  if (children == m_children)
    return;
  m_children = std::move(children);
  NoteChange();
  Q_EMIT childrenChanged();
}

// Kodi

QColor CKodiSingleton::color(const QString& name)
{
  auto it = m_colors.constFind(name);
  if (it != m_colors.constEnd())
    return *it;

  uint32_t argb = 0;
  IBackend* backend = Backend();
  if (backend)
    argb = backend->GetColor(name.toStdString());
  if (argb == 0)
  {
    QStringView hex(name);
    hex = hex.trimmed();
    if (hex.startsWith(u'#'))
      hex = hex.mid(1);
    else if (hex.startsWith(u"0x", Qt::CaseInsensitive))
      hex = hex.mid(2);
    bool ok = false;
    const uint32_t value = hex.toUInt(&ok, 16);
    if (ok && hex.size() == 8)
      argb = value;
    else if (ok && hex.size() == 6)
      argb = 0xff000000u | value;
  }
  const QColor color = QColor::fromRgba(argb);
  m_colors.insert(name, color);
  return color;
}

QString CKodiSingleton::fontFamily(const QString& fileName)
{
  SHostContext* context = HostContext();
  return context ? LoadSkinFont(*context, fileName) : QString();
}
