/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "qtui/host/QtUiBackend.h"

#include <string>

class CFileItem;
class CGUIListItem;

namespace KODI::QTUI
{

//! movie, tvshow, episode, song, channel, ...; empty for items without an info tag.
std::string MediaTypeOf(const CFileItem& item);

//! ListItem.IsPlaying of an item.
bool IsPlaying(const CGUIListItem& item, int contextWindow);
/*!
 * \brief The row fields of an item, on the GUI thread.
 * \param contextWindow the window labels of the item are evaluated for, as its container's
 */
void ReadRow(const CGUIListItem& item, int contextWindow, ItemRow& row);
//! Every field of an item and all of its art.
void ReadItem(const CGUIListItem& item, int contextWindow, ItemData& data);
//! A library item's details from the video database; for a job, off the GUI thread.
ItemDetails ReadDetails(const std::string& mediaType, int dbId);

} // namespace KODI::QTUI
