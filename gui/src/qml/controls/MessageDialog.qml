import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Effects
import QtQuick.Layouts

import org.streetpea.chiaking

import "." as C

// A question or message over the screen. Its buttons are focus stops; it opens on firstButton, and focus goes
// back to restoreFocusItem when it closes.
Dialog {
    id: dialog
    property alias text: label.text
    property Item restoreFocusItem
    property Item firstButton
    // Set by an answer that opens something of its own, which then has the focus
    property bool answered: false
    default property alias buttons: buttonRow.data
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    padding: 32
    topPadding: title.length > 0 ? 18 : 32
    // As wide as its text and buttons need, between these
    property int widest: 440
    width: Math.min(root.width - 48, widest, Math.max(320, title.length > 0 ? header.implicitWidth : 0, label.implicitWidth + 64, buttonRow.across + 64))
    closePolicy: Popup.CloseOnEscape

    function restoreFocus() {
        const item = restoreFocusItem;
        restoreFocusItem = null;
        if (item && typeof item.restoreFocus === "function")
            item.restoreFocus();
        else if (item && item.visible && item.enabled)
            item.forceActiveFocus(Qt.TabFocusReason);
        else
            root.focusScreen();
    }

    onAboutToShow: {
        reader.contentY = 0;
        answered = false;
        leaving = false;
    }
    onAboutToHide: leaving = true

    // Questions asked while this one is open wait for it; each is a function that fills the dialog in
    property var waiting: []
    function ask(fill) {
        if (visible) {
            waiting.push(fill);
            return;
        }
        fill();
        restoreFocusItem = root.Window.window.activeFocusItem;
        open();
    }
    function askNext() {
        if (visible || waiting.length === 0)
            return;
        ask(waiting.shift());
    }

    // Counted, so that what can't come up behind a question waits for it
    property bool counted: false
    onVisibleChanged: count(visible)
    Component.onDestruction: count(false)
    function count(open) {
        if (open === counted)
            return;
        counted = open;
        root.openQuestions += open ? 1 : -1;
    }
    onOpened: if (firstButton) firstButton.forceActiveFocus(Qt.TabFocusReason)
    onClosed: {
        root.lastBack = Date.now();
        if (!answered)
            restoreFocus();
        Qt.callLater(askNext);
    }

    // A page that comes up behind the dialog takes the focus, as one does after a sign-in. It belongs here until
    // the dialog closes, and then there.
    property bool leaving: false
    readonly property Item windowFocus: buttonRow.Window.activeFocusItem
    onWindowFocusChanged: {
        if (!visible || leaving || !windowFocus)
            return;
        for (let item = windowFocus; item; item = item.parent) {
            if (item === parent)
                return;
        }
        Qt.callLater(() => {
            if (!visible || leaving || activeFocus)
                return;
            // Where that page wants it, not where it was before
            restoreFocusItem = null;
            (firstButton || contentItem).forceActiveFocus(Qt.TabFocusReason);
        });
    }

    Overlay.modal: Rectangle { color: Theme.dimLight }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.motionFast }
        NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.motionFast; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.motionFast }
    }

    background: Rectangle {
        radius: Theme.radiusModal
        color: Theme.sheet
        border.width: 1
        border.color: Theme.edgeHover
        layer.enabled: true
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: "black"
            shadowOpacity: 0.55
            shadowBlur: 1
            blurMax: 48
            shadowVerticalOffset: 14
        }
    }

    header: Text {
        text: dialog.title
        textFormat: Text.PlainText
        visible: text.length > 0
        leftPadding: 32
        rightPadding: 32
        topPadding: 30
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        font.pixelSize: Theme.fontHeadline - 2
        font.weight: Font.DemiBold
        color: Theme.text
    }

    contentItem: ColumnLayout {
        spacing: 24
        // Scrolls when it is too long for the window, so the buttons stay in view
        Item {
            id: textPlace
            readonly property real room: root.height - 48 - dialog.topPadding - dialog.bottomPadding - (dialog.title.length > 0 ? dialog.header.height : 0) - buttonRow.height - 28
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(label.implicitHeight, Math.max(60, room))
            visible: label.text.length > 0
            implicitWidth: label.implicitWidth
            Flickable {
                id: reader
                readonly property bool scrolls: contentHeight > height + 1
                function scroll(down) {
                    contentY = Math.max(0, Math.min(contentHeight - height, contentY + (down ? 1 : -1) * Math.max(48, height * 0.6)));
                }
                // The bar is beside the text, which keeps its width
                anchors.fill: parent
                anchors.rightMargin: -16
                contentHeight: label.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                interactive: scrolls
                clip: scrolls
                ScrollBar.vertical: C.ScrollBar { backdrop: Theme.sheet }
                Text {
                    id: label
                    textFormat: Text.PlainText
                    width: textPlace.width
                    horizontalAlignment: Text.AlignHCenter
                    // An address has no spaces to break at
                    wrapMode: Text.Wrap
                    lineHeight: 1.15
                    font.pixelSize: Theme.fontBody
                    color: Theme.secondaryText
                }
            }
        }
        // Beside each other, or under each other when they don't fit
        Grid {
            id: buttonRow
            readonly property var shown: children.filter(child => child.visible && child.implicitWidth > 0)
            readonly property real across: shown.reduce((sum, child) => sum + child.width, 0) + (shown.length - 1) * spacing
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 4
            spacing: 12
            columns: across <= Math.min(dialog.widest, root.width - 48) - 64 ? Math.max(1, shown.length) : 1
            horizontalItemAlignment: Grid.AlignHCenter
            verticalItemAlignment: Grid.AlignVCenter
            // Along the buttons; nothing behind the dialog sees the arrows
            Keys.onPressed: (event) => {
                const back = event.key === Qt.Key_Left || event.key === Qt.Key_Up;
                if (!back && event.key !== Qt.Key_Right && event.key !== Qt.Key_Down)
                    return;
                event.accepted = true;
                const shown = buttonRow.children.filter(child => child.visible && child.enabled && child.activeFocusOnTab);
                const next = shown[shown.findIndex(child => child.activeFocus) + (back ? -1 : 1)];
                // Up and down are for a long text, unless the buttons are under each other
                const upright = event.key === Qt.Key_Up || event.key === Qt.Key_Down;
                if (reader.scrolls && upright && (buttonRow.columns > 1 || !next))
                    reader.scroll(!back);
                else if (next)
                    next.forceActiveFocus(Qt.TabFocusReason);
            }
        }
    }
}
