/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// qtui-when: !PVR.IsPlayingRecording
import QtQuick

// The skin's bar over the top of the video (title, chapter, clock, end
// time), opened with the seek bar: the native OSD and seek bar show all of
// it in their bottom block, so it draws nothing. Recordings keep the
// converted bar, as they keep the converted seek bar.
FocusScope {
    property bool open
}
