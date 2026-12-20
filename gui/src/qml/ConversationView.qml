import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C
import "Ago.js" as Ago

// One conversation: its messages, oldest first, and the reply below them.
PageScaffold {
    id: page
    required property string group
    required property string thread
    property string name
    readonly property var social: Chiaki.social.messages
    readonly property string key: group + "/" + thread
    // Not after the account it belongs to has gone
    readonly property bool here: social.openKey === key
    readonly property bool hidden: Chiaki.settings.streamerMode
    readonly property string shownTitle: (!hidden && here && social.title) || qsTr("Conversation")

    title: shownTitle
    firstFocus: field

    Component.onCompleted: social.open(group, thread, name)
    Component.onDestruction: if (here) social.close()

    // Another account has no part in it
    onHereChanged: if (!here && social.available && StackView.status === StackView.Active) Qt.callLater(goBack)
    StackView.onActivated: if (!here && social.available) goBack()

    function failureText(failure) {
        switch (failure) {
        case "signIn": return qsTr("Sign in to PlayStation Network again to read messages.");
        case "slowDown": return qsTr("PlayStation Network asked to slow down. Try again in a moment.");
        default: return qsTr("Couldn't load this conversation. Try again.");
        }
    }

    function askAboutLink(link) {
        root.showConfirmDialog(qsTr("Open this link?"), qsTr("It opens in your web browser. Only open links from people you trust.") + "\n\n" + link,
            () => Qt.openUrlExternally(link), null, null, {yes: qsTr("Open"), no: qsTr("Cancel")});
    }

    PageMessage {
        id: message
        anchors.centerIn: list
        visible: list.count === 0 && page.social.unsent.length === 0
        // What couldn't be read is said above the reply when there is something to show
        readonly property bool signIn: !page.social.available || page.social.readFailure === "signIn"
        busy: page.here && page.social.reading
        failed: !busy && (signIn || page.social.readFailure.length > 0)
        iconName: "message"
        text: busy ? qsTr("Loading messages") : signIn ? page.failureText("signIn") : failed ? page.failureText(page.social.readFailure) : qsTr("No messages yet. Say hello.")
        buttonText: !failed ? "" : signIn ? qsTr("Sign In") : qsTr("Try Again")
        onClicked: signIn ? root.showSignIn(false) : page.social.refreshOpen()
    }

    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: reply.top; bottomMargin: 14 }
        clip: true
        spacing: 10
        model: page.here ? page.social.messages : null
        keyNavigationEnabled: false
        cacheBuffer: 1500
        ScrollBar.vertical: C.ScrollBar { id: bar }

        // Shows the newest message unless someone is reading further up
        property bool atNewest: true
        readonly property bool reads: mover.focused !== null && mover.scrollerOf(mover.focused) === list
        function toNewest() {
            if (atNewest)
                positionViewAtEnd();
        }
        onCountChanged: Qt.callLater(toNewest)
        onHeightChanged: Qt.callLater(toNewest)
        onContentHeightChanged: if (!moving && !reads) Qt.callLater(toNewest)
        onContentYChanged: {
            if (moving || bar.pressed)
                wandered = true;
            if (!place && (moving || bar.pressed || reads))
                noteEnd();
            look.restart();
            if (contentY - originY < 160)
                Qt.callLater(wantOlder);
        }
        // Whoever is on a message further up keeps it, however near the end that is
        function noteEnd() {
            const message = reads ? messageAround(mover.focused) : null;
            atNewest = contentY + height > originY + contentHeight - 40
                && (!message || page.social.messages.indexOf(message.messageId) === count - 1);
        }

        // Rows get their real heights only once they are laid out, which can leave the control with the focus, or
        // everything, out of view. Not while somebody scrolls away from it with a mouse.
        property bool wandered: false
        property int looks: 0
        readonly property Item held: mover.focused
        onHeldChanged: {
            wandered = false;
            looks = 0;
            if (reads && !place)
                noteEnd();
            look.restart();
        }
        Timer {
            id: look
            interval: 40
            onTriggered: list.lookForFocus()
        }
        function lookForFocus() {
            if (moving || bar.pressed || !held || count === 0)
                return;
            if (mover.scrolling) {
                look.restart();
                return;
            }
            returnToBounds();
            if (wandered || !(reads || held === headerItem.button))
                return;
            const at = held.mapToItem(list, 0, 0).y;
            if ((at + Math.min(held.height, 24) <= height && at + held.height >= Math.min(held.height, 24)) || ++looks > 20) {
                looks = 0;
                return;
            }
            mover.reveal(held);
            look.restart();
        }

        // To the message before or after one, which may not be laid out yet
        function leave(bubble, step, event) {
            const next = page.social.messages.indexOf(bubble.messageId) + step;
            if (next < 0 || next >= count)
                return;
            event.accepted = true;
            let item = itemAtIndex(next);
            if (!item) {
                positionViewAtIndex(next, ListView.Contain);
                forceLayout();
                item = itemAtIndex(next);
            }
            if (item)
                mover.take(item.focusEntry);
        }

        // Reaching the top, or nothing to scroll yet, asks for what came before
        function wantOlder() {
            if (page.here && count > 0 && contentY - originY < 160 && page.social.olderFailure.length === 0 && (reads || moving || bar.pressed || contentHeight < height))
                page.social.loadOlder();
        }

        header: Item {
            width: ListView.view.width
            readonly property bool shows: page.here && page.social.loaded && !page.social.complete && list.count > 0
            height: shows ? 58 : 0
            visible: shows
            readonly property Item button: olderButton
            C.GlassButton {
                id: olderButton
                objectName: "Earlier"
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(implicitWidth, parent.width - 24)
                y: 4
                text: page.social.readingOlder ? qsTr("Loading earlier messages")
                    : page.social.olderFailure ? qsTr("Couldn't load earlier messages. Try again.") : qsTr("Earlier messages")
                // The page's buttons are no place to wait for earlier messages
                Keys.onUpPressed: (event) => event.accepted = page.social.readingOlder
                onClicked: page.social.loadOlder()
            }
        }

        // What comes in above mustn't move what is being read: the first message in view keeps its place, and the
        // focus its message. From the button for earlier messages it goes on to the newest of them.
        property var place: null
        function messageAround(item) {
            while (item && item.messageId === undefined)
                item = item.parent;
            return item;
        }
        function keepPlace() {
            place = null;
            if (count === 0) {
                atNewest = true;
                return;
            }
            const kept = {shown: "", offset: 0, focus: "", item: mover.focused, oldest: "", follows: false};
            for (let y = 0; y < height && !kept.shown; y += 8) {
                const item = itemAt(width / 2, contentY + y);
                if (item) {
                    kept.shown = item.messageId;
                    kept.offset = item.y - contentY;
                }
            }
            const focused = reads ? messageAround(mover.focused) : null;
            if (focused) {
                kept.focus = focused.messageId;
                // On the newest message it goes on to the new ones
                kept.follows = atNewest && page.social.messages.indexOf(kept.focus) === count - 1;
            }
            else if (mover.focused === headerItem.button)
                kept.oldest = page.social.messages.idAt(0);
            place = kept;
        }
        function putAt(kept) {
            for (let tries = 0; tries < 4; ++tries) {
                forceLayout();
                const item = itemAtIndex(page.social.messages.indexOf(kept.shown));
                const off = item ? item.y - contentY - kept.offset : 0;
                if (Math.abs(off) < 1)
                    return;
                contentY += off;
            }
        }
        function restorePlace() {
            const kept = place;
            place = null;
            if (!kept)
                return;
            mover.still();
            forceLayout();
            if (kept.follows && page.social.messages.indexOf(kept.focus) >= 0) {
                positionViewAtEnd();
                const newest = itemAtIndex(count - 1);
                if (newest)
                    mover.take(newest.focusEntry);
                return;
            }
            const at = page.social.messages.indexOf(kept.shown);
            if (at < 0)
                atNewest = true;
            else if (!atNewest) {
                positionViewAtIndex(at, ListView.Beginning);
                putAt(kept);
                // The rows above get their real heights once they are laid out
                Qt.callLater(putAt, kept);
            }
            const next = kept.oldest ? Math.max(0, page.social.messages.indexOf(kept.oldest) - 1) : page.social.messages.indexOf(kept.focus);
            if (next < 0 || (!kept.oldest && mover.focused === kept.item && messageAround(kept.item)))
                return;
            const item = itemAtIndex(next);
            if (item)
                mover.take(item.focusEntry);
        }
        Connections {
            target: page.here ? page.social.messages : null
            function onMerging() { list.keepPlace(); }
            function onMerged() { list.restorePlace(); }
        }

        // What hasn't reached PlayStation Network, after everything that has
        footer: Column {
            width: ListView.view.width
            topPadding: unsent.count > 0 ? 10 : 0
            spacing: 10
            Repeater {
                id: unsent
                model: page.here ? page.social.unsent : []
                UnsentReply {
                    required property var modelData
                    width: list.width
                    reply: modelData
                    hidden: page.hidden
                    onAgain: page.social.sendAgain(modelData.id)
                    onAnyway: page.social.sendAnyway(modelData.id)
                    onDiscard: page.social.discard(modelData.id)
                }
            }
        }

        delegate: ChatBubble {
            width: ListView.view.width
            hidden: page.hidden
            view: list
            onLinkChosen: (link) => page.askAboutLink(link)
            onPassed: (step, event) => list.leave(this, step, event)
        }
    }

    ColumnLayout {
        id: reply
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        visible: page.here
        spacing: 8
        // Coming down from the messages starts with the field, whatever side they are on
        readonly property bool focusGroup: true
        readonly property Item focusEntry: field

        Label {
            Layout.fillWidth: true
            readonly property int over: field.text.trim().length - page.social.longestText
            visible: over > 0
            textFormat: Text.PlainText
            text: qsTr("%1 characters too long").arg(over)
            font.pixelSize: Theme.fontCaption
            color: Theme.danger
        }
        // The messages from before are still there, but new ones couldn't be read
        RowLayout {
            Layout.fillWidth: true
            visible: !message.visible && page.social.readFailure.length > 0
            spacing: 12
            Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: page.failureText(page.social.readFailure)
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontCaption
                color: Theme.danger
            }
            C.GlassButton {
                objectName: "Reread"
                text: page.social.readFailure === "signIn" ? qsTr("Sign In") : qsTr("Try Again")
                onClicked: page.social.readFailure === "signIn" ? root.showSignIn(false) : page.social.refreshOpen()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            C.TextField {
                id: field
                Layout.fillWidth: true
                navigate: page.mover.move
                placeholderText: page.hidden || !page.social.title ? qsTr("Message") : qsTr("Message %1").arg(page.social.title)
                Accessible.name: placeholderText
                // Also what the keyboard for controllers types, which doesn't count as edited
                onTextChanged: if (page.here) page.social.draft = text

                // Done on that keyboard goes to Send; Return on a real one sends
                property bool withController: false
                onKeyboardChanged: if (keyboard) withController = true
                onAccepted: {
                    if (withController)
                        page.mover.take(sendButton);
                    else
                        page.sendReply(true);
                    withController = false;
                }
                onEditingFinished: withController = false
            }
            C.GlassButton {
                id: sendButton
                objectName: "Send"
                prominent: page.social.canSend
                // Stays in reach without a text, and while one is sent, so it never drops the focus
                opacity: page.social.canSend ? 1 : 0.5
                iconName: "send"
                text: page.social.sending ? qsTr("Sending") : qsTr("Send")
                onClicked: page.sendReply(false)
            }
        }
    }

    function sendReply(typing) {
        if (social.canSend) {
            social.send();
            list.atNewest = true;
            Qt.callLater(list.toNewest);
            // On to the next one
            mover.take(field);
        }
        if (typing)
            Qt.callLater(field.startTyping, false);
    }

    Connections {
        target: page.social
        function onDraftChanged() {
            if (page.here && field.text !== page.social.draft)
                field.text = page.social.draft;
        }
    }
}
