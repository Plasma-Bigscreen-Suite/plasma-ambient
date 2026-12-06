// What the picture shows and who made it, over a scrim, in the colour and alignment the bridge
// gives.
import QtQuick

Item {
    id: block

    property real unit: 1
    property string title
    property string region
    property string attribution
    property color textColor: "white"
    property color scrimColor: "#59000000"
    // 0, 0.5 or 1: lines line up on the left, the middle or the right.
    property real alignX: 1
    property int textAlign: Text.AlignRight

    width: column.width
    height: column.height
    visible: block.attribution !== "" || block.title !== ""

    Rectangle {
        anchors.fill: column
        anchors.margins: -24 * block.unit
        radius: 24 * block.unit
        color: block.scrimColor
    }

    Column {
        id: column

        spacing: 4 * block.unit

        Text {
            x: (column.width - width) * block.alignX
            visible: text !== ""
            text: block.title
            color: block.textColor
            font.pixelSize: 30 * block.unit
            font.weight: Font.DemiBold
            width: Math.min(implicitWidth, 900 * block.unit)
            horizontalAlignment: block.textAlign
            elide: Text.ElideRight
        }

        Text {
            x: (column.width - width) * block.alignX
            visible: text !== ""
            text: block.region
            color: block.textColor
            opacity: 0.9
            font.pixelSize: 24 * block.unit
            horizontalAlignment: block.textAlign
        }

        Text {
            x: (column.width - width) * block.alignX
            visible: text !== ""
            text: block.attribution
            color: block.textColor
            opacity: 0.8
            font.pixelSize: 18 * block.unit
            width: Math.min(implicitWidth, 900 * block.unit)
            horizontalAlignment: block.textAlign
            elide: Text.ElideMiddle
        }
    }
}
