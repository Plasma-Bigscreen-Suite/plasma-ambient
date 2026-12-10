// The preview of a motion scenery scene in the settings window: muted (there is no audio output),
// looping, fitted to the area. Loaded by a Loader, so the window opens where Qt Multimedia is
// missing; the stream and its end are the SettingsController's.
import QtQuick
import QtMultimedia

Rectangle {
    id: preview

    property url source

    signal failed

    objectName: "scenePreview"
    color: "black"

    VideoOutput {
        id: output

        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
    }

    MediaPlayer {
        id: player

        videoOutput: output
        source: preview.source
        autoPlay: true
        loops: MediaPlayer.Infinite
        onErrorOccurred: preview.failed()
    }
}
