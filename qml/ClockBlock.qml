// Bottom right: the clock and the date over a soft shadow.
import QtQuick

Item {
    id: block

    property real unit: 1
    property string clock
    property string date
    property real driftX: 0
    property real driftY: 0

    width: column.width
    height: column.height
    visible: block.clock !== "" || block.date !== ""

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
    }
}
