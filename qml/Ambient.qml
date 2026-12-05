// The whole screen: two picture layers that cross-fade, a video layer when Qt Multimedia is
// there, or the gradient when there is nothing to show, with the credits top right and the clock
// bottom right.
import QtQuick

Item {
    id: root

    // The ViewBridge (C++): every value shown here comes from it.
    required property var bridge
    property bool frontIsA: true
    // The video layer, untyped: naming its type would make this file need Qt Multimedia too.
    property var video: videoLoader.item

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
                      root.bridge.duration, root.bridge.fade);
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
        onLoaded: root.video.running = Qt.binding(() => root.bridge.running)
    }

    Connections {
        function onFailed() {
            root.bridge.reportPictureFailed();
        }

        target: root.video
        ignoreUnknownSignals: true
    }

    // Above the picture layers (z 0..1) and the video (z 2).
    InfoBlock {
        z: 3
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: root.bridge.marginY
        anchors.rightMargin: root.bridge.marginX
        unit: root.bridge.unit
        title: root.bridge.title
        region: root.bridge.region
        attribution: root.bridge.attribution
        driftX: root.bridge.driftX
        driftY: root.bridge.driftY
    }

    ClockBlock {
        z: 3
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.bottomMargin: root.bridge.marginY
        anchors.rightMargin: root.bridge.marginX
        unit: root.bridge.unit
        clock: root.bridge.showClock ? root.bridge.clock : ""
        date: root.bridge.showDate ? root.bridge.date : ""
        song: root.bridge.song
        songElapsed: root.bridge.songElapsed
        songLength: root.bridge.songLength
        songProgress: root.bridge.songProgress
        driftX: -root.bridge.driftX
        driftY: -root.bridge.driftY
    }

    Connections {
        function onSlideChanged() {
            root.showSlide();
        }

        target: root.bridge
    }

    Component.onCompleted: {
        if (root.bridge.slide > 0)
            root.showSlide();
    }
}
