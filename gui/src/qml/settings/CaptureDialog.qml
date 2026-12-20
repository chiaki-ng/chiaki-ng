import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

// Waits for a key or a button, and gives up by itself so that nobody is stuck without a mouse
Dialog {
    id: dialog
    property string message
    property int seconds: 10
    property int secondsLeft: seconds
    signal keyReleased(var event)

    // What QmlController marks its keys with
    function fromController(event) {
        return event.nativeScanCode === Chiaki.controllerScanCode;
    }

    parent: Overlay.overlay
    x: Math.round((root.width - width) / 2)
    y: Math.round((root.height - height) / 2)
    width: 560
    modal: true
    focus: false
    standardButtons: Dialog.Cancel
    closePolicy: Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: Theme.dimHeavy }
    Material.roundedScale: Material.MediumScale
    Material.background: "#18222f"
    onAboutToShow: secondsLeft = seconds
    onOpened: label.forceActiveFocus(Qt.TabFocusReason)
    onClosed: {
        label.focus = false;
        Qt.callLater(showFocus);
    }

    // Closing gives the focus back in a way that doesn't show it
    function showFocus() {
        const item = root.Window.window?.activeFocusItem;
        if (item?.focusReason !== undefined)
            item.focusReason = Qt.TabFocusReason;
    }

    Timer {
        interval: 1000
        repeat: true
        running: dialog.opened
        onTriggered: {
            if (--dialog.secondsLeft <= 0)
                dialog.close();
        }
    }

    Column {
        width: parent.width
        spacing: 12
        Label {
            textFormat: Text.PlainText
            id: label
            width: parent.width
            wrapMode: Text.Wrap
            text: dialog.message
            Keys.onPressed: (event) => event.accepted = true
            Keys.onReleased: (event) => {
                event.accepted = true;
                dialog.keyReleased(event);
            }
        }
        Label {
            textFormat: Text.PlainText
            text: qsTr("Closes in %1 s").arg(dialog.secondsLeft)
            color: Theme.secondaryText
            font.pixelSize: Theme.fontCaption
        }
    }
}
