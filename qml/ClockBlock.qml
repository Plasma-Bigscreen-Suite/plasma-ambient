// Bottom right: the clock and the date over a soft shadow.
import QtQuick

Item {
    id: block

    property real unit: 1
    property string clock
    property string date
    property string song
    property string songElapsed
    property string songLength
    property real songProgress: 0
    property real driftX: 0
    property real driftY: 0

    width: column.width
    height: column.height
    visible: block.clock !== "" || block.date !== "" || block.song !== ""

    transform: Translate {
        x: block.driftX
        y: block.driftY

        Behavior on x {
            NumberAnimation {
                duration: 2000
            }
        }

        Behavior on y {
            NumberAnimation {
                duration: 2000
            }
        }
    }

    Rectangle {
        anchors.fill: column
        anchors.margins: -24 * block.unit
        radius: 24 * block.unit
        color: "#59000000"
    }

    Column {
        id: column

        spacing: 2 * block.unit

        Text {
            anchors.right: parent.right
            visible: text !== ""
            text: block.clock
            color: "white"
            font.pixelSize: 96 * block.unit
            font.weight: Font.Light
        }

        Text {
            anchors.right: parent.right
            visible: text !== ""
            text: block.date
            color: "#e6ffffff"
            font.pixelSize: 30 * block.unit
        }

        Item {
            anchors.right: parent.right
            visible: block.song !== ""
            width: Math.max(songText.width, 480 * block.unit)
            height: songText.height + 16 * block.unit + times.height

            Text {
                id: songText

                anchors.right: parent.right
                text: block.song
                color: "white"
                font.pixelSize: 26 * block.unit
                width: Math.min(implicitWidth, 900 * block.unit)
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
            }

            Rectangle {
                id: track

                anchors.top: songText.bottom
                anchors.topMargin: 8 * block.unit
                anchors.left: parent.left
                anchors.right: parent.right
                height: 4 * block.unit
                radius: height / 2
                color: "#4dffffff"
                visible: block.songLength !== ""

                Rectangle {
                    width: parent.width * block.songProgress
                    height: parent.height
                    radius: parent.radius
                    color: "white"
                }
            }

            Text {
                id: times

                anchors.top: track.bottom
                anchors.topMargin: 4 * block.unit
                anchors.right: parent.right
                text: block.songLength !== "" ? block.songElapsed + " / " + block.songLength
                                              : block.songElapsed
                color: "#b3ffffff"
                font.pixelSize: 18 * block.unit
            }
        }
    }
}
