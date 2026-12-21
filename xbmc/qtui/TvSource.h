/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "qtui/host/QtUiBackend.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace PVR
{
class CPVRChannelGroup;
enum class PVREvent;
}

namespace KODI::QTUI
{

/*!
 * \brief The channel groups of TV or radio, the channels of the one Kodi's channel windows show,
 * and the programmes a guide asks for, for a TvModel.
 *
 * Groups and channels are read on the main thread when Kodi's PVR events say they changed;
 * programmes are read by a job, never on the frame path, and read again after EPG and timer
 * events, at most once a second.
 */
class CTvSource
{
public:
  explicit CTvSource(bool radio);
  ~CTvSource();
  CTvSource(const CTvSource&) = delete;
  CTvSource& operator=(const CTvSource&) = delete;

  void SetGroup(int groupId);
  void Want(std::vector<int64_t> channels, int64_t from, int64_t to);
  //! Once a frame: the state if it changed, and programmes read since that differ from those sent.
  void Take(int handle, StateBatch& batch, unsigned int frameTime);
  //! On the main loop, as a click
  void Act(int64_t channel, unsigned int programme, TvAction action);

private:
  struct Wanted
  {
    std::vector<int64_t> channels;
    int64_t from{0};
    int64_t to{0};
  };
  //! Shared with the guide jobs and Act()'s menus, which may outlive the source.
  struct Shared
  {
    std::mutex mutex;
    std::vector<TvGuide> answers;
    std::pair<int64_t, int64_t> range; //!< TvState::guideStart, guideEnd
    //! as TvState has them; set by Act(), whose menus the source may not outlive
    unsigned int navigations{0};
    int64_t pickedDate{0};
    unsigned int picks{0};
    bool running{false};
  };

  void OnPVREvent(const PVR::PVREvent& event);
  void ReadState();
  static std::vector<TvGuide> ReadGuide(const Wanted& want);
  static std::pair<int64_t, int64_t> ReadGuideRange();

  const bool m_radio;
  std::atomic<bool> m_stateDirty{true};
  std::atomic<bool> m_guideDirty{false};
  //! the group shown, whose own events include its renumbering
  std::shared_ptr<PVR::CPVRChannelGroup> m_group;
  unsigned int m_guideDue{0};
  TvState m_state;
  TvState m_sent;
  bool m_sentOnce{false};
  Wanted m_want;
  std::shared_ptr<Shared> m_shared;
  std::map<int64_t, std::vector<TvProgramme>> m_guideSent;
};

} // namespace KODI::QTUI
