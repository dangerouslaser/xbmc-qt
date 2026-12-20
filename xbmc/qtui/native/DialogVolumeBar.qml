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
