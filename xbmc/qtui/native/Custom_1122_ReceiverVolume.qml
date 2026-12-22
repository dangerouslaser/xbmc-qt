/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

import QtQuick
import Kodi

// The audio receiver's or Sonos player's volume (service.denonavr,
// service.sonos), which the skin shows for a moment whenever it changes,
// from Home's window properties: Sonos when it was the one to change,
// else the Denon receiver with its own display of the level.
VolumeRing {
    // Hidden, not destroyed, when the window closes.
    property bool keepAlive: true

    InfoBool {
        id: sonos
        expression: "Skin.HasSetting(setup_receiver_sonos) + System.AddonIsEnabled(service.sonos) + String.IsEqual(Window(Home).Property(Sonos.VolumeShow),true)"
    }
    WindowProperty { id: sonosPercent; window: "home"; name: "Sonos.VolumePercent" }
    WindowProperty { id: sonosVolume; window: "home"; name: "Sonos.Volume" }
    WindowProperty { id: sonosMute; window: "home"; name: "Sonos.Mute" }
    WindowProperty { id: denonPercent; window: "home"; name: "Denon.VolumePercent" }
    WindowProperty { id: denonVolume; window: "home"; name: "Denon.VolumeDisplay" }
    WindowProperty { id: denonMute; window: "home"; name: "Denon.Mute" }

    level: (Number(sonos.value ? sonosPercent.value : denonPercent.value) || 0) / 100
    number: sonos.value ? sonosVolume.value : denonVolume.value
    muted: (sonos.value ? sonosMute.value : denonMute.value) === "true"
}
