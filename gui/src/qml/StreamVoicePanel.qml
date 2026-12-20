import QtQuick

import org.streetpea.chiaking

import "controls" as C

// The stream menu's panel for the party voice chat on this device, and for inviting friends to it in the same place.
Column {
    id: panel
    readonly property var voice: Chiaki.partyVoice
    readonly property bool live: voice.phase === "live"
    property bool inviting: false
    // A control to go to, which the menu scrolls to
    signal focusWanted(Item control)
    spacing: 4

    // The PS5 that streams can take the voice chat over
    readonly property string moveMac: Chiaki.streamProfile.ps5 && Chiaki.streamProfile.mac || ""
    readonly property string moveName: {
        const host = Array.from(Chiaki.settings.registeredHosts).find(host => host.mac === moveMac);
        return root.shownName(host ? host.name : "", true);
    }
    property bool moving: false
    property string moveError
    // Counts for one party only, and while this device is in it
    readonly property bool running: voice.running
    readonly property string partyId: voice.partyId
    onPartyIdChanged: forgetMove()
    onRunningChanged: {
        forgetMove();
        inviting = false;
        // Once the rows have changed places
        if (controls().some(control => control.activeFocus))
            Qt.callLater(goOn);
    }
    // To what stays: how it ended, or the controls of the one that was joined again
    function goOn() {
        focusWanted(running ? muteButton : rejoinButton.visible ? rejoinButton : null);
    }
    function forgetMove() {
        moving = false;
        moveError = "";
    }

    function controls() {
        return Array.from(children).filter(row => row.control).map(row => row.control);
    }
    function showPicker(shows) {
        const held = controls().some(control => control.activeFocus);
        inviting = shows;
        if (shows)
            friends.load();
        if (held && running)
            focusWanted(shows ? backButton : live ? inviteButton : muteButton);
    }
    // Friends can be invited only while it is live
    onLiveChanged: {
        if (live)
            return;
        if (inviting)
            showPicker(false);
        else if (running && (inviteButton.activeFocus || controls().some(control => control.activeFocus && !control.visible)))
            focusWanted(muteButton);
    }
    // Opens again on the voice chat
    onVisibleChanged: if (!visible) inviting = false
    Keys.onEscapePressed: (event) => {
        event.accepted = inviting;
        if (inviting)
            showPicker(false);
    }

    function follow() {
        const buttons = () => controls().filter(control => control.memberId && control.visible);
        const at = buttons().findIndex(button => button.activeFocus);
        const id = at < 0 ? "" : buttons()[at].memberId;
        if (id && !voice.members.some(member => member.id === id)) {
            // The next member's, or the one before, for one who left. First, as the menu looks for a place by itself
            // once the focus is on nothing
            const stays = button => voice.members.some(member => member.id === button.memberId);
            focusWanted(buttons().slice(at + 1).find(stays) || buttons().slice(0, at).reverse().find(stays) || muteButton);
        }
        members.sync();
    }

    PartyVoiceWords { id: words }
    PartyInviting {
        id: friends
        partyId: panel.voice.partyId
    }
    PartyMembers { id: members }
    Component.onCompleted: members.sync()
    Connections {
        target: panel.voice
        function onMembersChanged() { panel.follow(); }
    }
    Connections {
        target: Chiaki
        function onInvitationJoinProgress(key, step, error) {
            if (key !== panel.partyId || !panel.running)
                return;
            panel.moving = step === "joining";
            panel.moveError = error;
        }
    }

    component Button: C.GlassButton {
        implicitHeight: 40
    }

    StreamMenuRow {
        width: parent.width
        visible: !panel.inviting
        label: panel.running || panel.voice.busy ? words.note : qsTr("The voice chat ended")
        detail: panel.running ? words.channelNote : panel.voice.problem
        Button {
            id: rejoinButton
            // Stays while it asks for the microphone, with the focus
            visible: !panel.running && panel.voice.canRejoin && panel.voice.kind !== "existing"
            prominent: true
            text: qsTr("Rejoin Your Party")
            onClicked: panel.voice.rejoin()
        }
    }
    Repeater {
        model: members
        delegate: StreamMenuRow {
            id: member
            required property var model
            width: panel.width
            visible: !panel.inviting
            label: words.nameOf(model)
            detail: words.stateOf(model)
            Button {
                readonly property string memberId: member.model.memberId
                visible: panel.live && !member.model.you
                iconName: member.model.mutedByYou ? "speaker-off" : "speaker"
                text: member.model.mutedByYou ? qsTr("Unmute") : qsTr("Mute")
                Accessible.name: (member.model.mutedByYou ? qsTr("Unmute %1") : qsTr("Mute %1")).arg(member.label)
                onClicked: panel.voice.toggleMemberMute(memberId)
            }
        }
    }
    StreamMenuRow {
        width: parent.width
        visible: !panel.inviting && panel.running
        label: qsTr("Your microphone")
        detail: words.muteNote
        Button {
            id: muteButton
            iconName: panel.voice.muted ? "mic-off" : "mic"
            text: words.muteText
            onClicked: panel.voice.toggleMute()
        }
    }
    StreamMenuRow {
        width: parent.width
        visible: !panel.inviting && panel.running
        label: qsTr("Voice channel")
        C.SegmentedControl {
            width: implicitWidth
            height: implicitHeight
            model: words.channels
            onActivated: (index) => panel.voice.channel = index ? "game" : "party"
            Binding on currentIndex { value: panel.voice.channel === "game" ? 1 : 0 }
        }
    }
    StreamMenuRow {
        width: parent.width
        visible: !panel.inviting && panel.running
        label: qsTr("Leave voice chat")
        Button {
            destructive: true
            iconName: "signout"
            text: qsTr("Leave")
            onClicked: panel.voice.leave()
        }
    }
    StreamMenuRow {
        width: parent.width
        visible: !panel.inviting && panel.live
        label: qsTr("Invite friends to your party")
        Button {
            id: inviteButton
            iconName: "invite"
            text: qsTr("Invite…")
            onClicked: panel.showPicker(true)
        }
    }
    StreamMenuRow {
        width: parent.width
        visible: !panel.inviting && panel.running && panel.moveMac.length > 0 && panel.partyId.length > 0
        label: qsTr("Move voice chat to %1").arg(panel.moveName)
        detail: panel.moveError || qsTr("It joins this party, and this device leaves the voice chat once it has.")
        Button {
            text: panel.moving ? qsTr("Moving…") : qsTr("Move")
            onClicked: if (!panel.moving) Chiaki.movePartyVoice(panel.moveMac)
        }
    }

    StreamMenuRow {
        width: parent.width
        visible: panel.inviting
        label: qsTr("Invite friends to your party")
        Button {
            id: backButton
            iconName: "back"
            text: qsTr("Back")
            Accessible.name: qsTr("Back to voice chat")
            onClicked: panel.showPicker(false)
        }
    }
    StreamMenuRow {
        width: parent.width
        visible: panel.inviting
        label: friends.friendsNote || friends.sendNote || qsTr("Ready to send")
        Button {
            readonly property bool again: friends.loadFailed
            prominent: again || friends.picked.length > 0
            iconName: again ? "refresh" : "invite"
            text: again ? qsTr("Try Again") : friends.sendText
            onClicked: again ? friends.load() : friends.send()
        }
    }
    Repeater {
        model: panel.inviting ? friends.friends : []
        delegate: PartyFriendRow {
            width: panel.width
            picked: friends.picked.includes(modelData.id)
            onClicked: friends.toggle(modelData.id)
        }
    }
}
