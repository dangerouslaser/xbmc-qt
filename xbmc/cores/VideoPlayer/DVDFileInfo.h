/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class CFileItem;
class CDVDDemux;
class CDVDVideoCodec;
class CStreamDetails;
class CStreamDetailSubtitle;
class CDVDInputStream;
class CTexture;
class CTextureDetails;
struct VideoPicture;

class CDVDFileInfo
{
public:
  //! \p offsetMs: how far past the chapter's start, when \p chapterNumber is given;
  //! \p chapterEndMs: where that chapter ends, 0 if not known
  static std::unique_ptr<CTexture> ExtractThumbToTexture(const CFileItem& fileItem,
                                                         int chapterNumber = 0,
                                                         int offsetMs = 0,
                                                         int64_t chapterEndMs = 0);

  /*!
   * @brief Seek the demuxer to a position and decode the first picture that is not dropped.
   * @param seekTo_ms position to seek to, in milliseconds
   * @param[out] picture the decoded picture
   * @param[out] packetsTried incremented once per packet read
   * @param backwards seek to the keyframe at or before \p seekTo_ms, else at or after it
   * @param before_ms if not 0, fail when the first video packet is not before this position
   * @return true when a picture was decoded
   */
  static bool SeekAndDecodeFirstPicture(CDVDDemux& demuxer,
                                        CDVDVideoCodec& codec,
                                        int videoStream,
                                        int64_t seekTo_ms,
                                        VideoPicture& picture,
                                        int& packetsTried,
                                        bool backwards = true,
                                        int64_t before_ms = 0);

  /*!
   * @brief Can a thumbnail image and file stream details be extracted from this file item?
  */
  static bool CanExtract(const CFileItem& fileItem);

  // Probe the files streams and store the info in the VideoInfoTag
  static bool GetFileStreamDetails(CFileItem* pItem);

  static bool GetFileDuration(const std::string& path, int& duration);

private:
  static bool DemuxerToStreamDetails(const std::shared_ptr<CDVDInputStream>& pInputStream,
                                     CDVDDemux* pDemux,
                                     CStreamDetails& details,
                                     const std::string& path = "");

  /** \brief Probe the file's internal and external streams and store the info in the StreamDetails parameter.
  *   \param[out] details The file's StreamDetails consisting of internal streams and external subtitle streams.
  */
  static bool DemuxerToStreamDetails(const std::shared_ptr<CDVDInputStream>& pInputStream,
                                     CDVDDemux* pDemuxer,
                                     const std::vector<CStreamDetailSubtitle>& subs,
                                     CStreamDetails& details);

  /** \brief Probe the streams of an external subtitle file and store the info in the StreamDetails parameter.
  *   \param[out] details The external subtitle file's StreamDetails.
  */
  static bool AddExternalSubtitleToDetails(const std::string &path, CStreamDetails &details, const std::string& filename, const std::string& subfilename = "");

  /** \brief Checks external subtitles for a given item and adds any existing ones to the stream details
  *   \param item The video item
  *   \param[out] details The stream details to add the subtitles to
  *   \sa AddExternalSubtitleToDetails
  */
  static void ProcessExternalSubtitles(const CFileItem& item, CStreamDetails& details);
};
