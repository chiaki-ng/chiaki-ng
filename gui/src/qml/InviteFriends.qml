import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The stream menu's panel for inviting friends to the streamed game, or to a party: what they would join, the
// button that sends, a link where anyone may join, and then the friends to choose from.
Column {
    id: panel
    // Chiaki.social.game or Chiaki.social.party
    required property var invite
    // While it is on the screen, as only then the game's session is looked for
    property bool active: visible && enabled
    // Its rows are rows of the panel it is in
    readonly property bool holdsRows: true
    readonly property bool forGame: invite.session !== undefined
    readonly property var list: Chiaki.social.friends
    readonly property bool hidden: Chiaki.settings.streamerMode
    readonly property int chosen: invite.chosen.length
    // Rows are made as they are asked for, as someone may have hundreds of friends
    readonly property int atATime: 40
    property int most: atATime
    spacing: 4
    // For the menu to give a control the focus and bring it into view
    signal shows(Item control)

    // Nobody sees it in a minimized window. What was found stays for when it is back.
    readonly property bool away: Chiaki.window.visibility === Window.Minimized
    onAwayChanged: if (forGame) invite.rest(away)

    onActiveChanged: follow()
    Component.onCompleted: {
        if (forGame)
            invite.rest(away);
        shown = list.friends;
        follow();
    }
    Component.onDestruction: {
        if (forGame) {
            invite.stop();
            invite.rest(false);
        }
    }
    function follow() {
        if (active)
            list.loadFresh();
        else
            most = atATime;
        if (!forGame)
            return;
        if (active)
            invite.start();
        else
            invite.stop();
    }

    // The row with the focus
    readonly property Item held: {
        for (let item = Window.activeFocusItem; item; item = item.parent) {
            if (item.parent === panel)
                return item;
        }
        return null;
    }
    // A row that goes away while it has the focus gives it to the one that takes its place, or the one before
    Connections {
        target: panel.held
        function onVisibleChanged() {
            const row = panel.held;
            if (!panel.active || !row || row.visible)
                return;
            const rows = Array.from(panel.children);
            const at = rows.indexOf(row);
            const left = rows.slice(at + 1).concat(rows.slice(0, at).reverse()).find(other => other.visible && other.control && other.control.visible && other.control.enabled);
            if (!left)
                return;
            left.control.forceActiveFocus(Qt.TabFocusReason);
            Qt.callLater(() => panel.show(left.control));
        }
    }
    function show(control) {
        if (control && control.activeFocus)
            shows(control);
    }

    // The friends as they are shown. When they are loaded again the focus stays with the same person, as the next
    // press would choose somebody else otherwise; who is gone leaves it to the tab.
    property var shown: []
    Connections {
        target: panel.list
        function onFriendsChanged() {
            const before = panel.held as InviteFriendRow;
            const key = before ? before.someone.key : "";
            const was = before ? before.index : -1;
            const now = panel.list.friends.findIndex(someone => someone.key === key);
            if (before && now < 0)
                before.control.focus = false;
            if (now >= panel.most)
                panel.most = now + 1;
            panel.shown = panel.list.friends;
            if (now < 0 || now === was)
                return;
            const control = rows.itemAt(now).control;
            control.forceActiveFocus(Qt.TabFocusReason);
            Qt.callLater(() => panel.show(control));
        }
    }

    // What went wrong, in words both invitations and links can use
    function failureText(failure, otherwise) {
        switch (failure) {
        case "signIn": return Chiaki.session ? qsTr("Your PlayStation Network sign-in has expired. Sign in again after the stream to invite friends.")
            : qsTr("Your PlayStation Network sign-in has expired. Sign in again to invite friends.");
        case "refused": return qsTr("PlayStation Network didn't allow this.");
        case "slowDown": return qsTr("PlayStation Network asked to slow down. Try again in a moment.");
        case "gone": return qsTr("Your session in the game has ended.");
        case "moved": return qsTr("You are in another session now. Press again to use that one.");
        default: return otherwise;
        }
    }

    StreamMenuText {
        width: parent.width
        visible: text.length > 0 && !refused.visible
        text: {
            if (!panel.forGame)
                return panel.invite.ready ? "" : qsTr("You aren't in a party. Once you are, you can invite friends to it here.");
            switch (panel.invite.session) {
            case "finding": return qsTr("Finding your game session");
            case "found": return panel.invite.maxPlayers > 0 ? qsTr("%1 of %2 players in your session").arg(panel.invite.players).arg(panel.invite.maxPlayers) : "";
            case "failed": return panel.invite.sessionFailure === "signIn" ? panel.failureText("signIn", "")
                : qsTr("Couldn't find your game session. It is looked for again by itself.");
            default: return (panel.invite.shareFailure === "gone" ? panel.failureText("gone", "") + " " : "") + qsTr("Start playing online in the game to invite friends to your session.");
            }
        }
    }

    // Asking again on its own would only be refused again
    StreamMenuRow {
        id: refused
        property bool again: false
        width: parent.width
        visible: panel.forGame && (panel.invite.sessionFailure === "refused" || (again && panel.invite.session === "finding"))
        label: qsTr("Your game session")
        detail: panel.invite.session === "finding" ? qsTr("Finding your game session") : qsTr("PlayStation Network didn't allow looking for it.")
        readonly property Connections settled: Connections {
            target: panel.invite
            function onInviteChanged() { if (panel.invite.session !== "finding") refused.again = false }
        }
        C.GlassButton {
            text: qsTr("Try Again")
            onClicked: {
                refused.again = true;
                panel.invite.lookAgain();
            }
        }
    }

    StreamMenuRow {
        width: parent.width
        label: panel.forGame ? qsTr("Invite friends") : qsTr("Invite friends to your party")
        detail: {
            const parts = [];
            if (panel.invite.invited === 1)
                parts.push(qsTr("Invitation sent."));
            else if (panel.invite.invited > 1)
                parts.push(qsTr("%1 invitations sent.").arg(panel.invite.invited));
            if (panel.invite.failure === "maybe")
                parts.push(qsTr("%1 may have been invited, as no answer came. Choose them again if they weren't.").arg(panel.invite.maybeInvited));
            else if (panel.invite.failure)
                parts.push(panel.failureText(panel.invite.failure, qsTr("The invitations couldn't be sent. Try again.")));
            if (parts.length === 0 && panel.invite.ready && panel.chosen === 0 && panel.shown.length > 0)
                parts.push(qsTr("Pick the friends to invite below."));
            return parts.join(" ");
        }
        C.GlassButton {
            // Stays in reach while nothing can be sent, so it never drops the focus
            opacity: panel.invite.canInvite ? 1 : 0.5
            prominent: panel.invite.canInvite
            iconName: "send"
            text: panel.invite.inviting ? qsTr("Sending") : panel.chosen > 1 ? qsTr("Send %1 invitations").arg(panel.chosen) : qsTr("Send invitations")
            onClicked: panel.invite.invite()
        }
    }

    StreamMenuRow {
        width: parent.width
        visible: panel.forGame && panel.invite.canShare
        label: qsTr("Link to your session")
        detail: !panel.forGame ? "" : panel.invite.shareFailure ? panel.failureText(panel.invite.shareFailure, qsTr("Couldn't make a link. Try again."))
            : qsTr("Anyone who has this link can join your session.")
        C.GlassButton {
            id: linkButton
            onActiveFocusChanged: if (activeFocus && made) linkTimer.restart()
            readonly property bool made: panel.forGame && panel.invite.link.length > 0
            text: panel.forGame && panel.invite.sharing ? qsTr("Making a link") : made ? (copied.running ? qsTr("Copied") : qsTr("Copy link")) : qsTr("Share link")
            onClicked: {
                if (!made) {
                    panel.invite.share();
                    return;
                }
                copier.text = panel.invite.link;
                copier.selectAll();
                copier.copy();
                copier.clear();
                copied.restart();
            }
            Timer { id: copied; interval: 2000 }
            TextEdit { id: copier; visible: false; textFormat: TextEdit.PlainText }
        }
    }

    // The link and its code, which a phone can scan
    Row {
        id: linkRow
        objectName: "SessionLink"
        visible: !panel.hidden && panel.forGame && panel.invite.canShare && panel.invite.link.length > 0
        onVisibleChanged: if (visible) linkTimer.restart()
        leftPadding: 14
        topPadding: 6
        bottomPadding: 8
        spacing: 16
        Rectangle {
            width: 160
            height: 160
            radius: 8
            color: "white"
            Image {
                readonly property bool given: panel.forGame && panel.invite.linkPicture.length > 0 && !failed
                property bool failed: false
                anchors.fill: parent
                anchors.margins: 8
                fillMode: Image.PreserveAspectFit
                smooth: given
                sourceSize: Qt.size(320, 320)
                source: panel.hidden || !panel.forGame || !panel.invite.link ? ""
                    : given ? panel.invite.linkPicture : "image://qr/" + encodeURIComponent(panel.invite.link)
                onStatusChanged: if (status === Image.Error) failed = true
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Code for the link")
            }
        }
        Text {
            width: panel.width - 204
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: panel.forGame && !panel.hidden ? panel.invite.link : ""
            wrapMode: Text.Wrap
            maximumLineCount: 8
            elide: Text.ElideRight
            font.pixelSize: Theme.fontCaption
            color: Theme.secondaryText
        }
    }

    // Brings the link into view under its button, once the panel has grown for it
    Timer {
        id: linkTimer
        interval: Theme.motionFast + 60
        onTriggered: {
            let view = panel.parent;
            while (view && !(view.flick && view.contentY !== undefined))
                view = view.parent;
            if (!view || !linkRow.visible || !linkButton.activeFocus)
                return;
            const top = linkButton.mapToItem(view.contentItem, 0, 0).y - 12;
            const bottom = linkRow.mapToItem(view.contentItem, 0, linkRow.height).y;
            if (bottom > view.contentY + view.height)
                view.contentY = Math.max(0, Math.min(top, bottom - view.height));
        }
    }
    StreamMenuText {
        width: parent.width
        visible: panel.hidden && panel.forGame && panel.invite.canShare && panel.invite.link.length > 0
        text: qsTr("The link is hidden in streamer mode.")
    }

    StreamMenuText {
        width: parent.width
        visible: text.length > 0 && panel.shown.length === 0 && !retry.visible
        busy: panel.list.loading
        text: panel.list.loading ? qsTr("Loading friends") : panel.list.loaded ? qsTr("Friends you add on PlayStation Network will be listed here.")
            // Unless it is said about the session already
            : panel.list.failure === "signIn" && !(panel.forGame && panel.invite.sessionFailure === "signIn") ? panel.failureText("signIn", "") : ""
    }
    StreamMenuRow {
        id: retry
        width: parent.width
        property bool again: false
        // Also while it tries again, so the focus has a place until there is an answer
        visible: (panel.list.failure.length > 0 && panel.list.failure !== "signIn") || (again && panel.list.loading)
        readonly property Connections settled: Connections {
            target: panel.list
            function onLoadingChanged() { if (!panel.list.loading) retry.again = false }
        }
        label: qsTr("Friends")
        detail: panel.list.loading ? qsTr("Loading friends") : panel.list.failure === "slowDown" ? panel.failureText(panel.list.failure, "") : qsTr("Couldn't load your friends. Try again.")
        C.GlassButton {
            text: qsTr("Try Again")
            onClicked: {
                retry.again = true;
                panel.list.load();
            }
        }
    }

    Repeater {
        id: rows
        model: Math.min(panel.shown.length, panel.most)
        InviteFriendRow {
            required property int index
            width: panel.width
            someone: panel.shown[index] ?? {}
            hidden: panel.hidden
            chosen: panel.invite.chosen.includes(someone.key)
            onPicked: panel.invite.choose(someone.key)
        }
    }
    StreamMenuRow {
        width: parent.width
        visible: panel.shown.length > panel.most
        label: qsTr("%1 more friends").arg(panel.shown.length - panel.most)
        C.GlassButton {
            text: qsTr("Show more")
            onClicked: {
                const next = panel.most;
                panel.most += panel.atATime;
                Qt.callLater(() => panel.shows(rows.itemAt(next).control));
            }
        }
    }
}
