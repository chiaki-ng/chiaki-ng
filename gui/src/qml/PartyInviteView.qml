import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Picks friends to invite to the party of the voice chat that runs.
PageScaffold {
    id: page
    title: qsTr("Invite Friends")
    subtitle: qsTr("Pick the friends to invite to your party.")
    property alias partyId: inviting.partyId
    readonly property bool live: Chiaki.partyVoice.phase === "live"
    onLiveChanged: if (!live) root.closePage(page)

    StackView.onActivated: {
        inviting.load();
        enterList(list, message);
    }
    Keys.onMenuPressed: inviting.send()

    PartyInviting {
        id: inviting
        onLoadingChanged: if (!loading) page.enterList(list, message)
    }

    PageMessage {
        id: message
        anchors.centerIn: parent
        visible: inviting.friendsNote.length > 0
        busy: inviting.loading
        failed: inviting.loadFailed
        iconName: "party"
        text: inviting.friendsNote
        buttonText: failed ? qsTr("Try Again") : ""
        button.iconName: "refresh"
        onClicked: inviting.load()
    }

    ListView {
        id: list
        anchors.fill: parent
        visible: !message.visible
        clip: true
        spacing: 8
        model: inviting.friends
        keyNavigationEnabled: false
        cacheBuffer: 1000
        ScrollBar.vertical: C.ScrollBar {}
        delegate: PartyFriendRow {
            width: ListView.view.width
            picked: inviting.picked.includes(modelData.id)
            onClicked: inviting.toggle(modelData.id)
        }
    }

    footer: [
        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, page.width - sendButton.width - 140)
            visible: text.length > 0
            text: inviting.sendNote
            elide: Text.ElideRight
            font.pixelSize: Theme.fontCallout
            color: inviting.sendFailed ? Theme.danger : Theme.secondaryText
        },
        ControllerHint {
            anchors.verticalCenter: parent.verticalCenter
            visible: list.visible && Chiaki.controllers.length > 0
            button: "options"
        },
        C.GlassButton {
            id: sendButton
            visible: list.visible
            implicitHeight: 48
            // Not disabled without any, which would lose the focus once they are sent
            prominent: inviting.picked.length > 0
            iconName: "invite"
            text: inviting.sendText
            onClicked: inviting.send()
        }
    ]
}
