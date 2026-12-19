/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "QtUiCondition.h"

#include "QtUiState.h"

#include <utility>

#include <QtCore/QStringList>

using namespace KODI::QTUI;

struct CStateCondition::SNode
{
  enum class Kind
  {
    Const,
    Not,
    And,
    Or,
    Value, //!< a property of a state object, as a bool or a string
    IsEmpty,
    IsEqual,
  };

  Kind kind{Kind::Const};
  bool constant{false};
  std::unique_ptr<SNode> a;
  std::unique_ptr<SNode> b;
  QPointer<QObject> object;
  QMetaProperty property;
  QString compare;

  QVariant Read() const { return object ? property.read(object) : QVariant(); }

  bool Bool() const
  {
    switch (kind)
    {
      case Kind::Const:
        return constant;
      case Kind::Not:
        return !a->Bool();
      case Kind::And:
        return a->Bool() && b->Bool();
      case Kind::Or:
        return a->Bool() || b->Bool();
      case Kind::Value:
        return Read().toBool();
      case Kind::IsEmpty:
        return a->Label().isEmpty();
      case Kind::IsEqual:
        return a->Label().compare(compare, Qt::CaseInsensitive) == 0;
    }
    return false;
  }

  QString Label() const { return kind == Kind::Value ? Read().toString() : QString(); }

  void Leaves(std::vector<const SNode*>& leaves) const
  {
    if (kind == Kind::Value)
      leaves.push_back(this);
    if (a)
      a->Leaves(leaves);
    if (b)
      b->Leaves(leaves);
  }
};

namespace
{

using SNode = CStateCondition::SNode;
using Node = std::unique_ptr<SNode>;

Node Const(bool value)
{
  auto node = std::make_unique<SNode>();
  node->constant = value;
  return node;
}

Node Unary(SNode::Kind kind, Node a)
{
  if (!a)
    return nullptr;
  auto node = std::make_unique<SNode>();
  node->kind = kind;
  node->a = std::move(a);
  return node;
}

Node Binary(SNode::Kind kind, Node a, Node b)
{
  if (!a || !b)
    return nullptr;
  auto node = Unary(kind, std::move(a));
  node->b = std::move(b);
  return node;
}

Node Value(QObject* object, const char* property)
{
  if (!object)
    return nullptr;
  const int index = object->metaObject()->indexOfProperty(property);
  if (index < 0)
    return nullptr;
  auto node = std::make_unique<SNode>();
  node->kind = SNode::Kind::Value;
  node->object = object;
  node->property = object->metaObject()->property(index);
  return node;
}

//! An info's parts: "Window(Home).Property(x)" is {window, [Home]}, {property, [x]}.
struct SPart
{
  QString name;
  QStringList params;
};

bool Split(const QString& info, std::vector<SPart>& parts, QString& path)
{
  int i = 0;
  const int n = info.size();
  while (i < n)
  {
    SPart part;
    while (i < n && info[i] != '(' && info[i] != '.')
      part.name += info[i++];
    part.name = part.name.trimmed().toLower();
    if (part.name.isEmpty())
      return false;
    if (i < n && info[i] == '(')
    {
      int depth = 1;
      QString param;
      for (++i; i < n && depth > 0; ++i)
      {
        const QChar c = info[i];
        if (c == '(')
          ++depth;
        else if (c == ')' && --depth == 0)
          break;
        if (c == ',' && depth == 1)
        {
          part.params.append(param.trimmed());
          param.clear();
          continue;
        }
        param += c;
      }
      if (depth != 0)
        return false;
      part.params.append(param.trimmed());
      ++i;
    }
    if (!path.isEmpty())
      path += '.';
    path += part.name;
    parts.push_back(std::move(part));
    if (i < n)
    {
      if (info[i] != '.')
        return false;
      ++i;
    }
  }
  return !parts.empty();
}

Node LabelNode(const QString& info, CStateHub& hub)
{
  std::vector<SPart> parts;
  QString path;
  if (!Split(info, parts, path))
    return nullptr;
  const QStringList& last = parts.back().params;

  if (path == "skin.string" && last.size() == 1)
    return Value(hub.Entry({StateKeyKind::SkinString, {}, last[0].toStdString()}), "value");
  if (path == "window.property" && parts[0].params.size() == 1 && last.size() == 1)
    return Value(hub.Entry({StateKeyKind::WindowProperty, parts[0].params[0].toStdString(),
                            last[0].toStdString()}),
                 "value");
  if (!last.isEmpty())
    return nullptr;
  static const std::pair<const char*, const char*> clock[] = {{"system.time", "time"},
                                                              {"system.date", "date"}};
  static const std::pair<const char*, const char*> system[] = {
      {"system.dvdlabel", "discLabel"}, {"system.profilename", "profileName"}};
  static const std::pair<const char*, const char*> weather[] = {
      {"weather.plugin", "provider"},       {"weather.location", "location"},
      {"weather.conditions", "condition"},  {"weather.temperature", "temperature"},
      {"weather.fanartcode", "fanartCode"}, {"weather.conditionsicon", "icon"}};
  for (const auto& [name, property] : clock)
    if (path == name)
      return Value(hub.Clock(), property);
  for (const auto& [name, property] : system)
    if (path == name)
      return Value(hub.System(), property);
  for (const auto& [name, property] : weather)
    if (path == name)
      return Value(hub.Weather(), property);
  if (path == "player.title")
    return Value(hub.Player()->Item(), "title");
  return nullptr;
}

Node Atom(const QString& atom, CStateHub& hub)
{
  const QString lower = atom.trimmed().toLower();
  if (lower == "true" || lower == "yes")
    return Const(true);
  if (lower == "false" || lower == "no")
    return Const(false);

  std::vector<SPart> parts;
  QString path;
  if (!Split(atom, parts, path))
    return nullptr;
  const QStringList& p = parts.back().params;

  if (path == "skin.hassetting" && p.size() == 1)
    return Value(hub.Entry({StateKeyKind::SkinBool, {}, p[0].toStdString()}), "value");
  if (path == "skin.string" && p.size() == 1)
    return Unary(SNode::Kind::Not, Unary(SNode::Kind::IsEmpty, LabelNode(atom, hub)));
  if (path == "skin.string" && p.size() == 2)
  {
    Node node = Unary(SNode::Kind::IsEqual, LabelNode("Skin.String(" + p[0] + ")", hub));
    if (node)
      node->compare = p[1];
    return node;
  }
  if (path == "string.isempty" && p.size() == 1)
    return Unary(SNode::Kind::IsEmpty, LabelNode(p[0], hub));
  if (path == "string.isequal" && p.size() == 2)
  {
    Node node = Unary(SNode::Kind::IsEqual, LabelNode(p[0], hub));
    if (node)
      node->compare = p[1];
    return node;
  }
  if (path == "library.hascontent" && p.size() == 1)
  {
    static const std::pair<const char*, const char*> content[] = {
        {"movies", "hasMovies"},         {"tvshows", "hasTvShows"},
        {"musicvideos", "hasMusicVideos"}, {"music", "hasMusic"},
        {"moviesets", "hasMovieSets"},   {"singles", "hasSingles"},
        {"compilations", "hasCompilations"}, {"boxsets", "hasBoxsets"},
        {"video", "hasVideo"}};
    for (const auto& [type, property] : content)
      if (p[0].compare(type, Qt::CaseInsensitive) == 0)
        return Value(hub.Library(), property);
    return nullptr;
  }
  if (path == "system.hasaddon" && p.size() == 1)
    return Value(hub.AddonEntry(p[0]), "installed");
  if (path == "system.addonisenabled" && p.size() == 1)
    return Value(hub.AddonEntry(p[0]), "enabled");
  if (path == "system.getbool" && p.size() == 1)
    return Value(hub.Entry({StateKeyKind::Setting, {}, p[0].toStdString()}), "value");
  if (path.startsWith("window.is") && p.size() == 1)
  {
    static const std::pair<const char*, const char*> window[] = {
        {"window.isactive", "active"},
        {"window.isvisible", "visible"},
        {"window.isdialogtopmost", "topmost"}};
    for (const auto& [name, property] : window)
      if (path == name)
        return Value(hub.WindowEntry(p[0]), property);
    return nullptr;
  }
  if (!p.isEmpty())
    return nullptr;
  struct SFlag
  {
    const char* name;
    QObject* object;
    const char* property;
  };
  const SFlag flags[] = {
      {"library.isscanning", hub.Library(), "scanning"},
      {"library.isscanningvideo", hub.Library(), "scanningVideo"},
      {"library.isscanningmusic", hub.Library(), "scanningMusic"},
      {"system.haspvraddon", hub.System(), "hasPvrClient"},
      {"system.hasmediadvd", hub.System(), "discPresent"},
      {"system.hasactivemodaldialog", hub.Windows(), "modalDialog"},
      {"system.hasvisiblemodaldialog", hub.Windows(), "visibleModalDialog"},
      {"weather.isfetched", hub.Weather(), "fetched"},
      {"player.hasmedia", hub.Player(), "active"},
      {"player.hasvideo", hub.Player(), "hasVideo"},
      {"player.hasaudio", hub.Player(), "hasAudio"},
      {"player.hasgame", hub.Player(), "hasGame"},
      {"player.paused", hub.Player(), "paused"},
      {"player.playing", hub.Player(), "playing"},
      {"player.caching", hub.Player(), "caching"},
  };
  for (const SFlag& flag : flags)
    if (path == flag.name)
      return Value(flag.object, flag.property);
  return nullptr;
}

// Kodi's precedence: ! binds tightest, then +, then |; [ ] groups.
class CParser
{
public:
  CParser(const QString& text, CStateHub& hub) : m_text(text), m_hub(hub) {}

  Node Parse()
  {
    Node node = Or();
    Skip();
    return m_pos == m_text.size() ? std::move(node) : nullptr;
  }

private:
  void Skip()
  {
    while (m_pos < m_text.size() && m_text[m_pos].isSpace())
      ++m_pos;
  }

  bool Take(QChar c)
  {
    Skip();
    if (m_pos < m_text.size() && m_text[m_pos] == c)
    {
      ++m_pos;
      return true;
    }
    return false;
  }

  Node Or()
  {
    Node node = And();
    while (node && Take('|'))
      node = Binary(SNode::Kind::Or, std::move(node), And());
    return node;
  }

  Node And()
  {
    Node node = Unary();
    while (node && Take('+'))
      node = Binary(SNode::Kind::And, std::move(node), Unary());
    return node;
  }

  Node Unary()
  {
    if (Take('!'))
      return ::Unary(SNode::Kind::Not, Unary());
    if (Take('['))
    {
      Node node = Or();
      return Take(']') ? std::move(node) : nullptr;
    }
    Skip();
    const int start = m_pos;
    int depth = 0;
    for (; m_pos < m_text.size(); ++m_pos)
    {
      const QChar c = m_text[m_pos];
      if (c == '(')
        ++depth;
      else if (c == ')')
        --depth;
      else if (depth == 0 && (c == '+' || c == '|' || c == ']' || c == '['))
        break;
    }
    const QString atom = m_text.mid(start, m_pos - start).trimmed();
    if (atom.isEmpty() || atom.contains('$'))
      return nullptr;
    return Atom(atom, m_hub);
  }

  const QString& m_text;
  CStateHub& m_hub;
  int m_pos{0};
};

} // namespace

std::unique_ptr<CStateCondition> CStateCondition::CompileBool(const QString& expression,
                                                              CStateHub& hub)
{
  const QString text = expression.contains(QLatin1String("$EXP["), Qt::CaseInsensitive)
                           ? QString::fromStdString(hub.ExpandCondition(expression.toStdString()))
                           : expression;
  Node root = CParser(text, hub).Parse();
  if (!root)
    return nullptr;
  std::unique_ptr<CStateCondition> condition(new CStateCondition);
  condition->m_root = std::move(root);
  return condition;
}

std::unique_ptr<CStateCondition> CStateCondition::CompileLabel(const QString& label,
                                                               CStateHub& hub)
{
  const QString text = label.trimmed();
  if (!text.startsWith(QLatin1String("$INFO["), Qt::CaseInsensitive) || !text.endsWith(']') ||
      text.count('$') != 1)
    return nullptr;
  Node root = LabelNode(text.mid(6, text.size() - 7), hub);
  if (!root)
    return nullptr;
  std::unique_ptr<CStateCondition> condition(new CStateCondition);
  condition->m_root = std::move(root);
  return condition;
}

CStateCondition::~CStateCondition()
{
  for (const QMetaObject::Connection& connection : m_connections)
    QObject::disconnect(connection);
}

bool CStateCondition::Bool() const
{
  return m_root->Bool();
}

QString CStateCondition::Label() const
{
  return m_root->Label();
}

void CStateCondition::Connect(QObject* receiver, const QMetaMethod& method)
{
  std::vector<const SNode*> leaves;
  m_root->Leaves(leaves);
  for (const SNode* leaf : leaves)
    m_connections.push_back(
        QObject::connect(leaf->object, leaf->property.notifySignal(), receiver, method));
}
