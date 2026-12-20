import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// The tabs of a settings dialog on a glass capsule, as the rest of the app's tab strips, with the buttons
// that switch them
TabBar {
    id: tabs
    required property Item dialog
    property var names: []
    readonly property bool hintsShown: Chiaki.controllers.length > 0
    anchors {
        top: parent.top
        left: parent.left
        right: parent.right
        topMargin: 6
        leftMargin: 28
        rightMargin: 28
    }
    leftPadding: hintsShown ? 40 : 6
    rightPadding: leftPadding

    function handleKey(event) {
        if (event.modifiers)
            return;
        // An open list has the keys
        for (let item = Window.window.activeFocusItem; item && item !== dialog; item = item.parent) {
            if (item.popup?.visible) {
                event.accepted = event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown;
                return;
            }
        }
        switch (event.key) {
        case Qt.Key_PageUp:
            decrementCurrentIndex();
            event.accepted = true;
            break;
        case Qt.Key_PageDown:
            incrementCurrentIndex();
            event.accepted = true;
            break;
        }
    }

    background: Rectangle {
        radius: Theme.radiusMedium
        color: Theme.control
        border.width: 1
        border.color: Theme.edge

        Image {
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            visible: tabs.hintsShown
            opacity: tabs.currentIndex > 0 ? 1 : 0.35
            width: 28
            height: 28
            sourceSize: Qt.size(56, 56)
            source: "qrc:/icons/l1.svg"
        }
        Image {
            x: parent.width - width - 8
            anchors.verticalCenter: parent.verticalCenter
            visible: tabs.hintsShown
            opacity: tabs.currentIndex < tabs.count - 1 ? 1 : 0.35
            width: 28
            height: 28
            sourceSize: Qt.size(56, 56)
            source: "qrc:/icons/r1.svg"
        }
    }

    Repeater {
        model: tabs.names
        TabButton {
            required property string modelData
            text: modelData
            focusPolicy: Qt.NoFocus
            font.pixelSize: Theme.fontCallout
            leftPadding: 4
            rightPadding: 4
        }
    }
}
