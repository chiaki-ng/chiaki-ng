import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

CheckBox {
    id: control
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false
    font.pixelSize: Theme.fontCallout
    leftInset: -2
    rightInset: -8

    background: Rectangle {
        radius: 10
        color: parent.visualFocus ? Theme.controlFocus : "transparent"
        border.width: parent.visualFocus ? 2 : 0
        border.color: Theme.accent
    }

    indicator: Rectangle {
        x: control.text ? control.leftPadding : control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        implicitWidth: 22
        implicitHeight: 22
        radius: 6
        color: control.checked ? Theme.accent : Theme.control
        border.width: control.checked ? 0 : 1
        border.color: Qt.rgba(1, 1, 1, 0.3)
        opacity: control.enabled ? 1 : 0.45
        Icon {
            anchors.centerIn: parent
            visible: control.checked
            name: "check"
            size: 16
            color: Theme.accentText
        }
    }

    Keys.onPressed: (event) => {
        switch (event.key) {
        case Qt.Key_Up:
            if (!firstInFocusChain) {
                let item = nextItemInFocusChain(false);
                if (item)
                    item.forceActiveFocus(Qt.TabFocusReason);
                if(!sendOutput)
                    event.accepted = true;
            }
            break;
        case Qt.Key_Down:
            if (!lastInFocusChain) {
                let item = nextItemInFocusChain();
                if (item)
                    item.forceActiveFocus(Qt.TabFocusReason);
                if(!sendOutput)
                    event.accepted = true;
            }
            break;
        case Qt.Key_Return:
            if (visualFocus) {
                // toggle() doesn't emit toggled, which most boxes save their setting from
                toggle();
                toggled();
                clicked();
            }
            event.accepted = true;
            break;
        }
    }
}
