import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C
import "Ago.js" as Ago

// The account's conversations, most recently changed first. What was written shows only inside one.
PageScaffold {
    id: page
    title: qsTr("Messages")
    subtitle: page.social.listFailure.length > 0 && page.shown.length > 0 ? page.failureText(page.social.listFailure) : ""

    readonly property var social: Chiaki.social.messages

    function failureText(failure) {
        switch (failure) {
        case "signIn": return qsTr("Sign in to PlayStation Network again to read messages.");
        case "slowDown": return qsTr("PlayStation Network asked to slow down. Try again in a moment.");
        default: return qsTr("Couldn't load your conversations. Try again.");
        }
    }

    // Closing a conversation reads the list again by itself
    StackView.onActivated: {
        social.listShown = true;
        Chiaki.social.friends.loadPictures();
        enterList(list, message);
    }
    StackView.onDeactivating: social.listShown = false
    Component.onDestruction: social.listShown = false

    // New rows take the place of the old, so the focus goes back to the same conversation
    property var shown: []
    Component.onCompleted: shown = social.conversations
    function follow() {
        if (JSON.stringify(shown) === JSON.stringify(social.conversations))
            return;
        const key = focusedKey;
        const first = shown.length === 0;
        const row = key ? mover.focused : null;
        const inView = row && row.y + row.height > list.contentY && row.y < list.contentY + list.height;
        const place = list.contentY;
        mover.still();
        shown = social.conversations;
        if (first) {
            enterList(list, message);
            return;
        }
        list.forceLayout();
        list.contentY = Math.max(0, Math.min(place, list.contentHeight - list.height));
        if (!key)
            return;
        // The focus goes along with a row that was seen. Another one was left by scrolling, which mustn't jump back.
        const at = inView ? shown.findIndex(conversation => conversation.key === key) : -1;
        if (at >= 0)
            list.positionViewAtIndex(at, ListView.Contain);
        list.forceLayout();
        mover.take(at >= 0 ? list.itemAtIndex(at) : list.itemAt(list.width / 2, list.contentY + list.height / 2) || list.itemAtIndex(0));
    }
    readonly property string focusedKey: mover.focused && mover.focused.conversation ? mover.focused.conversation.key : ""

    Connections {
        target: page.social
        // Someone signed in while this page was open
        function onAvailableChanged() {
            if (page.social.available && page.social.listShown)
                page.social.refresh();
        }
        function onConversationsChanged() { page.follow(); }
        function onListingChanged() {
            if (!page.social.listing && page.shown.length === 0)
                page.enterList(list, message);
        }
    }

    actions: [
        C.GlassButton {
            visible: page.social.available
            iconName: "refresh"
            text: page.width < 760 ? "" : qsTr("Refresh")
            Accessible.name: qsTr("Refresh")
            onClicked: page.social.refresh()
        }
    ]

    PageMessage {
        id: message
        anchors.centerIn: parent
        visible: page.shown.length === 0
        busy: page.social.available && !page.social.listed && page.social.listFailure.length === 0
        failed: page.social.listFailure.length > 0
        iconName: "message"
        text: !page.social.available ? qsTr("Sign in with a QR code to see messages.")
            : failed ? page.failureText(page.social.listFailure)
            : busy ? qsTr("Loading messages") : qsTr("No conversations yet.")
        buttonText: !page.social.available || page.social.listFailure === "signIn" ? qsTr("Sign In") : failed ? qsTr("Try Again") : ""
        onClicked: !page.social.available || page.social.listFailure === "signIn" ? root.showSignIn(false) : page.social.refresh()
    }

    ListView {
        id: list
        anchors.fill: parent
        visible: page.shown.length > 0
        clip: true
        spacing: 10
        model: page.shown
        keyNavigationEnabled: false
        cacheBuffer: 1000
        ScrollBar.vertical: C.ScrollBar {}
        delegate: ConversationRow {
            required property var modelData
            conversation: modelData
            width: ListView.view.width
            onClicked: root.showConversation(modelData.group, modelData.thread, modelData.title)
        }
    }
}
