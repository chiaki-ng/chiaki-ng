import QtQuick

import org.streetpea.chiaking

import "settings" as S

// What other players bring over the stream: the questions about their account, their passcode and a new controller,
// a controller's settings, and what happened to whom.
Item {
    id: overlay
    required property Item streamView
    readonly property bool separate: streamView.useSeparateMenuWindow
    readonly property var players: Chiaki.session ? Chiaki.session.players : null
    // One of these at a time, and a menu closes before anyone is asked about a new controller
    readonly property bool asking: accountDialog.shown || passcodeDialog.shown || controllerDialog.shown
    readonly property int choosingSeat: players ? players.choosingSeat : 0
    readonly property int passcodeSeat: players ? players.passcodeSeat : 0
    readonly property int newController: players ? players.newController : -1
    readonly property int settingsSeat: players ? players.settingsSeat : -1
    readonly property bool streams: streamView.layers.active && !streamView.sessionError
    // A player's own buttons are shown over their controls
    property bool buttonsWanted: false
    anchors.fill: parent
    // Where something this high fits at the top right without covering what happened to whom
    function roomFor(top, height) {
        return happened.visible && happened.height > 0 && top + height + 10 > happened.y ? Math.max(top, happened.y + happened.height + 10) : top;
    }

    // At once: with OpenGL the menu's window forgets its focused control when a dialog's window is in front
    onChoosingSeatChanged: update()
    onPasscodeSeatChanged: update()
    onNewControllerChanged: update()
    onSettingsSeatChanged: update()
    onStreamsChanged: Qt.callLater(update)
    Connections {
        target: overlay.streamView.layers
        function onTopChanged() { Qt.callLater(overlay.update) }
    }

    function show(host, wanted) {
        if (wanted)
            host.open();
        else
            host.close();
    }

    function update() {
        show(settingsDialog, streams && settingsSeat >= 0);
        if (settingsSeat < 0 || !streams)
            closeButtons();
        show(buttonsDialog, streams && settingsSeat >= 0 && buttonsWanted);
        show(accountDialog, streams && choosingSeat > 0);
        show(passcodeDialog, streams && choosingSeat === 0 && passcodeSeat > 0);
        show(controllerDialog, streams && choosingSeat === 0 && passcodeSeat === 0 && newController >= 0
            && (controllerDialog.shown || streamView.layers.top === null));
        if (players) {
            players.questionOpen = controllerDialog.shown;
            const top = streamView.layers.top;
            players.covered = top !== null && !["playerSettings", "playerButtons", "account", "passcode", "newController"].includes(top.name);
        }
    }

    function openButtons(seat, vidpid) {
        if (Chiaki.mapPlayerButtons(seat, vidpid)) {
            buttonsWanted = true;
            update();
        }
    }

    function closeButtons() {
        if (!buttonsWanted)
            return;
        buttonsWanted = false;
        if (Chiaki.controllerMappingInProgress)
            Chiaki.controllerMappingQuit();
        buttonsDialog.close();
    }

    function closeSettings() {
        if (players)
            players.settingsSeat = -1;
        settingsDialog.close();
    }

    StreamDialogHost {
        id: settingsDialog
        name: "playerSettings"
        parent: overlay.streamView
        streamView: overlay.streamView
        separate: overlay.separate
        settings: true
        content: Component {
            ControllerSettingsDialog {
                readonly property var seat: overlay.players?.seats[overlay.settingsSeat] ?? null
                // Stays what it was while it closes
                Component.onCompleted: {
                    vidpid = seat.vidpid;
                    model = Chiaki.controllers.find(c => c.vidpid === seat.vidpid)?.name ?? "";
                    title = qsTr("Player %1 controls").arg(seat.seat + 1);
                    header = seat.controllers > 1 ? qsTr("%1 controllers").arg(seat.controllers) : seat.controller;
                }
                // A keyboard's buttons are its keys
                player: seat.keyboard ? -1 : seat.seat
                overStream: true
                implicitWidth: Math.min(1060, overlay.width - 48)
                implicitHeight: Math.min(560, overlay.height - 48)
                closer: overlay.closeSettings
                onButtonsWanted: overlay.openButtons(seat.seat, seat.vidpid)
            }
        }
    }

    StreamDialogHost {
        id: buttonsDialog
        name: "playerButtons"
        parent: overlay.streamView
        streamView: overlay.streamView
        separate: overlay.separate
        settings: true
        content: Component {
            ControllerMappingDialog {
                overStream: true
                implicitWidth: Math.min(1240, overlay.width - 48)
                implicitHeight: Math.min(780, overlay.height - 48)
                closer: overlay.closeButtons
            }
        }
    }

    StreamDialogHost {
        id: accountDialog
        name: "account"
        parent: overlay.streamView
        streamView: overlay.streamView
        separate: overlay.separate
        content: Component {
            StreamAccountQuestion {
                seat: Math.max(1, overlay.choosingSeat)
                // Asked again whenever something about the players changes
                accounts: overlay.players && overlay.players.seats.length ? overlay.players.accountOptions(seat) : []
                maximumWidth: overlay.width - 48
                maximumHeight: overlay.height - 48
                onAnswered: (id) => overlay.players?.chooseAccount(seat, id)
                onRejected: overlay.players?.leave(seat)
            }
        }
    }

    StreamDialogHost {
        id: passcodeDialog
        name: "passcode"
        parent: overlay.streamView
        streamView: overlay.streamView
        separate: overlay.separate
        content: Component {
            StreamTextQuestion {
                readonly property int seat: Math.max(1, overlay.passcodeSeat)
                readonly property string account: Chiaki.settings.streamerMode ? "" : overlay.players?.seats[seat]?.account ?? ""
                // Another player's is another passcode
                onSeatChanged: {
                    const focused = activeFocus;
                    value = "";
                    if (focused)
                        Qt.callLater(focusInitialItem);
                }
                title: qsTr("Controller passcode")
                text: (overlay.players?.passcodeRetry ? qsTr("That passcode wasn't right.") + " " : "")
                    + (account ? qsTr("Enter the four-digit user passcode for %1, joining as Player %2.").arg(account).arg(seat + 1)
                        : qsTr("Enter the four-digit user passcode for Player %1.").arg(seat + 1))
                digits: 4
                secret: Chiaki.settings.streamerMode
                onAnswered: (value) => overlay.players?.enterPasscode(seat, value)
                onRejected: overlay.players?.leave(seat)
            }
        }
    }

    StreamDialogHost {
        id: controllerDialog
        name: "newController"
        parent: overlay.streamView
        streamView: overlay.streamView
        separate: overlay.separate
        content: Component {
            StreamQuestion {
                readonly property int next: overlay.players ? overlay.players.nextSeat : 0
                title: qsTr("Who's using the %1?").arg(overlay.players ? overlay.players.newControllerName : "")
                text: next > 0 ? "" : qsTr("No free seat")
                choices: [{text: qsTr("Not now"), icon: "close"}, {text: qsTr("Player %1").arg(1), icon: "person"}]
                    .concat(next > 0 ? [{text: qsTr("Player %1").arg(next + 1), icon: "plus"}] : [])
                // One press would give another player's controller a seat of its own
                initial: overlay.players?.newControllerUnsure ? 0 : next > 0 ? 2 : 1
                onChoicesChanged: if (activeFocus) Qt.callLater(focusInitialItem)
                onAnswered: (index) => {
                    if (index === 0)
                        overlay.players?.newControllerNotNow();
                    else if (index === 1)
                        overlay.players?.newControllerIsPlayerOne();
                    else
                        overlay.players?.newControllerIsNewPlayer();
                }
            }
        }
    }

    // Beside the picture's middle, where the game's own messages rarely are
    Column {
        id: happened
        objectName: "PlayerNotices"
        anchors {
            right: parent.right
            top: parent.top
            topMargin: Math.max(Math.min(96, parent.height / 8), overlay.streamView.clearTop(overlay.width - 28 - width))
            rightMargin: 28
        }
        width: Math.min(340, parent.width - 56)
        spacing: 10
        // In a small window the menu needs the place, and shows the same in its cards. Settings can be seen through, and
        // a question can be as large as the window.
        visible: overlay.streams && !overlay.streamView.sessionLoading && (overlay.streamView.layers.top?.rank ?? 0) < 3
            && !(overlay.streamView.menuSlides && overlay.height - overlay.streamView.streamMenuHeight < y + height)
        onHeightChanged: Chiaki.window.requestOverlayUpdate()
        onYChanged: if (visible) Chiaki.window.requestOverlayUpdate()

        S.KeptRows {
            id: rows
            key: "id"
            list: overlay.players ? overlay.players.notices : []
            delegate: Rectangle {
                id: notice
                required property string rowKey
                readonly property var entry: rows.entries[rowKey] ?? {id: 0, text: "", hiddenText: "", color: -1}
                readonly property var lines: (Chiaki.settings.streamerMode ? entry.hiddenText : entry.text).split("\n")
                width: parent.width
                height: texts.height + 22
                radius: Theme.radiusMedium
                color: "#e0121a26"
                border.color: Theme.edge
                Component.onCompleted: Chiaki.window.requestOverlayUpdate()
                Component.onDestruction: Chiaki.window.requestOverlayUpdate()
                Rectangle {
                    id: mark
                    anchors {
                        left: parent.left
                        leftMargin: 14
                        verticalCenter: parent.verticalCenter
                    }
                    width: 5
                    height: 32
                    radius: 2.5
                    color: notice.entry.color >= 0 ? Qt.rgba((notice.entry.color >> 16 & 255) / 255, (notice.entry.color >> 8 & 255) / 255, (notice.entry.color & 255) / 255, 1) : Theme.tertiaryText
                }
                Column {
                    id: texts
                    anchors {
                        left: mark.right
                        right: parent.right
                        leftMargin: 12
                        rightMargin: 14
                        verticalCenter: parent.verticalCenter
                    }
                    spacing: 3
                    Text {
                        width: parent.width
                        text: notice.lines[0]
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.fontCallout
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                    Text {
                        width: parent.width
                        visible: text.length > 0
                        text: notice.lines[1] ?? ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.fontCaption
                        color: Theme.secondaryText
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: overlay.players?.dismissNotice(notice.entry.id)
                }
            }
        }
    }
}
