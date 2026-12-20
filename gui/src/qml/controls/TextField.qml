import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

TextField {
    id: control
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    property bool sendOutput: false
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

    onActiveFocusChanged: {
        if (!activeFocus)
            readOnly = true;
    }

    Keys.onPressed: (event) => {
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
            if (readOnly) {
                readOnly = false;
                Qt.inputMethod.show();
                event.accepted = true;
            } else {
                readOnly = true;
            }
            break;
        case Qt.Key_Escape:
            if (!readOnly) {
                readOnly = true;
                editingFinished();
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
            parent.readOnly = false;
            Qt.inputMethod.show();
        }
    }
}
