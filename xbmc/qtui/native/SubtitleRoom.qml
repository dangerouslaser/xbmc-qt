/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

pragma Singleton
import QtQuick
import Kodi

// Where subtitles must stay above while the OSD or the seek bar covers the
// bottom of the picture: each sets the top of what it shows there (scene y)
// while it is shown, -1 otherwise. Kodi moves them, and puts them back.
QtObject {
    property real osd: -1
    property real seekBar: -1
    // the OSD covers the seek bar
    readonly property int limit: Math.round(osd >= 0 ? osd : seekBar >= 0 ? seekBar : -1)
    onLimitChanged: Kodi.player.setSubtitleLimit(limit)
}
