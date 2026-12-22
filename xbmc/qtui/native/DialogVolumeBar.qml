/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// Kodi's volume (CGUIDialogVolumeBar), shown for a moment when it changes.
VolumeRing {
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true

    level: Kodi.volume.level
    number: Kodi.volume.percent
    muted: Kodi.volume.muted
}
