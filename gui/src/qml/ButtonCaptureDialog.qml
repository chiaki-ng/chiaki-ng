import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

Dialog {
    id: root
    property string captureText: qsTr("Press any button to map or click close")
    property bool comboRecording: false
    property bool resetFocus: true
    property Item restoreFocusItem: null

    signal captured(int value, string physicalButton)

    focus: false
    parent: Overlay.overlay
    x: Math.round((Chiaki.window.width - width) / 2)
    y: Math.round((Chiaki.window.height - height) / 2)
    title: qsTr("Button Capture")
    modal: true
    standardButtons: Dialog.Close
    closePolicy: Popup.CloseOnPressOutside

    onOpened: {
        if (comboRecording)
            Chiaki.beginComboRecording();
        else
            Chiaki.controllerMappingSelectButton();
        label.forceActiveFocus(Qt.TabFocusReason);
        console.log("ButtonCaptureDialog opened, comboRecording:", comboRecording,
                    "geometry:", x, y, width, height,
                    "overlay:", parent.width, parent.height,
                    "window:", Chiaki.window.width, Chiaki.window.height);
    }
    onClosed: {
        if (comboRecording)
            Chiaki.controllerMappingQuit();
        else
            Chiaki.controllerMappingButtonQuit();
        if (resetFocus) {
            if (restoreFocusItem)
                restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
        } else {
            resetFocus = true;
        }
        label.focus = false;
        focus = false;
        console.log("ButtonCaptureDialog closed");
    }
    Material.roundedScale: Material.MediumScale

    function show(opts) {
        restoreFocusItem = opts.restoreFocusItem || null;
        resetFocus = true;
        open();
    }

    Label {
        Layout.preferredWidth: 400
        id: label
        text: root.captureText
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape) {
            close();
            event.accepted = true;
        }
    }
    Keys.onReleased: event => {
        event.accepted = true;
    }

    Connections {
        target: Chiaki

        function onControllerMappingButtonSelected(pressedButton) {
            if (!root.opened || root.comboRecording)
                return;

            // pressedButton is "b<N>", "a<N>" or "h<N>.<v>"
            let value = 0;
            const mapping = Chiaki.currentControllerMapping;
            for (let i = 0; i < mapping.length; i++) {
                const bindings = mapping[i].physicalButton;
                let matches = bindings.indexOf(pressedButton) >= 0;
                const axisMatch = pressedButton.match(/^[+-]a(\d+)$/);
                if (!matches && axisMatch) {
                    matches = bindings.indexOf("a" + axisMatch[1]) >= 0
                        || bindings.indexOf("~a" + axisMatch[1]) >= 0;
                }
                if (matches) {
                    value = mapping[i].buttonValue;
                    break;
                }
            }
            if (value > 0) {
                root.captured(value, pressedButton);
                root.close();
            } else {
                // Fallback for controllers without a complete SDL mapping.
                if (pressedButton.startsWith("b")) {
                    value = 1 << parseInt(pressedButton.slice(1));
                } else if (pressedButton.startsWith("h")) {
                    const parts = pressedButton.slice(1).split(".");
                    const hatValue = parseInt(parts[1]);
                    const hatButtonValues = {
                        1: 1 << 6, // D-Pad Up
                        2: 1 << 5, // D-Pad Right
                        4: 1 << 7, // D-Pad Down
                        8: 1 << 4  // D-Pad Left
                    };
                    value = hatButtonValues[hatValue] || 0;
                }
                if (value > 0) {
                    root.captured(value, pressedButton);
                    root.close();
                } else {
                    console.warn("ButtonCaptureDialog: physical input has no logical SDL mapping:", pressedButton);
                }
            }
        }

        function onComboControllerButtonSelected(value) {
            if (!root.opened || !root.comboRecording)
                return;
            console.log("ButtonCaptureDialog: captured logical combo button", value);
            root.captured(value, "SDL controller button");
            root.close();
        }
    }
}