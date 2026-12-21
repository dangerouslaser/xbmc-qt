/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBackend.h"
#include "QtUiCondition.h"
#include "QtUiContext.h"

#include <memory>
#include <string>
#include <vector>

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QVariantList>
#include <QtGui/QColor>
#include <QtQml/QQmlParserStatus>

namespace KODI::QTUI
{

//! Registers the QML module Kodi.
void RegisterQmlTypes();
//! Forget what the singleton Kodi cached for the previous skin; take the strings from \p backend.
void ResetQmlSingleton(IBackend* backend);

/*!
 * \brief Base of the types that follow application state.
 *
 * Inputs are applied once the component is complete; an object polls only
 * while it has something to ask.
 */
class CBackendObject : public QObject, public QQmlParserStatus, public IPollable
{
  Q_OBJECT
  Q_INTERFACES(QQmlParserStatus)

public:
  using QObject::QObject;
  ~CBackendObject() override;

  void classBegin() override {}
  void componentComplete() override;

protected:
  //! The inputs changed: register with the backend and update the outputs.
  virtual void Refresh(IBackend* backend) = 0;
  void InputsChanged();
  //! \param intervalMs as CPollRegistry::Add()
  void SetPolled(bool polled, int intervalMs = 0);
  //! Outputs changed.
  void NoteChange();
  //! Whether the visibility of the item the object is declared in may follow the object.
  virtual bool DrivesVisibility() const { return false; }

  int m_windowId{0};
  bool m_native{false}; //!< of a native window
  bool m_complete{false};

private:
  int m_pollInterval{-1};
};

/*!
 * \brief InfoBool and InfoLabel: a Kodi condition or label. In a native window, one made only
 * of values the state model follows is evaluated from it when they change; any other is polled
 * every interval ms.
 */
class CInfoObject : public CBackendObject
{
  Q_OBJECT
  //! ms between polls; -1 (default): 1000 in native windows, else every frame
  Q_PROPERTY(int interval READ interval WRITE setInterval NOTIFY intervalChanged)

public:
  using CBackendObject::CBackendObject;
  ~CInfoObject() override;

  int interval() const { return m_interval; }
  void setInterval(int ms);

Q_SIGNALS:
  void intervalChanged();

protected:
  int PollInterval() const;
  /*!
   * \brief Follow the state model for \p text if it covers it.
   * \return true if it does; StateChanged() then follows its changes
   */
  bool Compile(const QString& text, bool label);
  void Uncompile();
  //! A value the compiled condition depends on changed.
  virtual void StateChanged() = 0;
  //! QTUI_STATE_VERIFY=1: compiled conditions are also polled, and compared with Kodi.
#ifdef HAVE_DEBUG_TOOLS
  static bool Verify();
#else
  static constexpr bool Verify() { return false; }
#endif

  std::unique_ptr<CStateCondition> m_condition;
  int m_mismatches{0};

private Q_SLOTS:
  void OnStateChanged() { StateChanged(); }

private:
  int m_interval{-1};
  bool m_compileFailed{false};
};

class CInfoBool : public CInfoObject
{
  Q_OBJECT
  Q_PROPERTY(QString expression READ expression WRITE setExpression NOTIFY expressionChanged)
  Q_PROPERTY(int containerId READ containerId WRITE setContainerId NOTIFY containerIdChanged)
  Q_PROPERTY(int itemIndex READ itemIndex WRITE setItemIndex NOTIFY itemIndexChanged)
  Q_PROPERTY(bool value READ value NOTIFY valueChanged)
  //! The value until Kodi first answers for a condition registered between two rendezvous.
  Q_PROPERTY(bool provisional READ provisional WRITE setProvisional NOTIFY provisionalChanged)

public:
  using CInfoObject::CInfoObject;

  QString expression() const { return m_expression; }
  void setExpression(const QString& expression);
  int containerId() const { return m_item.containerId; }
  void setContainerId(int id);
  int itemIndex() const { return m_item.index; }
  void setItemIndex(int index);
  bool value() const { return m_value; }
  bool provisional() const { return m_provisional; }
  void setProvisional(bool provisional);

  void Poll(IBackend& backend) override;
  //! At a rendezvous: \p provisional, if still this object's handle, is registered as \p handle.
  void Registered(int provisional, int handle, IBackend& backend);

Q_SIGNALS:
  void expressionChanged();
  void containerIdChanged();
  void itemIndexChanged();
  void valueChanged();
  void provisionalChanged();

protected:
  void Refresh(IBackend* backend) override;
  bool DrivesVisibility() const override { return true; }
  void StateChanged() override;

private:
  void SetValue(bool value);

  QString m_expression;
  ItemRef m_item;
  int m_handle{-1}; //!< -1 none, < -1 provisional
  bool m_value{false};
  bool m_provisional{false};
};

/*!
 * \brief A condition's handle by window and expression; the backend gives the same one until
 * the skin unloads. Asked for between two rendezvous with \p waiting, a new condition gets a
 * provisional handle (< -1) at once; the next rendezvous registers it and tells \p waiting.
 * Without \p waiting the handle is registered at once.
 */
int BoolHandle(IBackend& backend, int windowId, const QString& expression, CInfoBool* waiting);

class CInfoLabel : public CInfoObject
{
  Q_OBJECT
  Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
  Q_PROPERTY(QString fallback READ fallback WRITE setFallback NOTIFY fallbackChanged)
  Q_PROPERTY(int containerId READ containerId WRITE setContainerId NOTIFY containerIdChanged)
  Q_PROPERTY(int itemIndex READ itemIndex WRITE setItemIndex NOTIFY itemIndexChanged)
  Q_PROPERTY(bool image READ image WRITE setImage NOTIFY imageChanged)
  Q_PROPERTY(int infoUpdate READ infoUpdate WRITE setInfoUpdate NOTIFY infoUpdateChanged)
  Q_PROPERTY(QString value READ value NOTIFY valueChanged)

public:
  using CInfoObject::CInfoObject;

  QString text() const { return m_text; }
  void setText(const QString& text);
  QString fallback() const { return m_fallback; }
  void setFallback(const QString& fallback);
  int containerId() const { return m_item.containerId; }
  void setContainerId(int id);
  int itemIndex() const { return m_item.index; }
  void setItemIndex(int index);
  //! True for a label that names a texture; see IBackend::RegisterImage().
  bool image() const { return m_image; }
  void setImage(bool image);
  //! An item label is evaluated again when its item changes and, if not 0, every this many ms,
  //! like an item layout's infoupdate.
  int infoUpdate() const { return m_infoUpdate; }
  void setInfoUpdate(int ms);
  QString value() const { return m_value; }

  void Poll(IBackend& backend) override;

Q_SIGNALS:
  void textChanged();
  void fallbackChanged();
  void containerIdChanged();
  void itemIndexChanged();
  void imageChanged();
  void infoUpdateChanged();
  void valueChanged();

protected:
  void Refresh(IBackend* backend) override;
  void StateChanged() override;

private:
  void SetValue(const QString& value);

  QString m_text;
  QString m_fallback;
  ItemRef m_item;
  bool m_image{false};
  int m_handle{-1};
  std::string m_raw;
  uint64_t m_stamp{0};
  int m_infoUpdate{0};
  int64_t m_updated{0};
  QString m_value;
};

class CControlState : public CBackendObject
{
  Q_OBJECT
  Q_PROPERTY(int controlId READ controlId WRITE setControlId NOTIFY controlIdChanged)
  Q_PROPERTY(bool exists READ exists NOTIFY existsChanged)
  Q_PROPERTY(bool visible READ visible NOTIFY visibleChanged)
  Q_PROPERTY(bool focused READ focused NOTIFY focusedChanged)
  Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged)
  Q_PROPERTY(bool selected READ selected NOTIFY selectedChanged)
  Q_PROPERTY(QString type READ type NOTIFY typeChanged)
  Q_PROPERTY(QString label READ label NOTIFY labelChanged)
  Q_PROPERTY(QString label2 READ label2 NOTIFY label2Changed)
  Q_PROPERTY(QString texture READ texture NOTIFY textureChanged)
  Q_PROPERTY(qreal value READ value NOTIFY valueChanged)
  Q_PROPERTY(qreal scroll READ scroll NOTIFY scrollChanged)
  Q_PROPERTY(qreal x READ x NOTIFY xChanged)
  Q_PROPERTY(qreal y READ y NOTIFY yChanged)
  Q_PROPERTY(qreal width READ width NOTIFY widthChanged)
  Q_PROPERTY(qreal height READ height NOTIFY heightChanged)
  Q_PROPERTY(int cursor READ cursor NOTIFY cursorChanged)
  Q_PROPERTY(bool cursorShown READ cursorShown NOTIFY cursorShownChanged)
  Q_PROPERTY(QString hint READ hint NOTIFY hintChanged)
  Q_PROPERTY(QColor color READ color NOTIFY colorChanged)
  Q_PROPERTY(int highlightStart READ highlightStart NOTIFY highlightChanged)
  Q_PROPERTY(int highlightEnd READ highlightEnd NOTIFY highlightChanged)

public:
  using CBackendObject::CBackendObject;

  int controlId() const { return m_controlId; }
  void setControlId(int id);
  bool exists() const { return m_state.exists; }
  bool visible() const { return m_state.visible; }
  bool focused() const { return m_state.focused; }
  bool enabled() const { return m_state.enabled; }
  bool selected() const { return m_state.selected; }
  QString type() const { return QString::fromStdString(m_state.type); }
  QString label() const { return QString::fromStdString(m_state.label); }
  QString label2() const { return QString::fromStdString(m_state.label2); }
  QString texture() const { return QString::fromStdString(m_state.texture); }
  qreal value() const { return m_state.value; }
  qreal scroll() const { return m_state.scroll; }
  qreal x() const { return m_state.x; }
  qreal y() const { return m_state.y; }
  qreal width() const { return m_state.width; }
  qreal height() const { return m_state.height; }
  int cursor() const { return m_state.cursor; }
  bool cursorShown() const { return m_state.cursorShown; }
  QString hint() const { return QString::fromStdString(m_state.hint); }
  QColor color() const { return QColor::fromRgba(m_state.color); }
  int highlightStart() const { return m_state.highlightStart; }
  int highlightEnd() const { return m_state.highlightEnd; }

  /*!
   * \brief Operate the control as guilib does with a key on it focused. \p action is an
   * action id or its name, as WindowItems.act() takes them: "select" (a radio button's toggle,
   * an edit's input, a button's click), "left" and "right" (a spin's steps) are meant; others
   * are handed on but not promised. A typed character (0xFFFE) is the first of \p text, as a
   * list jumps by it. Nothing waits on it: what it changes arrives in the properties.
   */
  Q_INVOKABLE void act(const QVariant& action, const QString& text = {});

  void Poll(IBackend& backend) override;

Q_SIGNALS:
  void controlIdChanged();
  void existsChanged();
  void visibleChanged();
  void focusedChanged();
  void enabledChanged();
  void selectedChanged();
  void typeChanged();
  void labelChanged();
  void label2Changed();
  void textureChanged();
  void valueChanged();
  void scrollChanged();
  void xChanged();
  void yChanged();
  void widthChanged();
  void heightChanged();
  void cursorChanged();
  void cursorShownChanged();
  void hintChanged();
  void colorChanged();
  void highlightChanged();

protected:
  void Refresh(IBackend* backend) override;
  bool DrivesVisibility() const override { return true; }

private:
  void SetState(const ControlState& state);

  int m_controlId{0};
  ControlState m_state;
};

//! The window's position and size as guilib has them now, for windows that move or size themselves.
class CWindowState : public CBackendObject
{
  Q_OBJECT
  Q_PROPERTY(bool exists READ exists NOTIFY existsChanged)
  Q_PROPERTY(qreal x READ x NOTIFY xChanged)
  Q_PROPERTY(qreal y READ y NOTIFY yChanged)
  Q_PROPERTY(qreal width READ width NOTIFY widthChanged)
  Q_PROPERTY(qreal height READ height NOTIFY heightChanged)

public:
  using CBackendObject::CBackendObject;

  bool exists() const { return m_state.exists; }
  qreal x() const { return m_state.x; }
  qreal y() const { return m_state.y; }
  qreal width() const { return m_state.width; }
  qreal height() const { return m_state.height; }

  void Poll(IBackend& backend) override;

Q_SIGNALS:
  void existsChanged();
  void xChanged();
  void yChanged();
  void widthChanged();
  void heightChanged();

protected:
  void Refresh(IBackend* backend) override;

private:
  void SetState(const WindowState& state);

  WindowState m_state;
};

class CContainerState : public CBackendObject
{
  Q_OBJECT
  Q_PROPERTY(int controlId READ controlId WRITE setControlId NOTIFY controlIdChanged)
  Q_PROPERTY(bool exists READ exists NOTIFY existsChanged)
  Q_PROPERTY(bool focused READ focused NOTIFY focusedChanged)
  Q_PROPERTY(int itemCount READ itemCount NOTIFY itemCountChanged)
  Q_PROPERTY(int offset READ offset NOTIFY offsetChanged)
  Q_PROPERTY(int cursor READ cursor NOTIFY cursorChanged)
  Q_PROPERTY(qreal scroll READ scroll NOTIFY scrollChanged)
  Q_PROPERTY(int generation READ generation NOTIFY generationChanged)

public:
  using CBackendObject::CBackendObject;

  int controlId() const { return m_controlId; }
  void setControlId(int id);
  bool exists() const { return m_state.exists; }
  bool focused() const { return m_state.focused; }
  int itemCount() const { return m_state.itemCount; }
  int offset() const { return m_state.offset; }
  int cursor() const { return m_state.cursor; }
  qreal scroll() const { return m_state.scroll; }
  int generation() const { return static_cast<int>(m_state.generation); }

  void Poll(IBackend& backend) override;

Q_SIGNALS:
  void controlIdChanged();
  void existsChanged();
  void focusedChanged();
  void itemCountChanged();
  void offsetChanged();
  void cursorChanged();
  void scrollChanged();
  void generationChanged();

protected:
  void Refresh(IBackend* backend) override;

private:
  void SetState(const ContainerState& state);

  int m_controlId{0};
  ContainerState m_state;
};

class CGroupState : public CBackendObject
{
  Q_OBJECT
  Q_PROPERTY(int controlId READ controlId WRITE setControlId NOTIFY controlIdChanged)
  Q_PROPERTY(QVariantList children READ children NOTIFY childrenChanged)

public:
  using CBackendObject::CBackendObject;

  int controlId() const { return m_controlId; }
  void setControlId(int id);
  QVariantList children() const;

  void Poll(IBackend& backend) override;

Q_SIGNALS:
  void controlIdChanged();
  void childrenChanged();

protected:
  void Refresh(IBackend* backend) override;

private:
  void SetChildren(std::vector<ChildInfo>&& children);

  int m_controlId{0};
  std::vector<ChildInfo> m_children;
};

//! The singleton Kodi.
class CKodiSingleton : public QObject
{
  Q_OBJECT

public:
  using QObject::QObject;

  //! A skin colour by name, else \p name read as AARRGGBB or RRGGBB hex.
  Q_INVOKABLE QColor color(const QString& name);
  //! Family of a font file of the skin's fonts directory.
  Q_INVOKABLE QString fontFamily(const QString& fileName);

  void Reset(IBackend* backend);

protected:
  QHash<int, QString> m_strings;
  //! m_strings has every string: one it lacks is empty.
  bool m_allStrings{false};

private:
  QHash<QString, QColor> m_colors;
};

} // namespace KODI::QTUI
