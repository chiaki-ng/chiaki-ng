import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The controller's picture with the console's controls around it, each tied to the button that drives it
DialogView {
    id: dialog
    readonly property var mapper: Chiaki.controllerMapper
    readonly property bool listening: mapper.listening.length > 0
    readonly property bool asking: mapper.question.length > 0
    // The control that has or had the focus, which comes back to it
    property int selected: 0
    property bool quitting: false

    title: mapper.forPlayer ? qsTr("Player %1's Buttons").arg(mapper.player) : Chiaki.currentControllerType
    header: mapper.forPlayer ? qsTr("What each button of %1 does for this player in the stream. Changes are saved right away").arg(Chiaki.currentControllerType)
        : qsTr("What each button does on the console. Changes are saved right away")
    buttonVisible: false
    recover: () => board.chipAt(selected).forceActiveFocus(Qt.TabFocusReason)

    Component.onDestruction: {
        // The end of the mapping that this asks for mustn't close the page under it as well
        quitting = true;
        if (Chiaki.controllerMappingInProgress)
            Chiaki.controllerMappingQuit();
    }
    StackView.onActivated: board.chipAt(selected).forceActiveFocus(Qt.TabFocusReason)

    // The buttons that had the focus go away
    onListeningChanged: if (!listening && !asking) recover()
    onAskingChanged: {
        if (asking)
            dropButton.forceActiveFocus(Qt.TabFocusReason);
        else
            recover();
    }

    function change(index, slot) {
        if (asking)
            return;
        selected = index;
        recover();
        mapper.listen(mapper.controls[index].key, slot);
    }

    // The nearest control that way, as it is seen
    function move(from, dx, dy) {
        const start = from.mapToItem(page, from.width / 2, from.height / 2);
        let best = null;
        let bestScore = Infinity;
        for (const item of page.stops()) {
            if (item === from)
                continue;
            // Chips of a list that are scrolled away can be level with the buttons under it
            if (dx && (item.spot === undefined) !== (from.spot === undefined))
                continue;
            const at = item.mapToItem(page, item.width / 2, item.height / 2);
            const along = dx ? (at.x - start.x) * dx : (at.y - start.y) * dy;
            const across = dx ? Math.abs(at.y - start.y) : Math.abs(at.x - start.x);
            if (along < 8 || (dx && across > 60 && !(from.beside && item.beside)))
                continue;
            const score = along + across * (dx ? 3 : 1.5);
            if (score < bestScore) {
                bestScore = score;
                best = item;
            }
        }
        if (best)
            best.forceActiveFocus(Qt.TabFocusReason);
    }

    function handleKey(item, event) {
        switch (event.key) {
        case Qt.Key_Escape:
            // The controller's own keys are held back while it listens, so then this is a keyboard or another controller
            if (listening)
                mapper.cancel();
            else if (asking)
                mapper.undo();
            else
                return;
            break;
        case Qt.Key_Delete:
            if (!listening)
                return;
            mapper.clear(mapper.listening);
            break;
        case Qt.Key_Up: move(item, 0, -1); break;
        case Qt.Key_Down: move(item, 0, 1); break;
        case Qt.Key_Left: move(item, -1, 0); break;
        case Qt.Key_Right: move(item, 1, 0); break;
        default:
            if (!listening)
                return;
        }
        event.accepted = true;
    }

    component Action: C.GlassButton {
        readonly property bool beside: false
        Keys.priority: Keys.BeforeItem
        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (enabled)
                    clicked();
                event.accepted = true;
            } else {
                dialog.handleKey(this, event);
            }
        }
    }

    Item {
        id: page

        Connections {
            target: dialog.mapper
            // A controller with fewer controls makes the chips again, and the focused one goes with them
            function onControllerChanged() {
                Qt.callLater(() => {
                    if (dialog.StackView.status !== StackView.Active || dialog.listening || dialog.asking)
                        return;
                    dialog.selected = Math.max(0, Math.min(dialog.selected, dialog.mapper.controlCount - 1));
                    dialog.recover();
                });
            }
        }

        Connections {
            target: Chiaki
            // The controller was unplugged
            function onControllerMappingInProgressChanged() {
                if (!Chiaki.controllerMappingInProgress && !dialog.quitting) {
                    dialog.quitting = true;
                    dialog.close();
                }
            }
        }

        function stops() {
            const items = [];
            if (dialog.listening || dialog.asking)
                return [slotButton, clearButton, cancelButton, dropButton, keepButton].filter((item) => item.visible);
            for (let i = 0; i < chips.count; i++)
                if (chips.itemAt(i))
                    items.push(chips.itemAt(i));
            for (const item of [undoButton, defaultsButton, stickCheck])
                if (item.visible && item.enabled)
                    items.push(item);
            return items;
        }

        Flickable {
            id: scroller
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
                bottom: footer.top
                leftMargin: 28
                rightMargin: 28
                bottomMargin: 12
            }
            contentHeight: board.height
            boundsBehavior: Flickable.StopAtBounds
            clip: board.layout.listed
            ScrollBar.vertical: C.ScrollBar {}
            Behavior on contentY {
                enabled: !scroller.moving
                NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
            }

            onHeightChanged: {
                const chip = board.chipAt(dialog.selected);
                if (chip)
                    show(chip);
            }

            // Some of the next row shows, as there is more that way
            function show(item) {
                // Before the page has its size there is nothing to scroll
                if (height <= 0)
                    return;
                const top = item.y - 30;
                const bottom = item.y + item.height + 30;
                if (top < contentY)
                    contentY = Math.max(0, top);
                else if (bottom > contentY + height)
                    contentY = Math.max(0, Math.min(contentHeight - height, bottom - height));
            }

            Item {
                id: board
                width: scroller.width
                height: layout.height

                readonly property int gap: 8
                readonly property int rowColumns: Math.max(1, Math.floor((width + gap) / (200 + gap)))
                readonly property var layout: place(dialog.mapper.controls, scroller.width, scroller.height)
                readonly property real othersTop: layout.othersTop

                function chipAt(index) {
                    return chips.itemAt(index);
                }

                // Chips go on the side their button is on, from top to bottom, so that few lines cross
                function place(controls, width, height) {
                    const left = [], right = [], others = [], spots = [];
                    for (let i = 0; i < controls.length; i++) {
                        if (!controls[i].placed)
                            others.push(i);
                        else if (controls[i].x < 0.5)
                            left.push(i);
                        else
                            right.push(i);
                    }
                    const rows = Math.ceil(others.length / rowColumns);
                    const othersHeight = rows ? rows * (34 + gap) - gap + 26 : 0;
                    const boardHeight = height - othersHeight - (rows ? 14 : 0);
                    const artWidth = Math.min(width * 0.46, 760, (boardHeight - 8) * dialog.mapper.aspect);
                    const artHeight = artWidth / dialog.mapper.aspect;
                    const art = Qt.rect((width - artWidth) / 2, (boardHeight - artHeight) / 2, artWidth, artHeight);
                    const chipWidth = Math.min(260, (width - artWidth) / 2 - 48);
                    const longest = Math.max(left.length, right.length);
                    // Where the chips around the picture would be too small to read, they are a list instead
                    if (chipWidth < 150 || (longest > 0 && (boardHeight + 4) / longest - 4 < 28)) {
                        const columns = Math.max(1, Math.floor((width + gap) / (260 + gap)));
                        const listWidth = (width - (columns - 1) * gap) / columns;
                        for (let i = 0; i < controls.length; i++)
                            spots[i] = {
                                x: (i % columns) * (listWidth + gap), y: Math.floor(i / columns) * (40 + gap),
                                width: listWidth, height: 40, leading: false, line: false
                            };
                        return {art: Qt.rect(0, 0, 0, 0), spots: spots, othersTop: -1, listed: true,
                            height: Math.max(height, Math.ceil(controls.length / columns) * (40 + gap) - gap)};
                    }
                    for (const leading of [true, false]) {
                        const column = leading ? left : right;
                        column.sort((a, b) => {
                            const dy = controls[a].y - controls[b].y;
                            return dy !== 0 ? dy : (leading ? 1 : -1) * (controls[a].x - controls[b].x);
                        });
                        const chipHeight = Math.min(42, (boardHeight + 4) / Math.max(1, column.length) - 4);
                        const span = Math.min(boardHeight - chipHeight, (column.length - 1) * (chipHeight + 26));
                        for (let i = 0; i < column.length; i++)
                            spots[column[i]] = {
                                x: leading ? art.x - 40 - chipWidth : art.x + art.width + 40,
                                y: (boardHeight - chipHeight - span) / 2 + (column.length > 1 ? i * span / (column.length - 1) : 0),
                                width: chipWidth, height: chipHeight, leading: leading, line: true,
                                anchorX: art.x + controls[column[i]].x * art.width, anchorY: art.y + controls[column[i]].y * art.height
                            };
                    }
                    const otherWidth = (width - (rowColumns - 1) * gap) / rowColumns;
                    for (let i = 0; i < others.length; i++)
                        spots[others[i]] = {
                            x: (i % rowColumns) * (otherWidth + gap),
                            y: height - othersHeight + 26 + Math.floor(i / rowColumns) * (34 + gap),
                            width: otherWidth, height: 34, leading: false, line: false
                        };
                    return {art: art, spots: spots, othersTop: rows ? height - othersHeight : -1, listed: false, height: height};
                }

                Image {
                    x: board.layout.art.x
                    y: board.layout.art.y
                    width: board.layout.art.width
                    height: board.layout.art.height
                    visible: !board.layout.listed
                    source: dialog.mapper.picture
                    mipmap: true
                    smooth: true
                }

                Canvas {
                    id: lines
                    anchors.fill: parent
                    readonly property var watched: [board.layout, dialog.mapper.listening, dialog.mapper.pressed, dialog.selected]
                    onWatchedChanged: requestPaint()
                    onPaint: {
                        const context = getContext("2d");
                        context.reset();
                        const controls = dialog.mapper.controls;
                        for (let i = 0; i < controls.length; i++) {
                            const spot = board.layout.spots[i];
                            if (!spot || !spot.line)
                                continue;
                            const key = controls[i].key;
                            const active = dialog.mapper.listening === key || dialog.mapper.pressed.includes(key) || dialog.selected === i;
                            const x = spot.leading ? spot.x + spot.width : spot.x;
                            const y = spot.y + spot.height / 2;
                            // A dark edge keeps the line apart from the light parts of the picture
                            for (const pass of [{color: "#b0101820", width: active ? 5 : 3}, {color: active ? Theme.accent : "#a8b4bec8", width: active ? 2.5 : 1.2}]) {
                                context.strokeStyle = pass.color;
                                context.lineWidth = pass.width;
                                context.beginPath();
                                context.moveTo(x, y);
                                context.lineTo(x + (spot.leading ? 16 : -16), y);
                                context.lineTo(spot.anchorX, spot.anchorY);
                                context.stroke();
                            }
                            context.fillStyle = "#101820";
                            context.beginPath();
                            context.arc(spot.anchorX, spot.anchorY, active ? 7 : 5, 0, 2 * Math.PI);
                            context.fill();
                            context.fillStyle = active ? Theme.accent : "#e6ecf0";
                            context.beginPath();
                            context.arc(spot.anchorX, spot.anchorY, active ? 5 : 3.5, 0, 2 * Math.PI);
                            context.fill();
                        }
                    }
                }

                // A button on the picture can be chosen there too
                Repeater {
                    model: dialog.mapper.controlCount
                    MouseArea {
                        required property int index
                        readonly property var spot: board.layout.spots[index] ?? ({})
                        visible: spot.line ?? false
                        width: 34
                        height: 34
                        x: (spot.anchorX ?? 0) - width / 2
                        y: (spot.anchorY ?? 0) - height / 2
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (!dialog.listening)
                                dialog.change(index, 0);
                        }
                    }
                }

                Text {
                    textFormat: Text.PlainText
                    visible: board.othersTop >= 0
                    y: board.othersTop
                    text: qsTr("Not on the picture")
                    font.pixelSize: Theme.fontCaption
                    color: Theme.secondaryText
                }

                Repeater {
                    id: chips
                    model: dialog.mapper.controlCount
                    MappingChip {
                        id: chip
                        required property int index
                        readonly property var spot: board.layout.spots[index] ?? ({})
                        // In a column next to the picture
                        readonly property bool beside: spot.line ?? false
                        info: dialog.mapper.controls[index] ?? ({})
                        x: spot.x ?? 0
                        y: spot.y ?? 0
                        width: spot.width ?? 0
                        height: spot.height ?? 0
                        leading: spot.leading ?? false
                        listening: dialog.mapper.listening === info.key
                        lit: dialog.mapper.pressed.includes(info.key)
                        onActiveFocusChanged: {
                            if (!activeFocus)
                                return;
                            dialog.selected = index;
                            scroller.show(chip);
                        }
                        onClicked: {
                            if (!dialog.listening)
                                dialog.change(index, 0);
                        }
                        Keys.priority: Keys.BeforeItem
                        Keys.onPressed: (event) => {
                            if (dialog.listening || dialog.asking) {
                                dialog.handleKey(chip, event);
                                return;
                            }
                            switch (event.key) {
                            case Qt.Key_Return:
                            case Qt.Key_Enter:
                                dialog.change(index, 0);
                                event.accepted = true;
                                break;
                            case Qt.Key_No:
                                dialog.change(index, 1);
                                event.accepted = true;
                                break;
                            case Qt.Key_Yes:
                            case Qt.Key_Delete:
                                dialog.mapper.clear(info.key);
                                event.accepted = true;
                                break;
                            default:
                                dialog.handleKey(chip, event);
                            }
                        }
                    }
                }
            }

        }

        C.GlassPanel {
            id: footer
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                margins: 20
            }
            height: footerRows.implicitHeight + 20
            raised: true
            highlighted: dialog.listening || dialog.asking

            ColumnLayout {
                id: footerRows
                anchors {
                    fill: parent
                    leftMargin: 20
                    rightMargin: 20
                    topMargin: 10
                    bottomMargin: 10
                }
                spacing: 8

                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontCallout
                    color: dialog.listening ? Theme.accent : Theme.text
                    text: {
                        if (dialog.asking)
                            return dialog.mapper.question;
                        if (dialog.listening)
                            return dialog.mapper.hint || (dialog.mapper.listeningSlot > 0 ? qsTr("Press a second button for %1. Hold any button to cancel (%2 s).")
                                : qsTr("Press a button for %1. Hold any button to cancel (%2 s).")).arg(dialog.mapper.listeningLabel).arg(dialog.mapper.secondsLeft);
                        return dialog.mapper.notice || qsTr("Choose a control, then press the button you want for it.");
                    }
                }

                // The buttons, and beside or under them what the controller's do
                Flow {
                    Layout.fillWidth: true
                    spacing: 10

                    Action {
                        id: slotButton
                        readonly property bool second: dialog.mapper.listeningSlot > 0
                        visible: dialog.listening && (second || dialog.mapper.controls[dialog.selected].inputs.length > 0)
                        text: second ? qsTr("As 1st Button") : qsTr("As 2nd Button")
                        onClicked: dialog.mapper.useSlot(second ? 0 : 1)
                    }
                    Action {
                        id: clearButton
                        visible: dialog.listening
                        text: qsTr("Clear")
                        onClicked: dialog.mapper.clear(dialog.mapper.listening)
                    }
                    Action {
                        id: cancelButton
                        visible: dialog.listening
                        text: qsTr("Cancel")
                        onClicked: dialog.mapper.cancel()
                    }
                    Action {
                        id: dropButton
                        visible: dialog.asking
                        text: qsTr("Undo")
                        onClicked: dialog.mapper.undo()
                    }
                    Action {
                        id: keepButton
                        visible: dialog.asking
                        destructive: true
                        text: qsTr("Save Anyway")
                        onClicked: dialog.mapper.keep()
                    }
                    Action {
                        id: undoButton
                        text: qsTr("Undo")
                        visible: dialog.mapper.canUndo && !dialog.listening && !dialog.asking
                        onClicked: {
                            // It goes away with the change
                            dialog.recover();
                            dialog.mapper.undo();
                        }
                    }
                    Action {
                        id: defaultsButton
                        visible: !dialog.listening && !dialog.asking
                        text: dialog.mapper.forPlayer ? qsTr("Controller's Buttons") : qsTr("Defaults")
                        onClicked: dialog.mapper.restoreDefaults()
                    }
                    C.CheckBox {
                        id: stickCheck
                        readonly property bool beside: false
                        visible: !dialog.listening && !dialog.asking && !dialog.mapper.forPlayer
                        text: qsTr("Sticks can be mapped")
                        font.pixelSize: Theme.fontCallout
                        checked: Chiaki.enableAnalogStickMapping
                        onToggled: Chiaki.enableAnalogStickMapping = checked
                        Keys.priority: Keys.BeforeItem
                        Keys.onPressed: (event) => {
                            if (event.key !== Qt.Key_Return)
                                dialog.handleKey(stickCheck, event);
                        }
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 16
                    visible: hints.count > 0
                    Repeater {
                        id: hints
                        model: Chiaki.controllers.length > 0 && !dialog.listening && !dialog.asking ? [["cross", qsTr("Change")], ["box", qsTr("2nd")], ["pyramid", qsTr("Clear")]] : []
                        Row {
                            required property var modelData
                            spacing: 6
                            Image {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 24
                                height: 24
                                sourceSize: Qt.size(48, 48)
                                source: root.controllerButton(parent.modelData[0])
                            }
                            Text {
                                textFormat: Text.PlainText
                                anchors.verticalCenter: parent.verticalCenter
                                text: parent.modelData[1]
                                font.pixelSize: Theme.fontCaption
                                color: Theme.secondaryText
                            }
                        }
                    }
                }
            }
        }
    }
}
