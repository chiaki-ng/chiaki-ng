import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

CheckBox {
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false
    leftInset: -2
    rightInset: -8

    background: Rectangle {
        radius: 10
        color: parent.visualFocus ? Theme.control : "transparent"
        border.width: parent.visualFocus ? 2 : 0
        border.color: Theme.accent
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
