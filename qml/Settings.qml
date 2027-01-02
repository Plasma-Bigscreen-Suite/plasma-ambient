// The settings window, for the remote: a status card on top, the sections on the left, the
// selected section's rows (or a sub-page) on the right and a hint bar at the bottom. Every key goes
// to the SettingsController (C++), which decides what it does; this file only shows its state. It
// follows the suite's settings pattern, shared with Glance and Assist.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic as Controls

Item {
    id: root

    required property var settings

    // Sizes are given at 1080p.
    readonly property real unit: height / 1080
    readonly property real marginX: width * root.settings.overscan + 48 * root.unit
    readonly property real marginY: height * root.settings.overscan + 28 * root.unit
    readonly property color cardColor: "#1d2433"
    readonly property color raisedColor: "#2a3346"
    readonly property color textColor: "#ffffff"
    readonly property color secondaryColor: "#c9d0dc"
    readonly property color dangerColor: "#ff8a80"
    // What a delegate shows while the list it belongs to is being replaced.
    readonly property var none: ({"label": "", "value": "", "hint": "", "kind": "", "title": "", "icon": "",
                                  "enabled": true, "selected": false, "destructive": false})
    // Room around a list for its focused item, which grows by 1.5 % on each side.
    readonly property real focusRoomX: 24 * root.unit
    readonly property real focusRoomY: 10 * root.unit
    readonly property bool subPage: root.settings.page === "choices" || root.settings.page === "list"
                                    || root.settings.page === "picker" || root.settings.page === "confirm"
                                    || root.settings.page === "scene"
    // While the on-screen keyboard is up, the window keeps to the part above it: the text entry,
    // the message line and the hint bar, without the header, status card and sections.
    readonly property bool keyboardUp: root.settings.keyboardRect.height > 0
    readonly property real bottomEdge: root.keyboardUp
                                       ? Math.min(root.height - root.marginY, root.settings.keyboardRect.y - 16 * root.unit)
                                       : root.height - root.marginY

    focus: true
    Keys.onPressed: event => {
        event.accepted = root.settings.key(event.key, event.isAutoRepeat);
    }

    Connections {
        target: root.settings
        // The text field has the keys while it has the focus; otherwise the window has them.
        function onFocusChanged() {
            if (root.settings.page !== "entry" || root.settings.entryButton >= 0)
                root.forceActiveFocus();
            else if (entry.visible)
                entry.forceActiveFocus();
        }
        function onFieldReset() {
            entry.text = root.settings.editText;
        }
    }

    // A dimmed backdrop.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#141a26" }
            GradientStop { position: 1.0; color: "#07090d" }
        }
    }

    // The focus: a bright outline, the system's highlight colour (darkened, so white text keeps its
    // contrast) and a slightly larger size.
    component Focusable: Rectangle {
        id: focusable

        property bool focused: false
        property bool selected: false

        radius: 20 * root.unit
        color: focusable.focused ? Qt.darker(root.settings.accent, 1.6) : focusable.selected ? root.raisedColor
                                                                                               : root.cardColor
        border.width: focusable.focused ? 4 * root.unit : 0
        border.color: "#ffffff"
        scale: focusable.focused ? 1.03 : 1.0
        // Above its neighbours, so nothing covers the outline.
        z: focusable.focused ? 1 : 0

        Behavior on scale {
            NumberAnimation { duration: root.settings.motionMs; easing.type: Easing.OutCubic }
        }
        Behavior on color {
            ColorAnimation { duration: root.settings.motionMs }
        }
    }

    Row {
        id: header

        x: root.marginX
        y: root.marginY
        visible: !root.keyboardUp
        spacing: 20 * root.unit

        Image {
            width: 56 * root.unit
            height: width
            sourceSize: Qt.size(width, height)
            source: "image://icon/preferences-desktop-screensaver"
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "Ambient Settings"
            color: root.textColor
            font.pixelSize: 44 * root.unit
            font.bold: true
        }
    }

    Rectangle {
        id: statusCard

        objectName: "settingsStatus"
        visible: !root.keyboardUp
        x: root.marginX
        y: header.y + header.height + 20 * root.unit
        width: root.width - 2 * root.marginX
        height: 112 * root.unit
        radius: 24 * root.unit
        color: root.cardColor

        Row {
            anchors.fill: parent
            anchors.leftMargin: 32 * root.unit
            anchors.rightMargin: 32 * root.unit

            Repeater {
                model: root.settings.status.length

                delegate: Column {
                    id: line

                    required property int index
                    readonly property var modelData: root.settings.status[line.index] ?? root.none

                    anchors.verticalCenter: parent.verticalCenter
                    width: (statusCard.width - 64 * root.unit) / 5
                    spacing: 4 * root.unit

                    Text {
                        width: parent.width - 16 * root.unit
                        text: line.modelData.label
                        color: root.secondaryColor
                        font.pixelSize: 22 * root.unit
                        wrapMode: Text.Wrap
                    }

                    Text {
                        width: parent.width - 16 * root.unit
                        text: line.modelData.value
                        textFormat: Text.PlainText
                        color: root.textColor
                        font.pixelSize: 28 * root.unit
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }

    Item {
        id: body

        x: root.marginX
        y: root.keyboardUp ? root.marginY : statusCard.y + statusCard.height + 28 * root.unit
        width: root.width - 2 * root.marginX
        height: hintBar.y - 72 * root.unit - y

        // The sections.
        Column {
            id: sectionColumn

            objectName: "settingsSections"
            visible: !root.keyboardUp
            y: root.focusRoomY
            width: 420 * root.unit
            // Five 88 px sections fit down to the largest edge margin: the gaps give way first.
            spacing: Math.max(4 * root.unit, Math.min(12 * root.unit,
                                                      (body.height - 2 * root.focusRoomY - root.settings.sections.length
                                                       * 88 * root.unit) / Math.max(1, root.settings.sections.length - 1)))

            Repeater {
                model: root.settings.sections.length

                delegate: Focusable {
                    id: sectionItem

                    required property int index
                    readonly property var modelData: root.settings.sections[sectionItem.index] ?? root.none

                    width: sectionColumn.width
                    height: 88 * root.unit
                    focused: root.settings.page === "sections" && root.settings.section === sectionItem.index
                    selected: root.settings.section === sectionItem.index

                    Image {
                        id: sectionIcon

                        x: 24 * root.unit
                        anchors.verticalCenter: parent.verticalCenter
                        width: 48 * root.unit
                        height: width
                        sourceSize: Qt.size(width, height)
                        source: "image://icon/" + sectionItem.modelData.icon
                    }

                    Text {
                        anchors.left: sectionIcon.right
                        anchors.leftMargin: 20 * root.unit
                        anchors.right: parent.right
                        anchors.rightMargin: 20 * root.unit
                        anchors.verticalCenter: parent.verticalCenter
                        text: sectionItem.modelData.title
                        color: root.textColor
                        font.pixelSize: 30 * root.unit
                        font.bold: sectionItem.selected
                        wrapMode: Text.Wrap
                    }
                }
            }
        }

        // The selected section's rows.
        ListView {
            id: rows

            objectName: "settingsRows"
            x: sectionColumn.width + 40 * root.unit - root.focusRoomX
            width: (root.settings.previewShown || root.settings.updateInfoShown ? body.width - 480 * root.unit
                                                                                : body.width) - x
            height: body.height
            visible: root.settings.page === "sections" || root.settings.page === "rows"
            opacity: root.settings.page === "rows" ? 1.0 : 0.75
            spacing: 14 * root.unit
            clip: true
            interactive: false
            // A count, not the list: a changed value must not reset the list.
            model: root.settings.rows.length
            currentIndex: root.settings.row
            highlight: Item {}
            highlightMoveDuration: root.settings.motionMs
            highlightMoveVelocity: -1
            // The range below holds the whole focused item at once, not a growing highlight.
            highlightResizeDuration: 0
            highlightResizeVelocity: -1
            highlightRangeMode: ListView.ApplyRange
            // The focused row, its outline and its larger size stay whole inside the list.
            topMargin: root.focusRoomY
            bottomMargin: root.focusRoomY
            preferredHighlightBegin: root.focusRoomY
            preferredHighlightEnd: height - root.focusRoomY
            // Another section with as many rows would keep the delegates and lay them out again
            // around the one in view, leaving the first row above the list: a new section gets
            // new delegates, as one with another number of rows does. Emptying the list resets
            // its current index, so that is bound again too.
            readonly property int shownSection: root.settings.section
            onShownSectionChanged: {
                rows.model = 0;
                rows.model = Qt.binding(() => root.settings.rows.length);
                rows.currentIndex = Qt.binding(() => root.settings.row);
            }

            delegate: Focusable {
                id: row

                required property int index
                readonly property var modelData: root.settings.rows[row.index] ?? root.none
                readonly property bool valueKind: row.modelData.kind === "choice" || row.modelData.kind === "stepper"
                readonly property bool pill: row.modelData.kind === "switch"
                                             && (row.modelData.value === "On" || row.modelData.value === "Off")

                // Room on both sides for the outline and the larger size; the list places its
                // delegates at x 0.
                transform: Translate { x: root.focusRoomX }
                width: rows.width - 2 * root.focusRoomX
                // A wide value (an address, a long choice) goes under the text in a narrow list.
                readonly property bool stacked: value.width > (row.width - 80 * root.unit) * 0.4
                // Grows when its explanation needs more lines.
                height: row.stacked ? rowText.height + value.height + 36 * root.unit
                                    : Math.max(104 * root.unit, rowText.height + 28 * root.unit)
                focused: root.settings.page === "rows" && root.settings.row === row.index
                opacity: row.modelData.enabled ? 1.0 : 0.6

                Column {
                    id: rowText

                    x: 28 * root.unit
                    y: row.stacked ? 14 * root.unit : (row.height - height) / 2
                    width: row.stacked ? row.width - 56 * root.unit : row.width - 80 * root.unit - value.width
                    spacing: 4 * root.unit

                    Text {
                        width: parent.width
                        text: row.modelData.label
                        color: root.textColor
                        font.pixelSize: 30 * root.unit
                        wrapMode: Text.Wrap
                    }

                    Text {
                        width: parent.width
                        text: row.modelData.hint
                        color: row.focused ? root.textColor : root.secondaryColor
                        font.pixelSize: 22 * root.unit
                        wrapMode: Text.Wrap
                    }
                }

                // A switch is drawn as one; other values as text, with arrows where Left and
                // Right change them.
                Rectangle {
                    id: value

                    x: row.width - 28 * root.unit - width
                    y: row.stacked ? rowText.y + rowText.height + 8 * root.unit : (row.height - height) / 2
                    width: row.pill ? 88 * root.unit : valueText.width
                    height: row.pill ? 48 * root.unit : valueText.height
                    radius: height / 2
                    color: !row.pill ? "transparent" : row.modelData.value === "On" ? "#4caf50" : "#5a6478"

                    Rectangle {
                        visible: row.pill
                        width: 40 * root.unit
                        height: width
                        radius: width / 2
                        anchors.verticalCenter: parent.verticalCenter
                        x: row.modelData.value === "On" ? parent.width - width - 4 * root.unit : 4 * root.unit
                        color: "#ffffff"

                        Behavior on x {
                            NumberAnimation { duration: root.settings.motionMs }
                        }
                    }

                    Text {
                        id: valueText

                        visible: !row.pill
                        width: Math.min(implicitWidth, row.width - 56 * root.unit)
                        horizontalAlignment: Text.AlignRight
                        wrapMode: Text.WrapAnywhere
                        text: row.valueKind ? "‹  " + row.modelData.value + "  ›" : row.modelData.value
                        textFormat: Text.PlainText
                        color: root.textColor
                        font.pixelSize: 30 * root.unit
                        font.bold: true
                    }
                }
            }
        }

        // The screen as Ambient would show it with these settings: a picture, the clock and date,
        // the playing song, inside the edge margin.
        Rectangle {
            id: preview

            objectName: "settingsPreview"
            anchors.right: parent.right
            y: root.focusRoomY
            width: 448 * root.unit
            height: width * 9 / 16
            visible: root.settings.previewShown
            radius: 12 * root.unit
            border.width: 3 * root.unit
            border.color: "#5a6478"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#3b6ea5" }
                GradientStop { position: 0.55; color: "#f0b46a" }
                GradientStop { position: 0.56; color: "#2f4a2c" }
                GradientStop { position: 1.0; color: "#16241a" }
            }

            readonly property real factor: width / 1920
            readonly property real insetX: width * root.settings.overscan + 64 * preview.factor
            readonly property real insetY: height * root.settings.overscan + 48 * preview.factor

            // The credits and the clock block at the places and in the colour burn-in protection
            // gives them now; the preview steps through the moves.
            Rectangle {
                id: previewCredits

                x: preview.insetX + (preview.width - 2 * preview.insetX - width) * root.settings.preview.creditsX
                y: preview.insetY + (preview.height - 2 * preview.insetY - height) * root.settings.preview.creditsY
                width: previewCreditsText.width + 32 * preview.factor
                height: previewCreditsText.height + 24 * preview.factor
                radius: 16 * preview.factor
                color: root.settings.preview.scrim

                Text {
                    id: previewCreditsText

                    anchors.centerIn: parent
                    text: "A lake in the mountains"
                    color: root.settings.preview.color
                    font.pixelSize: 40 * preview.factor
                }
            }

            Rectangle {
                id: previewClock

                objectName: "settingsPreviewClock"
                x: preview.insetX + (preview.width - 2 * preview.insetX - width) * root.settings.preview.clockX
                y: preview.insetY + (preview.height - 2 * preview.insetY - height) * root.settings.preview.clockY
                width: previewClockColumn.width + 32 * preview.factor
                height: previewClockColumn.height + 24 * preview.factor
                radius: 16 * preview.factor
                color: root.settings.preview.scrim
                visible: root.settings.preview.clock || root.settings.preview.music

                Column {
                    id: previewClockColumn

                    anchors.centerIn: parent

                    Text {
                        x: (previewClockColumn.width - width) * root.settings.preview.clockX
                        visible: root.settings.preview.clock
                        text: "21:30"
                        color: root.settings.preview.color
                        font.pixelSize: 120 * preview.factor
                        font.weight: Font.Light
                    }

                    Text {
                        x: (previewClockColumn.width - width) * root.settings.preview.clockX
                        visible: root.settings.preview.clock && root.settings.preview.date
                        text: "Sunday 6 December"
                        color: root.settings.preview.color
                        font.pixelSize: 44 * preview.factor
                    }

                    Text {
                        x: (previewClockColumn.width - width) * root.settings.preview.clockX
                        visible: root.settings.preview.music
                        text: "A song - An artist"
                        color: root.settings.preview.color
                        font.pixelSize: 36 * preview.factor
                    }
                }
            }

            Text {
                anchors.top: parent.bottom
                anchors.topMargin: 12 * root.unit
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Preview: " + root.settings.preview.style
                textFormat: Text.PlainText
                color: root.secondaryColor
                font.pixelSize: 22 * root.unit
            }
        }

        // The Advanced section's updates: what is installed, what waits and why, the last check.
        Rectangle {
            id: updateCard

            objectName: "settingsUpdateInfo"
            anchors.right: parent.right
            y: root.focusRoomY
            width: 448 * root.unit
            height: updateLines.height + 56 * root.unit
            visible: root.settings.updateInfoShown
            radius: 24 * root.unit
            color: root.cardColor

            FontMetrics {
                id: valueMetrics

                font.pixelSize: 28 * root.unit
            }

            Column {
                id: updateLines

                x: 28 * root.unit
                y: 28 * root.unit
                width: parent.width - 56 * root.unit
                spacing: 18 * root.unit

                Repeater {
                    model: root.settings.updateInfo.length

                    delegate: Column {
                        id: updateLine

                        required property int index
                        readonly property var modelData: root.settings.updateInfo[updateLine.index] ?? root.none

                        width: updateLines.width
                        spacing: 4 * root.unit

                        Text {
                            width: parent.width
                            text: updateLine.modelData.label
                            color: root.secondaryColor
                            font.pixelSize: 22 * root.unit
                            wrapMode: Text.Wrap
                        }

                        Text {
                            id: updateValue

                            width: parent.width
                            text: updateLine.modelData.value
                            textFormat: Text.PlainText
                            color: root.textColor
                            font.pixelSize: 28 * root.unit
                            wrapMode: Text.Wrap
                            // The last check can say at length why a release cannot be used: the card ends
                            // above the hint bar (72 below the rows). update-state.json has all of it.
                            maximumLineCount: Math.max(1, Math.floor((body.height + 60 * root.unit
                                                                      - updateCard.y - 56 * root.unit
                                                                      - updateLine.y - updateValue.y)
                                                                     / Math.ceil(valueMetrics.height)))
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }

        // Motion scenery: the scenes to browse (thumbnail, title, place, length and size, credit),
        // and the preview of one, playing muted in the window.
        Column {
            id: sceneryView

            objectName: "settingsScenery"
            x: sectionColumn.width + 40 * root.unit
            width: body.width - x
            height: body.height
            visible: root.settings.page === "scenes" || root.settings.page === "watch"
            spacing: 12 * root.unit

            Text {
                id: sceneryTitle

                width: parent.width
                text: root.settings.pageTitle
                textFormat: Text.PlainText
                color: root.textColor
                font.pixelSize: 40 * root.unit
                font.bold: true
                wrapMode: Text.Wrap
            }

            Text {
                id: sceneryHint

                width: parent.width
                text: root.settings.pageHint
                textFormat: Text.PlainText
                color: root.secondaryColor
                font.pixelSize: 24 * root.unit
                wrapMode: Text.Wrap
            }

            ListView {
                id: sceneList

                objectName: "settingsScenes"
                x: -root.focusRoomX
                width: parent.width + root.focusRoomX
                height: sceneryView.height - sceneryTitle.height - sceneryHint.height - 2 * sceneryView.spacing
                visible: root.settings.page === "scenes"
                spacing: 12 * root.unit
                clip: true
                interactive: false
                model: root.settings.scenes.length
                currentIndex: root.settings.item
                highlight: Item {}
                highlightMoveDuration: root.settings.motionMs
                highlightMoveVelocity: -1
                highlightResizeDuration: 0
                highlightResizeVelocity: -1
                highlightRangeMode: ListView.ApplyRange
                topMargin: root.focusRoomY
                bottomMargin: root.focusRoomY
                preferredHighlightBegin: root.focusRoomY
                preferredHighlightEnd: height - root.focusRoomY

                delegate: Focusable {
                    id: sceneItem

                    required property int index
                    readonly property var modelData: root.settings.scenes[sceneItem.index] ?? ({})

                    transform: Translate { x: root.focusRoomX }
                    width: sceneList.width - 2 * root.focusRoomX
                    height: 150 * root.unit
                    focused: root.settings.item === sceneItem.index
                    selected: sceneItem.modelData.chosen ?? false

                    Image {
                        id: thumbnail

                        x: 16 * root.unit
                        anchors.verticalCenter: parent.verticalCenter
                        width: 210 * root.unit
                        height: 118 * root.unit
                        fillMode: Image.PreserveAspectCrop
                        cache: false
                        source: sceneItem.modelData.thumbnail ?? ""
                    }

                    Column {
                        anchors.left: thumbnail.right
                        anchors.leftMargin: 24 * root.unit
                        anchors.right: parent.right
                        anchors.rightMargin: 24 * root.unit
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2 * root.unit

                        Text {
                            width: parent.width
                            text: sceneItem.modelData.label ?? ""
                            textFormat: Text.PlainText
                            color: root.textColor
                            font.pixelSize: 30 * root.unit
                            font.bold: sceneItem.modelData.chosen ?? false
                            elide: Text.ElideRight
                        }

                        Text {
                            width: parent.width
                            text: sceneItem.modelData.line ?? ""
                            textFormat: Text.PlainText
                            color: root.secondaryColor
                            font.pixelSize: 22 * root.unit
                            elide: Text.ElideRight
                        }

                        Text {
                            width: parent.width
                            text: sceneItem.modelData.attribution ?? ""
                            textFormat: Text.PlainText
                            color: root.secondaryColor
                            font.pixelSize: 20 * root.unit
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            // The preview: loaded only while it shows, and only where Qt Multimedia is.
            Loader {
                id: scenePreview

                objectName: "settingsScenePreview"
                width: parent.width
                height: Math.min(width * 9 / 16, sceneryView.height - sceneryTitle.height - sceneryHint.height
                                 - 2 * sceneryView.spacing)
                active: root.settings.page === "watch"
                source: "ScenePreview.qml"
                onStatusChanged: {
                    if (scenePreview.status === Loader.Error)
                        root.settings.watchFailed();
                }
            }

            Binding {
                target: scenePreview.item
                property: "source"
                value: root.settings.watchSource
                when: scenePreview.status === Loader.Ready
            }

            Connections {
                function onFailed() {
                    root.settings.watchFailed();
                }

                target: scenePreview.item
                ignoreUnknownSignals: true
            }
        }

        // A sub-page: the values of a choice, a list, the albums, people or tags to mark, a
        // confirmation, the actions of a scene.
        Column {
            id: subPageView

            x: root.keyboardUp ? 0 : sectionColumn.width + 40 * root.unit
            width: body.width - x
            height: body.height
            visible: root.subPage || root.settings.page === "entry"
            spacing: 12 * root.unit

            Text {
                id: pageTitle

                width: parent.width
                text: root.settings.pageTitle
                textFormat: Text.PlainText
                color: root.textColor
                font.pixelSize: 40 * root.unit
                font.bold: true
                wrapMode: Text.Wrap
            }

            Text {
                id: pageHint

                width: parent.width
                text: root.settings.pageHint
                color: root.secondaryColor
                font.pixelSize: 24 * root.unit
                wrapMode: Text.Wrap
            }

            ListView {
                id: items

                objectName: "settingsItems"
                x: -root.focusRoomX
                width: parent.width + root.focusRoomX
                height: subPageView.height - pageTitle.height - pageHint.height - 2 * subPageView.spacing
                visible: root.subPage
                spacing: 12 * root.unit
                clip: true
                interactive: false
                model: root.settings.items.length
                currentIndex: root.settings.item
                highlight: Item {}
                highlightMoveDuration: root.settings.motionMs
                highlightMoveVelocity: -1
                // The range below holds the whole focused item at once, not a growing highlight.
                highlightResizeDuration: 0
                highlightResizeVelocity: -1
                highlightRangeMode: ListView.ApplyRange
                topMargin: root.focusRoomY
                bottomMargin: root.focusRoomY
                preferredHighlightBegin: root.focusRoomY
                preferredHighlightEnd: height - root.focusRoomY

                delegate: Focusable {
                    id: entryItem

                    required property int index
                    readonly property var modelData: root.settings.items[entryItem.index] ?? root.none

                    transform: Translate { x: root.focusRoomX }
                    width: items.width - 2 * root.focusRoomX
                    // Grows when its label needs more lines.
                    height: Math.max(88 * root.unit, itemLabel.implicitHeight + 32 * root.unit)
                    focused: root.settings.item === entryItem.index

                    Rectangle {
                        id: mark

                        x: 28 * root.unit
                        anchors.verticalCenter: parent.verticalCenter
                        width: 20 * root.unit
                        height: width
                        radius: width / 2
                        color: entryItem.modelData.selected ? root.textColor : "transparent"
                        border.width: 2 * root.unit
                        border.color: entryItem.modelData.selected ? root.textColor : "transparent"
                    }

                    Text {
                        id: itemLabel

                        anchors.left: mark.right
                        anchors.leftMargin: 20 * root.unit
                        anchors.right: parent.right
                        anchors.rightMargin: 28 * root.unit
                        anchors.verticalCenter: parent.verticalCenter
                        text: entryItem.modelData.label
                        textFormat: Text.PlainText
                        color: entryItem.modelData.destructive && !entryItem.focused ? root.dangerColor
                                                                                      : root.textColor
                        font.pixelSize: 30 * root.unit
                        font.bold: entryItem.modelData.selected
                        wrapMode: Text.Wrap
                    }
                }
            }

            // The text entry: the field takes a keyboard's keys at once; OK on it opens the
            // on-screen keyboard (never the focus alone). Its buttons are under it.
            Focusable {
                id: entryBox

                objectName: "settingsEntryBox"
                width: parent.width - root.focusRoomX
                height: 96 * root.unit
                visible: root.settings.page === "entry"
                focused: root.settings.entryButton < 0
                selected: true

                Controls.TextField {
                    id: entry

                    objectName: "settingsEntry"
                    anchors.fill: parent
                    anchors.leftMargin: 28 * root.unit
                    anchors.rightMargin: 28 * root.unit
                    verticalAlignment: TextInput.AlignVCenter
                    // Qt owns editor, placeholder and accessibility behavior; the controller
                    // retains remote-key routing and when the on-screen keyboard opens.
                    background: null
                    padding: 0
                    placeholderText: root.settings.editPlaceholder
                    placeholderTextColor: "#8a93a6"
                    Accessible.name: root.settings.pageTitle
                    Accessible.description: root.settings.editPlaceholder
                    // Gaining the focus must not open the on-screen keyboard.
                    activeFocusOnPress: false
                    color: root.textColor
                    selectionColor: root.settings.accent
                    font.pixelSize: 32 * root.unit
                    clip: true
                    inputMethodHints: root.settings.editHints
                    // A secret is never shown, and never put back into the field.
                    echoMode: root.settings.editSecret ? TextInput.Password : TextInput.Normal
                    onVisibleChanged: {
                        if (entry.visible && root.settings.entryButton < 0)
                            entry.forceActiveFocus();
                    }
                    onTextChanged: root.settings.edited(entry.text)
                    Keys.onPressed: event => {
                        event.accepted = root.settings.key(event.key, event.isAutoRepeat);
                    }

                }
            }

            Row {
                objectName: "settingsEntryButtons"
                visible: root.settings.page === "entry"
                topPadding: 8 * root.unit
                spacing: 24 * root.unit

                Repeater {
                    model: root.settings.entryButtons.length

                    delegate: Focusable {
                        id: entryButton

                        required property int index

                        objectName: "settingsEntryButton"
                        width: Math.max(240 * root.unit, buttonLabel.implicitWidth + 64 * root.unit)
                        height: 88 * root.unit
                        focused: root.settings.entryButton === entryButton.index

                        Text {
                            id: buttonLabel

                            anchors.centerIn: parent
                            text: root.settings.entryButtons[entryButton.index] ?? ""
                            color: root.textColor
                            font.pixelSize: 30 * root.unit
                            font.bold: entryButton.focused
                        }
                    }
                }
            }
        }
    }

    Text {
        objectName: "settingsMessage"
        x: root.marginX
        width: root.width - 2 * root.marginX
        anchors.bottom: hintBar.top
        anchors.bottomMargin: 16 * root.unit
        text: root.settings.message
        textFormat: Text.PlainText
        color: root.textColor
        font.pixelSize: 28 * root.unit
        elide: Text.ElideRight
    }

    Rectangle {
        id: hintBar

        objectName: "settingsHint"
        x: root.marginX
        y: root.bottomEdge - height
        width: root.width - 2 * root.marginX
        height: 60 * root.unit
        radius: height / 2
        color: root.cardColor

        Text {
            anchors.centerIn: parent
            width: parent.width - 48 * root.unit
            horizontalAlignment: Text.AlignHCenter
            text: root.settings.hint
            color: root.secondaryColor
            font.pixelSize: 24 * root.unit
            elide: Text.ElideRight
        }
    }
}
