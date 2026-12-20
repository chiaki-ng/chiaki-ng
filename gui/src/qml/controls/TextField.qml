import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

TextField {
    id: control
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false
    // Takes what is typed as soon as it has the focus, and leaves Return and Escape to what is around it
    property bool typesAtOnce: false
    // Whether Cross opens the keyboard for controllers
    property bool controllerKeyboard: true
    // That keyboard while it is open
    property ControllerKeyboard keyboard: null
    readOnly: true
    // Set on pages that move focus by position: called with an arrow key in place of following the focus chain
    property var navigate: null
    implicitHeight: 44
    topInset: 0
    bottomInset: 0
    topPadding: 0
    bottomPadding: 0
    leftPadding: 16
    rightPadding: 16
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: Theme.fontCallout
    color: Theme.text
    opacity: enabled ? 1 : 0.45
    // The style's own one floats up onto the edge, so this draws it instead
    placeholderTextColor: "transparent"

    background: Rectangle {
        implicitWidth: 120
        implicitHeight: 44
        radius: 14
        // Brighter while it takes what is typed
        color: control.activeFocus && !control.readOnly ? Theme.controlHover : Theme.control
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? Theme.accent : Theme.edge
    }

    Text {
        anchors {
            fill: parent
            leftMargin: control.leftPadding
            rightMargin: control.rightPadding
        }
        visible: !control.text && !control.preeditText
        text: control.placeholderText
        textFormat: Text.PlainText
        font: control.font
        color: Theme.tertiaryText
        elide: Text.ElideRight
        horizontalAlignment: control.horizontalAlignment
        verticalAlignment: Text.AlignVCenter
    }

    onActiveFocusChanged: readOnly = !(activeFocus && typesAtOnce)
    onReadOnlyChanged: if (readOnly) closeKeyboard()
    onVisibleChanged: if (!visible) closeKeyboard()

    // With the controller's keyboard, unless Steam has one of its own
    function startTyping(withController) {
        readOnly = false;
        Qt.inputMethod.show();
        if (withController && controllerKeyboard && !Chiaki.settings.steamKeyboard && !keyboard) {
            keyboard = keyboardComponent.createObject(control, {field: control, digits: (inputMethodHints & Qt.ImhDigitsOnly) !== 0});
            keyboard.open();
        }
    }

    function closeKeyboard() {
        const closing = keyboard;
        if (!closing)
            return;
        keyboard = null;
        closing.close();
        closing.destroy();
    }

    // As Return and Escape on a real keyboard do
    function stopTyping(done) {
        closeKeyboard();
        if (!typesAtOnce)
            readOnly = true;
        if (done && !acceptableInput)
            return;
        if (done)
            accepted();
        editingFinished();
    }

    Component {
        id: keyboardComponent
        ControllerKeyboard {
            onFinished: (done) => control.stopTyping(done)
        }
    }

    // Without a controller the field is left as it is, for a real keyboard
    Connections {
        target: Chiaki
        enabled: control.keyboard !== null
        function onControllersChanged() {
            if (Chiaki.controllers.length === 0)
                control.closeKeyboard();
        }
    }

    Keys.onPressed: (event) => {
        const fromController = event.nativeScanCode === Chiaki.controllerScanCode;
        if (keyboard && fromController) {
            event.accepted = true;
            keyboard.press(event.key);
            return;
        }
        if (navigate && readOnly && event.key >= Qt.Key_Left && event.key <= Qt.Key_Down) {
            navigate(event.key);
            event.accepted = true;
            return;
        }
        switch (event.key) {
        case Qt.Key_Up:
            if (!firstInFocusChain && readOnly) {
                let item = nextItemInFocusChain(false);
                if (item)
                    item.forceActiveFocus(Qt.TabFocusReason);
                if(!sendOutput)
                    event.accepted = true;
            }
            break;
        case Qt.Key_Down:
            if (!lastInFocusChain && readOnly) {
                let item = nextItemInFocusChain();
                if (item)
                    item.forceActiveFocus(Qt.TabFocusReason);
                if(!sendOutput)
                    event.accepted = true;
            }
            break;
        case Qt.Key_Return:
            if (readOnly || (fromController && controllerKeyboard && (!Chiaki.settings.steamKeyboard || (typesAtOnce && !Qt.inputMethod.visible)))) {
                startTyping(fromController);
                event.accepted = true;
            } else if (!typesAtOnce) {
                readOnly = true;
            }
            break;
        case Qt.Key_Escape:
            if (!readOnly && (keyboard || !typesAtOnce)) {
                stopTyping(false);
                event.accepted = true;
            }
            break;
        }
    }

    MouseArea {
        anchors.fill: parent
        enabled: parent.readOnly
        onClicked: {
            parent.forceActiveFocus(Qt.TabFocusReason);
            parent.startTyping(false);
        }
    }
}
