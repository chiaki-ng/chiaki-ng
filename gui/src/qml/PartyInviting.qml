import QtQuick

import org.streetpea.chiaking

// Inviting friends to one party: all that the page and the stream menu use for it.
Item {
    visible: false
    property string partyId
    readonly property var invites: Chiaki.partyInvites
    readonly property var friends: invites.friends
    readonly property var picked: invites.picked
    readonly property bool loading: invites.state === "loading"
    readonly property bool loadFailed: invites.state === "failed"
    readonly property bool sendFailed: invites.sending === "failed"

    readonly property string sendText: invites.sending === "sending" ? qsTr("Sending…")
        : picked.length > 1 ? qsTr("Send %1 Invitations").arg(picked.length) : qsTr("Send Invitation")
    readonly property string sendNote: invites.sending === "sent" ? (invites.sentCount === 1 ? qsTr("Invitation sent.") : qsTr("%1 invitations sent.").arg(invites.sentCount))
        : sendFailed ? qsTr("The invitations couldn't be sent. Try again.")
        : picked.length === 0 && friends.length > 0 ? qsTr("Pick the friends to invite.") : ""
    readonly property string friendsNote: loading ? qsTr("Loading friends")
        : loadFailed ? qsTr("Couldn't load your friends. Try again.")
        : friends.length === 0 ? qsTr("Friends you add on PlayStation Network will be listed here.") : ""

    function load() { invites.load(); }
    function toggle(id) { invites.toggle(id); }
    function send() { invites.send(partyId); }
}
