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
    leftPadding: hintsShown ? Math.max(leftHint.width, rightHint.width) + 20 : 6
    rightPadding: leftPadding
    // Names that don't all fit keep their length, and the strip scrolls to the chosen one
    property real namesWidth: 0
    readonly property real extra: Math.max(0, (availableWidth - namesWidth - (names.length - 1) * spacing) / Math.max(1, names.length))
    contentWidth: namesWidth + (names.length - 1) * spacing
    Component.onCompleted: {
        contentItem.clip = true;
        // It would keep the first tab away from the edge, and so cut it
        contentItem.highlightRangeMode = ListView.NoHighlightRange;
    }
    onAvailableWidthChanged: Qt.callLater(showCurrent)

    function measure() {
        let sum = 0;
        for (let i = 0; i < count; ++i)
            sum += itemAt(i).implicitWidth;
        namesWidth = sum;
        Qt.callLater(showCurrent);
    }

    // The strip moves while the names are still being measured
    function showCurrent() {
        contentItem.forceLayout();
        if (currentIndex <= 0)
            contentItem.contentX = contentItem.originX;
        else
            contentItem.positionViewAtIndex(currentIndex, ListView.Contain);
    }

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

        ControllerHint {
            id: leftHint
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            opacity: tabs.currentIndex > 0 ? 1 : 0.35
            button: "L1"
        }
        ControllerHint {
            id: rightHint
            x: parent.width - width - 10
            anchors.verticalCenter: parent.verticalCenter
            opacity: tabs.currentIndex < tabs.count - 1 ? 1 : 0.35
            button: "R1"
        }
    }

    Repeater {
        model: tabs.names
        TabButton {
            required property string modelData
            text: modelData
            focusPolicy: Qt.NoFocus
            font.pixelSize: Theme.fontCallout
            leftPadding: 8
            rightPadding: 8
            width: implicitWidth + tabs.extra
            onImplicitWidthChanged: tabs.measure()
            Component.onCompleted: tabs.measure()
        }
    }
}
