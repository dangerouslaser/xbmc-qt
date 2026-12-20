/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "TvSource.h"

#include "ContextMenuManager.h"
#include "FileItem.h"
#include "ServiceBroker.h"
#include "XBDateTime.h"
#include "jobs/JobManager.h"
#include "pvr/PVRManager.h"
#include "pvr/PVRPlaybackState.h"
#include "pvr/addons/PVRClient.h"
#include "pvr/addons/PVRClients.h"
#include "pvr/channels/PVRChannel.h"
#include "pvr/channels/PVRChannelGroup.h"
#include "pvr/channels/PVRChannelGroupMember.h"
#include "pvr/channels/PVRChannelGroups.h"
#include "pvr/channels/PVRChannelGroupsContainer.h"
#include "pvr/epg/Epg.h"
#include "pvr/epg/EpgInfoTag.h"
#include "pvr/guilib/PVRGUIActionsEPG.h"
#include "pvr/guilib/PVRGUIActionsPlayback.h"
#include "pvr/timers/PVRTimers.h"
#include "pvr/windows/GUIWindowPVRBase.h"
#include "pvr/windows/GUIWindowPVRGuide.h"
#include "qtui/StateHooks.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"

#include <algorithm>
#include <ctime>
#include <utility>

using namespace PVR;

namespace KODI::QTUI
{
namespace
{

int64_t KeyOf(const CPVRChannel& channel)
{
  return (static_cast<int64_t>(static_cast<uint32_t>(channel.ClientID())) << 32) |
         static_cast<uint32_t>(channel.UniqueID());
}

std::pair<int, int> IdOf(int64_t key)
{
  return {static_cast<int>(static_cast<uint32_t>(key >> 32)),
          static_cast<int>(static_cast<uint32_t>(key))};
}

int64_t EpochMs(const CDateTime& time)
{
  time_t t = 0;
  time.GetAsTime(t);
  return static_cast<int64_t>(t) * 1000;
}

std::shared_ptr<CPVRChannelGroupMember> MemberOf(bool radio, int64_t key)
{
  CPVRManager& pvr = CServiceBroker::GetPVRManager();
  if (!pvr.IsStarted())
    return {};
  // the group shown, so that a switch goes on in it; else any group the channel is in
  if (const auto group = pvr.PlaybackState()->GetActiveChannelGroup(radio))
    if (auto member = group->GetByUniqueID(IdOf(key)))
      return member;
  const auto all = pvr.ChannelGroups()->Get(radio)->GetGroupAll();
  return all ? all->GetByUniqueID(IdOf(key)) : nullptr;
}

} // namespace

CTvSource::CTvSource(bool radio) : m_radio(radio), m_shared(std::make_shared<Shared>())
{
  CServiceBroker::GetPVRManager().Events().Subscribe(
      this, [this](const PVREvent& event) { OnPVREvent(event); });
}

CTvSource::~CTvSource()
{
  CServiceBroker::GetPVRManager().Events().Unsubscribe(this);
  if (m_group)
    m_group->Events().Unsubscribe(this);
}

void CTvSource::OnPVREvent(const PVREvent& event)
{
  switch (event)
  {
    case PVREvent::ManagerStarted:
    case PVREvent::ManagerStopped:
    case PVREvent::ChannelGroup:
    case PVREvent::ChannelGroupInvalidated:
    case PVREvent::ChannelGroupsInvalidated:
    case PVREvent::ClientsInvalidated:
      m_stateDirty = true;
      m_guideDirty = true;
      break;
    case PVREvent::Timers:
    case PVREvent::TimersInvalidated:
      m_stateDirty = true; // a channel recording
      m_guideDirty = true;
      break;
    case PVREvent::Epg:
    case PVREvent::EpgContainer:
    case PVREvent::EpgItemUpdate:
    case PVREvent::EpgDeleted:
      m_guideDirty = true;
      break;
    default:
      return;
  }
  NotifyStateChanged(STATE_TV);
}

void CTvSource::SetGroup(int groupId)
{
  CPVRManager& pvr = CServiceBroker::GetPVRManager();
  if (!pvr.IsStarted())
    return;
  if (const auto group = pvr.ChannelGroups()->Get(m_radio)->GetById(groupId))
    pvr.PlaybackState()->SetActiveChannelGroup(group);
  m_stateDirty = true;
}

void CTvSource::Want(std::vector<int64_t> channels, int64_t from, int64_t to)
{
  m_want = {std::move(channels), from, to};
  m_guideDirty = true;
  m_guideDue = 0;
}

void CTvSource::ReadState()
{
  TvState state;
  CPVRManager& pvr = CServiceBroker::GetPVRManager();
  const auto groups = pvr.ChannelGroups()->Get(m_radio);
  for (const auto& group : groups->GetMembers(true))
    state.groups.push_back(
        {group->GroupID(), group->GroupName(),
         static_cast<int>(group->GetMembers(CPVRChannelGroup::Include::ONLY_VISIBLE).size())});
  const auto shown = pvr.PlaybackState()->GetActiveChannelGroup(m_radio);
  if (shown != m_group)
  {
    if (m_group)
      m_group->Events().Unsubscribe(this);
    m_group = shown;
    if (m_group)
      m_group->Events().Subscribe(this, [this](const PVREvent& event) { OnPVREvent(event); });
  }
  if (shown)
  {
    state.group = shown->GroupID();
    const auto& timers = pvr.Timers();
    for (const auto& member : shown->GetMembers(CPVRChannelGroup::Include::ONLY_VISIBLE))
    {
      const std::shared_ptr<CPVRChannel> channel = member->Channel();
      state.channels.push_back({KeyOf(*channel), member->ChannelNumber().FormattedChannelNumber(),
                                channel->ChannelName(), channel->IconPath(),
                                channel->HasArchive(), timers->IsRecordingOnChannel(*channel)});
    }
  }
  m_state.recordings = pvr.Clients()->AnyClientSupportingRecordings();
  const auto clients = pvr.Clients()->GetCreatedClients();
  m_state.timers = std::ranges::any_of(
      clients, [](const auto& client)
      { return client.second->GetClientCapabilities().SupportsTimers(); });
  m_state.groups = std::move(state.groups);
  m_state.group = state.group;
  m_state.channels = std::move(state.channels);
}

std::vector<TvGuide> CTvSource::ReadGuide(const Wanted& want)
{
  std::vector<TvGuide> guides;
  CPVRManager& pvr = CServiceBroker::GetPVRManager();
  if (!pvr.IsStarted())
    return guides;
  const CDateTime from(static_cast<time_t>(want.from / 1000));
  const CDateTime to(static_cast<time_t>(want.to / 1000));
  const CDateTime now = CDateTime::GetUTCDateTime();
  const auto& timers = pvr.Timers();
  for (const int64_t key : want.channels)
  {
    TvGuide guide{key, {}};
    const auto id = IdOf(key);
    const std::shared_ptr<CPVRChannel> channel =
        pvr.ChannelGroups()->GetByUniqueID(id.second, id.first);
    const std::shared_ptr<CPVREpg> epg = channel ? channel->GetEPG() : nullptr;
    if (epg)
    {
      for (const auto& tag : epg->GetTimeline(from, to, from, to))
      {
        if (tag->IsGapTag())
          continue;
        TvProgramme programme;
        programme.id = tag->UniqueBroadcastID();
        programme.start = EpochMs(tag->StartAsUTC());
        programme.end = EpochMs(tag->EndAsUTC());
        programme.title = tag->Title();
        programme.episode = tag->EpisodeName();
        programme.plot = tag->Plot();
        programme.genre = tag->GetGenresLabel(" / ");
        // asks the add-on: only where it can be so
        programme.playable = channel->HasArchive() && tag->EndAsUTC() < now && tag->IsPlayable();
        programme.timer = timers->GetTimerForEpgTag(tag) != nullptr;
        guide.programmes.push_back(std::move(programme));
      }
    }
    guides.push_back(std::move(guide));
  }
  return guides;
}

void CTvSource::Take(int handle, StateBatch& batch, unsigned int frameTime)
{
  CPVRManager& pvr = CServiceBroker::GetPVRManager();
  if (pvr.IsStarted())
  {
    // Kodi's windows may show another group meanwhile; there is no event for that
    const auto shown = pvr.PlaybackState()->GetActiveChannelGroup(m_radio);
    if ((shown ? shown->GroupID() : -1) != m_state.group)
      m_stateDirty = true;
    if (m_stateDirty.exchange(false))
      ReadState();
    const auto playing = pvr.PlaybackState()->GetPlayingChannelGroupMember();
    m_state.playing = playing && playing->Channel()->IsRadio() == m_radio
                          ? KeyOf(*playing->Channel())
                          : 0;
  }
  if (!m_sentOnce || m_state != m_sent)
  {
    m_sent = m_state;
    m_sentOnce = true;
    batch.tv.emplace_back(handle, m_state);
  }

  {
    std::lock_guard lock(m_shared->mutex);
    for (TvGuide& guide : m_shared->answers)
    {
      std::vector<TvProgramme>& sent = m_guideSent[guide.channel];
      if (sent == guide.programmes)
        continue;
      sent = guide.programmes;
      batch.guides.emplace_back(handle, std::move(guide));
    }
    m_shared->answers.clear();
    if (m_shared->running || !m_guideDirty || m_want.channels.empty() ||
        static_cast<int>(frameTime - m_guideDue) < 0)
      return;
    m_shared->running = true;
  }
  m_guideDirty = false;
  m_guideDue = frameTime + 1000;
  CServiceBroker::GetJobManager()->Submit(
      [shared = m_shared, want = m_want]
      {
        std::vector<TvGuide> guides = ReadGuide(want);
        {
          std::lock_guard lock(shared->mutex);
          for (TvGuide& guide : guides)
            shared->answers.push_back(std::move(guide));
          shared->running = false;
        }
        NotifyStateChanged(STATE_TV);
      });
}

void CTvSource::Act(int64_t channel, unsigned int programme, TvAction action)
{
  const std::shared_ptr<CPVRChannelGroupMember> member = MemberOf(m_radio, channel);
  if (!member)
    return;
  auto item = std::make_shared<CFileItem>(member);
  if (programme != 0)
  {
    const std::shared_ptr<CPVREpg> epg = member->Channel()->GetEPG();
    const std::shared_ptr<CPVREpgInfoTag> tag = epg ? epg->GetTagByBroadcastId(programme) : nullptr;
    if (!tag)
      return;
    item = std::make_shared<CFileItem>(tag);
  }
  CPVRManager& pvr = CServiceBroker::GetPVRManager();
  switch (action)
  {
    case TvAction::Select:
      // a channel as Kodi's channel windows do, a programme as its guide does
      if (programme == 0)
        pvr.Get<PVR::GUI::Playback>().SwitchToChannel(*item);
      else if (CServiceBroker::GetSettingsComponent()->GetSettings()->GetInt(
                   CSettings::SETTING_EPG_SELECTACTION) == EPG_SELECT_ACTION_CONTEXT_MENU)
        CONTEXTMENU::ShowFor(item, CContextMenuManager::MAIN);
      else
        CGUIWindowPVRGuideBase::ExecuteSelectAction(item);
      break;
    case TvAction::Switch:
      pvr.Get<PVR::GUI::Playback>().SwitchToChannel(*item);
      break;
    case TvAction::Info:
      pvr.Get<PVR::GUI::EPG>().ShowEPGInfo(*item);
      break;
    case TvAction::ContextMenu:
      CONTEXTMENU::ShowFor(item, CContextMenuManager::MAIN);
      break;
  }
}

} // namespace KODI::QTUI
