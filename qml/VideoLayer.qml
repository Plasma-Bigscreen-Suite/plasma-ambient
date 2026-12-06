// A cached video, muted and looping, over the picture layers. Loaded by a Loader: when Qt
// Multimedia is missing the Loader fails and Ambient skips videos. There is no audio output at
// all, so nothing can ever be heard.
import QtQuick
import QtMultimedia

Item {
    id: videoLayer

    property bool running: true
    readonly property url source: player.source

    signal failed

    function play(source, fade) {
        fadeOut.stop();
        player.source = source;
        player.play();
        if (!videoLayer.running)
            player.pause();
        fadeIn.duration = fade;
        fadeIn.start();
    }

    function stop(fade) {
        fadeIn.stop();
        fadeOut.duration = fade;
        fadeOut.start();
    }

    objectName: "videoLayer"
    opacity: 0
    onRunningChanged: {
        if (player.source.toString() === "")
            return;
        if (videoLayer.running)
            player.play();
        else
            player.pause();
    }

    VideoOutput {
        id: output

        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectCrop
    }

    MediaPlayer {
        id: player

        videoOutput: output
        loops: MediaPlayer.Infinite
        onErrorOccurred: videoLayer.failed()
    }

    NumberAnimation {
        id: fadeIn

        target: videoLayer
        property: "opacity"
        to: 1
        easing.type: Easing.InOutQuad
    }

    NumberAnimation {
        id: fadeOut

        target: videoLayer
        property: "opacity"
        to: 0
        easing.type: Easing.InOutQuad
        onFinished: {
            player.stop();
            player.source = "";
        }
    }
}
