/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "ItemFields.h"

#include "FileItem.h"
#include "FileItemList.h"
#include "GUIInfoManager.h"
#include "ServiceBroker.h"
#include "URL.h"
#include "guilib/GUIComponent.h"
#include "guilib/GUIListItem.h"
#include "guilib/guiinfo/GUIInfoLabels.h"
#include "media/MediaType.h"
#include "music/tags/MusicInfoTag.h"
#include "pvr/epg/EpgInfoTag.h"
#include "pvr/recordings/PVRRecording.h"
#include "pvr/timers/PVRTimerInfoTag.h"
#include "utils/StreamDetails.h"
#include "utils/URIUtils.h"
#include "video/VideoDatabase.h"
#include "video/VideoInfoTag.h"
#include "video/VideoManagerTypes.h"

#include <algorithm>
#include <cmath>

using namespace KODI::QTUI;
using namespace KODI::GUILIB::GUIINFO;

namespace
{

// what rows show; read with the list's fallbacks (tvshow.*, season.*, set.*)
const char* const ROW_ART[] = {"poster",    "thumb",  "fanart", "landscape",
                               "clearlogo", "banner", "icon"};

std::string KeyOf(const ItemRow& row)
{
  if (row.dbId >= 0 && !row.mediaType.empty())
    return "db:" + row.mediaType + ":" + std::to_string(row.dbId);
  // a filter changes folder paths without changing what they are
  if (row.path.find("filter=") == std::string::npos)
    return row.path;
  CURL url(row.path);
  url.RemoveOption("filter");
  return url.Get();
}

std::string Label(const CFileItem& item, int contextWindow, int info)
{
  return CServiceBroker::GetGUI()->GetInfoManager().GetItemLabel(&item, contextWindow, info);
}

bool Bool(const CFileItem& item, int contextWindow, int info)
{
  return CServiceBroker::GetGUI()->GetInfoManager().GetItemBool(&item, contextWindow, info);
}

int64_t EpochMs(const CDateTime& time)
{
  return time.IsValid() ? time.GetAsSecondsSinceEpoch() * 1000 : 0;
}

//! A guide programme's fields, as the ListItem labels of a skin show them.
void ReadProgramme(const CFileItem& item, int contextWindow, ItemRow& row)
{
  const auto& tag = *item.GetEPGInfoTag();
  row.startTime = EpochMs(tag.StartAsUTC());
  row.endTime = EpochMs(tag.EndAsUTC());
  row.channelName = Label(item, contextWindow, LISTITEM_CHANNEL_NAME);
  row.channelNumber = Label(item, contextWindow, LISTITEM_CHANNEL_NUMBER);
  row.episodeName = Label(item, contextWindow, LISTITEM_EPISODENAME);
  if (Bool(item, contextWindow, LISTITEM_ISRECORDING))
    row.timerState = "recording";
  else if (Bool(item, contextWindow, LISTITEM_TIMERHASCONFLICT))
    row.timerState = "conflict";
  else if (Bool(item, contextWindow, LISTITEM_HASTIMER))
    row.timerState = Bool(item, contextWindow, LISTITEM_TIMERISACTIVE) ? "scheduled" : "disabled";
  row.hasRecording = Bool(item, contextWindow, LISTITEM_HASRECORDING);
  row.isNew = Bool(item, contextWindow, LISTITEM_IS_NEW);
  row.isPlayable = Bool(item, contextWindow, LISTITEM_ISPLAYABLE);
  // the item's icon falls back to the channel's
  if (const std::string image = tag.IconPath(); !image.empty())
    row.art.emplace_back("thumb", image);
  const std::string logo = Label(item, contextWindow, LISTITEM_CHANNEL_LOGO);
  if (!logo.empty())
    row.art.emplace_back("channellogo", logo);
}

//! A recording's fields beyond its video tag's, as a skin shows them.
void ReadRecording(const CFileItem& item, int contextWindow, ItemRow& row)
{
  const auto& tag = *item.GetPVRRecordingInfoTag();
  row.startTime = EpochMs(tag.RecordingTimeAsUTC());
  row.endTime = EpochMs(tag.EndTimeAsUTC());
  row.channelName = Label(item, contextWindow, LISTITEM_CHANNEL_NAME);
  row.episodeName = Label(item, contextWindow, LISTITEM_EPISODENAME);
  if (tag.IsInProgress())
    row.timerState = "recording";
  const std::string logo = Label(item, contextWindow, LISTITEM_CHANNEL_LOGO);
  if (!logo.empty())
    row.art.emplace_back("channellogo", logo);
}

//! A timer's or a timer rule's fields, as a skin shows them.
void ReadTimer(const CFileItem& item, int contextWindow, ItemRow& row)
{
  const auto& tag = *item.GetPVRTimerInfoTag();
  row.title = Label(item, contextWindow, LISTITEM_TITLE);
  row.startTime = EpochMs(tag.StartAsUTC());
  row.endTime = EpochMs(tag.EndAsUTC());
  row.channelName = Label(item, contextWindow, LISTITEM_CHANNEL_NAME);
  row.episodeName = Label(item, contextWindow, LISTITEM_EPISODENAME);
  row.isRule = tag.IsTimerRule();
  row.status = Label(item, contextWindow, LISTITEM_COMMENT);
  row.summary = Label(item, contextWindow, LISTITEM_DATE);
  row.timerType = Label(item, contextWindow, LISTITEM_TIMERTYPE);
  if (tag.IsRecording())
    row.timerState = "recording";
  else if (tag.HasConflict())
    row.timerState = "conflict";
  else if (tag.IsBroken())
    row.timerState = "error";
  else
    row.timerState = tag.IsActive() ? "scheduled" : "disabled";
  const std::string logo = Label(item, contextWindow, LISTITEM_CHANNEL_LOGO);
  if (!logo.empty())
    row.art.emplace_back("channellogo", logo);
}

} // namespace

std::string KODI::QTUI::MediaTypeOf(const CFileItem& item)
{
  if (item.HasPVRChannelInfoTag())
    return "channel";
  if (item.HasVideoInfoTag())
  {
    const std::string& type = item.GetVideoInfoTag()->m_type;
    return type.empty() ? "video" : type;
  }
  if (item.HasMusicInfoTag())
  {
    const std::string& type = item.GetMusicInfoTag()->GetType();
    return type.empty() ? "song" : type;
  }
  if (item.HasGameInfoTag())
    return "game";
  return {};
}

bool KODI::QTUI::IsPlaying(const CGUIListItem& item, int contextWindow)
{
  return CServiceBroker::GetGUI()->GetInfoManager().GetItemBool(&item, contextWindow,
                                                                LISTITEM_ISPLAYING);
}

void KODI::QTUI::ReadRow(const CGUIListItem& listItem, int contextWindow, ItemRow& row)
{
  row = {};
  row.label = listItem.GetLabel();
  row.label2 = listItem.GetLabel2();
  row.isFolder = listItem.IsFolder();
  row.isSelected = listItem.IsSelected();
  for (const char* type : ROW_ART)
  {
    std::string url = listItem.GetArt(type);
    if (!url.empty())
      row.art.emplace_back(type, std::move(url));
  }
  if (!listItem.IsFileItem())
  {
    row.key = row.label;
    return;
  }

  const auto& item = static_cast<const CFileItem&>(listItem);
  row.path = item.GetPath();
  row.isParentFolder = item.IsParentFolder();
  row.mediaType = MediaTypeOf(item);
  row.isPlaying = IsPlaying(item, contextWindow);
  if (item.HasVideoInfoTag())
  {
    const CVideoInfoTag& tag = *item.GetVideoInfoTag();
    row.dbId = tag.m_iDbId;
    row.title = tag.GetTitle();
    row.tvShowTitle = tag.m_strShowTitle;
    row.year = tag.GetYear();
    row.season = tag.m_iSeason;
    row.episode = tag.m_iEpisode;
    row.rating = tag.GetRating().rating;
    row.duration = static_cast<int>(tag.GetDuration());
    row.playCount = tag.GetPlayCount();
    // a set's films as a show's episodes
    const bool set = tag.m_type == MediaTypeVideoCollection;
    row.totalEpisodes =
        static_cast<int>(item.GetProperty(set ? "total" : "totalepisodes").asInteger());
    row.watchedEpisodes =
        static_cast<int>(item.GetProperty(set ? "watched" : "watchedepisodes").asInteger());
    const CBookmark resume = tag.GetResumePoint();
    if (resume.IsPartWay())
      row.resumePercent =
          static_cast<float>(100.0 * resume.timeInSeconds / resume.totalTimeInSeconds);
  }
  else if (item.HasMusicInfoTag())
  {
    const MUSIC_INFO::CMusicInfoTag& tag = *item.GetMusicInfoTag();
    row.dbId = tag.GetDatabaseId();
    row.title = tag.GetTitle();
    row.year = tag.GetYear();
    row.rating = tag.GetRating();
    row.duration = tag.GetDuration();
    row.playCount = tag.GetPlayCount();
  }
  else if (item.HasEPGInfoTag() && !item.HasPVRTimerInfoTag())
  {
    // as a skin shows it, parental lock applied
    row.title = Label(item, contextWindow, LISTITEM_TITLE);
    ReadProgramme(item, contextWindow, row);
  }
  if (item.HasPVRRecordingInfoTag())
    ReadRecording(item, contextWindow, row);
  else if (item.HasPVRTimerInfoTag())
    ReadTimer(item, contextWindow, row);
  else if (item.IsFolder() && URIUtils::IsPVRRecordingFileOrFolder(row.path))
  {
    // a folder of recordings, as Kodi counts them
    row.totalEpisodes = static_cast<int>(item.GetProperty("totalepisodes").asInteger());
    row.watchedEpisodes = static_cast<int>(item.GetProperty("watchedepisodes").asInteger());
  }
  row.key = KeyOf(row);
}

void KODI::QTUI::ReadItem(const CGUIListItem& listItem, int contextWindow, ItemData& data)
{
  data = {};
  ReadRow(listItem, contextWindow, data);
  for (const auto& [type, url] : listItem.GetArt())
  {
    if (std::none_of(data.art.begin(), data.art.end(),
                     [&type](const auto& art) { return art.first == type; }))
      data.art.emplace_back(type, url);
  }
  if (!listItem.IsFileItem())
    return;

  const auto& item = static_cast<const CFileItem&>(listItem);
  data.originalTitle = Label(item, contextWindow, LISTITEM_ORIGINALTITLE);
  data.plot = Label(item, contextWindow, LISTITEM_PLOT);
  data.plotOutline = Label(item, contextWindow, LISTITEM_PLOT_OUTLINE);
  data.tagline = Label(item, contextWindow, LISTITEM_TAGLINE);
  data.genre = Label(item, contextWindow, LISTITEM_GENRE);
  data.director = Label(item, contextWindow, LISTITEM_DIRECTOR);
  data.writer = Label(item, contextWindow, LISTITEM_WRITER);
  data.studio = Label(item, contextWindow, LISTITEM_STUDIO);
  data.country = Label(item, contextWindow, LISTITEM_COUNTRY);
  data.mpaa = Label(item, contextWindow, LISTITEM_MPAA);
  data.premiered = Label(item, contextWindow, LISTITEM_PREMIERED);
  data.set = Label(item, contextWindow, LISTITEM_SET);
  data.trailer = Label(item, contextWindow, LISTITEM_TRAILER);
  data.videoResolution = Label(item, contextWindow, LISTITEM_VIDEO_RESOLUTION);
  data.videoCodec = Label(item, contextWindow, LISTITEM_VIDEO_CODEC);
  data.videoAspect = Label(item, contextWindow, LISTITEM_VIDEO_ASPECT);
  data.hdrType = Label(item, contextWindow, LISTITEM_VIDEO_HDR_TYPE);
  data.audioCodec = Label(item, contextWindow, LISTITEM_AUDIO_CODEC);
  data.audioChannels = Label(item, contextWindow, LISTITEM_AUDIO_CHANNELS);
  data.audioLanguage = Label(item, contextWindow, LISTITEM_AUDIO_LANGUAGE);
  data.subtitleLanguage = Label(item, contextWindow, LISTITEM_SUBTITLE_LANGUAGE);
  data.artist = Label(item, contextWindow, LISTITEM_ARTIST);
  data.album = Label(item, contextWindow, LISTITEM_ALBUM);
  if (item.HasVideoInfoTag())
  {
    const CVideoInfoTag& tag = *item.GetVideoInfoTag();
    data.userRating = tag.m_iUserRating;
    data.votes = tag.GetRating().votes;
    data.trackNumber = tag.m_iTrack;
  }
  else if (item.HasMusicInfoTag())
  {
    const MUSIC_INFO::CMusicInfoTag& tag = *item.GetMusicInfoTag();
    data.userRating = tag.GetUserrating();
    data.votes = tag.GetVotes();
    data.trackNumber = tag.GetTrackNumber();
  }
}

ItemDetails KODI::QTUI::ReadDetails(const std::string& mediaType, int dbId)
{
  ItemDetails details;
  CVideoDatabase db;
  if (!db.Open())
    return details;

  CVideoInfoTag tag;
  bool found = false;
  if (mediaType == MediaTypeMovie)
    found = db.GetMovieInfo("", tag, dbId);
  else if (mediaType == MediaTypeEpisode)
    found = db.GetEpisodeInfo("", tag, dbId);
  else if (mediaType == MediaTypeTvShow)
    found = db.GetTvShowInfo("", tag, dbId);
  else if (mediaType == MediaTypeMusicVideo)
    found = db.GetMusicVideoInfo("", tag, dbId);
  if (!found)
    return details;

  for (const SActorInfo& actor : tag.m_cast)
    details.cast.push_back({actor.strName, actor.strRole, actor.thumb});

  const CStreamDetails& streams = tag.m_streamDetails;
  for (int i = 1; i <= streams.GetVideoStreamCount(); ++i)
  {
    StreamInfo video;
    video.codec = streams.GetVideoCodec(i);
    video.language = streams.GetVideoLanguage(i);
    video.width = streams.GetVideoWidth(i);
    video.height = streams.GetVideoHeight(i);
    video.aspect = streams.GetVideoAspect(i);
    video.hdrType = streams.GetVideoHdrType(i);
    details.video.push_back(std::move(video));
  }
  for (int i = 1; i <= streams.GetAudioStreamCount(); ++i)
  {
    StreamInfo audio;
    audio.codec = streams.GetAudioCodec(i);
    audio.language = streams.GetAudioLanguage(i);
    audio.channels = streams.GetAudioChannels(i);
    details.audio.push_back(std::move(audio));
  }
  for (int i = 1; i <= streams.GetSubtitleStreamCount(); ++i)
  {
    StreamInfo subtitle;
    subtitle.language = streams.GetSubtitleLanguage(i);
    details.subtitles.push_back(std::move(subtitle));
  }

  if (mediaType == MediaTypeMovie)
  {
    CFileItemList versions;
    db.GetVideoVersions(VideoDbContentType::MOVIES, dbId, versions, VideoAssetType::VERSION);
    if (versions.Size() > 1)
    {
      for (const auto& version : versions)
        details.versions.push_back(version->GetLabel());
    }
  }
  return details;
}
