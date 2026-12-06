// The clock, the date and the playing song over a scrim, in the colour and alignment the bridge
// gives.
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
    property color textColor: "white"
    property color scrimColor: "#59000000"
    // 0, 0.5 or 1: lines line up on the left, the middle or the right.
    property real alignX: 1
    property int textAlign: Text.AlignRight

    width: column.width
    height: column.height
    visible: block.clock !== "" || block.date !== "" || block.song !== ""

    Rectangle {
        anchors.fill: column
        anchors.margins: -24 * block.unit
        radius: 24 * block.unit
        color: block.scrimColor
    }

    Column {
        id: column

        spacing: 2 * block.unit

        Text {
            x: (column.width - width) * block.alignX
            visible: text !== ""
            text: block.clock
            color: block.textColor
            font.pixelSize: 96 * block.unit
            font.weight: Font.Light
        }

        Text {
            x: (column.width - width) * block.alignX
            visible: text !== ""
            text: block.date
            color: block.textColor
            opacity: 0.9
            font.pixelSize: 30 * block.unit
        }

        Item {
            x: (column.width - width) * block.alignX
            visible: block.song !== ""
            width: Math.max(songText.width, 480 * block.unit)
            height: songText.height + (times.visible ? 16 * block.unit + times.height : 0)

            Text {
                id: songText

                x: (parent.width - width) * block.alignX
                text: block.song
                color: block.textColor
                font.pixelSize: 26 * block.unit
                width: Math.min(implicitWidth, 900 * block.unit)
                horizontalAlignment: block.textAlign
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
                color: block.textColor
                opacity: 0.3
                visible: block.songLength !== ""
            }

            Rectangle {
                anchors.top: track.top
                anchors.left: track.left
                width: track.width * block.songProgress
                height: track.height
                radius: track.radius
                color: block.textColor
                visible: track.visible
            }

            Text {
                id: times

                objectName: "songTimes"
                anchors.top: track.bottom
                anchors.topMargin: 4 * block.unit
                x: (parent.width - width) * block.alignX
                // Never wider than the song line's block, whatever the text; shown only when the
                // length is known.
                width: Math.min(implicitWidth, parent.width)
                visible: block.songLength !== ""
                text: block.songElapsed + " / " + block.songLength
                elide: Text.ElideMiddle
                color: block.textColor
                opacity: 0.8
                font.pixelSize: 18 * block.unit
            }
        }
    }
}
