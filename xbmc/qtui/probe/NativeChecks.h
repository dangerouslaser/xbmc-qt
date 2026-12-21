/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "QtUiBackend.h"
#include "StateStore.h"

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace KODI::QTUI
{
class CQtUiHost;
}

namespace NATIVE_PROBE
{

//! The native window part of the probe's backend: lists, item actions, built-ins, strings.
class CNativeBackend
{
public:
  struct List
  {
    std::vector<KODI::QTUI::ItemData> items;
    std::map<std::string, std::string> labels; //!< "<row>:<label>" -> value
    uint32_t generation{0};
    bool updating{false};
  };

  std::map<std::string, List> lists; //!< by path
  std::vector<std::string> listReads; //!< the path of each GetListItems()
  std::vector<std::tuple<std::string, int, int>> actions; //!< path, row, action id
  std::map<std::string, KODI::QTUI::ItemDetails> details; //!< by item key
  std::vector<KODI::QTUI::RowUpdate> rowUpdates; //!< sent with the next batch
  int detailRequests{0};
  std::vector<std::pair<int, std::string>> builtins; //!< window, built-in
  std::vector<int> localized;
  std::map<std::string, std::string> expressions; //!< $EXP[name] -> its condition
  std::vector<std::pair<std::string, std::string>> settings; //!< written: id, value
  int opened{0};
  int closed{0};
  std::vector<std::pair<int, int>> clicks; //!< window, control
  std::vector<std::tuple<int, int, int>> controlActions; //!< window, control, action id
  std::vector<std::string> controlTexts; //!< the text each of controlActions carried
  //! Media windows by window id; their rows are lists["media://<window id>"]
  std::map<int, KODI::QTUI::MediaWindowState> mediaWindows;
  std::vector<std::pair<int, int>> mediaSelects; //!< window id, row
  std::vector<int> mediaCancels; //!< window id
  std::vector<std::tuple<int, int, std::string>> mediaActions; //!< window id, action, text
  //! window id, command, value, text
  std::vector<std::tuple<int, KODI::QTUI::MediaCommand, int, std::string>> mediaCommands;

  KODI::QTUI::CStateStore state;

  //! TV: what open TV models are sent, and what they asked for
  KODI::QTUI::TvState tv;
  std::map<int64_t, std::vector<KODI::QTUI::TvProgramme>> programmes; //!< by channel key
  struct TvWant
  {
    std::vector<int64_t> channels;
    int64_t from{0};
    int64_t to{0};
  };
  std::vector<TvWant> tvWants;
  //! Sent with the next batch while subtitlesChanged
  KODI::QTUI::SubtitleState subtitles;
  bool subtitlesChanged{false};
  std::vector<int> tvGroups; //!< SetTvGroup()
  std::vector<std::tuple<int64_t, unsigned int, KODI::QTUI::TvAction>> tvActions;
  int tvOpened{0};
  int tvClosed{0};
  int OpenTv(bool radio);
  void CloseTv(int handle);
  void SetTvGroup(int handle, int groupId) { tvGroups.push_back(groupId); }
  void WantTvGuide(int handle, const std::vector<int64_t>& channels, int64_t from, int64_t to);
  void ActOnTv(int handle, int64_t channel, unsigned int programme, KODI::QTUI::TvAction action)
  {
    tvActions.emplace_back(channel, programme, action);
  }

  int OpenList(int windowId, const KODI::QTUI::ListSpec& spec);
  //! A window's items are lists["window://<control>"].
  int OpenWindowItems(int windowId, int controlId);
  void ClickControl(int windowId, int controlId) { clicks.emplace_back(windowId, controlId); }
  void CloseList(int handle);
  bool TakeStateChanges(KODI::QTUI::StateBatch& batch);
  //! The handle of the open list of \p path; -1 if none.
  int HandleOf(const std::string& path) const;
  std::vector<KODI::QTUI::ItemRow> GetListItems(int handle);
  bool GetListItem(int handle, int row, KODI::QTUI::ItemData& item);
  std::string GetListItemLabel(int handle, int row, const std::string& label);
  bool DoListItemAction(int handle, int row, int action);
  int TranslateAction(const std::string& name);
  int RequestItemDetails(const std::string& mediaType, int dbId);
  bool ExecuteBuiltin(int windowId, const std::string& builtin);
  std::string Localize(int id);
  std::vector<std::pair<int, std::string>> GetStrings();
  std::string ExpandCondition(const std::string& condition);
  bool SetSetting(const std::string& id, const std::string& value);
  int OpenMediaWindow(int windowId);
  void SelectMediaItem(int handle, int row);
  void CancelMediaLoad(int handle);
  void SendMediaAction(int handle, int action, const std::string& text);
  void SendMediaCommand(int handle, KODI::QTUI::MediaCommand command, int value,
                        const std::string& text);
  //! From any thread, as Kodi's.
  void SendPlayerCommand(const KODI::QTUI::PlayerCommand& command)
  {
    std::lock_guard lock(m_commandMutex);
    m_playerCommands.push_back(command);
  }
  std::vector<KODI::QTUI::PlayerCommand> PlayerCommands()
  {
    std::lock_guard lock(m_commandMutex);
    return m_playerCommands;
  }
  struct VideoArea
  {
    int windowId;
    float x, y, width, height;
  };
  //! From any thread, as Kodi's.
  void SetVideoArea(int windowId, float x, float y, float width, float height)
  {
    std::lock_guard lock(m_commandMutex);
    m_videoAreas.push_back({windowId, x, y, width, height});
  }
  std::vector<VideoArea> VideoAreas()
  {
    std::lock_guard lock(m_commandMutex);
    return m_videoAreas;
  }

private:
  std::map<int, std::string> m_handles;
  std::map<int, KODI::QTUI::ListState> m_sent;
  std::map<int, int> m_media; //!< handle -> window id
  std::map<int, KODI::QTUI::MediaWindowState> m_mediaSent;
  struct Tv
  {
    TvWant want;
    KODI::QTUI::TvState sent;
    bool all{true}; //!< nothing sent yet
    std::map<int64_t, std::vector<KODI::QTUI::TvProgramme>> guideSent;
  };
  std::map<int, Tv> m_tvs;
  std::vector<std::pair<int, KODI::QTUI::ItemDetails>> m_answers;
  int m_next{1};
  std::mutex m_commandMutex;
  std::vector<KODI::QTUI::PlayerCommand> m_playerCommands;
  std::vector<VideoArea> m_videoAreas;
};

struct SRgba
{
  int r, g, b, a;
};

//! What the checks need of the probe.
struct SProbe
{
  KODI::QTUI::CQtUiHost& host;
  CNativeBackend& backend;
  std::function<void(bool ok, const char* what, const std::string& detail)> check;
  std::function<SRgba(int x, int y)> pixel;     //!< at a point of the scene, in output pixels
  //! The pixels of a rectangle of output pixels, in no particular order
  std::function<std::vector<SRgba>(int x, int y, int w, int h)> region;
  std::function<int()> settle;                  //!< frames until idle; \return frames drawn
  std::function<int(int frames)> countDraws;
  std::function<void(int64_t ms)> advance;      //!< frames for ms of the host's clock
  std::function<std::pair<int, int>(const std::string& url)> imageRequest;
  std::function<bool()> loadedOnMainThread;
  std::function<void(const std::string& condition, bool value)> setBool;
  std::function<void(const std::string& name, const std::string& value)> setLabel; //!< $INFO[name]
  std::function<void(int id, const KODI::QTUI::ControlState& control)> setControl;
  std::function<void(int id, const KODI::QTUI::ContainerState& container)> setContainer;
  std::function<int64_t()> now; //!< the host's clock
  std::function<int64_t()> backendCalls; //!< conditions and labels asked for so far
  //! times a condition or "$INFO[name]" label was asked for
  std::function<int64_t(const std::string& name)> polls;
  int width;
  int height;
  std::function<void(const std::string& name)> snapshot; //!< the scene now, for comparison
};

void Run(SProbe& probe);
//! Home's rows read again: what is in view as it changes, the others an update each.
void RunHomeReads(SProbe& probe);
//! The state model: Kodi.player and friends, element types, conditions it evaluates.
void RunState(SProbe& probe);
//! Items: the list model's diff, rows changed in place, MediaItem, item actions, MediaWindow.
void RunItems(SProbe& probe);
//! The native dialogs Kodi's dialog classes drive: labels in, rows' selection, choices out.
void RunDialogs(SProbe& probe);
//! TvModel: channels, groups, programmes asked for and changed in place, actions.
void RunTv(SProbe& probe);
//! VideoArea: what a native window gives Kodi as its video's rectangle, and when.
void RunVideoArea(SProbe& probe);
//! ControlState.act(): a native window operating guilib controls, their state read back.
void RunControls(SProbe& probe);
/*!
 * \brief A skin directory whose native window VideoMoves has a VideoArea at (100, 108), 960x540
 * in its 1080 lines, active with Kodi.player.hasVideo, that a timer moves 100 to the right
 * 300 ms after the window opens.
 */
std::string VideoAreaSkin();

} // namespace NATIVE_PROBE
