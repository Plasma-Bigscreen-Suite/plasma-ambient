// A video, muted and looping, over the picture layers: a cached clip, or motion scenery streamed
// through memory. Loaded by a Loader: when Qt Multimedia is missing the Loader fails and Ambient
// skips videos. There is no audio output at all, so nothing can ever be heard.
// The bridge says where the video sits and whether it pans (`pan`); every frame is reported, so
// the service can tell whether playback is smooth.
import QtQuick
import QtMultimedia

Item {
    id: videoLayer

    property bool running: true
    // {"x", "y", "width", "height", "toX", "sweepMs"}: see ViewBridge.pan.
    property var pan: ({"x": 0, "y": 0, "width": 0, "height": 0, "toX": 0, "sweepMs": 0})
    readonly property url source: player.source

    signal failed
    signal frameShown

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

    // Places the video and starts its pan (there and back, again and again) when it has one.
    function place() {
        panMove.stop();
        frame.x = videoLayer.pan.x;
        frame.y = videoLayer.pan.y;
        frame.width = videoLayer.pan.width;
        frame.height = videoLayer.pan.height;
        if (videoLayer.pan.sweepMs <= 0)
            return;
        there.from = videoLayer.pan.x;
        there.to = videoLayer.pan.toX;
        there.duration = videoLayer.pan.sweepMs;
        back.from = videoLayer.pan.toX;
        back.to = videoLayer.pan.x;
        back.duration = videoLayer.pan.sweepMs;
        panMove.start();
    }

    objectName: "videoLayer"
    opacity: 0
    clip: true
    onPanChanged: videoLayer.place()
    onRunningChanged: {
        if (player.source.toString() === "")
            return;
        if (videoLayer.running)
            player.play();
        else
            player.pause();
    }

    Item {
        id: frame

        objectName: "videoFrame"

        VideoOutput {
            id: output

            anchors.fill: parent
            fillMode: VideoOutput.PreserveAspectCrop
        }
    }

    MediaPlayer {
        id: player

        videoOutput: output
        loops: MediaPlayer.Infinite
        onErrorOccurred: videoLayer.failed()
    }

    Connections {
        function onVideoFrameChanged() {
            videoLayer.frameShown();
        }

        target: output.videoSink
    }

    SequentialAnimation {
        id: panMove

        objectName: "panMove"
        loops: Animation.Infinite
        paused: panMove.running && !videoLayer.running

        XAnimator {
            id: there

            target: frame
            easing.type: Easing.InOutSine
        }

        XAnimator {
            id: back

            target: frame
            easing.type: Easing.InOutSine
        }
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
