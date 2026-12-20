import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C
import "Ago.js" as Ago

// What friends sent: game and party invitations, which a registered PS5 can join, and messages that arrived.
PageScaffold {
    id: page
    title: qsTr("Notifications")
    subtitle: qsTr("Invitations and messages from friends. Joining has your PS5 join through PlayStation, even from rest mode.")

    // The registered PS5s an invitation can be joined on, at home or away: joining goes through PlayStation
    readonly property var consoles: {
        let list = [];
        for (const host of Chiaki.settings.registeredHosts) {
            if (host.ps5 && host.mac && !list.some(c => c.mac === host.mac))
                list.push({ mac: host.mac, name: root.shownName(host.name, true) });
        }
        return list;
    }
    property var voiceCard: ({ offered: false })
    // The invitation being joined, and the one whose join failed, by session
    property string joining
    property string joinError
    property string failedKey

    readonly property var alerts: Chiaki.social.alerts
    readonly property bool listsAlerts: true

    Component.onDestruction: alerts.setListShown(false)
    // Nor is it seen behind another page, such as a conversation opened here
    StackView.onDeactivating: alerts.setListShown(false)
    StackView.onActivated: {
        alerts.setListShown(true);
        Chiaki.loadInvitations();
        Chiaki.markInvitationsSeen();
        if (voiceCard.offered && (Chiaki.partyVoice.busy || shown.length === 0) && unvisited())
            Qt.callLater(() => mover.take(voiceCard.entry));
        else
            enterList(list, message);
    }

    // Whether a party voice chat can be gone to from here
    readonly property bool offersVoice: Chiaki.partyVoice.available && Chiaki.psnPagesAvailable
    function joinVoice(key) {
        voiceCard.handOver = true;
        Chiaki.partyVoice.join(key);
    }

    // What is listed, which stays as it is while a check finds nothing new
    property var shown: []
    Component.onCompleted: shown = all()
    // Invitations and messages together, newest first
    function all() {
        const messages = alerts.entries.map(entry => ({key: entry.key, message: true, inviter: entry.sender, others: entry.others, sent: entry.sent,
            count: entry.count, group: entry.group, thread: entry.thread}));
        const either = Chiaki.invitations.concat(messages);
        // Those from the same moment keep their order, which sorting alone doesn't promise
        const list = either.map((entry, i) => i).sort((a, b) => either[b].sent - either[a].sent || a - b).map(i => either[i]);
        // Muting is offered once for everybody
        const senders = new Set();
        return list.map(entry => {
            const first = entry.inviter && !senders.has(entry.inviter);
            senders.add(entry.inviter);
            return Object.assign({}, entry, {mutes: first});
        });
    }
    function follow() {
        const next = all();
        if (JSON.stringify(shown) === JSON.stringify(next))
            return;
        const before = focusedRow ? focusedRow.modelData : null;
        const was = focusedRow ? focusedRow.controls.findIndex(control => control.activeFocus) : -1;
        const muting = focusedRow !== null && focusedRow.controls[was] === focusedRow.muteControl;
        shown = next;
        if (!before)
            return;
        // New rows take the place of the old: back to the control that had the focus, wherever its row is now.
        // At once, as another change may follow before anything else happens.
        let at = muting ? shown.findIndex(entry => entry.mutes && entry.inviter === before.inviter) : -1;
        if (at < 0)
            at = shown.findIndex(entry => entry.key === before.key);
        if (at < 0)
            return;
        list.positionViewAtIndex(at, ListView.Contain);
        const row = list.itemAtIndex(at);
        if (!row)
            return;
        const control = row.controls[was];
        mover.take(control && control.visible && control.enabled ? control : row.focusEntry);
    }

    // The console each invitation would be joined on, where another than the first was chosen
    property var targets: ({})
    // The row with the focus, and its invitation for the Square button
    readonly property Item focusedRow: {
        for (let p = mover.focused; p; p = p.parent) {
            if (p.isInvitation === true)
                return p;
        }
        return null;
    }
    readonly property string focusedKey: focusedRow ? focusedRow.modelData.key : ""
    Keys.onNoPressed: dismiss(focusedKey)
    Keys.onDeletePressed: dismiss(focusedKey)

    function dismiss(key) {
        if (key.startsWith("message:"))
            alerts.remove(key);
        else if (key && joining.length === 0)
            Chiaki.dismissInvitation(key);
    }

    function clearAll() {
        alerts.clear();
        if (Chiaki.invitations.length > 0)
            Chiaki.dismissAllInvitations();
    }

    actions: [
        C.GlassButton {
            visible: Chiaki.social.messages.available
            iconName: "bell"
            text: page.width < 900 ? "" : qsTr("Alerts")
            Accessible.name: qsTr("Alerts")
            onClicked: root.showAlertSettings()
        },
        C.GlassButton {
            visible: Chiaki.social.messages.available
            iconName: "message"
            text: page.width < 760 ? "" : qsTr("Messages")
            Accessible.name: qsTr("Messages")
            onClicked: root.showMessages()
        },
        C.GlassButton {
            visible: page.shown.length > 0
            enabled: page.joining.length === 0
            iconName: "delete"
            text: qsTr("Clear All")
            onClicked: root.showConfirmDialog(qsTr("Clear all notifications?"), qsTr("Invitations are removed from your PlayStation notifications too. Your conversations stay."), () => page.clearAll(), null, null, {yes: qsTr("Clear All"), destructive: true})
        }
    ]

    Connections {
        target: Chiaki
        function onInvitationJoinProgress(key, step, error) {
            page.joining = step === "joining" ? key : "";
            page.failedKey = step === "failed" ? key : "";
            page.joinError = error;
        }
        function onInvitationsChanged() {
            page.follow();
            if (page.StackView.status === StackView.Active)
                Chiaki.markInvitationsSeen();
        }
    }

    Connections {
        target: page.alerts
        function onEntriesChanged() { page.follow(); }
    }

    PageMessage {
        id: message
        anchors.centerIn: parent
        visible: page.shown.length === 0 && !voiceCard.offered
        iconName: "bell"
        text: Chiaki.psnPagesAvailable ? qsTr("Nothing new. Invitations and messages will appear here.") : qsTr("Sign in with a QR code to see invitations and messages.")
        buttonText: Chiaki.psnPagesAvailable ? "" : qsTr("Sign In")
        onClicked: root.showSignIn(false)
    }

    ListView {
        id: list
        anchors.fill: parent
        visible: page.shown.length > 0 || voiceCard.offered
        clip: true
        spacing: 12
        model: page.shown
        keyNavigationEnabled: false
        cacheBuffer: 1000
        ScrollBar.vertical: C.ScrollBar {}
        header: Item {
            width: list.width
            height: voiceCard.offered ? voiceCard.height + 12 : 0
            // It grows above what is listed, out of sight
            property real before: 0
            onHeightChanged: {
                if (list.contentY <= -before + 1)
                    Qt.callLater(list.positionViewAtBeginning);
                before = height;
                // Where that pushes the control with the focus out of sight, it comes back
                Qt.callLater(page.mover.revealFocused);
            }
            PartyVoiceCard {
                id: card
                width: parent.width
                offered: page.offersVoice || Chiaki.partyVoice.busy
                visible: offered
                inSight: list.contentY < 40 - parent.height
                mover: page.mover
                Component.onCompleted: page.voiceCard = card
            }
        }
        footer: Item {
            width: list.width
            height: page.shown.length === 0 ? nothing.implicitHeight + 40 : 0
            visible: page.shown.length === 0
            Label {
                id: nothing
                width: parent.width
                anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: message.text
                font.pixelSize: Theme.fontBody
                color: Theme.secondaryText
            }
        }
        delegate: C.GlassPanel {
            id: row
            required property var modelData
            required property int index
            width: ListView.view.width
            // The controls go under the text where they leave it no room
            readonly property bool narrow: width < (voiceButton.visible ? 1000 : 760)
            height: (narrow ? 160 : 112) + (narrow && voiceButton.visible ? 54 : 0)
            // This device is in its voice chat, which a PS5 that joins takes over
            readonly property bool moves: modelData.party === true && Chiaki.partyVoice.running && Chiaki.partyVoice.partyId === modelData.key
            radius: Theme.radiusLarge - 4
            raised: page.focusedKey === modelData.key
            readonly property bool isInvitation: true
            readonly property bool focusGroup: true
            readonly property Item focusEntry: joinButton.visible && joinButton.enabled ? joinButton : voiceButton.visible ? voiceButton : replyButton.visible ? replyButton : dismissButton
            readonly property var controls: [target, joinButton, voiceButton, replyButton, muteButton, dismissButton]
            readonly property Item muteControl: muteButton
            readonly property bool isMessage: modelData.message === true
            readonly property bool isMuted: page.alerts.muted.includes(modelData.inviter)
            readonly property bool busy: page.joining === modelData.key
            function join() {
                if (modelData.joinable && page.consoles.length > 0 && page.joining.length === 0)
                    Chiaki.joinInvitation(modelData.key, page.consoles[Math.max(0, target.currentIndex)].mac);
            }

            GridLayout {
                anchors.fill: parent
                anchors.leftMargin: 22
                anchors.rightMargin: 18
                anchors.topMargin: row.narrow ? 14 : 0
                anchors.bottomMargin: row.narrow ? 14 : 0
                columns: row.narrow ? 2 : voiceButton.visible ? 4 : 3
                columnSpacing: 16
                rowSpacing: 10
                Rectangle {
                    Layout.preferredWidth: 48
                    Layout.preferredHeight: 48
                    radius: 24
                    color: row.modelData.party ? Theme.slate : Qt.rgba(0.8, 0.86, 0.16, 0.25)
                    C.Icon {
                        anchors.centerIn: parent
                        name: row.isMessage ? "message" : row.modelData.party ? "party" : "gamepad"
                        size: 26
                    }
                    // Not seen before
                    Rectangle {
                        visible: row.modelData.unread === true
                        anchors.right: parent.right
                        anchors.top: parent.top
                        width: 12; height: 12; radius: 6
                        color: Theme.accent
                        border.width: 2
                        border.color: Theme.base
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Label {
                        id: writer
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        // The name gives way to the words around it, wherever they stand
                        readonly property string others: qsTr("%1 and others")
                        FontMetrics {
                            id: metrics
                            font: writer.font
                        }
                        readonly property string who: Chiaki.settings.streamerMode ? qsTr("A friend") : row.modelData.inviter || qsTr("A friend")
                        text: !row.modelData.others ? who
                            : others.arg(metrics.elidedText(who, Text.ElideRight, Math.max(0, Math.floor(width - metrics.advanceWidth(others.arg(""))) - 2)))
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                        color: Theme.text
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: row.isMessage ? (row.modelData.count > 1 ? qsTr("Sent %1 messages").arg(row.modelData.count) : qsTr("Sent you a message"))
                            : row.modelData.party ? qsTr("Invited you to a party") : qsTr("Invited you to play %1").arg(!Chiaki.settings.streamerMode && row.modelData.session || qsTr("a game"))
                        font.pixelSize: Theme.fontCallout
                        color: Theme.secondaryText
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: page.failedKey === row.modelData.key ? page.joinError
                            : [Ago.text(row.modelData.sent), row.modelData.maxPlayers > 0 ? qsTr("%1 of %2 players").arg(row.modelData.players).arg(row.modelData.maxPlayers) : ""].filter(t => t).join(" · ")
                            + (row.modelData.state === "full" ? " · " + qsTr("full") : row.modelData.state === "joined" ? " · " + qsTr("you're in it") : "")
                        font.pixelSize: Theme.fontCaption
                        color: page.failedKey === row.modelData.key ? Theme.danger : Theme.tertiaryText
                        elide: Text.ElideRight
                    }
                }
                C.GlassButton {
                    id: voiceButton
                    visible: row.modelData.party === true && page.offersVoice && !Chiaki.partyVoice.busy
                    Layout.columnSpan: row.narrow ? 2 : 1
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    iconName: "mic"
                    text: qsTr("Join Voice Chat Here")
                    onClicked: page.joinVoice(row.modelData.key)
                }
                RowLayout {
                    Layout.columnSpan: row.narrow ? 2 : 1
                    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                    // Together at the right, with the choice of console giving way where there is little room
                    Layout.fillWidth: false
                    Layout.preferredWidth: Math.min(implicitWidth, row.width - 40)
                    spacing: row.narrow ? 10 : 16
                    C.ComboBox {
                        id: target
                        visible: row.modelData.joinable === true && page.consoles.length > 1
                        Layout.preferredWidth: 240
                        Layout.minimumWidth: 110
                        Layout.fillWidth: row.narrow
                        Layout.maximumWidth: 240
                        navigate: page.mover.move
                        function place() {
                            return Math.max(0, page.consoles.findIndex(c => c.mac === page.targets[row.modelData.key]));
                        }
                        currentIndex: place()
                        onActivated: (index) => {
                            const key = row.modelData.key;
                            page.targets = Object.assign({}, page.targets, { [key]: page.consoles[index].mac });
                            // Choosing sets the box's own index, which would no longer follow the consoles
                            Qt.callLater(() => currentIndex = Qt.binding(place));
                        }
                        model: page.consoles.map(c => c.name)
                    }
                    BusyIndicator {
                        visible: row.busy
                        running: visible
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                        Material.accent: Theme.accent
                    }
                    C.GlassButton {
                        id: joinButton
                        visible: row.modelData.joinable === true && page.consoles.length > 0
                        // Keeps the focus while it runs, so not disabled for a moment either
                        enabled: page.joining.length === 0 || page.joining === row.modelData.key
                        prominent: !row.busy
                        text: row.busy ? (row.moves ? qsTr("Moving…") : qsTr("Joining…")) : row.moves ? (page.consoles.length === 1 ? qsTr("Move to %1").arg(page.consoles[0].name) : qsTr("Move")) : page.consoles.length === 1 ? qsTr("Join on %1").arg(page.consoles[0].name) : qsTr("Join")
                        onClicked: row.join()
                    }
                    C.GlassButton {
                        id: replyButton
                        visible: row.isMessage && !!row.modelData.group && !!row.modelData.thread
                        iconName: "reply"
                        text: qsTr("Reply")
                        onClicked: root.showConversation(row.modelData.group, row.modelData.thread, row.modelData.inviter)
                    }
                    C.IconButton {
                        id: muteButton
                        visible: row.modelData.mutes === true
                        iconName: row.isMuted ? "bell" : "mute"
                        name: row.isMuted ? qsTr("Unmute") : qsTr("Mute")
                        onClicked: page.alerts.setMuted(row.modelData.inviter, !row.isMuted)
                    }
                    C.IconButton {
                        id: dismissButton
                        iconName: "close"
                        name: qsTr("Dismiss")
                        enabled: row.isMessage || page.joining.length === 0
                        onClicked: page.dismiss(row.modelData.key)
                    }
                }
            }
        }
    }
}
