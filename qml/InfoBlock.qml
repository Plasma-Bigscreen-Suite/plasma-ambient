// Top right: what the picture shows and who made it, over a soft shadow.
import QtQuick

Item {
    id: block

    property real unit: 1
    property string title
    property string region
    property string attribution
    property real driftX: 0
    property real driftY: 0

    width: column.width
    height: column.height
    visible: block.attribution !== "" || block.title !== ""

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

        spacing: 4 * block.unit

        Text {
            anchors.right: parent.right
            visible: text !== ""
            text: block.title
            color: "white"
            font.pixelSize: 30 * block.unit
            font.weight: Font.DemiBold
            width: Math.min(implicitWidth, 900 * block.unit)
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideRight
        }

        Text {
            anchors.right: parent.right
            visible: text !== ""
            text: block.region
            color: "#e6ffffff"
            font.pixelSize: 24 * block.unit
            horizontalAlignment: Text.AlignRight
        }

        Text {
            anchors.right: parent.right
            visible: text !== ""
            text: block.attribution
            color: "#b3ffffff"
            font.pixelSize: 18 * block.unit
            width: Math.min(implicitWidth, 900 * block.unit)
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideMiddle
        }
    }
}
