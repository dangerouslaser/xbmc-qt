// qtui-when: !PVR.IsPlayingRecording + [!VideoPlayer.Content(LiveTV) | Window.IsActive(videoosd)]
import QtQuick

// The skin's bar over the top of the video (title, chapter, clock, end
// time), opened with the seek bar: the native OSD and seek bar show all of
// it in their bottom block, so it draws nothing. Recordings keep the
// converted bar, and live TV keeps it unless it opens with the OSD.
FocusScope {
    property bool open
}
