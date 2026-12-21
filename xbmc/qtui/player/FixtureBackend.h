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

#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace KODI::QTUI
{

/*!
 * \brief Answers a converted skin's questions from JSON: the skin's skin.json and a fixture.
 *
 * See README.md for both formats.
 */
class CFixtureBackend : public CBackendDefaults
{
public:
  //! \return false, with \p error set, if a file cannot be read or parsed
  bool Load(const std::string& skinDir, const std::string& fixturePath, std::string& error);

  int WindowId() const { return m_windowId; }
  int SkinWidth() const { return m_skinWidth; }
  int SkinHeight() const { return m_skinHeight; }

  int RegisterBool(int windowId, const std::string& expression) override;
  bool GetBool(int handle, const ItemRef& item) override;
  int RegisterLabel(int windowId, const std::string& label, const std::string& fallback) override;
  std::string GetLabel(int handle, const ItemRef& item) override;
  ControlState GetControl(int windowId, int controlId) override;
  ContainerState GetContainer(int windowId, int controlId) override;
  std::vector<ChildInfo> GetChildren(int windowId, int groupId) override;
  uint32_t GetColor(const std::string& name) override;
  bool LoadImage(const std::string& url, int maxWidth, int maxHeight, Image& image) override;

  int OpenList(int windowId, const ListSpec& spec) override;
  void CloseList(int handle) override;
  std::vector<ItemRow> GetListItems(int handle) override;
  bool GetListItem(int handle, int row, ItemData& item) override;
  std::string GetListItemLabel(int handle, int row, const std::string& label) override;
  bool DoListItemAction(int handle, int row, int action) override;
  int TranslateAction(const std::string& name) override;
  int RequestItemDetails(const std::string& mediaType, int dbId) override;
  int OpenMediaWindow(int windowId) override;
  void SelectMediaItem(int handle, int row) override;
  void CancelMediaLoad(int handle) override;
  void SendMediaAction(int handle, int action, const std::string& text) override;
  void SendMediaCommand(int handle, MediaCommand command, int value, const std::string& text) override;
  int OpenWindowItems(int windowId, int controlId) override;
  void ClickControl(int windowId, int controlId) override;
  void DoControlAction(int windowId, int controlId, int action, const std::string& text) override;
  int OpenTv(bool radio) override;
  void CloseTv(int handle) override;
  void SetTvGroup(int handle, int groupId) override;
  void WantTvGuide(int handle,
                   const std::vector<int64_t>& channels,
                   int64_t from,
                   int64_t to) override;
  void ActOnTv(int handle, int64_t channel, unsigned int programme, TvAction action) override;
  bool ExecuteBuiltin(int windowId, const std::string& builtin) override;
  std::string ExpandCondition(const std::string& condition) override;
  bool SetSetting(const std::string& id, const std::string& value) override;
  std::string Localize(int id) override;

  void SubscribeState(uint32_t domains) override { m_state.Subscribe(domains); }
  StateValue WatchState(const StateKey& key) override { return m_state.Watch(key); }
  //! Applied at the next TakeStateChanges(), as Kodi applies them at its next frame; logged.
  void SendPlayerCommand(const PlayerCommand& command) override;
  bool TakeStateChanges(StateBatch& batch) override;
  //! Change the state model, as a fixture's "state" does. \return false for an unknown name
  bool SetState(const std::string& name, const std::string& value);

  //! What the media window does with Back once its QML declined it. \return false: it leaves
  bool MediaBack();
  //! Flip the media window's selected item between watched and not, and list its directory again,
  //! as Kodi refreshes it.
  bool ToggleWatched();
  //! Every programme of the fixture's guide is renamed, as an EPG update; false without "tv".
  bool UpdateGuide();

  //! Simulated time in ms, for lists that take time to load.
  void SetClock(double ms) { m_clock = ms; }
  //! Built-ins and item actions are written here, one per line; may be null.
  void SetLog(FILE* log) { m_log = log; }
  void Log(const std::string& line);

  //! Evaluate a condition or resolve a label directly; for tests.
  bool Evaluate(const std::string& expression, const ItemRef& item = {});
  std::string Resolve(const std::string& label, const ItemRef& item = {});

  struct Node;

private:
  struct Item
  {
    std::unordered_map<std::string, std::string> labels; //!< lower-case names
    std::unordered_map<std::string, bool> bools;
  };
  struct Container
  {
    ContainerState state;
    std::vector<Item> items;
  };
  struct FixtureList
  {
    std::vector<ItemData> items;
    std::vector<std::unordered_map<std::string, std::string>> labels; //!< per item, lower-case
    double delay{0}; //!< ms from opening until the items are there
    double emptyAt{0}; //!< ms from ready until the list empties for emptyFor ms
    double emptyFor{0};
  };
  struct OpenedList
  {
    std::string path;
    int limit{0};
    double readyAt{0};
    double emptyFrom{0};
    double emptyUntil{0};
    bool open{false};
    ListState sent;
    // a media window: path is the directory shown, pending the one it is loading
    bool media{false};
    std::string pending;
    double pendingAt{0};
    int pendingSelected{0};
    std::vector<std::pair<std::string, int>> history; //!< parent directories, selected row
    std::vector<std::pair<std::string, int>> historyBefore; //!< restored by a cancelled load
    MediaWindowState mediaState;
    MediaWindowState mediaSent;
    //! A media window's rows: the fixture list's items they are, sorted and filtered
    std::vector<int> rows;
    int watchedMode{0}; //!< all, unwatched, watched
  };
  struct MediaDirectory
  {
    std::string label;
    std::string content;
    ItemArt art;
    std::vector<std::pair<std::string, std::string>> properties;
    int selected{0};
    bool options{false}; //!< sorted, filtered by watched mode and text
  };
  struct MediaSort
  {
    SortInfo info;
    std::string field; //!< title, year or rating
  };
  void LoadDirectory(OpenedList& opened, const std::string& path, int selected);
  /*!
   * \brief What Kodi's video info dialog is given for an item: the item, as window items of
   * control 0, and its cast (a set's films) as those of container 50.
   */
  void ShowInfo(const ItemData& item, const std::unordered_map<std::string, std::string>& labels);
  //! The media window's rows, letters and options for its directory.
  void Arrange(OpenedList& opened);
  int ItemIndex(const OpenedList& opened, int row) const;
  ListState StateOf(const OpenedList& opened) const;
  const ItemData* FindListItem(int handle, int row) const;
  bool IsEmptied(const OpenedList& opened) const;
  struct VariableValue
  {
    std::string condition;
    std::string value;
  };

  const Item* FindItem(const ItemRef& item) const;
  bool Leaf(const std::string& name, const ItemRef& item);
  std::string Info(const std::string& name, const ItemRef& item) const;
  std::string Variable(const std::string& name, const ItemRef& item, int depth);
  std::string ResolveLabel(const std::string& label, const ItemRef& item, int depth);
  bool EvaluateNode(const Node& node, const ItemRef& item);
  std::shared_ptr<Node> Parse(const std::string& expression);

  int m_windowId{10000};
  int m_skinWidth{1920};
  int m_skinHeight{1080};
  std::string m_media;
  std::string m_skinRoot;
  std::unordered_map<std::string, uint32_t> m_colors; //!< lower-case names
  std::unordered_map<std::string, std::string> m_strings;
  std::unordered_map<std::string, std::string> m_expressions; //!< $EXP[name] -> condition
  std::unordered_map<std::string, std::vector<VariableValue>> m_variables; //!< lower-case
  std::unordered_map<std::string, bool> m_bools; //!< lower-case, trimmed
  std::unordered_map<std::string, std::string> m_labels; //!< lower-case
  std::unordered_map<int, ControlState> m_controls;
  std::unordered_map<int, Container> m_containers;
  std::unordered_map<int, std::vector<ChildInfo>> m_groups;
  std::unordered_map<std::string, std::string> m_images; //!< read by worker threads
  std::unordered_map<std::string, FixtureList> m_lists;
  // the media window: where it starts, its directories and views
  std::string m_mediaPath;
  std::unordered_map<std::string, MediaDirectory> m_mediaDirectories;
  std::vector<ViewInfo> m_mediaViews;
  int m_mediaView{0};
  std::vector<MediaSort> m_mediaSorts;
  std::vector<OpenedList> m_opened;
  //! The fixture's "tv": channel keys are their index + 1
  struct FixtureTv
  {
    std::vector<TvGroup> groups;
    std::vector<std::vector<int>> members; //!< channel indexes of each group
    std::vector<TvChannel> channels;
    std::vector<std::vector<TvProgramme>> programmes;
    int group{-1};
    int64_t playing{0};
    double guideDelay{0}; //!< ms a want takes to be answered, one at a time
    bool recordings{true};
    bool timers{true};
    int64_t guideStart{0};
    int64_t guideEnd{0};
    //! the date "pickdate" gives, as if typed; 0: none is
    int64_t pickedDate{0};
    unsigned int navigations{0};
    unsigned int picks{0};
  };
  FixtureTv m_tv;
  struct OpenedTv
  {
    bool open{true};
    bool sentOnce{false};
    TvState sent;
    std::vector<int64_t> want;
    int64_t from{0};
    int64_t to{0};
    bool wantChanged{false};
    //! the want being answered, and when its answer is ready
    std::vector<int64_t> asked;
    int64_t askedFrom{0};
    int64_t askedTo{0};
    double answerAt{-1};
    std::map<int64_t, std::vector<TvProgramme>> guideSent;
  };
  std::vector<OpenedTv> m_tvs;
  void TakeTv(StateBatch& batch);
  std::unordered_map<std::string, ItemDetails> m_details; //!< by item key
  std::vector<std::pair<int, ItemDetails>> m_detailRequests;
  int m_lastRequest{0};
  double m_clock{0};
  FILE* m_log{nullptr};
  CStateStore m_state;
  std::mutex m_commandMutex;
  std::vector<PlayerCommand> m_commands; //!< from the scene's thread
  //! A seek being made: the time it goes to and when it is done
  struct Seek
  {
    int64_t targetMs;
    double doneAt;
  };
  std::vector<Seek> m_seeks;
  int m_seekDelay{150}; //!< ms a seek takes, "player.seekDelay" of the fixture

  std::vector<std::shared_ptr<Node>> m_boolHandles;
  std::map<std::string, int> m_boolIndex;
  std::unordered_map<std::string, std::shared_ptr<Node>> m_parsed;
  struct Label
  {
    std::string label;
    std::string fallback;
  };
  std::vector<Label> m_labelHandles;
  std::map<std::pair<std::string, std::string>, int> m_labelIndex;
};

} // namespace KODI::QTUI
