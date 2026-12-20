import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The party voice chat on this device: starting a party, or who is in the one that runs and its controls.
C.GlassPanel {
    id: card
    required property var mover
    property bool offered: true
    readonly property var voice: Chiaki.partyVoice
    readonly property bool live: voice.phase === "live"
    // A button that goes to a party was pressed, so the focus goes on to the controls that replace it
    property bool handOver: false
    // Whether the list has it in sight
    property bool inSight: true
    readonly property bool tellsReason: visible && inSight && Chiaki.window.visibility !== Window.Minimized && !voice.busy && voice.problem.length > 0
    onTellsReasonChanged: if (tellsReason) voice.reasonSeen()
    readonly property Item entry: muteButton.visible ? muteButton : leaveButton.visible ? leaveButton : rejoinButton.visible ? rejoinButton : startButton
    height: column.implicitHeight + 36
    radius: Theme.radiusLarge - 4

    function holdsFocus() {
        for (let p = mover.focused; p; p = p.parent) {
            if (p === card)
                return true;
        }
        return false;
    }

    // Hiding a control leaves it the focus, which goes on to one that is there
    function settle() {
        if (!offered)
            return;
        if (handOver && voice.running) {
            handOver = false;
            mover.take(muteButton);
        } else if (holdsFocus() && mover.lost()) {
            mover.take(entry);
        }
        if (!voice.busy)
            handOver = false;
    }

    function follow() {
        const buttons = () => Array.from(rows.children).filter(row => row.button).map(row => row.button);
        const at = buttons().findIndex(button => button.activeFocus);
        const id = at < 0 ? "" : buttons()[at].memberId;
        members.sync();
        if (!id || voice.members.some(member => member.id === id))
            return;
        // The next member's, or the one before, for one who left
        const left = buttons().filter(button => button.memberId !== id);
        mover.take(left[at] || left[left.length - 1] || entry);
    }

    PartyVoiceWords { id: words }
    PartyMembers { id: members }
    Component.onCompleted: members.sync()
    Connections {
        target: card.voice
        function onMembersChanged() { card.follow(); }
        function onPhaseChanged() { Qt.callLater(card.settle); }
    }

    ColumnLayout {
        id: column
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            topMargin: 18
            leftMargin: 22
            rightMargin: 18
        }
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            Rectangle {
                Layout.preferredWidth: 48
                Layout.preferredHeight: 48
                Layout.alignment: Qt.AlignTop
                radius: 24
                color: card.live ? Theme.selection : Theme.slate
                C.Icon {
                    anchors.centerIn: parent
                    name: "party"
                    size: 26
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Label {
                    Layout.fillWidth: true
                    text: card.voice.busy && card.voice.kind !== "existing" ? qsTr("Your Party") : qsTr("Party Voice Chat")
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.DemiBold
                    color: Theme.text
                    elide: Text.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    text: card.voice.busy ? words.note : card.voice.problem || qsTr("Talk with friends in a PlayStation party on this device, also while you play.")
                    textFormat: Text.PlainText
                    font.pixelSize: Theme.fontCallout
                    color: !card.voice.busy && card.voice.problem ? Theme.danger : Theme.secondaryText
                    wrapMode: Text.WordWrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: card.voice.running
                    text: words.channelNote
                    font.pixelSize: Theme.fontCaption
                    color: Theme.secondaryText
                    wrapMode: Text.WordWrap
                }
            }
        }

        Column {
            id: rows
            Layout.fillWidth: true
            visible: card.voice.running && members.count > 0
            spacing: 4
            Repeater {
                model: members
                delegate: Item {
                    id: member
                    required property var model
                    readonly property Item button: model.you ? null : memberButton
                    readonly property string name: words.nameOf(model)
                    width: rows.width
                    height: 48
                    C.Icon {
                        id: state
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        name: words.iconOf(member.model)
                        color: member.model.talking && !member.model.mutedByYou ? Theme.accent : Theme.secondaryText
                    }
                    Column {
                        anchors {
                            left: state.right
                            leftMargin: 14
                            right: memberButton.visible ? memberButton.left : parent.right
                            rightMargin: 12
                            verticalCenter: parent.verticalCenter
                        }
                        Text {
                            width: parent.width
                            text: member.name
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.pixelSize: Theme.fontCallout
                            font.weight: Font.Medium
                            color: Theme.text
                        }
                        Text {
                            width: parent.width
                            text: words.stateOf(member.model)
                            elide: Text.ElideRight
                            font.pixelSize: Theme.fontCaption
                            color: Theme.secondaryText
                        }
                    }
                    C.GlassButton {
                        id: memberButton
                        readonly property string memberId: member.model.memberId
                        objectName: member.name
                        visible: !member.model.you && card.live
                        anchors {
                            right: parent.right
                            rightMargin: 4
                            verticalCenter: parent.verticalCenter
                        }
                        implicitHeight: 40
                        iconName: member.model.mutedByYou ? "speaker-off" : "speaker"
                        text: member.model.mutedByYou ? qsTr("Unmute") : qsTr("Mute")
                        Accessible.name: (member.model.mutedByYou ? qsTr("Unmute %1") : qsTr("Mute %1")).arg(member.name)
                        onClicked: card.voice.toggleMemberMute(memberId)
                    }
                }
            }
        }

        C.SegmentedControl {
            objectName: "Channel"
            visible: card.voice.running
            Accessible.name: qsTr("Voice channel")
            model: words.channels
            onActivated: (index) => card.voice.channel = index ? "game" : "party"
            Binding on currentIndex { value: card.voice.channel === "game" ? 1 : 0 }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 12
            C.GlassButton {
                id: startButton
                visible: !card.voice.busy
                prominent: !card.voice.canRejoin
                iconName: "party"
                text: qsTr("Start a Party")
                onClicked: {
                    card.handOver = true;
                    card.voice.startParty();
                }
            }
            C.GlassButton {
                id: rejoinButton
                visible: !card.voice.busy && card.voice.canRejoin
                prominent: true
                text: qsTr("Rejoin Your Party")
                onClicked: {
                    card.handOver = true;
                    card.voice.rejoin();
                }
            }
            C.GlassButton {
                id: muteButton
                objectName: "Microphone"
                visible: card.voice.running
                iconName: card.voice.muted ? "mic-off" : "mic"
                text: words.muteText
                Accessible.description: words.muteNote
                onClicked: card.voice.toggleMute()
            }
            C.GlassButton {
                id: leaveButton
                // Stays while it leaves, with the focus
                visible: card.voice.busy
                destructive: true
                iconName: "signout"
                text: card.voice.phase === "leaving" ? qsTr("Leaving…") : qsTr("Leave")
                Accessible.name: qsTr("Leave voice chat")
                onClicked: card.voice.leave()
            }
            C.GlassButton {
                id: inviteButton
                visible: card.live
                iconName: "invite"
                text: qsTr("Invite Friends")
                onClicked: root.showPartyInvites()
            }
        }
    }
}
