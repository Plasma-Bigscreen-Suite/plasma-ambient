// The whole screen: two picture layers that cross-fade, a video layer when Qt Multimedia is
// there, or the gradient when there is nothing to show, with the credits and the clock block at
// the places the bridge gives them (burn-in protection: they move, drift and change colour).
import QtQuick

Item {
    id: root

    // The ViewBridge (C++): every value shown here comes from it.
    required property var bridge
    property bool frontIsA: true
    // The video layer, untyped: naming its type would make this file need Qt Multimedia too.
    property var video: videoLoader.item

    // The next stretch of the drift, on the render thread.
    function drift() {
        driftMove.stop();
        clockDriftX.from = root.bridge.driftFromX;
        clockDriftX.to = root.bridge.driftToX;
        clockDriftY.from = root.bridge.driftFromY;
        clockDriftY.to = root.bridge.driftToY;
        creditsDriftX.from = -root.bridge.driftFromX;
        creditsDriftX.to = -root.bridge.driftToX;
        creditsDriftY.from = -root.bridge.driftFromY;
        creditsDriftY.to = -root.bridge.driftToY;
        clockDriftX.duration = root.bridge.driftDuration;
        clockDriftY.duration = root.bridge.driftDuration;
        creditsDriftX.duration = root.bridge.driftDuration;
        creditsDriftY.duration = root.bridge.driftDuration;
        driftMove.start();
    }

    function showSlide() {
        const incoming = root.frontIsA ? layerB : layerA;
        const outgoing = root.frontIsA ? layerA : layerB;
        if (root.bridge.hasPicture && root.bridge.video) {
            if (!root.video) {
                root.bridge.reportPictureFailed();
                return;
            }
            root.video.play(root.bridge.source, root.bridge.fade);
            layerA.hide(root.bridge.fade);
            layerB.hide(root.bridge.fade);
            return;
        }
        if (root.video)
            root.video.stop(root.bridge.fade);
        if (!root.bridge.hasPicture) {
            layerA.hide(root.bridge.fade);
            layerB.hide(root.bridge.fade);
            return;
        }
        incoming.show(root.bridge.source, root.bridge.from, root.bridge.to,
                      root.bridge.duration, root.bridge.fade, root.bridge.pictureSize);
        outgoing.hide(root.bridge.fade);
        root.frontIsA = !root.frontIsA;
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
    }

    Fallback {
        anchors.fill: parent
        opacity: root.bridge.hasPicture ? 0 : 1
        running: root.bridge.running && !root.bridge.hasPicture

        Behavior on opacity {
            NumberAnimation {
                duration: root.bridge.fade
            }
        }
    }

    Layer {
        id: layerA

        anchors.fill: parent
        running: root.bridge.running
        onFailed: root.bridge.reportPictureFailed()
    }

    Layer {
        id: layerB

        anchors.fill: parent
        running: root.bridge.running
        onFailed: root.bridge.reportPictureFailed()
    }

    Loader {
        id: videoLoader

        anchors.fill: parent
        z: 2
        source: "VideoLayer.qml"
        onStatusChanged: {
            if (videoLoader.status === Loader.Error)
                root.bridge.reportVideoUnavailable();
        }
        onLoaded: {
            root.video.running = Qt.binding(() => root.bridge.running);
            root.video.pan = Qt.binding(() => root.bridge.pan);
        }
    }

    Connections {
        function onFailed() {
            root.bridge.reportPictureFailed();
        }

        function onFrameShown() {
            root.bridge.reportVideoFrame();
        }

        target: root.video
        ignoreUnknownSignals: true
    }

    // Above the picture layers (z 0..1) and the video (z 2). Each block sits at its place between
    // the insets; the inner item drifts.
    Item {
        id: creditsSpot

        objectName: "creditsSpot"
        z: 3
        x: root.bridge.insetX + (root.width - 2 * root.bridge.insetX - width) * root.bridge.creditsAlignX
        y: root.bridge.insetY + (root.height - 2 * root.bridge.insetY - height) * root.bridge.creditsAlignY
        width: credits.width
        height: credits.height
        opacity: root.bridge.overlayShown ? 1 : 0

        Behavior on opacity {
            NumberAnimation {
                duration: root.bridge.overlayFade
            }
        }

        Item {
            id: creditsDrift

            width: credits.width
            height: credits.height

            InfoBlock {
                id: credits

                unit: root.bridge.unit
                title: root.bridge.title
                region: root.bridge.region
                attribution: root.bridge.attribution
                textColor: root.bridge.textColor
                scrimColor: root.bridge.creditsScrim
                alignX: root.bridge.creditsAlignX
                textAlign: root.bridge.creditsTextAlign
            }
        }
    }

    Item {
        id: clockSpot

        objectName: "clockSpot"
        z: 3
        x: root.bridge.insetX + (root.width - 2 * root.bridge.insetX - width) * root.bridge.clockAlignX
        y: root.bridge.insetY + (root.height - 2 * root.bridge.insetY - height) * root.bridge.clockAlignY
        width: clock.width
        height: clock.height
        opacity: root.bridge.overlayShown ? 1 : 0

        Behavior on opacity {
            NumberAnimation {
                duration: root.bridge.overlayFade
            }
        }

        Item {
            id: clockDrift

            width: clock.width
            height: clock.height

            ClockBlock {
                id: clock

                objectName: "clockBlock"
                unit: root.bridge.unit
                clock: root.bridge.showClock ? root.bridge.clock : ""
                date: root.bridge.showDate ? root.bridge.date : ""
                song: root.bridge.song
                songElapsed: root.bridge.songElapsed
                songLength: root.bridge.songLength
                songProgress: root.bridge.songProgress
                textColor: root.bridge.textColor
                scrimColor: root.bridge.clockScrim
                alignX: root.bridge.clockAlignX
                textAlign: root.bridge.clockTextAlign
            }
        }
    }

    ParallelAnimation {
        id: driftMove

        paused: driftMove.running && !root.bridge.running

        XAnimator {
            id: clockDriftX

            target: clockDrift
        }

        YAnimator {
            id: clockDriftY

            target: clockDrift
        }

        XAnimator {
            id: creditsDriftX

            target: creditsDrift
        }

        YAnimator {
            id: creditsDriftY

            target: creditsDrift
        }
    }

    Connections {
        function onDriftChanged() {
            root.drift();
        }

        target: root.bridge
    }

    Connections {
        function onSlideChanged() {
            root.showSlide();
        }

        function onMoveChanged() {
            const front = root.frontIsA ? layerA : layerB;
            front.retarget(root.bridge.from, root.bridge.to, root.bridge.moveDuration,
                           root.bridge.pictureSize);
        }

        target: root.bridge
    }

    Component.onCompleted: {
        root.drift();
        if (root.bridge.slide > 0)
            root.showSlide();
    }
}
