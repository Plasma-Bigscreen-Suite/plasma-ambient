// The settings window, for the remote: Up and Down move, Left and Right change a value, Enter
// opens a picker or a text entry, Back goes one step back and closes at the top. Every value and
// every decision comes from the SettingsController (C++).
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

Item {
    id: root

    required property var settings
    readonly property real unit: height / 1080

    function isBack(key) {
        return key === Qt.Key_Escape || key === Qt.Key_Back || key === Qt.Key_Backspace;
    }

    function isEnter(key) {
        return key === Qt.Key_Return || key === Qt.Key_Enter || key === Qt.Key_Select;
    }

    focus: true

    Text {
        id: heading

        x: 120 * root.unit
        y: 60 * root.unit
        text: root.settings.picker === "albums" ? "Albums"
            : root.settings.picker === "people" ? "People" : "Ambient settings"
        color: "white"
        font.pixelSize: 48 * root.unit
    }

    ListView {
        id: rows

        objectName: "settingsRows"
        anchors.fill: parent
        anchors.topMargin: 150 * root.unit
        anchors.bottomMargin: 120 * root.unit
        anchors.leftMargin: 120 * root.unit
        anchors.rightMargin: 120 * root.unit
        visible: root.settings.picker === ""
        focus: visible && root.settings.editing === ""
        // A count, not the list: a changed value must not reset the list and lose the cursor.
        model: root.settings.rows.length
        currentIndex: 0
        keyNavigationEnabled: true
        highlightMoveDuration: 120
        clip: true

        delegate: Rectangle {
            id: row

            required property int index
            readonly property var modelData: root.settings.rows[row.index]

            width: ListView.view.width
            height: 64 * root.unit
            radius: 12 * root.unit
            color: ListView.isCurrentItem ? "#335c9cff" : "transparent"

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 24 * root.unit
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.label
                color: "white"
                font.pixelSize: 30 * root.unit
            }

            Text {
                anchors.right: parent.right
                anchors.rightMargin: 24 * root.unit
                anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.kind === "toggle" || row.modelData.kind === "choice"
                    || row.modelData.kind === "number" ? "‹  " + row.modelData.value + "  ›"
                                                         : row.modelData.value
                color: "#ccffffff"
                font.pixelSize: 30 * root.unit
            }
        }

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                root.settings.step(rows.currentIndex, event.key === Qt.Key_Left ? -1 : 1);
                event.accepted = true;
            } else if (root.isEnter(event.key)) {
                root.settings.activate(rows.currentIndex);
                event.accepted = true;
            } else if (root.isBack(event.key)) {
                root.settings.back();
                event.accepted = true;
            }
        }
    }

    ListView {
        id: picker

        objectName: "settingsPicker"
        anchors.fill: rows
        visible: root.settings.picker !== ""
        focus: visible
        model: root.settings.pickerItems.length
        keyNavigationEnabled: true
        clip: true

        delegate: Rectangle {
            id: item

            required property int index
            readonly property var modelData: root.settings.pickerItems[item.index]

            width: ListView.view.width
            height: 64 * root.unit
            radius: 12 * root.unit
            color: ListView.isCurrentItem ? "#335c9cff" : "transparent"

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 24 * root.unit
                anchors.verticalCenter: parent.verticalCenter
                text: (item.modelData.selected ? "☑  " : "☐  ") + item.modelData.name
                color: "white"
                font.pixelSize: 30 * root.unit
            }
        }

        Keys.onPressed: event => {
            if (root.isEnter(event.key)) {
                root.settings.togglePicked(picker.currentIndex);
                event.accepted = true;
            } else if (root.isBack(event.key)) {
                root.settings.back();
                event.accepted = true;
            }
        }
    }

    TextField {
        id: entry

        objectName: "settingsEntry"
        anchors.centerIn: parent
        width: parent.width * 0.6
        visible: root.settings.editing !== ""
        focus: visible
        echoMode: root.settings.editing === "immich_key" ? TextInput.Password : TextInput.Normal
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        font.pixelSize: 32 * root.unit
        placeholderText: root.settings.editing === "immich_key" ? "API key"
                                                                 : "https://immich.example:2283"
        onVisibleChanged: {
            if (visible) {
                entry.text = root.settings.editText;
                entry.forceActiveFocus();
            } else {
                entry.text = "";
            }
        }
        onAccepted: root.settings.submitText(entry.text)
        Keys.onPressed: event => {
            if (root.isBack(event.key) && event.key !== Qt.Key_Backspace) {
                root.settings.back();
                event.accepted = true;
            }
        }
    }

    Text {
        objectName: "settingsMessage"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 60 * root.unit
        horizontalAlignment: Text.AlignHCenter
        text: root.settings.busy ? "…" : root.settings.message
        color: "#e6ffffff"
        font.pixelSize: 28 * root.unit
        elide: Text.ElideRight
    }
}
