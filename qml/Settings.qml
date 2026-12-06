// The settings window, for a remote with Up, Down, Left, Right, OK and Back: a status card on
// top, the sections on the left, the open section's rows (or a row's page, or a text entry) on
// the right, and a hint bar saying what the keys do. Every value, text and decision comes from
// the SettingsController (C++); this file only lays it out. The sizes are those of the suite's
// settings pattern at the 1080p reference.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var settings
    readonly property real unit: height / 1080
    // The overscan setting, and never less than the reference's own margin.
    readonly property real marginX: width * root.settings.safeArea + 60 * root.unit
    readonly property real marginY: height * root.settings.safeArea + 30 * root.unit
    readonly property int moveDuration: root.settings.moveDuration

    readonly property color textColor: "#ffffff"
    readonly property color secondaryColor: "#aab4c3"
    readonly property color valueColor: "#c8d2e0"
    readonly property color cardColor: "#222b38"
    readonly property color focusColor: "#3a4a63"
    readonly property color accentColor: "#5ea2ff"

    function isBack(key) {
        return key === Qt.Key_Escape || key === Qt.Key_Back || key === Qt.Key_Backspace;
    }

    function isEnter(key) {
        return key === Qt.Key_Return || key === Qt.Key_Enter || key === Qt.Key_Select;
    }

    // Keys go where the controller says.
    function placeFocus() {
        if (root.settings.area === "sections")
            sections.forceActiveFocus();
        else if (root.settings.area === "rows")
            rows.forceActiveFocus();
        else if (root.settings.area === "page")
            picker.forceActiveFocus();
        else
            entry.forceActiveFocus();
    }

    focus: true
    Component.onCompleted: root.placeFocus()

    Connections {
        target: root.settings

        function onAreaChanged() {
            root.placeFocus();
        }

        function onSectionChanged() {
            sections.currentIndex = root.settings.section;
            rows.currentIndex = 0;
        }

        function onPickerChanged() {
            if (root.settings.picker !== "" && !root.settings.pickerMulti)
                picker.currentIndex = root.settings.pickerIndex;
        }
    }

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop {
                position: 0
                color: "#10141b"
            }
            GradientStop {
                position: 1
                color: "#1a2230"
            }
        }
    }

    Text {
        id: heading

        objectName: "settingsTitle"
        x: root.marginX
        y: root.marginY
        height: 64 * root.unit
        verticalAlignment: Text.AlignVCenter
        text: root.settings.title
        color: root.textColor
        font.pixelSize: 44 * root.unit
        font.bold: true
    }

    Rectangle {
        id: status

        objectName: "settingsStatus"
        x: root.marginX
        y: heading.y + heading.height + 16 * root.unit
        width: root.width - 2 * root.marginX
        height: 120 * root.unit
        radius: 20 * root.unit
        color: root.cardColor

        Row {
            anchors.fill: parent

            Repeater {
                model: root.settings.status.length

                delegate: Column {
                    id: cell

                    required property int index
                    readonly property var modelData: root.settings.status[cell.index]

                    width: status.width / root.settings.status.length
                    padding: 24 * root.unit
                    spacing: 6 * root.unit

                    Text {
                        width: cell.width - 2 * cell.padding
                        text: cell.modelData.label
                        color: root.secondaryColor
                        font.pixelSize: 22 * root.unit
                        elide: Text.ElideRight
                    }

                    Text {
                        width: cell.width - 2 * cell.padding
                        text: cell.modelData.value
                        color: root.textColor
                        font.pixelSize: 28 * root.unit
                        font.bold: true
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }

    ListView {
        id: sections

        objectName: "settingsSections"
        x: root.marginX
        y: status.y + status.height + 24 * root.unit
        width: 440 * root.unit
        height: message.y - y - 12 * root.unit
        spacing: 8 * root.unit
        model: root.settings.sections.length
        currentIndex: root.settings.section
        keyNavigationEnabled: true
        highlightMoveDuration: root.moveDuration
        onCurrentIndexChanged: root.settings.selectSection(sections.currentIndex)

        delegate: Rectangle {
            id: sectionItem

            required property int index
            readonly property var modelData: root.settings.sections[sectionItem.index]
            readonly property bool focused: ListView.isCurrentItem && sections.activeFocus
            readonly property bool open: sectionItem.index === root.settings.section

            width: ListView.view.width
            height: 88 * root.unit
            radius: 16 * root.unit
            color: sectionItem.focused ? root.focusColor : sectionItem.open ? "#263247" : "transparent"
            border.width: sectionItem.focused ? 4 * root.unit : 0
            border.color: "white"
            scale: sectionItem.focused ? 1.03 : 1

            Behavior on scale {
                NumberAnimation {
                    duration: root.moveDuration
                }
            }

            Rectangle {
                visible: sectionItem.open && !sectionItem.focused
                width: 6 * root.unit
                height: parent.height - 24 * root.unit
                anchors.verticalCenter: parent.verticalCenter
                radius: 3 * root.unit
                color: root.accentColor
            }

            Image {
                id: icon

                x: 24 * root.unit
                anchors.verticalCenter: parent.verticalCenter
                width: 48 * root.unit
                height: 48 * root.unit
                sourceSize.width: width
                sourceSize.height: height
                source: sectionItem.modelData.iconSource
            }

            Text {
                anchors.left: icon.right
                anchors.leftMargin: 20 * root.unit
                anchors.verticalCenter: parent.verticalCenter
                text: sectionItem.modelData.label
                color: root.textColor
                font.pixelSize: 30 * root.unit
            }
        }

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Right || root.isEnter(event.key)) {
                root.settings.enterRows();
                event.accepted = true;
            } else if (root.isBack(event.key)) {
                root.settings.back();
                event.accepted = true;
            }
        }
    }

    ListView {
        id: rows

        objectName: "settingsRows"
        x: sections.x + sections.width + 32 * root.unit
        y: sections.y
        width: root.width - root.marginX - x
        height: sections.height
        visible: root.settings.area === "sections" || root.settings.area === "rows"
        spacing: 8 * root.unit
        // A count, not the list: a changed value must not reset the list and lose the cursor.
        model: root.settings.rows.length
        currentIndex: 0
        keyNavigationEnabled: true
        highlightMoveDuration: root.moveDuration
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: 100 * root.unit
        preferredHighlightEnd: height - 100 * root.unit
        topMargin: 6 * root.unit
        bottomMargin: 6 * root.unit
        clip: true
        onCurrentIndexChanged: root.settings.setRow(rows.currentIndex)

        delegate: Rectangle {
            id: row

            required property int index
            readonly property var modelData: root.settings.rows[row.index]
            readonly property bool focused: ListView.isCurrentItem && rows.activeFocus

            x: ListView.view.width * 0.02
            width: ListView.view.width * 0.96
            height: 88 * root.unit
            radius: 16 * root.unit
            color: row.focused ? root.focusColor : root.cardColor
            border.width: row.focused ? 4 * root.unit : 0
            border.color: "white"
            scale: row.focused ? 1.03 : 1

            Behavior on scale {
                NumberAnimation {
                    duration: root.moveDuration
                }
            }

            Column {
                anchors.left: parent.left
                anchors.leftMargin: 28 * root.unit
                anchors.right: value.left
                anchors.rightMargin: 24 * root.unit
                anchors.verticalCenter: parent.verticalCenter

                Text {
                    width: parent.width
                    text: row.modelData.label
                    color: root.textColor
                    font.pixelSize: 30 * root.unit
                    elide: Text.ElideRight
                }

                Text {
                    width: parent.width
                    visible: row.focused
                    text: row.modelData.help
                    color: root.secondaryColor
                    font.pixelSize: 22 * root.unit
                    elide: Text.ElideRight
                }
            }

            Row {
                id: value

                anchors.right: parent.right
                anchors.rightMargin: 28 * root.unit
                anchors.verticalCenter: parent.verticalCenter
                spacing: 16 * root.unit

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData.adjustable && row.focused && row.modelData.kind !== "toggle"
                        ? "‹  " + row.modelData.value + "  ›" : row.modelData.value
                    color: root.valueColor
                    font.pixelSize: 28 * root.unit
                }

                Rectangle {
                    visible: row.modelData.kind === "toggle"
                    anchors.verticalCenter: parent.verticalCenter
                    width: 72 * root.unit
                    height: 40 * root.unit
                    radius: height / 2
                    color: row.modelData.value === "On" ? root.accentColor : "#4a5566"

                    Rectangle {
                        width: 32 * root.unit
                        height: 32 * root.unit
                        radius: width / 2
                        anchors.verticalCenter: parent.verticalCenter
                        x: row.modelData.value === "On" ? parent.width - width - 4 * root.unit
                                                         : 4 * root.unit
                        color: "white"

                        Behavior on x {
                            NumberAnimation {
                                duration: root.moveDuration
                            }
                        }
                    }
                }

                Text {
                    visible: !row.modelData.adjustable
                    anchors.verticalCenter: parent.verticalCenter
                    text: "›"
                    color: root.valueColor
                    font.pixelSize: 36 * root.unit
                }
            }
        }

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                root.settings.step(rows.currentIndex, event.key === Qt.Key_Left ? -1 : 1,
                    event.isAutoRepeat);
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

    Text {
        id: pageHelp

        x: rows.x
        y: rows.y
        width: rows.width
        visible: root.settings.area === "page" || root.settings.area === "edit"
        text: root.settings.pageHelp
        color: root.secondaryColor
        font.pixelSize: 26 * root.unit
        wrapMode: Text.WordWrap
        maximumLineCount: 2
    }

    ListView {
        id: picker

        objectName: "settingsPicker"
        x: rows.x
        y: pageHelp.y + pageHelp.height + 24 * root.unit
        width: rows.width
        height: rows.y + rows.height - y
        visible: root.settings.area === "page"
        spacing: 8 * root.unit
        model: root.settings.pickerItems.length
        keyNavigationEnabled: true
        highlightMoveDuration: root.moveDuration
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: 100 * root.unit
        preferredHighlightEnd: height - 100 * root.unit
        topMargin: 6 * root.unit
        bottomMargin: 6 * root.unit
        clip: true

        delegate: Rectangle {
            id: item

            required property int index
            readonly property var modelData: root.settings.pickerItems[item.index]
            readonly property bool focused: ListView.isCurrentItem && picker.activeFocus

            x: ListView.view.width * 0.02
            width: ListView.view.width * 0.96
            height: 88 * root.unit
            radius: 16 * root.unit
            color: item.focused ? root.focusColor : root.cardColor
            border.width: item.focused ? 4 * root.unit : 0
            border.color: "white"
            scale: item.focused ? 1.03 : 1

            Behavior on scale {
                NumberAnimation {
                    duration: root.moveDuration
                }
            }

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 28 * root.unit
                anchors.right: parent.right
                anchors.rightMargin: 28 * root.unit
                anchors.verticalCenter: parent.verticalCenter
                text: (root.settings.pickerMulti ? (item.modelData.selected ? "☑   " : "☐   ")
                                                 : (item.modelData.selected ? "●   " : "○   "))
                    + item.modelData.name
                color: root.textColor
                font.pixelSize: 30 * root.unit
                elide: Text.ElideRight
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
        x: rows.x
        y: pageHelp.y + pageHelp.height + 32 * root.unit
        width: rows.width
        height: 88 * root.unit
        visible: root.settings.area === "edit"
        echoMode: root.settings.editSecret ? TextInput.Password : TextInput.Normal
        inputMethodHints: root.settings.editHints
        font.pixelSize: 32 * root.unit
        color: "#10141b"
        placeholderText: root.settings.editPlaceholder
        background: Rectangle {
            radius: 16 * root.unit
            color: "#f2f5f9"
            border.width: 4 * root.unit
            border.color: root.accentColor
        }
        leftPadding: 28 * root.unit
        rightPadding: 28 * root.unit
        onVisibleChanged: entry.text = entry.visible ? root.settings.editText : ""
        onAccepted: root.settings.submitText(entry.text)
        Keys.onPressed: event => {
            if (root.isBack(event.key) && event.key !== Qt.Key_Backspace) {
                root.settings.back();
                event.accepted = true;
            }
        }
    }

    Text {
        id: message

        objectName: "settingsMessage"
        x: root.marginX
        width: root.width - 2 * root.marginX
        y: hintBar.y - height - 12 * root.unit
        horizontalAlignment: Text.AlignHCenter
        text: root.settings.busy ? "…" : root.settings.message
        color: "#e6ebf2"
        font.pixelSize: 28 * root.unit
        elide: Text.ElideRight
    }

    Rectangle {
        id: hintBar

        objectName: "settingsHint"
        x: root.marginX
        width: root.width - 2 * root.marginX
        height: 64 * root.unit
        y: root.height - root.marginY - height
        radius: 16 * root.unit
        color: "#e60b0e13"

        Row {
            anchors.centerIn: parent
            spacing: 32 * root.unit

            Repeater {
                model: root.settings.hints.length

                delegate: Row {
                    id: hintItem

                    required property int index
                    readonly property var modelData: root.settings.hints[hintItem.index]

                    spacing: 12 * root.unit

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: keyText.implicitWidth + 24 * root.unit
                        height: 40 * root.unit
                        radius: 8 * root.unit
                        color: "transparent"
                        border.width: 2 * root.unit
                        border.color: "#e6ebf2"

                        Text {
                            id: keyText

                            anchors.centerIn: parent
                            text: hintItem.modelData.key
                            color: "#e6ebf2"
                            font.pixelSize: 22 * root.unit
                            font.bold: true
                        }
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: hintItem.modelData.action
                        color: "#e6ebf2"
                        font.pixelSize: 24 * root.unit
                    }
                }
            }
        }
    }
}
