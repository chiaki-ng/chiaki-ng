import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

import org.streetpea.chiaking

// A question or message over the screen. Its buttons are focus stops; it opens on firstButton, and focus goes
// back to restoreFocusItem when it closes.
Dialog {
    id: dialog
    property alias text: label.text
    property Item restoreFocusItem
    property Item firstButton
    // Set by an answer that opens something of its own, which then has the focus
    property bool answered: false
    default property alias buttons: row.data
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    padding: 28
    topPadding: 8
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
        answered = false;
        leaving = false;
    }
    onAboutToHide: leaving = true
    onOpened: if (firstButton) firstButton.forceActiveFocus(Qt.TabFocusReason)
    onClosed: {
        root.lastBack = Date.now();
        if (!answered)
            restoreFocus();
    }

    // A page that comes up behind the dialog takes the focus, as one does after a sign-in. It belongs here until
    // the dialog closes, and then there.
    property bool leaving: false
    readonly property Item windowFocus: row.Window.activeFocusItem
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

    Overlay.modal: Rectangle { color: Theme.dimHeavy }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.motionFast }
        NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.motionFast; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.motionFast }
    }

    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.sheet
        border.width: 1
        border.color: Theme.edge
    }

    header: Text {
        text: dialog.title
        textFormat: Text.PlainText
        visible: text.length > 0
        leftPadding: 28
        rightPadding: 28
        topPadding: 26
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        font.pixelSize: Theme.fontHeadline - 2
        font.weight: Font.DemiBold
        color: Theme.text
    }

    contentItem: ColumnLayout {
        spacing: 26
        Text {
            id: label
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.preferredWidth: Math.min(implicitWidth, 620, root.width - 120)
            Layout.alignment: Qt.AlignHCenter
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            lineHeight: 1.15
            font.pixelSize: Theme.fontBody
            color: Theme.secondaryText
        }
        Row {
            id: row
            Layout.alignment: Qt.AlignHCenter
            spacing: 14
            // Along the buttons; nothing behind the dialog sees the arrows
            Keys.onPressed: (event) => {
                const back = event.key === Qt.Key_Left || event.key === Qt.Key_Up;
                if (!back && event.key !== Qt.Key_Right && event.key !== Qt.Key_Down)
                    return;
                event.accepted = true;
                const shown = row.children.filter(child => child.visible && child.enabled && child.activeFocusOnTab);
                const next = shown[shown.findIndex(child => child.activeFocus) + (back ? -1 : 1)];
                if (next)
                    next.forceActiveFocus(Qt.TabFocusReason);
            }
        }
    }
}
