/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiTypes.h"

#include "QtUiCondition.h"
#include "QtUiNative.h"
#include "QtUiState.h"
#include "QtUiTexture.h"

#include <cstdio>
#include <utility>

#include <QtCore/QPointer>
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

struct SBoolHandles
{
  using Key = QPair<int, QString>;
  QHash<Key, int> handles; //!< by window and expression; < -1 provisional
  QHash<int, QList<QPointer<CInfoBool>>> waiting; //!< by provisional handle
  int next{-2};
};
SBoolHandles g_bools;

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
  RegisterStateTypes(uri);
  g_singleton = new CKodiNative;
  qmlRegisterSingletonInstance(uri, 1, 0, "Kodi", g_singleton);
}

void KODI::QTUI::ResetQmlSingleton(IBackend* backend)
{
  g_bools.handles.clear();
  g_bools.waiting.clear();
  if (g_singleton)
    g_singleton->Reset(backend);
}

namespace
{

void Resolve(IBackend& backend, int provisional, int handle)
{
  for (const QPointer<CInfoBool>& object : g_bools.waiting.take(provisional))
    if (object)
      object->Registered(provisional, handle, backend);
}

} // namespace

int KODI::QTUI::BoolHandle(IBackend& backend,
                           int windowId,
                           const QString& expression,
                           CInfoBool* waiting)
{
  const SBoolHandles::Key key{windowId, expression};
  const auto it = g_bools.handles.constFind(key);
  const int known = it != g_bools.handles.constEnd() ? *it : -1;
  if (known >= 0 || (known < -1 && waiting))
  {
    if (known < -1)
      g_bools.waiting[known].append(waiting);
    return known;
  }
  if (known == -1 && waiting)
  {
    const int provisional = g_bools.next;
    if (backend.Later(
            [&backend, key, provisional]
            {
              if (g_bools.handles.value(key) != provisional)
                return;
              const int handle = backend.RegisterBool(key.first, key.second.toStdString());
              g_bools.handles.insert(key, handle);
              Resolve(backend, provisional, handle);
            }))
    {
      --g_bools.next;
      g_bools.handles.insert(key, provisional);
      g_bools.waiting[provisional].append(waiting);
      return provisional;
    }
  }
  const int handle = backend.RegisterBool(windowId, expression.toStdString());
  g_bools.handles.insert(key, handle);
  if (known < -1)
    Resolve(backend, known, handle);
  return handle;
}

void CKodiSingleton::Reset(IBackend* backend)
{
  m_colors.clear();
  m_strings.clear();
  m_allStrings = false;
  if (!backend)
    return;
  // All at once, here at a rendezvous: asked one by one, a string first used between two would
  // wait for the next.
  for (const auto& [id, text] : backend->GetStrings())
    m_strings.insert(id, QString::fromStdString(text));
  m_allStrings = !m_strings.isEmpty();
}

CBackendObject::~CBackendObject()
{
  SetPolled(false);
}

void CBackendObject::componentComplete()
{
  m_windowId = WindowIdOf(this);
  m_native = IsNativeObject(this);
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

void CBackendObject::SetPolled(bool polled, int intervalMs)
{
  SHostContext* context = HostContext();
  if (!context)
    return;
  if (polled)
  {
    if (m_pollInterval >= 0 && m_pollInterval != intervalMs)
      context->registry.Remove(this);
    m_pollInterval = intervalMs;
    context->registry.Add(this, AnchorOf(this), DrivesVisibility(), intervalMs);
  }
  else
  {
    context->registry.Remove(this);
    m_pollInterval = -1;
  }
}

// InfoBool and InfoLabel

CInfoObject::~CInfoObject()
{
  Uncompile();
}

void CInfoObject::setInterval(int ms)
{
  if (m_interval == ms)
    return;
  m_interval = ms;
  Q_EMIT intervalChanged();
  Uncompile();
  InputsChanged();
}

int CInfoObject::PollInterval() const
{
  if (m_interval >= 0)
    return m_interval;
  return m_native ? 1000 : 0;
}

bool CInfoObject::Compile(const QString& text, bool label)
{
  if (m_condition)
    return true;
  SHostContext* context = HostContext();
  if (!m_native || m_interval >= 0 || m_compileFailed || !context || !context->state)
    return false;
  m_condition = label ? CStateCondition::CompileLabel(text, *context->state)
                      : CStateCondition::CompileBool(text, *context->state);
  if (!m_condition)
  {
    m_compileFailed = true;
    return false;
  }
  m_condition->Connect(
      this, staticMetaObject.method(staticMetaObject.indexOfSlot("OnStateChanged()")));
  context->state->CountCondition(1);
  return true;
}

void CInfoObject::Uncompile()
{
  m_compileFailed = false;
  m_mismatches = 0;
  if (!m_condition)
    return;
  m_condition.reset();
  if (SHostContext* context = HostContext(); context && context->state)
    context->state->CountCondition(-1);
}

#ifdef HAVE_DEBUG_TOOLS
bool CInfoObject::Verify()
{
  static const bool verify = qEnvironmentVariableIntValue("QTUI_STATE_VERIFY") != 0;
  return verify;
}
#endif

// InfoBool

void CInfoBool::setExpression(const QString& expression)
{
  if (m_expression == expression)
    return;
  m_expression = expression;
  Q_EMIT expressionChanged();
  m_handle = -1;
  Uncompile();
  InputsChanged();
}

void CInfoBool::setContainerId(int id)
{
  if (m_item.containerId == id)
    return;
  m_item.containerId = id;
  Q_EMIT containerIdChanged();
  Uncompile();
  InputsChanged();
}

void CInfoBool::setItemIndex(int index)
{
  if (m_item.index == index)
    return;
  m_item.index = index;
  Q_EMIT itemIndexChanged();
  Uncompile();
  InputsChanged();
}

void CInfoBool::Refresh(IBackend* backend)
{
  if (m_expression.isEmpty() || !backend)
  {
    SetPolled(false);
    Uncompile();
    SetValue(m_expression.isEmpty());
    return;
  }
  const bool compiled =
      m_item.containerId == 0 && m_item.index < 0 && Compile(m_expression, false);
  if (m_handle == -1 && (!compiled || Verify()))
    m_handle = BoolHandle(*backend, m_windowId, m_expression, this);
  if (compiled)
  {
    SetPolled(Verify(), 1000);
    SetValue(m_condition->Bool());
    return;
  }
  SetPolled(true, PollInterval());
  Poll(*backend);
}

void CInfoBool::setProvisional(bool provisional)
{
  if (m_provisional == provisional)
    return;
  m_provisional = provisional;
  Q_EMIT provisionalChanged();
  if (m_handle < -1 && !m_condition)
    SetValue(m_provisional);
}

void CInfoBool::Registered(int provisional, int handle, IBackend& backend)
{
  if (m_handle != provisional)
    return;
  m_handle = handle;
  Poll(backend);
}

void CInfoBool::Poll(IBackend& backend)
{
  if (m_handle < -1)
  {
    if (!m_condition)
      SetValue(m_provisional);
    return;
  }
  if (!m_condition)
  {
    SetValue(backend.GetBool(m_handle, m_item));
    return;
  }
#ifdef HAVE_DEBUG_TOOLS
  const bool kodi = backend.GetBool(m_handle, m_item);
  if (kodi == m_condition->Bool())
    m_mismatches = 0;
  else if (++m_mismatches == 2)
    std::fprintf(stderr, "QtUi state verify: InfoBool \"%s\" is %d, Kodi says %d\n",
                 qPrintable(m_expression), !kodi, kodi);
#endif
}

void CInfoBool::StateChanged()
{
  if (m_condition)
    SetValue(m_condition->Bool());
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
  Uncompile();
  InputsChanged();
}

void CInfoLabel::setFallback(const QString& fallback)
{
  if (m_fallback == fallback)
    return;
  m_fallback = fallback;
  Q_EMIT fallbackChanged();
  m_handle = -1;
  Uncompile();
  InputsChanged();
}

void CInfoLabel::setContainerId(int id)
{
  if (m_item.containerId == id)
    return;
  m_item.containerId = id;
  Q_EMIT containerIdChanged();
  Uncompile();
  InputsChanged();
}

void CInfoLabel::setItemIndex(int index)
{
  if (m_item.index == index)
    return;
  m_item.index = index;
  Q_EMIT itemIndexChanged();
  Uncompile();
  InputsChanged();
}

void CInfoLabel::setImage(bool image)
{
  if (m_image == image)
    return;
  m_image = image;
  Q_EMIT imageChanged();
  m_handle = -1;
  Uncompile();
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
    Uncompile();
    m_raw.clear();
    m_stamp = 0;
    SetValue(m_text.isEmpty() ? m_fallback : m_text);
    return;
  }
  const bool compiled = !m_image && m_fallback.isEmpty() && m_item.containerId == 0 &&
                        m_item.index < 0 && Compile(m_text, true);
  if (m_handle < 0 && (!compiled || Verify()))
    m_handle = m_image ? backend->RegisterImage(m_windowId, m_text.toStdString(),
                                                m_fallback.toStdString())
                       : backend->RegisterLabel(m_windowId, m_text.toStdString(),
                                                m_fallback.toStdString());
  if (compiled)
  {
    SetPolled(Verify(), 1000);
    SetValue(m_condition->Label());
    return;
  }
  SetPolled(true, PollInterval());
  m_stamp = 0;
  backend->UpdateLabel(m_handle, m_item, m_raw, m_stamp);
  SetValue(QString::fromStdString(m_raw));
}

void CInfoLabel::Poll(IBackend& backend)
{
  if (m_condition)
  {
#ifdef HAVE_DEBUG_TOOLS
    const std::string kodi = backend.GetLabel(m_handle, m_item);
    if (kodi == m_condition->Label().toStdString())
      m_mismatches = 0;
    else if (++m_mismatches == 2)
      std::fprintf(stderr, "QtUi state verify: InfoLabel \"%s\" is \"%s\", Kodi says \"%s\"\n",
                   qPrintable(m_text), qPrintable(m_condition->Label()), kodi.c_str());
#endif
    return;
  }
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

void CInfoLabel::StateChanged()
{
  if (m_condition)
    SetValue(m_condition->Label());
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

void CControlState::act(const QVariant& action, const QString& text)
{
  IBackend* backend = Backend();
  if (!backend || !m_complete || m_controlId == 0)
    return;
  bool numeric = false;
  int id = action.toInt(&numeric);
  if (!numeric)
    id = backend->TranslateAction(action.toString().toStdString());
  if (id > 0)
    backend->DoControlAction(m_windowId, m_controlId, id, text.toStdString());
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
  if (old.color != state.color)
    Q_EMIT colorChanged();
  if (old.highlightStart != state.highlightStart || old.highlightEnd != state.highlightEnd)
    Q_EMIT highlightChanged();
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
