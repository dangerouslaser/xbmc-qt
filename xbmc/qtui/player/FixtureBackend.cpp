/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "FixtureBackend.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <climits>
#include <cstring>
#include <utility>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtGui/QImage>
#include <QtGui/QImageReader>

using namespace KODI::QTUI;

struct CFixtureBackend::Node
{
  enum class Type
  {
    Leaf,
    Not,
    And,
    Or,
  };
  Type type{Type::Leaf};
  std::string leaf;
  std::vector<std::shared_ptr<Node>> children;
};

namespace
{

constexpr int MAX_DEPTH = 16;

std::string Lower(std::string s)
{
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string Trim(const std::string& s)
{
  const auto begin = s.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos)
    return {};
  const auto end = s.find_last_not_of(" \t\r\n");
  return s.substr(begin, end - begin + 1);
}

std::string Key(const std::string& s)
{
  return Lower(Trim(s));
}

bool ReadJson(const QString& path, QJsonObject& object, std::string& error)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    error = path.toStdString() + ": " + file.errorString().toStdString();
    return false;
  }
  QJsonParseError parseError;
  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
  if (!doc.isObject())
  {
    error = path.toStdString() + ": " + parseError.errorString().toStdString() + " at offset " +
            std::to_string(parseError.offset);
    return false;
  }
  object = doc.object();
  return true;
}

uint32_t ParseColor(const QString& text)
{
  QString hex = text.trimmed();
  if (hex.startsWith('#'))
    hex = hex.mid(1);
  bool ok = false;
  const uint32_t value = hex.toUInt(&ok, 16);
  if (!ok)
    return 0;
  return hex.size() <= 6 ? (0xff000000u | value) : value;
}

// The parameters of $INFO[a,b,c]: split at commas outside brackets.
std::vector<std::string> SplitParams(const std::string& params)
{
  std::vector<std::string> out(1);
  int depth = 0;
  for (char c : params)
  {
    if (c == '[')
      ++depth;
    else if (c == ']')
      --depth;
    if (c == ',' && depth == 0)
      out.emplace_back();
    else
      out.back() += c;
  }
  return out;
}

// Kodi's condition syntax: ! before + before |, [ ] to group. Operators inside
// a leaf's parentheses belong to the leaf.
class CParser
{
public:
  using Node = CFixtureBackend::Node;

  explicit CParser(const std::string& text) : m_text(text) {}

  std::shared_ptr<Node> Parse() { return Or(); }

private:
  void Skip()
  {
    while (m_pos < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_pos])))
      ++m_pos;
  }
  bool Accept(char c)
  {
    Skip();
    if (m_pos < m_text.size() && m_text[m_pos] == c)
    {
      ++m_pos;
      return true;
    }
    return false;
  }
  std::shared_ptr<Node> Or()
  {
    auto left = And();
    while (Accept('|'))
    {
      auto node = std::make_shared<Node>();
      node->type = Node::Type::Or;
      node->children = {left, And()};
      left = node;
    }
    return left;
  }
  std::shared_ptr<Node> And()
  {
    auto left = Unary();
    while (Accept('+'))
    {
      auto node = std::make_shared<Node>();
      node->type = Node::Type::And;
      node->children = {left, Unary()};
      left = node;
    }
    return left;
  }
  std::shared_ptr<Node> Unary()
  {
    if (Accept('!'))
    {
      auto node = std::make_shared<Node>();
      node->type = Node::Type::Not;
      node->children = {Unary()};
      return node;
    }
    if (Accept('['))
    {
      auto node = Or();
      Accept(']');
      return node;
    }
    auto node = std::make_shared<Node>();
    std::string leaf;
    int depth = 0;
    while (m_pos < m_text.size())
    {
      const char c = m_text[m_pos];
      if (depth == 0 && (c == '+' || c == '|' || c == '[' || c == ']'))
        break;
      if (c == '(')
        ++depth;
      else if (c == ')' && depth > 0)
        --depth;
      leaf += c;
      ++m_pos;
    }
    node->leaf = Key(leaf);
    return node;
  }

  const std::string& m_text;
  size_t m_pos{0};
};

void ReadField(const QJsonValue& v, std::string& out)
{
  out = v.toVariant().toString().toStdString();
}

void ReadField(const QJsonValue& v, bool& out)
{
  out = v.toBool();
}

void ReadField(const QJsonValue& v, int& out)
{
  out = v.toInt();
}

void ReadField(const QJsonValue& v, int64_t& out)
{
  out = static_cast<int64_t>(v.toDouble());
}

void ReadField(const QJsonValue& v, float& out)
{
  out = static_cast<float>(v.toDouble());
}

//! An item as a fixture gives it: the field table's names, "art" and "details".
ItemData ReadItem(const QJsonObject& v)
{
  ItemData item;
#define QTUI_FIELD_READ(name, type, init) \
  if (v.contains(#name)) \
    ReadField(v.value(#name), item.name);
  QTUI_ROW_FIELDS(QTUI_FIELD_READ)
  QTUI_DETAIL_FIELDS(QTUI_FIELD_READ)
#undef QTUI_FIELD_READ
  // the name before the field table
  if (!v.contains("tvShowTitle") && v.contains("showTitle"))
    ReadField(v.value("showTitle"), item.tvShowTitle);
  if (!v.contains("title"))
    item.title = item.label;
  const QJsonObject art = v.value("art").toObject();
  for (auto a = art.begin(); a != art.end(); ++a)
    item.art.emplace_back(a.key().toStdString(), a.value().toString().toStdString());
  return item;
}

std::vector<StreamInfo> ReadStreams(const QJsonArray& array)
{
  std::vector<StreamInfo> streams;
  for (const QJsonValue& value : array)
  {
    const QJsonObject o = value.toObject();
    StreamInfo stream;
    stream.codec = o.value("codec").toString().toStdString();
    stream.language = o.value("language").toString().toStdString();
    stream.channels = o.value("channels").toInt();
    stream.width = o.value("width").toInt();
    stream.height = o.value("height").toInt();
    stream.aspect = static_cast<float>(o.value("aspect").toDouble());
    stream.hdrType = o.value("hdrType").toString().toStdString();
    streams.push_back(std::move(stream));
  }
  return streams;
}

ItemDetails ReadDetails(const QJsonObject& o)
{
  ItemDetails details;
  for (const QJsonValue& value : o.value("cast").toArray())
  {
    const QJsonObject c = value.toObject();
    details.cast.push_back({c.value("name").toString().toStdString(),
                            c.value("role").toString().toStdString(),
                            c.value("thumb").toString().toStdString()});
  }
  details.video = ReadStreams(o.value("video").toArray());
  details.audio = ReadStreams(o.value("audio").toArray());
  details.subtitles = ReadStreams(o.value("subtitles").toArray());
  for (const QJsonValue& value : o.value("versions").toArray())
    details.versions.push_back(value.toString().toStdString());
  return details;
}

// Actions a fixture knows, by their names in Kodi's keymaps, with Kodi's ids.
const std::pair<const char*, int> ACTIONS[] = {
    {"select", 7},  {"info", 11},     {"queue", 34},        {"play", 79},
    {"delete", 80}, {"contextmenu", 117}, {"togglewatched", 200}, {"queuenext", 251},
};

} // namespace

bool CFixtureBackend::Load(const std::string& skinDir,
                           const std::string& fixturePath,
                           std::string& error)
{
  const QDir dir(QString::fromStdString(skinDir));
  QJsonObject skin;
  const QString skinJson = dir.filePath(QStringLiteral("skin.json"));
  if (QFileInfo::exists(skinJson) && !ReadJson(skinJson, skin, error))
    return false;

  m_skinWidth = skin.value("width").toInt(m_skinWidth);
  m_skinHeight = skin.value("height").toInt(m_skinHeight);
  QString media = skin.value("media").toString();
  if (media.isEmpty())
    media = dir.filePath(QStringLiteral("media"));
  m_media = QDir::cleanPath(media).toStdString();
  m_skinRoot = QFileInfo(QString::fromStdString(m_media)).path().toStdString();

  const QJsonObject colors = skin.value("colors").toObject();
  for (auto it = colors.begin(); it != colors.end(); ++it)
    m_colors[Lower(it.key().toStdString())] = ParseColor(it.value().toString());
  const QJsonObject strings = skin.value("strings").toObject();
  for (auto it = strings.begin(); it != strings.end(); ++it)
    m_strings[it.key().toStdString()] = it.value().toString().toStdString();
  const QJsonObject variables = skin.value("variables").toObject();
  for (auto it = variables.begin(); it != variables.end(); ++it)
  {
    auto& values = m_variables[Lower(it.key().toStdString())];
    for (const QJsonValue& v : it.value().toArray())
    {
      const QJsonObject o = v.toObject();
      values.push_back(
          {o.value("condition").toString().toStdString(), o.value("value").toString().toStdString()});
    }
  }

  QJsonObject fixture;
  if (!fixturePath.empty() && !ReadJson(QString::fromStdString(fixturePath), fixture, error))
    return false;

  m_windowId = fixture.value("windowId").toInt(m_windowId);
  const QJsonObject bools = fixture.value("bools").toObject();
  for (auto it = bools.begin(); it != bools.end(); ++it)
    m_bools[Key(it.key().toStdString())] = it.value().toBool();
  const QJsonObject labels = fixture.value("labels").toObject();
  for (auto it = labels.begin(); it != labels.end(); ++it)
    m_labels[Key(it.key().toStdString())] = it.value().toVariant().toString().toStdString();

  // The state model follows the fixture's conditions and labels, unless its state says otherwise.
  StateBatch& state = m_state.state;
  state.library.known = true;
  state.library.hasMovies = Evaluate("Library.HasContent(movies)");
  state.library.hasMovieSets = Evaluate("Library.HasContent(moviesets)");
  state.library.hasTvShows = Evaluate("Library.HasContent(tvshows)");
  state.library.hasMusicVideos = Evaluate("Library.HasContent(musicvideos)");
  state.library.hasMusic = Evaluate("Library.HasContent(music)");
  state.clock.time = Resolve("$INFO[System.Time]");
  state.clock.date = Resolve("$INFO[System.Date]");
  state.system.hasPvrClient = Evaluate("System.HasPVRAddon");
  state.system.discPresent = Evaluate("System.HasMediaDVD");
  state.system.discLabel = Resolve("$INFO[System.DVDLabel]");
  state.weather.provider = Resolve("$INFO[Weather.Plugin]");
  state.player.active = Evaluate("Player.HasMedia");
  state.player.hasVideo = Evaluate("Player.HasVideo");
  state.player.hasAudio = Evaluate("Player.HasAudio");
  state.player.paused = Evaluate("Player.Paused");
  state.player.speed = Evaluate("Player.Playing") ? 1.0f : 0.0f;
  m_state.defaults = [this](const StateKey& key)
  {
    StateValue value;
    switch (key.kind)
    {
      case StateKeyKind::SkinBool:
        value.boolValue = Evaluate("Skin.HasSetting(" + key.key + ")");
        break;
      case StateKeyKind::SkinString:
        value.stringValue = Resolve("$INFO[Skin.String(" + key.key + ")]");
        break;
      case StateKeyKind::WindowProperty:
        value.stringValue = Resolve("$INFO[Window(" + key.window + ").Property(" + key.key + ")]");
        value.exists = !value.stringValue.empty();
        break;
      case StateKeyKind::Addon:
        value.addon.installed = Evaluate("System.HasAddon(" + key.key + ")");
        value.addon.enabled = Evaluate("System.AddonIsEnabled(" + key.key + ")");
        break;
      case StateKeyKind::Window:
        value.window.active = Evaluate("Window.IsActive(" + key.key + ")");
        value.window.visible = Evaluate("Window.IsVisible(" + key.key + ")");
        value.window.topmost = Evaluate("Window.IsDialogTopmost(" + key.key + ")");
        break;
      case StateKeyKind::WeatherData:
        value.stringValue = Resolve("$INFO[Weather.Data(" + key.key + ")]");
        break;
    }
    return value;
  };
  const QJsonObject playerObject = fixture.value("player").toObject();
  if (!playerObject.isEmpty())
  {
    PlayerDetails& details = m_state.state.playerDetails;
    for (const QJsonValue& value : playerObject.value("chapters").toArray())
    {
      const QJsonObject o = value.toObject();
      details.chapters.push_back(
          {o.value("name").toString().toStdString(),
           static_cast<int64_t>(o.value("start").toDouble()),
           o.value("thumb").toString().toStdString()});
    }
    const auto streams = [](const QJsonArray& array)
    {
      std::vector<PlayerStream> list;
      for (const QJsonValue& value : array)
      {
        const QJsonObject o = value.toObject();
        list.push_back({o.value("id").toInt(static_cast<int>(list.size())),
                        o.value("name").toString().toStdString(),
                        o.value("language").toString().toStdString(),
                        o.value("codec").toString().toStdString(), o.value("channels").toInt(),
                        o.value("forced").toBool(), o.value("external").toBool()});
      }
      return list;
    };
    details.audioStreams = streams(playerObject.value("audioStreams").toArray());
    details.audioStream = playerObject.value("audioStream").toInt(-1);
    details.subtitleStreams = streams(playerObject.value("subtitleStreams").toArray());
    details.subtitleStream = playerObject.value("subtitleStream").toInt(-1);
    details.subtitlesOn = playerObject.value("subtitlesOn").toBool();
    const QJsonObject video = playerObject.value("video").toObject();
    details.videoWidth = video.value("width").toInt();
    details.videoHeight = video.value("height").toInt();
    details.videoCodec = video.value("codec").toString().toStdString();
    details.hdrType = video.value("hdrType").toString().toStdString();
    details.videoAspect = static_cast<float>(video.value("aspect").toDouble());
    details.audioCodec = video.value("audioCodec").toString().toStdString();
    details.audioChannels = video.value("audioChannels").toInt();
    details.audioLanguage = video.value("audioLanguage").toString().toStdString();
    details.hasMenu = playerObject.value("hasMenu").toBool();
    details.playlistPosition = playerObject.value("playlistPosition").toInt();
    details.playlistLength = playerObject.value("playlistLength").toInt();
    const QJsonObject live = playerObject.value("live").toObject();
    details.live.channelName = live.value("channelName").toString().toStdString();
    details.live.channelNumber = live.value("channelNumber").toString().toStdString();
    details.live.channelIcon = live.value("channelIcon").toString().toStdString();
    details.live.title = live.value("title").toString().toStdString();
    details.live.startEpochMs = static_cast<int64_t>(live.value("start").toDouble());
    details.live.endEpochMs = static_cast<int64_t>(live.value("end").toDouble());
    details.live.nextTitle = live.value("nextTitle").toString().toStdString();
    details.live.nextStartEpochMs = static_cast<int64_t>(live.value("nextStart").toDouble());
    details.live.nextEndEpochMs = static_cast<int64_t>(live.value("nextEnd").toDouble());
    details.live.channelPath = live.value("channelPath").toString().toStdString();
    details.live.hasTeletext = live.value("hasTeletext").toBool();
    details.live.recording = live.value("recording").toBool();
    details.live.canRecord = live.value("canRecord").toBool();
    details.live.timeshift = live.value("timeshift").toBool();
    m_seekDelay = playerObject.value("seekDelay").toInt(m_seekDelay);
    m_state.Touch(STATE_PLAYER_DETAILS);
  }

  const QJsonObject stateValues = fixture.value("state").toObject();
  for (auto it = stateValues.begin(); it != stateValues.end(); ++it)
  {
    if (!SetState(it.key().toStdString(), it.value().toVariant().toString().toStdString()))
    {
      error = fixturePath + ": unknown state " + it.key().toStdString();
      return false;
    }
  }

  const QJsonObject controls = fixture.value("controls").toObject();
  for (auto it = controls.begin(); it != controls.end(); ++it)
  {
    const QJsonObject o = it.value().toObject();
    ControlState& c = m_controls[it.key().toInt()];
    c.exists = true;
    c.visible = o.value("visible").toBool(true);
    c.focused = o.value("focused").toBool(false);
    c.enabled = o.value("enabled").toBool(true);
    c.selected = o.value("selected").toBool(false);
    c.type = o.value("type").toString().toStdString();
    c.label = o.value("label").toString().toStdString();
    c.label2 = o.value("label2").toString().toStdString();
    c.texture = o.value("texture").toString().toStdString();
    c.value = static_cast<float>(o.value("value").toDouble());
    c.scroll = static_cast<float>(o.value("scroll").toDouble());
    c.color = o.value("color").toString().toUInt(nullptr, 16);
    c.cursor = o.value("cursor").toInt(-1);
    c.cursorShown = o.value("cursorShown").toBool(false);
    c.hint = o.value("hint").toString().toStdString();
    c.highlightStart = o.value("highlightStart").toInt();
    c.highlightEnd = o.value("highlightEnd").toInt();
  }

  const QJsonObject containers = fixture.value("containers").toObject();
  for (auto it = containers.begin(); it != containers.end(); ++it)
  {
    const QJsonObject o = it.value().toObject();
    Container& c = m_containers[it.key().toInt()];
    for (const QJsonValue& v : o.value("items").toArray())
    {
      const QJsonObject itemObject = v.toObject();
      Item item;
      const QJsonObject itemLabels = itemObject.value("labels").toObject();
      for (auto l = itemLabels.begin(); l != itemLabels.end(); ++l)
        item.labels[Key(l.key().toStdString())] = l.value().toVariant().toString().toStdString();
      const QJsonObject itemBools = itemObject.value("bools").toObject();
      for (auto b = itemBools.begin(); b != itemBools.end(); ++b)
        item.bools[Key(b.key().toStdString())] = b.value().toBool();
      c.items.push_back(std::move(item));
    }
    c.state.exists = true;
    c.state.focused = o.value("focused").toBool(false);
    c.state.itemCount = o.value("itemCount").toInt(static_cast<int>(c.items.size()));
    c.state.offset = o.value("offset").toInt();
    c.state.cursor = o.value("cursor").toInt();
    c.state.scroll = static_cast<float>(o.value("scroll").toDouble());
    c.state.generation = 1;
  }

  const QJsonObject groups = fixture.value("groups").toObject();
  for (auto it = groups.begin(); it != groups.end(); ++it)
  {
    auto& children = m_groups[it.key().toInt()];
    for (const QJsonValue& v : it.value().toArray())
    {
      const QJsonObject o = v.toObject();
      children.push_back({o.value("id").toInt(), o.value("type").toString().toStdString()});
    }
  }

  const QJsonObject tv = fixture.value("tv").toObject();
  for (const QJsonValue& v : tv.value("channels").toArray())
  {
    const QJsonObject o = v.toObject();
    TvChannel channel;
    channel.key = static_cast<int64_t>(m_tv.channels.size()) + 1;
    channel.number = o.value("number").toString().toStdString();
    channel.name = o.value("name").toString().toStdString();
    channel.icon = o.value("icon").toString().toStdString();
    channel.archive = o.value("archive").toBool();
    channel.recording = o.value("recording").toBool();
    if (o.value("playing").toBool())
      m_tv.playing = channel.key;
    m_tv.channels.push_back(channel);
    std::vector<TvProgramme>& programmes = m_tv.programmes.emplace_back();
    for (const QJsonValue& p : o.value("programmes").toArray())
    {
      const QJsonObject po = p.toObject();
      TvProgramme programme;
      programme.id = static_cast<unsigned int>(po.value("id").toInt());
      programme.start = static_cast<int64_t>(po.value("start").toDouble());
      programme.end = static_cast<int64_t>(po.value("end").toDouble());
      programme.title = po.value("title").toString().toStdString();
      programme.episode = po.value("episode").toString().toStdString();
      programme.plot = po.value("plot").toString().toStdString();
      programme.genre = po.value("genre").toString().toStdString();
      programme.playable = po.value("playable").toBool();
      programme.timer = po.value("timer").toBool();
      programmes.push_back(std::move(programme));
    }
  }
  for (const QJsonValue& v : tv.value("groups").toArray())
  {
    const QJsonObject o = v.toObject();
    std::vector<int>& members = m_tv.members.emplace_back();
    for (const QJsonValue& index : o.value("channels").toArray())
      members.push_back(index.toInt());
    m_tv.groups.push_back({o.value("id").toInt(), o.value("name").toString().toStdString(),
                           static_cast<int>(members.size())});
  }
  m_tv.group = tv.value("group").toInt(m_tv.groups.empty() ? -1 : m_tv.groups.front().id);
  m_tv.guideDelay = tv.value("guideDelay").toDouble();
  m_tv.recordings = tv.value("recordings").toBool(true);
  m_tv.timers = tv.value("timers").toBool(true);
  m_tv.guideStart = static_cast<int64_t>(tv.value("guideStart").toDouble());
  m_tv.guideEnd = static_cast<int64_t>(tv.value("guideEnd").toDouble());
  m_tv.pickedDate = static_cast<int64_t>(tv.value("pickedDate").toDouble());

  const QJsonObject expressions = fixture.value("expressions").toObject();
  for (auto it = expressions.begin(); it != expressions.end(); ++it)
    m_expressions[it.key().toStdString()] = it.value().toString().toStdString();

  const QJsonObject images = fixture.value("images").toObject();
  for (auto it = images.begin(); it != images.end(); ++it)
    m_images[it.key().toStdString()] = it.value().toString().toStdString();

  const QJsonObject lists = fixture.value("lists").toObject();
  for (auto it = lists.begin(); it != lists.end(); ++it)
  {
    const QJsonObject o = it.value().toObject();
    FixtureList& list = m_lists[it.key().toStdString()];
    list.delay = o.value("delay").toDouble();
    list.emptyAt = o.value("emptyAt").toDouble();
    list.emptyFor = o.value("emptyFor").toDouble();
    // a longer list for measuring: each item followed by copies of it, as
    // other items, so that a sorted list stays sorted
    const QJsonArray unique = o.value("items").toArray();
    const int repeat = std::max(1, o.value("repeat").toInt(1));
    QJsonArray items;
    for (qsizetype i = 0; i < unique.size(); ++i)
    {
      items.append(unique[i]);
      for (int r = 1; r < repeat; ++r)
      {
        QJsonObject copy = unique[i].toObject();
        copy["dbId"] = copy.value("dbId").toInt(static_cast<int>(i)) + r * 100000;
        copy["label"] = copy.value("label").toString() + " " + QString::number(r + 1);
        copy.remove("path");
        items.append(copy);
      }
    }
    for (qsizetype i = 0; i < items.size(); ++i)
    {
      const QJsonObject v = items[i].toObject();
      ItemData item = ReadItem(v);
      if (item.path.empty())
        item.path = it.key().toStdString() + std::to_string(i);
      item.key = item.dbId >= 0 && !item.mediaType.empty()
                     ? "db:" + item.mediaType + ":" + std::to_string(item.dbId)
                     : item.path;
      if (v.contains("details"))
        m_details[item.key] = ReadDetails(v.value("details").toObject());
      std::unordered_map<std::string, std::string> itemLabels;
      const QJsonObject l = v.value("labels").toObject();
      for (auto a = l.begin(); a != l.end(); ++a)
        itemLabels[Key(a.key().toStdString())] = a.value().toVariant().toString().toStdString();
      list.items.push_back(std::move(item));
      list.labels.push_back(std::move(itemLabels));
    }
  }

  const QJsonObject mediaWindow = fixture.value("mediaWindow").toObject();
  m_mediaPath = mediaWindow.value("path").toString().toStdString();
  const QJsonObject directories = mediaWindow.value("directories").toObject();
  for (auto it = directories.begin(); it != directories.end(); ++it)
  {
    const QJsonObject o = it.value().toObject();
    MediaDirectory& directory = m_mediaDirectories[it.key().toStdString()];
    directory.label = o.value("label").toString().toStdString();
    directory.content = o.value("content").toString().toStdString();
    directory.selected = o.value("selected").toInt();
    directory.options = o.value("options").toBool();
    const QJsonObject art = o.value("art").toObject();
    for (auto a = art.begin(); a != art.end(); ++a)
      directory.art.emplace_back(a.key().toStdString(), a.value().toString().toStdString());
    const QJsonObject properties = o.value("properties").toObject();
    for (auto p = properties.begin(); p != properties.end(); ++p)
      directory.properties.emplace_back(p.key().toStdString(),
                                        p.value().toVariant().toString().toStdString());
  }
  for (const QJsonValue v : mediaWindow.value("views").toArray())
  {
    const QJsonObject o = v.toObject();
    m_mediaViews.push_back({o.value("id").toInt(), o.value("type").toString().toStdString(),
                            o.value("label").toString().toStdString()});
  }
  m_mediaView = mediaWindow.value("view").toInt(m_mediaViews.empty() ? 0 : m_mediaViews.front().id);
  for (const QJsonValue v : mediaWindow.value("sorts").toArray())
  {
    const QJsonObject o = v.toObject();
    m_mediaSorts.push_back({{o.value("method").toInt(), o.value("label").toString().toStdString()},
                            o.value("field").toString().toStdString()});
  }
  return true;
}

// Conditions

std::shared_ptr<CFixtureBackend::Node> CFixtureBackend::Parse(const std::string& expression)
{
  auto it = m_parsed.find(expression);
  if (it != m_parsed.end())
    return it->second;
  auto node = CParser(expression).Parse();
  m_parsed.emplace(expression, node);
  return node;
}

const CFixtureBackend::Item* CFixtureBackend::FindItem(const ItemRef& item) const
{
  if (item.index < 0)
    return nullptr;
  auto it = m_containers.find(item.containerId);
  if (it == m_containers.end() || item.index >= static_cast<int>(it->second.items.size()))
    return nullptr;
  return &it->second.items[item.index];
}

bool CFixtureBackend::Leaf(const std::string& name, const ItemRef& item)
{
  if (name == "true" || name == "yes")
    return true;
  if (name == "false" || name == "no" || name.empty())
    return false;
  if (const Item* i = FindItem(item))
  {
    auto it = i->bools.find(name);
    if (it != i->bools.end())
      return it->second;
  }
  auto it = m_bools.find(name);
  return it != m_bools.end() && it->second;
}

bool CFixtureBackend::EvaluateNode(const Node& node, const ItemRef& item)
{
  switch (node.type)
  {
    case Node::Type::Leaf:
      return Leaf(node.leaf, item);
    case Node::Type::Not:
      return !EvaluateNode(*node.children[0], item);
    case Node::Type::And:
      return EvaluateNode(*node.children[0], item) && EvaluateNode(*node.children[1], item);
    case Node::Type::Or:
      return EvaluateNode(*node.children[0], item) || EvaluateNode(*node.children[1], item);
  }
  return false;
}

bool CFixtureBackend::Evaluate(const std::string& expression, const ItemRef& item)
{
  if (Trim(expression).empty())
    return true;
  return EvaluateNode(*Parse(expression), item);
}

int CFixtureBackend::RegisterBool(int, const std::string& expression)
{
  auto it = m_boolIndex.find(expression);
  if (it != m_boolIndex.end())
    return it->second;
  const int handle = static_cast<int>(m_boolHandles.size());
  m_boolHandles.push_back(Trim(expression).empty() ? nullptr : Parse(ExpandCondition(expression)));
  m_boolIndex.emplace(expression, handle);
  return handle;
}

bool CFixtureBackend::GetBool(int handle, const ItemRef& item)
{
  if (handle < 0 || handle >= static_cast<int>(m_boolHandles.size()))
    return false;
  const auto& node = m_boolHandles[handle];
  return !node || EvaluateNode(*node, item);
}

// Labels

std::string CFixtureBackend::Info(const std::string& name, const ItemRef& item) const
{
  const std::string key = Key(name);
  if (const Item* i = FindItem(item))
  {
    auto it = i->labels.find(key);
    if (it != i->labels.end())
      return it->second;
  }
  auto it = m_labels.find(key);
  return it != m_labels.end() ? it->second : std::string();
}

std::string CFixtureBackend::Variable(const std::string& name, const ItemRef& item, int depth)
{
  auto it = m_variables.find(Key(name));
  if (it == m_variables.end())
    return {};
  for (const VariableValue& v : it->second)
  {
    if (Trim(v.condition).empty() || EvaluateNode(*Parse(v.condition), item))
      return ResolveLabel(v.value, item, depth + 1);
  }
  return {};
}

std::string CFixtureBackend::ResolveLabel(const std::string& label, const ItemRef& item, int depth)
{
  if (depth > MAX_DEPTH)
    return {};

  std::string out;
  size_t i = 0;
  const size_t n = label.size();
  while (i < n)
  {
    if (label[i] != '$')
    {
      out += label[i++];
      continue;
    }
    if (i + 1 < n && label[i + 1] == '$')
    {
      out += '$';
      i += 2;
      continue;
    }
    size_t j = i + 1;
    while (j < n && std::isalpha(static_cast<unsigned char>(label[j])))
      ++j;
    const std::string keyword = Lower(label.substr(i + 1, j - i - 1));
    if (j >= n || label[j] != '[')
    {
      if (keyword == "comma")
        out += ',';
      else if (keyword == "lbracket")
        out += '[';
      else if (keyword == "rbracket")
        out += ']';
      else
        out += label.substr(i, j - i);
      i = j;
      continue;
    }

    size_t k = j + 1;
    int nesting = 1;
    while (k < n)
    {
      if (label[k] == '[')
        ++nesting;
      else if (label[k] == ']' && --nesting == 0)
        break;
      ++k;
    }
    const std::vector<std::string> params = SplitParams(label.substr(j + 1, k - j - 1));
    i = std::min(k + 1, n);

    const auto affixed = [&](const std::string& value) {
      if (value.empty())
        return value;
      std::string prefix = params.size() > 1 ? ResolveLabel(params[1], item, depth + 1) : "";
      std::string postfix = params.size() > 2 ? ResolveLabel(params[2], item, depth + 1) : "";
      return prefix + value + postfix;
    };

    if (keyword == "info" || keyword == "escinfo")
      out += affixed(Info(params[0], item));
    else if (keyword == "var" || keyword == "escvar")
      out += affixed(Variable(Trim(params[0]), item, depth));
    else if (keyword == "localize")
    {
      auto it = m_strings.find(Trim(params[0]));
      if (it != m_strings.end())
        out += it->second;
    }
    else if (keyword == "number")
      out += Trim(params[0]);
  }
  return out;
}

std::string CFixtureBackend::Resolve(const std::string& label, const ItemRef& item)
{
  return ResolveLabel(label, item, 0);
}

int CFixtureBackend::RegisterLabel(int, const std::string& label, const std::string& fallback)
{
  auto key = std::make_pair(label, fallback);
  auto it = m_labelIndex.find(key);
  if (it != m_labelIndex.end())
    return it->second;
  const int handle = static_cast<int>(m_labelHandles.size());
  m_labelHandles.push_back({label, fallback});
  m_labelIndex.emplace(std::move(key), handle);
  return handle;
}

std::string CFixtureBackend::GetLabel(int handle, const ItemRef& item)
{
  if (handle < 0 || handle >= static_cast<int>(m_labelHandles.size()))
    return {};
  const Label& l = m_labelHandles[handle];
  std::string value = ResolveLabel(l.label, item, 0);
  if (value.empty())
    value = ResolveLabel(l.fallback, item, 0);
  return value;
}

// State

ControlState CFixtureBackend::GetControl(int, int controlId)
{
  auto it = m_controls.find(controlId);
  return it != m_controls.end() ? it->second : ControlState{};
}

ContainerState CFixtureBackend::GetContainer(int, int controlId)
{
  auto it = m_containers.find(controlId);
  return it != m_containers.end() ? it->second.state : ContainerState{};
}

std::vector<ChildInfo> CFixtureBackend::GetChildren(int, int groupId)
{
  auto it = m_groups.find(groupId);
  return it != m_groups.end() ? it->second : std::vector<ChildInfo>{};
}

uint32_t CFixtureBackend::GetColor(const std::string& name)
{
  auto it = m_colors.find(Key(name));
  return it != m_colors.end() ? it->second : 0;
}

// Images

bool CFixtureBackend::LoadImage(const std::string& url, int maxWidth, int maxHeight, Image& image)
{
  std::string path = url;
  auto mapped = m_images.find(url);
  if (mapped != m_images.end())
  {
    path = mapped->second;
  }
  else
  {
    const auto startsWith = [&path](const char* prefix) {
      return path.compare(0, std::strlen(prefix), prefix) == 0;
    };
    if (startsWith("special://skin/media/"))
      path = m_media + "/" + path.substr(std::strlen("special://skin/media/"));
    else if (startsWith("special://skin/"))
      path = m_skinRoot + "/" + path.substr(std::strlen("special://skin/"));
    else if (path.find("://") != std::string::npos)
      return false;
    else if (!path.empty() && path[0] != '/')
      path = m_media + "/" + path;
  }

  const auto start = std::chrono::steady_clock::now();
  QImageReader reader(QString::fromStdString(path));
  reader.setAutoTransform(true);
  const QSize size = reader.size();
  QSize bounds(maxWidth > 0 ? maxWidth : INT_MAX, maxHeight > 0 ? maxHeight : INT_MAX);
  if (size.isValid() && (size.width() > bounds.width() || size.height() > bounds.height()))
    reader.setScaledSize(size.scaled(bounds, Qt::KeepAspectRatio));
  QImage decoded = reader.read();
  if (decoded.isNull())
    return false;
  if (decoded.width() > bounds.width() || decoded.height() > bounds.height())
    decoded = decoded.scaled(bounds, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  decoded = decoded.convertToFormat(QImage::Format_ARGB32);

  image.width = decoded.width();
  image.height = decoded.height();
  image.bgra.resize(static_cast<size_t>(image.width) * image.height * 4);
  for (int y = 0; y < image.height; ++y)
    std::memcpy(image.bgra.data() + static_cast<size_t>(y) * image.width * 4,
                decoded.constScanLine(y), static_cast<size_t>(image.width) * 4);
  char line[64];
  std::snprintf(line, sizeof(line), "decode %.1f ms %dx%d to %dx%d ",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                    .count(),
                size.width(), size.height(), image.width, image.height);
  Log(line + url);
  return true;
}

// Native windows

void CFixtureBackend::Log(const std::string& line)
{
  if (!m_log)
    return;
  std::fprintf(m_log, "%s\n", line.c_str());
  std::fflush(m_log);
}

int CFixtureBackend::OpenList(int, const ListSpec& spec)
{
  const int handle = static_cast<int>(m_opened.size());
  auto it = m_lists.find(spec.path);
  OpenedList opened{spec.path, spec.limit, m_clock, 0, 0, true};
  if (it != m_lists.end())
  {
    opened.readyAt += it->second.delay;
    opened.emptyFrom = opened.readyAt + it->second.emptyAt;
    opened.emptyUntil = opened.emptyFrom + it->second.emptyFor;
  }
  m_opened.push_back(opened);
  return handle;
}

void CFixtureBackend::CloseList(int handle)
{
  if (handle >= 0 && handle < static_cast<int>(m_opened.size()))
    m_opened[handle].open = false;
}

int CFixtureBackend::OpenMediaWindow(int)
{
  if (m_mediaPath.empty())
    return -1;
  const int handle = static_cast<int>(m_opened.size());
  OpenedList& opened = m_opened.emplace_back();
  opened.open = true;
  opened.media = true;
  opened.mediaState.selectSequence = 0;
  for (const ViewInfo& view : m_mediaViews)
  {
    if (view.id == m_mediaView)
      opened.mediaState.view = view;
  }
  opened.mediaState.views = m_mediaViews;
  // as the window opened before its QML: the first directory is there
  LoadDirectory(opened, m_mediaPath, -1);
  opened.pendingAt = m_clock;
  return handle;
}

void CFixtureBackend::SelectMediaItem(int handle, int row)
{
  if (handle >= 0 && handle < static_cast<int>(m_opened.size()) && m_opened[handle].media)
    m_opened[handle].mediaState.selected = row;
}

void CFixtureBackend::CancelMediaLoad(int handle)
{
  if (handle < 0 || handle >= static_cast<int>(m_opened.size()) || m_opened[handle].pending.empty())
    return;
  OpenedList& opened = m_opened[handle];
  Log("cancel " + opened.pending);
  opened.pending.clear();
  opened.history = opened.historyBefore;
}

void CFixtureBackend::SendMediaAction(int handle, int action, const std::string& text)
{
  if (handle < 0 || handle >= static_cast<int>(m_opened.size()) || !m_opened[handle].media)
    return;
  OpenedList& opened = m_opened[handle];
  MediaWindowState& state = opened.mediaState;
  const std::vector<LetterInfo>& letters = state.letters;
  if (letters.empty())
    return;
  // the letter run the selection is in
  size_t at = 0;
  while (at + 1 < letters.size() && letters[at + 1].row <= state.selected)
    ++at;
  int row = -1;
  if (action == 140 && at + 1 < letters.size()) // next letter
    row = letters[at + 1].row;
  else if (action == 141) // previous letter
    row = letters[state.selected > letters[at].row || at == 0 ? at : at - 1].row;
  else if (action == 0xFFFE && !text.empty()) // a typed letter
  {
    for (const LetterInfo& letter : letters)
    {
      if (Lower(letter.letter) == Lower(text.substr(0, 1)))
      {
        row = letter.row;
        break;
      }
    }
  }
  Log("letter action " + std::to_string(action) + " " + text + " -> " + std::to_string(row));
  if (row < 0)
    return;
  state.selected = row;
  ++state.selectSequence;
}

namespace
{
const std::array<std::string, 3> WATCHED_MODES{"All", "Unwatched", "Watched"};
}

void CFixtureBackend::Arrange(OpenedList& opened)
{
  MediaWindowState& state = opened.mediaState;
  opened.rows.clear();
  state.letters.clear();
  const auto list = m_lists.find(opened.path);
  const auto directory = m_mediaDirectories.find(opened.path);
  const bool options = directory != m_mediaDirectories.end() && directory->second.options;
  if (options)
  {
    if (state.sorts.empty())
    {
      for (const MediaSort& sort : m_mediaSorts)
        state.sorts.push_back(sort.info);
      state.sort = state.sorts.empty() ? -1 : 0;
      state.order = state.sorts.empty() ? SortDirection::None : SortDirection::Ascending;
    }
    state.watched = WATCHED_MODES[opened.watchedMode];
  }
  else
  {
    state.sorts.clear();
    state.sort = -1;
    state.order = SortDirection::None;
    state.watched.clear();
    state.filter.clear();
  }
  if (list == m_lists.end())
    return;
  const std::vector<ItemData>& items = list->second.items;
  const std::string filter = Lower(state.filter);
  for (int i = 0; i < static_cast<int>(items.size()); ++i)
  {
    const ItemData& item = items[i];
    if (opened.watchedMode == 1 && item.playCount > 0)
      continue;
    if (opened.watchedMode == 2 && item.playCount == 0)
      continue;
    if (!filter.empty() && Lower(item.label).find(filter) == std::string::npos)
      continue;
    opened.rows.push_back(i);
  }
  const std::string field =
      options && state.sort >= 0 ? m_mediaSorts[state.sort].field : std::string("title");
  const auto key = [&items, &field](int i) -> std::string
  {
    const ItemData& item = items[i];
    if (field == "year")
      return std::to_string(item.year);
    if (field == "rating")
      return QString::number(item.rating, 'f', 1).rightJustified(5, '0').toStdString();
    return QString::fromStdString(item.title.empty() ? item.label : item.title)
        .toUpper()
        .toStdString();
  };
  if (options && state.sort >= 0)
  {
    std::ranges::stable_sort(opened.rows, [&key](int a, int b) { return key(a) < key(b); });
    if (state.order == SortDirection::Descending)
      std::ranges::reverse(opened.rows);
  }
  // as Kodi's views make them, from the first character of each sort label
  for (size_t row = 0; row < opened.rows.size(); ++row)
  {
    const std::string letter =
        QString::fromStdString(key(opened.rows[row])).left(1).toUpper().toStdString();
    if (state.letters.empty() || state.letters.back().letter != letter)
      state.letters.push_back({letter, static_cast<int>(row)});
  }
}

int CFixtureBackend::ItemIndex(const OpenedList& opened, int row) const
{
  if (opened.media)
    return row >= 0 && row < static_cast<int>(opened.rows.size()) ? opened.rows[row] : -1;
  return row;
}

void CFixtureBackend::SendMediaCommand(int handle,
                                       MediaCommand command,
                                       int value,
                                       const std::string& text)
{
  if (handle < 0 || handle >= static_cast<int>(m_opened.size()) || !m_opened[handle].media ||
      !m_opened[handle].pending.empty())
    return;
  OpenedList& opened = m_opened[handle];
  MediaWindowState& state = opened.mediaState;
  static const std::array<std::string, 8> names{"sort",   "order",       "view",   "watched",
                                                "filter", "open filter", "search", "search guide"};
  Log("command " + names[static_cast<int>(command)] + " " + std::to_string(value) +
      (text.empty() ? "" : " " + text));
  switch (command)
  {
    case MediaCommand::Sort:
      if (value < 0 || value >= static_cast<int>(state.sorts.size()))
        return;
      state.sort = value;
      break;
    case MediaCommand::Order:
      if (state.order == SortDirection::None)
        return;
      state.order = state.order == SortDirection::Ascending ? SortDirection::Descending
                                                            : SortDirection::Ascending;
      break;
    case MediaCommand::View:
      for (const ViewInfo& view : state.views)
      {
        if (view.id == value)
        {
          state.view = view;
          m_mediaView = value;
        }
      }
      return;
    case MediaCommand::Watched:
      if (state.watched.empty())
        return;
      opened.watchedMode = (opened.watchedMode + 1) % static_cast<int>(WATCHED_MODES.size());
      break;
    case MediaCommand::Filter:
      state.filter = text;
      break;
    case MediaCommand::SearchGuide:
    {
      // the fixture's rows are the results; only the search shown changes
      std::erase_if(state.properties, [](const auto& p)
                    { return p.first == "searchterm" || p.first == "searchoptions"; });
      state.properties.emplace_back("searchterm", text);
      state.properties.emplace_back("searchoptions", std::to_string(value));
      state.list = {state.list.generation + 1, false};
      return;
    }
    default:
      return;
  }
  // the window lists its items again and keeps the selected one selected, if still there
  const int item = ItemIndex(opened, state.selected);
  Arrange(opened);
  const auto at = std::ranges::find(opened.rows, item);
  state.selected = at != opened.rows.end() ? static_cast<int>(at - opened.rows.begin())
                                           : std::min(std::max(0, state.selected),
                                                      static_cast<int>(opened.rows.size()) - 1);
  state.list = {state.list.generation + 1, false};
  ++state.selectSequence;
}

void CFixtureBackend::LoadDirectory(OpenedList& opened, const std::string& path, int selected)
{
  opened.pending = path;
  const auto list = m_lists.find(path);
  opened.pendingAt = m_clock + (list != m_lists.end() ? list->second.delay : 0);
  const auto directory = m_mediaDirectories.find(path);
  opened.pendingSelected =
      selected >= 0 ? selected : directory != m_mediaDirectories.end() ? directory->second.selected : 0;
}

bool CFixtureBackend::MediaBack()
{
  for (OpenedList& opened : m_opened)
  {
    if (!opened.open || !opened.media)
      continue;
    if (opened.history.empty())
    {
      Log("back leaves the window");
      return false;
    }
    const auto [path, row] = opened.history.back();
    opened.historyBefore = opened.history;
    opened.history.pop_back();
    Log("back " + path);
    LoadDirectory(opened, path, row);
    return true;
  }
  return false;
}

bool CFixtureBackend::ToggleWatched()
{
  for (OpenedList& opened : m_opened)
  {
    if (!opened.open || !opened.media || !opened.pending.empty())
      continue;
    const auto list = m_lists.find(opened.path);
    const int index = ItemIndex(opened, opened.mediaState.selected);
    if (list == m_lists.end() || index < 0)
      return false;
    ItemData& item = list->second.items[index];
    item.playCount = item.playCount > 0 ? 0 : 1;
    Log("watched " + item.path + " " + std::to_string(item.playCount));
    opened.historyBefore = opened.history;
    LoadDirectory(opened, opened.path, opened.mediaState.selected);
    return true;
  }
  return false;
}

void CFixtureBackend::SendPlayerCommand(const PlayerCommand& command)
{
  std::lock_guard lock(m_commandMutex);
  m_commands.push_back(command);
}

bool CFixtureBackend::TakeStateChanges(StateBatch& batch)
{
  std::vector<PlayerCommand> commands;
  {
    std::lock_guard lock(m_commandMutex);
    commands.swap(m_commands);
  }
  const int64_t now = static_cast<int64_t>(m_clock);
  StateBatch& state = m_state.state;
  PlaybackSample& sample = state.playback;
  const auto resample = [&]
  {
    int64_t time = sample.timeMs + std::llround(static_cast<double>(now - sample.sampledAt) *
                                                sample.rate);
    if (sample.maxMs > sample.minMs)
      time = std::clamp(time, sample.minMs, sample.maxMs);
    sample.timeMs = std::max<int64_t>(time, 0);
    sample.sampledAt = now;
  };
  // as Kodi plays them: seeks take m_seekDelay, the rest are made at once
  static const char* const NAMES[] = {"playpause", "stop",     "seekto", "seekby",   "chapter",
                                      "audio",     "subtitle", "speed",  "next",     "previous",
                                      "subtitlelimit"};
  for (const PlayerCommand& command : commands)
  {
    Log("player " + std::string(NAMES[static_cast<int>(command.kind)]) + " " +
        std::to_string(command.kind == PlayerCommandKind::Speed
                           ? static_cast<int64_t>(command.speed * 100)
                           : command.value));
    resample();
    PlayerDetails& details = state.playerDetails;
    switch (command.kind)
    {
      case PlayerCommandKind::PlayPause:
        state.player.paused = !state.player.paused;
        state.player.speed = state.player.paused ? 0.0f : 1.0f;
        sample.rate = state.player.speed;
        break;
      case PlayerCommandKind::Stop:
        state.player = {};
        sample = {};
        break;
      case PlayerCommandKind::SeekTo:
        m_seeks.push_back({command.value, m_clock + m_seekDelay});
        break;
      case PlayerCommandKind::SeekBy:
        m_seeks.push_back({sample.timeMs + command.value, m_clock + m_seekDelay});
        break;
      case PlayerCommandKind::Chapter:
        if (command.value >= 0 && command.value < static_cast<int64_t>(details.chapters.size()))
          m_seeks.push_back({details.chapters[command.value].startMs, m_clock + m_seekDelay});
        break;
      case PlayerCommandKind::AudioStream:
        details.audioStream = static_cast<int>(command.value);
        m_state.Touch(STATE_PLAYER_DETAILS);
        break;
      case PlayerCommandKind::Subtitle:
        details.subtitlesOn = command.value >= 0;
        if (command.value >= 0)
          details.subtitleStream = static_cast<int>(command.value);
        m_state.Touch(STATE_PLAYER_DETAILS);
        break;
      case PlayerCommandKind::Speed:
        state.player.speed = command.speed;
        state.player.paused = false;
        sample.rate = command.speed;
        break;
      case PlayerCommandKind::Next:
      case PlayerCommandKind::Previous:
      case PlayerCommandKind::SubtitleLimit:
        break;
    }
    state.player.command = command.id;
    m_state.Touch(STATE_PLAYER | STATE_PLAYBACK_CLOCK);
  }
  for (auto it = m_seeks.begin(); it != m_seeks.end();)
  {
    if (m_clock < it->doneAt)
    {
      ++it;
      continue;
    }
    resample();
    sample.timeMs = it->targetMs;
    if (sample.maxMs > sample.minMs)
      sample.timeMs = std::clamp(sample.timeMs, sample.minMs, sample.maxMs);
    ++sample.jump;
    m_state.Touch(STATE_PLAYBACK_CLOCK);
    it = m_seeks.erase(it);
  }

  bool changed = m_state.Take(batch);
  TakeTv(batch);
  if (!batch.tv.empty() || !batch.guides.empty())
  {
    batch.changed |= STATE_TV;
    changed = true;
  }
  if (!m_detailRequests.empty())
  {
    batch.details = std::move(m_detailRequests);
    m_detailRequests.clear();
    batch.changed |= STATE_ITEMS;
    changed = true;
  }
  for (size_t handle = 0; handle < m_opened.size(); ++handle)
  {
    OpenedList& list = m_opened[handle];
    if (!list.open)
      continue;
    if (list.media)
    {
      MediaWindowState& state = list.mediaState;
      state.loading = !list.pending.empty() && m_clock < list.pendingAt;
      const bool elsewhere = state.loading && list.pending != list.path;
      state.loadingPath = elsewhere ? list.pending : "";
      state.loadingNavigation =
          elsewhere ? NavigationOf(list.path, list.pending, state.history) : Navigation::Jump;
      if (!list.pending.empty() && m_clock >= list.pendingAt)
      {
        // the window gives its view the new directory and selects in it
        const std::string from = list.path;
        list.path = std::exchange(list.pending, {});
        if (list.path != from)
        {
          state.navigation = NavigationOf(from, list.path, state.history);
          ++state.navigationSequence;
        }
        Arrange(list);
        const auto directory = m_mediaDirectories.find(list.path);
        const MediaDirectory none;
        const MediaDirectory& d = directory != m_mediaDirectories.end() ? directory->second : none;
        state.path = list.path;
        state.directory = list.path;
        state.history.clear();
        for (const auto& [parent, row] : list.history)
        {
          if (parent != list.path)
            state.history.push_back(parent);
        }
        state.label = d.label;
        state.content = d.content;
        state.art = d.art;
        state.properties = d.properties;
        state.list = {state.list.generation + 1, false};
        state.selected = std::min(list.pendingSelected, static_cast<int>(list.rows.size()) - 1);
        ++state.selectSequence;
      }
      if (state == list.mediaSent)
        continue;
      list.mediaSent = state;
      list.sent = state.list;
      batch.mediaWindows.emplace_back(static_cast<int>(handle), state);
      batch.changed |= STATE_MEDIA_WINDOW;
      changed = true;
      continue;
    }
    const ListState state = StateOf(list);
    if (state == list.sent)
      continue;
    list.sent = state;
    batch.lists.emplace_back(static_cast<int>(handle), state);
    batch.changed |= STATE_LISTS;
    changed = true;
  }
  return changed;
}

bool CFixtureBackend::SetState(const std::string& name, const std::string& value)
{
  return m_state.Set(name, value, static_cast<int64_t>(m_clock));
}

ListState CFixtureBackend::StateOf(const OpenedList& opened) const
{
  if (m_clock < opened.readyAt)
    return {0, true};
  if (opened.emptyUntil <= opened.emptyFrom || m_clock < opened.emptyFrom)
    return {1, false};
  return {m_clock < opened.emptyUntil ? 2u : 3u, false};
}

bool CFixtureBackend::IsEmptied(const OpenedList& opened) const
{
  return m_clock >= opened.emptyFrom && m_clock < opened.emptyUntil;
}

const ItemData* CFixtureBackend::FindListItem(int handle, int row) const
{
  if (handle < 0 || handle >= static_cast<int>(m_opened.size()))
    return nullptr;
  const OpenedList& opened = m_opened[handle];
  auto it = m_lists.find(opened.path);
  const int index = ItemIndex(opened, row);
  if (it == m_lists.end() || IsEmptied(opened) || index < 0 ||
      index >= static_cast<int>(it->second.items.size()) || (opened.limit > 0 && row >= opened.limit))
    return nullptr;
  return &it->second.items[index];
}

std::vector<ItemRow> CFixtureBackend::GetListItems(int handle)
{
  std::vector<ItemRow> rows;
  for (int row = 0; const ItemData* item = FindListItem(handle, row); ++row)
    rows.push_back(*item);
  return rows;
}

bool CFixtureBackend::GetListItem(int handle, int row, ItemData& item)
{
  const ItemData* found = FindListItem(handle, row);
  if (!found)
    return false;
  item = *found;
  return true;
}

std::string CFixtureBackend::GetListItemLabel(int handle, int row, const std::string& label)
{
  if (handle < 0 || handle >= static_cast<int>(m_opened.size()))
    return {};
  auto it = m_lists.find(m_opened[handle].path);
  row = ItemIndex(m_opened[handle], row);
  if (it == m_lists.end() || row < 0 || row >= static_cast<int>(it->second.items.size()))
    return {};

  std::string name = Trim(label);
  if (Lower(name).rfind("$info[", 0) == 0 && name.back() == ']')
    name = name.substr(6, name.size() - 7);
  const std::string key = Key(name);
  const auto& labels = it->second.labels[row];
  if (auto l = labels.find(key); l != labels.end())
    return l->second;

  const ItemData& item = it->second.items[row];
  const auto art = [&item](const std::string& type) {
    for (const auto& [t, url] : item.art)
    {
      if (Lower(t) == type)
        return url;
    }
    return std::string();
  };
  if (key.rfind("listitem.art(", 0) == 0 && key.back() == ')')
    return art(key.substr(13, key.size() - 14));
  if (key == "listitem.label")
    return item.label;
  if (key == "listitem.label2")
    return item.label2;
  if (key == "listitem.title")
    return item.title;
  if (key == "listitem.tvshowtitle")
    return item.tvShowTitle;
  if (key == "listitem.plot")
    return item.plot;
  if (key == "listitem.premiered")
    return item.premiered;
  if (key == "listitem.path" || key == "listitem.filenameandpath")
    return item.path;
  if (key == "listitem.dbtype")
    return item.mediaType;
  if (key == "listitem.year")
    return item.year > 0 ? std::to_string(item.year) : std::string();
  if (key == "listitem.playcount")
    return std::to_string(item.playCount);
  if (key == "listitem.season")
    return item.season >= 0 ? std::to_string(item.season) : std::string();
  if (key == "listitem.episode")
    return item.episode >= 0 ? std::to_string(item.episode) : std::string();
  if (key == "listitem.icon")
    return art("icon").empty() ? art("thumb") : art("icon");
  return {};
}

bool CFixtureBackend::DoListItemAction(int handle, int row, int action)
{
  std::string name = std::to_string(action);
  for (const auto& [n, id] : ACTIONS)
  {
    if (id == action)
      name = n;
  }
  const ItemData* item = FindListItem(handle, row);
  Log("item " + name + " " + std::to_string(row) + " " + (item ? item->path : std::string()));
  if (item && action == 11 && m_opened[handle].media)
    ShowInfo(*item, m_lists[m_opened[handle].path].labels[ItemIndex(m_opened[handle], row)]);
  // a media window opens folders itself
  if (item && item->isFolder && action == 7 && m_opened[handle].media)
  {
    OpenedList& opened = m_opened[handle];
    opened.historyBefore = opened.history;
    opened.history.emplace_back(opened.path, row);
    LoadDirectory(opened, item->path, -1);
  }
  return true;
}

void CFixtureBackend::ShowInfo(const ItemData& item,
                               const std::unordered_map<std::string, std::string>& labels)
{
  m_lists["window://0"] = FixtureList{{item}, {labels}};
  FixtureList& cast = m_lists["window://50"];
  cast = {};
  if (item.mediaType == "set")
  {
    // as the dialog lists a set's films: by title, descending
    const auto films = m_lists.find("videodb://movies/sets/" + std::to_string(item.dbId) + "/");
    if (films != m_lists.end())
    {
      cast = films->second;
      cast.delay = 0;
      std::vector<size_t> order(cast.items.size());
      for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
      std::ranges::sort(order, [&cast](size_t a, size_t b)
                        { return Lower(cast.items[a].title) > Lower(cast.items[b].title); });
      FixtureList sorted;
      for (size_t i : order)
      {
        sorted.items.push_back(cast.items[i]);
        sorted.labels.push_back(cast.labels[i]);
      }
      cast = std::move(sorted);
    }
    return;
  }
  const auto details = m_details.find(item.key);
  if (details == m_details.end())
    return;
  for (const CastMember& member : details->second.cast)
  {
    ItemData row;
    row.label = member.name;
    row.label2 = member.role;
    row.key = member.name;
    if (!member.thumb.empty())
      row.art.emplace_back("thumb", member.thumb);
    row.art.emplace_back("icon", "DefaultActor.png");
    cast.items.push_back(std::move(row));
    cast.labels.emplace_back();
  }
}

int CFixtureBackend::OpenWindowItems(int windowId, int controlId)
{
  const int handle = static_cast<int>(m_opened.size());
  m_opened.push_back({"window://" + std::to_string(controlId), 0, m_clock, 0, 0, true});
  return handle;
}

void CFixtureBackend::ClickControl(int windowId, int controlId)
{
  Log("click " + std::to_string(windowId) + " " + std::to_string(controlId));
}

void CFixtureBackend::DoControlAction(int windowId,
                                      int controlId,
                                      int action,
                                      const std::string& text)
{
  Log("control action " + std::to_string(windowId) + " " + std::to_string(controlId) + " " +
      std::to_string(action) + (text.empty() ? "" : " " + text));
}

int CFixtureBackend::TranslateAction(const std::string& name)
{
  for (const auto& [n, id] : ACTIONS)
  {
    if (Lower(name) == n)
      return id;
  }
  return 0;
}

int CFixtureBackend::RequestItemDetails(const std::string& mediaType, int dbId)
{
  const auto it = m_details.find("db:" + mediaType + ":" + std::to_string(dbId));
  if (it == m_details.end())
    return 0;
  // answered with the next batch, as a job would
  m_detailRequests.emplace_back(++m_lastRequest, it->second);
  return m_lastRequest;
}

int CFixtureBackend::OpenTv(bool radio)
{
  m_tvs.emplace_back();
  return static_cast<int>(m_tvs.size()) - 1;
}

void CFixtureBackend::CloseTv(int handle)
{
  if (handle >= 0 && handle < static_cast<int>(m_tvs.size()))
    m_tvs[handle].open = false;
}

void CFixtureBackend::SetTvGroup(int handle, int groupId)
{
  Log("tv group " + std::to_string(groupId));
  if (std::ranges::find(m_tv.groups, groupId, &TvGroup::id) != m_tv.groups.end())
    m_tv.group = groupId;
}

void CFixtureBackend::WantTvGuide(int handle,
                                  const std::vector<int64_t>& channels,
                                  int64_t from,
                                  int64_t to)
{
  if (handle < 0 || handle >= static_cast<int>(m_tvs.size()))
    return;
  OpenedTv& tv = m_tvs[handle];
  tv.want = channels;
  tv.from = from;
  tv.to = to;
  tv.wantChanged = true;
}

void CFixtureBackend::ActOnTv(int handle, int64_t channel, unsigned int programme, TvAction action)
{
  static const char* const NAMES[] = {"select",    "switch", "info", "menu", "guidemenu",
                                        "pickdate",  "record", "timerrule", "hide"};
  // as if Navigate... were chosen, or the fixture's date typed
  if (action == TvAction::GuideMenu)
    ++m_tv.navigations;
  else if (action == TvAction::PickDate && m_tv.pickedDate > 0)
    ++m_tv.picks;
  const std::string number = channel >= 1 && channel <= static_cast<int64_t>(m_tv.channels.size())
                                 ? m_tv.channels[channel - 1].number
                                 : "?";
  Log("tv " + std::string(NAMES[static_cast<int>(action)]) + " " + number + " " +
      std::to_string(programme));
}

void CFixtureBackend::TakeTv(StateBatch& batch)
{
  TvState state;
  state.groups = m_tv.groups;
  state.group = m_tv.group;
  state.playing = m_tv.playing;
  state.recordings = m_tv.recordings;
  state.timers = m_tv.timers;
  state.guideStart = m_tv.guideStart;
  state.guideEnd = m_tv.guideEnd;
  state.navigations = m_tv.navigations;
  state.pickedDate = m_tv.pickedDate;
  state.picks = m_tv.picks;
  const auto group = std::ranges::find(m_tv.groups, m_tv.group, &TvGroup::id);
  if (group != m_tv.groups.end())
    for (const int index : m_tv.members[group - m_tv.groups.begin()])
      state.channels.push_back(m_tv.channels[index]);
  for (size_t handle = 0; handle < m_tvs.size(); ++handle)
  {
    OpenedTv& tv = m_tvs[handle];
    if (!tv.open)
      continue;
    if (!tv.sentOnce || tv.sent != state)
    {
      tv.sent = state;
      tv.sentOnce = true;
      batch.tv.emplace_back(static_cast<int>(handle), state);
    }
    if (tv.wantChanged && tv.answerAt < 0)
    {
      tv.wantChanged = false;
      tv.asked = tv.want;
      tv.askedFrom = tv.from;
      tv.askedTo = tv.to;
      tv.answerAt = m_clock + m_tv.guideDelay;
    }
    if (tv.answerAt < 0 || m_clock < tv.answerAt)
      continue;
    tv.answerAt = -1;
    for (const int64_t key : tv.asked)
    {
      if (key < 1 || key > static_cast<int64_t>(m_tv.programmes.size()))
        continue;
      TvGuide guide{key, {}};
      for (const TvProgramme& programme : m_tv.programmes[key - 1])
        if (programme.end > tv.askedFrom && programme.start < tv.askedTo)
          guide.programmes.push_back(programme);
      auto [sent, first] = tv.guideSent.try_emplace(key);
      if (!first && sent->second == guide.programmes)
        continue;
      sent->second = guide.programmes;
      batch.guides.emplace_back(static_cast<int>(handle), std::move(guide));
    }
  }
}

bool CFixtureBackend::UpdateGuide()
{
  if (m_tv.programmes.empty())
    return false;
  for (std::vector<TvProgramme>& programmes : m_tv.programmes)
    for (TvProgramme& programme : programmes)
      programme.title += " (updated)";
  for (OpenedTv& tv : m_tvs)
    tv.wantChanged = true;
  return true;
}

bool CFixtureBackend::ExecuteBuiltin(int windowId, const std::string& builtin)
{
  Log("execute " + std::to_string(windowId) + " " + builtin);
  return true;
}

std::string CFixtureBackend::ExpandCondition(const std::string& condition)
{
  std::string expanded = condition;
  for (const auto& [name, value] : m_expressions)
  {
    const std::string reference = "$EXP[" + name + "]";
    for (size_t at = expanded.find(reference); at != std::string::npos;
         at = expanded.find(reference, at))
      expanded.replace(at, reference.size(), "[" + value + "]");
  }
  return expanded;
}

bool CFixtureBackend::SetSetting(const std::string& id, const std::string& value)
{
  Log("setting " + id + " " + value);
  return m_state.Set("setting." + id, value, static_cast<int64_t>(m_clock));
}

std::string CFixtureBackend::Localize(int id)
{
  auto it = m_strings.find(std::to_string(id));
  return it != m_strings.end() ? it->second : std::string();
}
