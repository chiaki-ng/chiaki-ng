import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Picks friends to invite to the party of the voice chat that runs.
PageScaffold {
    id: page
    title: qsTr("Invite Friends")
    subtitle: qsTr("Pick the friends to invite to your party.")
    readonly property bool live: Chiaki.partyVoice.phase === "live"
    onLiveChanged: if (!live) root.closePage(page)

    StackView.onActivated: enter()
    // Focus on the first control there is, unless somebody went on already
    function enter() {
        if (unvisited())
            Qt.callLater(() => mover.take(mover.stops(friends)[0]));
    }
    Keys.onMenuPressed: friends.invite.invite()

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: friends.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: C.ScrollBar {}
        InviteFriends {
            id: friends
            width: scroller.width
            invite: Chiaki.social.party
            onShows: (control) => page.mover.reveal(control)
        }
    }

    footer: [
        ControllerHint {
            anchors.verticalCenter: parent.verticalCenter
            visible: friends.invite.canInvite && Chiaki.controllers.length > 0
            button: "options"
        },
        Label {
            anchors.verticalCenter: parent.verticalCenter
            visible: friends.invite.canInvite && Chiaki.controllers.length > 0
            text: qsTr("Send")
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
        }
    ]
}
