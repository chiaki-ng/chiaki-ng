import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C
import "settings" as S

// The stream menu's players: a card for each seat with its buttons under each other, and below them the list a
// controller is chosen from. Left and Right go from card to card, Up and Down within one.
Item {
    id: panel
    readonly property var players: Chiaki.session ? Chiaki.session.players : null
    readonly property var seats: players ? players.seats : []
    readonly property int picking: players ? players.picking : -1
    readonly property bool wide: width >= 600
    // Where the focus was, for when its button goes away
    property int lastSeat: -1
    // The menu scrolls to what it gives the focus
    signal focusWanted(Item control)
    // Down past the last button
    signal leaveRequested()
    implicitHeight: rows.implicitHeight

    // Options on a controller stands for choosing it only as long as the list can be seen
    readonly property bool here: visible && enabled
    onHereChanged: {
        if (!here && players)
            players.picking = -1;
        if (!menuOpen)
            lastSeat = -1;
    }
    // A menu that opens again starts at its tab, but one that a question covered goes on where it was
    property bool menuOpen: true
    onMenuOpenChanged: if (!menuOpen) lastSeat = -1

    function controls() {
        if (picking >= 0)
            return pickable().concat(cancelPicking);
        let all = [];
        for (let seat = 0; seat < cards.count; ++seat)
            all = all.concat(buttons(seat));
        return all;
    }

    function pickable() {
        const found = [];
        for (let i = 0; i < options.count; ++i)
            if (options.itemAt(i)?.enabled)
                found.push(options.itemAt(i));
        return found;
    }

    function buttons(seat) {
        const card = cards.itemAt(seat);
        return card ? card.buttons.filter(button => button.visible && button.enabled) : [];
    }

    function nextBest() {
        if (picking >= 0)
            return controls()[0];
        return lastSeat < 0 ? null : buttons(lastSeat)[0] || controls()[0] || null;
    }

    function handleKey(key) {
        // Options chooses the controller it is pressed on
        if (picking >= 0 && key === Qt.Key_Menu)
            return true;
        const all = controls();
        const at = all.findIndex(control => control.activeFocus);
        if (picking >= 0 && at >= 0 && key === Qt.Key_Escape) {
            stopPicking();
            return true;
        }
        if (at < 0 || ![Qt.Key_Up, Qt.Key_Down, Qt.Key_Left, Qt.Key_Right].includes(key))
            return false;
        if (picking >= 0) {
            if (key === Qt.Key_Up && at > 0)
                take(all[at - 1]);
            else if (key === Qt.Key_Down && at < all.length - 1)
                take(all[at + 1]);
            else if (key === Qt.Key_Down)
                leaveRequested();
            return true;
        }
        const columns = [0, 1, 2, 3].map(seat => buttons(seat)).filter(column => column.length);
        const column = columns.findIndex(column => column.some(button => button.activeFocus));
        const row = columns[column].findIndex(button => button.activeFocus);
        if (key === Qt.Key_Up && row > 0) {
            take(columns[column][row - 1]);
        } else if (key === Qt.Key_Down) {
            if (row < columns[column].length - 1)
                take(columns[column][row + 1]);
            else
                leaveRequested();
        } else if (key === Qt.Key_Left || key === Qt.Key_Right) {
            const next = columns[column + (key === Qt.Key_Left ? -1 : 1)];
            if (next)
                take(next[Math.min(row, next.length - 1)]);
        }
        return true;
    }

    // With everything where it belongs, as the menu scrolls to it
    function take(control) {
        if (!control)
            return;
        list.forceLayout();
        rows.forceLayout();
        focusWanted(control);
    }

    function pick(seat) {
        lastSeat = seat;
        players.picking = seat;
        take(controls()[0]);
    }

    function stopPicking() {
        const seat = picking;
        players.picking = -1;
        take(buttons(seat)[0]);
    }

    function choose(id) {
        const seat = picking;
        players.chooseController(seat, id);
        take(buttons(seat)[0] || controls()[0]);
    }

    readonly property Item focused: Window.activeFocusItem
    onFocusedChanged: {
        // A question over the menu has the focus meanwhile
        if (!here || !menuOpen)
            return;
        for (let seat = 0; seat < cards.count; ++seat)
            if (cards.itemAt(seat)?.buttons.includes(focused))
                lastSeat = seat;
        // On a tab, and not only lost
        if (focused instanceof AbstractButton && !controls().includes(focused) && focused.visible)
            lastSeat = -1;
    }

    function status(seat) {
        switch (seat.state) {
        case "host": return qsTr("Ready");
        case "open": return qsTr("Open");
        case "account": return qsTr("Choosing an account");
        case "joining": return panel.players?.ps5 ? qsTr("Waiting for the PS5") : qsTr("Joining");
        case "tv": return qsTr("Choose a user on the TV");
        case "passcode": return qsTr("Entering a passcode");
        case "rejoining": return qsTr("Joining");
        }
        return qsTr("Ready");
    }

    function input(seat) {
        if (seat.state === "open")
            return "";
        const some = seat.controllers > 1 ? qsTr("%1 controllers").arg(seat.controllers) : seat.controllers ? seat.controller : "";
        if (!seat.keyboard)
            return some || qsTr("No controller");
        return some ? qsTr("%1 and the keyboard").arg(some) : qsTr("Keyboard");
    }

    component Action: C.GlassButton {
        implicitHeight: 38
        fontSize: Theme.fontCaption
        width: parent.width
    }

    component Card: Rectangle {
        id: card
        required property int index
        readonly property var seat: panel.seats[index] ?? {state: "open", controllers: 0, color: -1, canPick: false, vidpid: "", account: ""}
        readonly property bool open: seat.state === "open"
        readonly property bool chosen: panel.picking === index
        readonly property var buttons: [settingsButton, addButton, changeButton, removeButton]
        readonly property real needed: texts.height + actions.implicitHeight + 34
        width: (cardGrid.width - (cardGrid.columns - 1) * cardGrid.spacing) / cardGrid.columns
        height: cardGrid.tallest
        radius: 16
        color: open ? "transparent" : Theme.control
        border.width: chosen ? 2 : open ? 0 : 1
        border.color: chosen ? Theme.accent : Theme.edge

        // A dashed edge, which a rectangle can't have
        Canvas {
            anchors.fill: parent
            visible: card.open && !card.chosen
            onPaint: {
                const context = getContext("2d");
                context.reset();
                context.strokeStyle = Theme.edgeHover;
                context.lineWidth = 1;
                context.setLineDash([5, 4]);
                context.beginPath();
                context.roundedRect(0.5, 0.5, width - 1, height - 1, card.radius, card.radius);
                context.stroke();
            }
        }

        Column {
            id: texts
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                margins: 12
            }
            spacing: 6
            Item {
                width: parent.width
                height: 24
                Rectangle {
                    id: light
                    width: 5
                    height: 20
                    radius: 2.5
                    anchors.verticalCenter: parent.verticalCenter
                    color: card.seat.color >= 0 ? Qt.rgba((card.seat.color >> 16 & 255) / 255, (card.seat.color >> 8 & 255) / 255, (card.seat.color & 255) / 255, 1) : Theme.tertiaryText
                }
                Text {
                    anchors {
                        left: light.right
                        right: hostTag.visible ? hostTag.left : parent.right
                        leftMargin: 8
                        rightMargin: 6
                        verticalCenter: parent.verticalCenter
                    }
                    text: qsTr("Player %1").arg(card.index + 1)
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
                Rectangle {
                    id: hostTag
                    anchors {
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                    }
                    visible: card.seat.state === "host"
                    width: hostText.implicitWidth + 14
                    height: 20
                    radius: 10
                    color: Theme.controlHover
                    Text {
                        id: hostText
                        anchors.centerIn: parent
                        text: qsTr("Host")
                        font.pixelSize: 11
                        font.weight: Font.Bold
                        font.capitalization: Font.AllUppercase
                        color: Theme.secondaryText
                    }
                }
            }
            Text {
                width: parent.width
                visible: text.length > 0
                text: !card.seat.account ? "" : Chiaki.settings.streamerMode ? qsTr("hidden") : card.seat.account
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: Theme.fontCallout
                font.weight: Font.DemiBold
                color: Theme.text
            }
            Text {
                width: parent.width
                text: card.chosen ? qsTr("Choosing a controller") : panel.status(card.seat)
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontCallout
                color: card.chosen ? Theme.resting : card.open ? Theme.secondaryText
                    : card.seat.state === "host" || card.seat.state === "ready" ? Theme.ready : Theme.resting
            }
            Text {
                width: parent.width
                visible: text.length > 0 && !card.chosen
                text: panel.input(card.seat)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                font.pixelSize: Theme.fontCaption
                color: Theme.secondaryText
            }
        }

        Column {
            id: actions
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                margins: 12
            }
            spacing: 6
            visible: !card.chosen
            Action {
                id: settingsButton
                visible: !card.chosen && !!card.seat.vidpid
                text: qsTr("Controls")
                Accessible.name: qsTr("Player %1 controls").arg(card.index + 1)
                iconName: "settings"
                onClicked: panel.players.settingsSeat = card.index
            }
            Action {
                id: addButton
                visible: !card.chosen && card.open && card.seat.canPick
                text: qsTr("Add player")
                iconName: "plus"
                onClicked: panel.pick(card.index)
            }
            Action {
                id: changeButton
                visible: !card.chosen && !card.open && card.seat.canPick
                text: qsTr("Change controller")
                Accessible.name: qsTr("Controller for Player %1").arg(card.index + 1)
                iconName: "gamepad"
                onClicked: panel.pick(card.index)
            }
            Action {
                id: removeButton
                visible: !card.chosen && !card.open && card.seat.state !== "host"
                text: card.seat.state === "ready" || card.seat.state === "rejoining" ? qsTr("Remove") : qsTr("Cancel join")
                destructive: true
                onClicked: {
                    panel.players.leave(card.index);
                    panel.take(panel.nextBest());
                }
            }
        }
    }

    Column {
        id: rows
        width: parent.width
        spacing: 10

        Text {
            width: parent.width
            leftPadding: 14
            text: qsTr("%1 of 4 seats taken").arg(panel.players ? panel.players.taken : 1)
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
        }

        Grid {
            id: cardGrid
            width: parent.width
            columns: panel.wide ? 4 : 2
            spacing: 10
            readonly property real tallest: {
                let most = 168;
                for (let i = 0; i < cards.count; ++i)
                    most = Math.max(most, cards.itemAt(i)?.needed ?? 0);
                return most;
            }
            Repeater {
                id: cards
                model: 4
                delegate: Card { }
            }
        }

        Rectangle {
            width: parent.width
            height: list.implicitHeight + 28
            visible: panel.picking >= 0
            radius: 16
            color: Theme.control

            Column {
                id: list
                anchors {
                    left: parent.left
                    right: parent.right
                    top: parent.top
                    margins: 14
                }
                spacing: 8
                Text {
                    width: parent.width
                    text: qsTr("Controller for Player %1").arg(panel.picking + 1)
                    elide: Text.ElideRight
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
                Text {
                    width: parent.width
                    visible: options.count === 0
                    text: qsTr("No other controllers connected")
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontCallout
                    color: Theme.secondaryText
                }
                S.KeptRows {
                    id: options
                    key: "id"
                    // Asked again whenever something about the players changes
                    list: panel.seats.length && panel.picking >= 0 ? panel.players.controllerOptions(panel.picking) : []
                    delegate: AbstractButton {
                        id: option
                        required property string rowKey
                        readonly property var entry: options.entries[rowKey] ?? {id: -1, name: "", holder: -1, available: false}
                        readonly property bool keys: entry.id === 0
                        width: list.width
                        height: 44
                        enabled: entry.available
                        opacity: enabled ? 1 : 0.45
                        focusPolicy: Qt.StrongFocus
                        hoverEnabled: true
                        text: keys && panel.picking === 0 && entry.holder === 0 ? qsTr("Keyboard only") : entry.name
                        onClicked: panel.choose(entry.id)
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        background: Rectangle {
                            radius: Theme.radiusSmall
                            color: option.visualFocus ? Theme.controlFocus : option.hovered ? Theme.controlHover : Theme.control
                            border.width: option.visualFocus ? 2 : 1
                            border.color: option.visualFocus ? Theme.accent : Theme.edge
                        }
                        contentItem: Item {
                            C.Icon {
                                id: optionIcon
                                name: option.keys ? "keyboard" : "gamepad"
                                size: 20
                                anchors {
                                    left: parent.left
                                    leftMargin: 6
                                    verticalCenter: parent.verticalCenter
                                }
                            }
                            Text {
                                anchors {
                                    left: optionIcon.right
                                    right: tag.visible ? tag.left : parent.right
                                    leftMargin: 12
                                    rightMargin: 8
                                    verticalCenter: parent.verticalCenter
                                }
                                text: option.text
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.pixelSize: Theme.fontCallout
                                font.weight: Font.DemiBold
                                color: Theme.text
                            }
                            Text {
                                id: tag
                                anchors {
                                    right: parent.right
                                    rightMargin: 8
                                    verticalCenter: parent.verticalCenter
                                }
                                // Player one has the keyboard beside a controller, so it's as good as free
                                visible: option.entry.holder > 0 || (option.entry.holder === 0 && !(option.keys && panel.seats[0]?.controllers > 0))
                                text: qsTr("Player %1").arg(option.entry.holder + 1)
                                font.pixelSize: Theme.fontCaption
                                font.weight: Font.DemiBold
                                color: Theme.secondaryText
                            }
                        }
                    }
                }
                C.GlassButton {
                    id: cancelPicking
                    implicitHeight: 38
                    width: 200
                    text: qsTr("Cancel")
                    onClicked: panel.stopPicking()
                }
            }
        }
    }
}
