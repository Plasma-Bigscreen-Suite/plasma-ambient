// The whole screen: two picture layers that cross-fade, or the gradient when there is no
// picture, with the credits top right and the clock bottom right.
import QtQuick

Item {
    id: root

    // The ViewBridge (C++): every value shown here comes from it.
    required property var bridge
    property bool frontIsA: true

    function showSlide() {
        const incoming = root.frontIsA ? layerB : layerA;
        const outgoing = root.frontIsA ? layerA : layerB;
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

    InfoBlock {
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
