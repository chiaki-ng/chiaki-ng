import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "../controls" as C

// Waits for a key or a button, and gives up by itself so that nobody is stuck without a mouse
C.MessageDialog {
    id: dialog
    property string message
    property int seconds: 10
    property int secondsLeft: seconds
    signal keyReleased(var event)

    // What QmlController marks its keys with
    function fromController(event) {
        return event.nativeScanCode === Chiaki.controllerScanCode;
    }

    text: message + "\n\n" + qsTr("Closes in %1 s").arg(secondsLeft)
    firstButton: catcher
    closePolicy: Popup.CloseOnPressOutside
    // The keys pressed here: the one that opened this is still held, and its release means nothing
    property var held: []
    onAboutToShow: {
        held = [];
        secondsLeft = seconds;
        restoreFocusItem = root.Window.window.activeFocusItem;
    }

    Timer {
        id: countdown
        interval: 1000
        repeat: true
        running: dialog.opened
        onTriggered: {
            if (--dialog.secondsLeft <= 0)
                dialog.close();
        }
    }

    // Has the focus and takes every key; only the mouse reaches the button
    Item {
        id: catcher
        Keys.onPressed: (event) => {
            event.accepted = true;
            if (!event.isAutoRepeat && !dialog.held.includes(event.key))
                dialog.held.push(event.key);
        }
        Keys.onReleased: (event) => {
            event.accepted = true;
            if (!event.isAutoRepeat && dialog.held.includes(event.key))
                dialog.keyReleased(event);
        }
    }
    C.GlassButton {
        implicitHeight: 48
        implicitWidth: 120
        focusPolicy: Qt.NoFocus
        text: qsTr("Cancel")
        onClicked: dialog.close()
    }
}
