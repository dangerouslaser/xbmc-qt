/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "interfaces/IAnnouncer.h"
#include "qtui/host/QtUiBackend.h"
#include "settings/lib/ISettingCallback.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

class CGUIMessage;
class CGUIWindow;
class CGUIWindowManager;

namespace KODI::QTUI
{

//! Of STATE_MEDIA_WINDOW, STATE_ITEMS and STATE_PLAYING_ITEM, those notified since the last call,
//! for the backend's rows; on the GUI thread. CStateTracker::Take() still sees them.
uint32_t TakeRowChanges();

/*!
 * \brief The state model on Kodi's side: what changed since the last frame, read only where it
 * changed.
 *
 * Kodi's announcements, messages, setting and add-on events and the hooks of StateHooks.h mark
 * domains changed, from any thread, by setting bits. Once a frame, on the GUI thread, Take()
 * reads the marked domains and hands over what differs from what was handed over before.
 * Nothing it reads blocks: what needs the databases is read by a job and handed over when the
 * job is done.
 */
class CStateTracker : public ANNOUNCEMENT::IAnnouncer, public ISettingCallback
{
public:
  explicit CStateTracker(CGUIWindowManager& windowManager);
  ~CStateTracker() override;

  //! On the GUI thread, with the skin loaded: follow Kodi; the next Take() carries everything.
  void Start();
  //! On the GUI thread, before the skin is unloaded.
  void Stop();

  //! Once a frame, before the scene's frame: the windows guilib renders and the frame's time.
  void BeginFrame(unsigned int frameTime,
                  const CGUIWindow* activeWindow,
                  const std::vector<CGUIWindow*>& rendered);
  unsigned int FrameTime() const { return m_frameTime; }

  //! Messages of the window manager, from the backend's message target.
  void OnMessage(const CGUIMessage& message);

  void Subscribe(uint32_t domains);
  StateValue Watch(const StateKey& key);
  //! On the GUI thread: the player commands up to \p id have been applied.
  void CommandApplied(uint32_t id);
  /*!
   * \return false if nothing changed; STATE_LISTS, STATE_ITEMS and STATE_MEDIA_WINDOW are
   * passed on for the backend's lists
   */
  bool Take(StateBatch& batch);

  void Announce(ANNOUNCEMENT::AnnouncementFlag flag,
                const std::string& sender,
                const std::string& message,
                const CVariant& data) override;
  void OnSettingChanged(const std::shared_ptr<const CSetting>& setting) override;
  void OnSettingPropertyChanged(const std::shared_ptr<const CSetting>& setting,
                                const char* propertyName) override;

private:
  struct SWatched
  {
    StateKey key;
    StateValue sent;
    bool known{false};
    int window{-2}; //!< resolved window id; -1: by xml file name; -2: not yet resolved
    int info{0}; //!< Skin.HasSetting, Skin.String: the info manager's id, for the loaded skin
  };
  struct SLibraryJob;

  void ReadWindows(StateBatch& batch);
  void ReadSkin(StateBatch& batch);
  void ReadLibrary(StateBatch& batch);
  void ReadClock(StateBatch& batch);
  void ReadWeather(StateBatch& batch);
  void ReadSystem(StateBatch& batch);
  void ReadVolume(StateBatch& batch);
  void ReadPlayer(StateBatch& batch);
  void ReadPlayback(StateBatch& batch);
  void ReadPlayingItem(StateBatch& batch);
  void ReadPlayerDetails(StateBatch& batch);
  void ReadWatched(StateBatch& batch, uint32_t domains);
  StateValue Read(SWatched& watched);
  //! The info manager's id of a single info label or bool, translated once a skin.
  int Info(const std::string& info);
  std::string Label(const std::string& info);
  bool Bool(const std::string& condition);
  void Schedule();

  CGUIWindowManager& m_windowManager;
  bool m_started{false};
  bool m_all{true}; //!< the next Take() carries every domain
  uint32_t m_subscribed{0};
  uint32_t m_pending{0}; //!< marked on the GUI thread
  unsigned int m_frameTime{0};

  // timers, as frame times
  unsigned int m_nextDue{0};
  unsigned int m_clockDue{0};
  unsigned int m_weatherDue{0};
  unsigned int m_playerDue{0};
  unsigned int m_cacheDue{0};
  unsigned int m_liveDue{0};

  uint32_t m_command{0}; //!< the last player command applied
  uint32_t m_jumps{0}; //!< where playback jumped: seeks, new items

  // what the windows were last frame: the active window, then the dialogs rendered, as
  // id * 2 + 1 while closing
  std::vector<int> m_windows;
  std::vector<int> m_nextWindows;

  StateBatch m_sent; //!< what was handed over, per domain
  std::map<std::tuple<int, std::string, std::string>, SWatched> m_watched;
  std::map<std::string, int> m_infos;
  std::shared_ptr<SLibraryJob> m_library;
};

} // namespace KODI::QTUI
