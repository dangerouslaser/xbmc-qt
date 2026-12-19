// qtui-when: !VideoPlayer.Content(LiveTV) + !PVR.IsPlayingRecording
import QtQuick

// The skin's bar over the top of the video (title, chapter, clock, end
// time), opened with the seek bar: the native OSD and seek bar show all of
// it in their bottom block, so it draws nothing. Live TV and recordings
// keep the converted bar, as they keep the converted seek bar.
FocusScope {
    property bool open
}
