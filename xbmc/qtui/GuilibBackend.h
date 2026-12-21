/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "guilib/IMsgTargetCallback.h"
#include "guilib/guiinfo/GUIInfoLabel.h"
#include "interfaces/info/InfoBool.h"
#include "qtui/host/QtUiBackend.h"
#include "qtui/host/QtUiSubtitleLift.h"
#include "utils/Geometry.h"

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class CGUIBaseContainer;
class CGUIControl;
class CGUIListItem;
class CGUIWindow;
class CGUIWindowManager;
class CXBTFReader;

namespace KODI::QTUI
{

class CListProvider;
class CMediaWindowSource;
class CTvSource;
class CStateTracker;

/*!
 * \brief Answers the Qt Quick scene's questions from guilib's control trees.
 *
 * Everything but LoadImage() runs on the GUI thread, from CQtUiHost::Frame() or
 * CQtUiHost::SendAction(). What the scene asks to be done (built-ins, item actions) is
 * posted to the GUI thread's message queue: it may open modal dialogs, which must not run
 * inside the scene's event handling.
 */
class CGuilibBackend : public CBackendDefaults, public IMsgTargetCallback
{
public:
  explicit CGuilibBackend(CGUIWindowManager& windowManager);
  ~CGuilibBackend() override;

  //! Reads where the skin's textures are; on the GUI thread, with the skin loaded.
  void LoadSkin();
  //! Drops everything that refers to the skin, before the info manager forgets it.
  void UnloadSkin();
  //! Forgets what was looked up during the previous frame.
  void BeginFrame();
  //! Once a frame, before the scene's frame: what guilib renders, for the state model.
  void TrackFrame(unsigned int frameTime,
                  const CGUIWindow* activeWindow,
                  const std::vector<CGUIWindow*>& rendered);
  //! Runs the moves the scene posted for a key, at the front of the queue, as guilib would
  //! have run them for the key.
  void RunMoves();
  //! The subtitles over full-screen video, sent with the next batch if they changed.
  void SetSubtitles(SubtitleState subtitles);
  /*!
   * \brief Once a frame, before the scene's frame: reads the rows of media windows given new
   * items and the rows that changed in place, for TakeStateChanges() to hand over. The scene
   * waits for what TakeStateChanges() does, not for this.
   */
  void PrepareLists();

  int RegisterBool(int windowId, const std::string& expression) override;
  bool GetBool(int handle, const ItemRef& item) override;
  int RegisterLabel(int windowId, const std::string& label, const std::string& fallback) override;
  int RegisterImage(int windowId, const std::string& label, const std::string& fallback) override;
  std::string GetLabel(int handle, const ItemRef& item) override;
  bool UpdateLabel(int handle,
                   const ItemRef& item,
                   std::string& label,
                   uint64_t& stamp) override;
  ControlState GetControl(int windowId, int controlId) override;
  WindowState GetWindow(int windowId) override;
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
  void DoControlAction(int windowId, int controlId, int action) override;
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
  std::vector<std::pair<int, std::string>> GetStrings() override;

  void SubscribeState(uint32_t domains) override;
  StateValue WatchState(const StateKey& key) override;
  void SendPlayerCommand(const PlayerCommand& command) override;
  bool TakeStateChanges(StateBatch& batch) override;
  void SetVideoArea(int windowId, float x, float y, float width, float height) override;
  //! The area SetVideoArea() last gave the window, empty for none.
  CRect GetVideoArea(int windowId) const;

  bool OnMessage(CGUIMessage& message) override;

private:
  // Item layouts create their controls with parent 0, so what they show is evaluated with context
  // window 0 (the topmost modal dialog, else the active window); their items are in windowId.
  struct Bool
  {
    int windowId;
    std::string expression;
    INFO::InfoPtr info;
    INFO::InfoPtr itemInfo; //!< in context 0, made when an item layout first asks
  };

  struct Label
  {
    int windowId;
    bool image;
    std::string label;
    std::string fallback;
    KODI::GUILIB::GUIINFO::CGUIInfoLabel info;
    std::optional<KODI::GUILIB::GUIINFO::CGUIInfoLabel> itemInfo; //!< as Bool::itemInfo
  };

  //! The controls of an id in a window, kept while no lookup changes.
  struct Lookup
  {
    const CGUIWindow* window{nullptr};
    unsigned int generation{0};
    std::vector<CGUIControl*> controls;
  };

  struct Container
  {
    std::vector<const CGUIListItem*> items;
    uint32_t generation{0};
  };

  //! A row as the scene has it.
  struct Row
  {
    std::shared_ptr<CGUIListItem> item;
    uint64_t generation; //!< the item's info generation when it was read
    ItemRow sent;
  };

  /*!
   * \brief A directory a native window shows: filled as a guilib container's <content> fills
   * it, or a media window's (media).
   */
  struct List
  {
    int windowId{0};
    std::shared_ptr<CListProvider> provider;
    std::unique_ptr<CMediaWindowSource> media;
    MediaWindowState mediaSent;
    //! Items of the window itself (OpenWindowItems()): 0 its own item, else a container's.
    std::optional<int> control;
    bool dynamic{false}; //!< its spec has info labels
    std::string content; //!< its spec, the key it is parked under
    bool reopened{false}; //!< a parked provider taken back, its items not yet sent
    std::vector<std::shared_ptr<CGUIListItem>> items; //!< the provider's, as last fetched
    std::vector<Row> rows; //!< as GetListItems() last returned them
    uint32_t rowsGeneration{0}; //!< the generation rows are of
    //! A media window's rows of generation, read ahead; GetListItems() makes them rows.
    std::optional<std::vector<Row>> next;
    //! Copies of next's rows for GetListItems() to hand over, made before the scene's update
    std::optional<std::vector<ItemRow>> handover;
    //! Playback changed while its window was not drawn: isPlaying is read when it is.
    bool playingUnread{false};
    uint32_t generation{0};
    ListState sent;
  };

  //! Answers of item details jobs; shared with the jobs, which may outlive the backend.
  struct Details
  {
    std::mutex mutex;
    std::vector<std::pair<int, ItemDetails>> answers;
  };

  struct Bundle
  {
    std::string path;
    std::unique_ptr<CXBTFReader> reader;
    bool opened{false};
  };

  const std::string& LabelOf(int handle, const ItemRef& item);
  const std::string& LabelOf(int handle, const CGUIListItem* item);
  const KODI::GUILIB::GUIINFO::CGUIInfoLabel& ItemLayoutInfo(Label& entry);
  int Register(int windowId, const std::string& label, const std::string& fallback, bool image);
  CGUIWindow* FindWindow(int windowId);
  CGUIControl* FindControl(int windowId, int controlId);
  CGUIBaseContainer* FindContainer(int windowId, int containerId);
  const CGUIListItem* FindItem(int windowId, const ItemRef& item);
  bool LoadBundled(const std::string& name, Image& image);
  List* FindList(int handle);
  //! \param dynamic also the lists that have no event
  void UpdateLists(StateBatch& batch, bool dynamic);
  //! Rows whose items changed since they were read; \param playing all rows of the lists of
  //! windows drawn, for isPlaying
  void UpdateRows(StateBatch& batch, bool playing);
  //! Whether a list's isPlaying is to be read; for a window not drawn, it is read once it is.
  bool ReadsPlaying(List& list, bool playing) const;
  void UpdateMediaWindows(StateBatch& batch);
  //! The rows of a media window's new items: changes of the rows the scene has if they are the
  //! same items listed again, else the next generation's rows.
  void ReadMediaRows(List& list, int handle, StateBatch& batch);
  /*!
   * \brief The items of windows, looked at every frame; their rows are read again if
   * \p reread, as a window's own item can change without a new info generation.
   */
  void UpdateWindowItems(StateBatch& batch, bool reread);
  //! A row's item read again; true if it changed since it was sent.
  //! \param details also when only detail fields may have changed
  bool ReadAgain(List& list, int handle, size_t row, StateBatch& batch, bool details = false);
  //! The player commands queued since the last frame.
  void ApplyPlayerCommands();
  void UpdateSubtitleLift();

  //! Something the scene asked for, run on Kodi's thread after the scene showed that it did.
  struct Task
  {
    std::function<void()> run;
    uint64_t frame; //!< runs once this frame has been presented
    bool window; //!< acts through a window: not inside one of Kodi's nested loops
    bool now; //!< a move: runs as soon as it may
  };
  /*!
   * \brief Run \p task on Kodi's thread once a frame drawn after this call has been presented,
   * so that the press it answers shows before Kodi may block.
   * \param window it acts through a media window: it waits for Kodi's nested loops (a fetch,
   * a modal dialog) to end, as it could start a window update within another
   * \param now it cannot block (a move): it runs at once, still after the tasks before it
   */
  void Post(std::function<void()> task, bool window = false, bool now = false);
  bool IsReady(const Task& task) const;

  CGUIWindowManager& m_windowManager;

  std::vector<Bool> m_bools;
  std::map<std::pair<int, std::string>, int> m_boolHandles;
  std::vector<Label> m_labels;
  std::map<std::pair<int, std::string>, int> m_labelHandles;
  std::unordered_map<uint64_t, Container> m_containers;
  std::unordered_map<uint64_t, Lookup> m_lookups;

  std::unique_ptr<CStateTracker> m_state;
  //! Media window states and row updates PrepareLists() read, for TakeStateChanges()
  StateBatch m_prepared;
  //! Rows replaced, freed by PrepareLists() a few a frame: their items may be the last
  //! references to a directory's CFileItems
  std::vector<Row> m_retired;
  //! Moves a list's rows to m_retired.
  void Retire(std::vector<Row>& rows);
  SubtitleState m_subtitles;
  bool m_subtitlesChanged{false};

  std::unordered_map<int, List> m_lists;
  int m_nextList{0};
  //! Providers of closed lists by window and spec, kept as a container keeps its provider
  //! while its window is away: a list opened again refetches only once an event invalidated it.
  std::map<std::pair<int, std::string>, std::shared_ptr<CListProvider>> m_parked;
  std::map<int, std::unique_ptr<CTvSource>> m_tvs;
  int m_windowItems{0}; //!< open lists of OpenWindowItems()
  unsigned int m_listsDue{0};
  std::shared_ptr<Details> m_details{std::make_shared<Details>()};
  int m_lastRequest{0};
  std::map<std::pair<int, std::string>, KODI::GUILIB::GUIINFO::CGUIInfoLabel> m_itemLabels;
  std::deque<Task> m_posted;
  size_t m_messages{0}; //!< GUI_MSG_QTUI_TASK messages on their way
  uint64_t m_frames{0};
  std::vector<int> m_renderedWindows; //!< the ids of the windows drawn this frame

  std::mutex m_commandMutex;
  std::vector<PlayerCommand> m_commands; //!< from any thread, applied on the GUI thread
  mutable std::mutex m_videoAreaMutex;
  std::unordered_map<int, CRect> m_videoAreas; //!< from any thread
  int m_subtitleLimit{-1}; //!< PlayerCommandKind::SubtitleLimit's last value
  CSubtitleLift m_subtitleLift;

  // lookups of the current frame
  int m_windowId{-1};
  CGUIWindow* m_window{nullptr};
  int m_containerWindowId{-1};
  int m_containerId{-1};
  CGUIBaseContainer* m_container{nullptr};

  std::mutex m_bundleMutex;
  Bundle m_bundles[2]; // the theme's first, as guilib looks them up
};

} // namespace KODI::QTUI
