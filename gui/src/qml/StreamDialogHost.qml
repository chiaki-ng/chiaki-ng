import QtQuick

import org.streetpea.chiaking

// Puts a question or a settings dialog over the stream: in the picture with Vulkan, in a window of
// its own with OpenGL. StreamLayers gives it the focus.
Item {
    id: host
    required property Item streamView
    property alias name: layer.name
    property bool separate: false
    property Component content
    property bool shown: false
    // Settings of the picture leave it to be seen, and lie below questions
    property bool settings: false
    readonly property Item item: separate ? windowLoader.item : inlineLoader.item
    signal opened()
    anchors.fill: parent
    z: layer.rank * 1000 + layer.order

    function open() {
        if (shown)
            return;
        shown = true;
        opened();
    }

    function close() {
        shown = false;
    }

    StreamLayer {
        id: layer
        layers: host.streamView.layers
        open: host.shown
        rank: host.settings ? 3 : 4
        window: host.separate ? dialogWindow : null
        scope: host.separate ? windowLoader : inlineScope
        focusInitial: () => host.item.focusInitialItem()
    }

    FocusScope {
        id: inlineScope
        anchors.fill: parent
        visible: host.shown && !host.separate
        enabled: layer.onTop
        Rectangle {
            anchors.fill: parent
            color: host.settings ? "transparent" : Theme.dimHeavy
        }
        // Nothing behind may be clicked
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onWheel: {}
        }
        Loader {
            id: inlineLoader
            anchors.horizontalCenter: parent.horizontalCenter
            y: host.settings ? (item && item.atBottom ? parent.height - height - 24 : 24) : Math.round((parent.height - height) / 2)
            active: host.shown && !host.separate
            sourceComponent: host.content
        }
    }

    Window {
        id: dialogWindow
        visible: host.shown && host.separate
        flags: Qt.Dialog | Qt.FramelessWindowHint
        color: Theme.base
        transientParent: Chiaki.window
        modality: Qt.ApplicationModal
        width: windowLoader.item ? windowLoader.item.implicitWidth : 460
        height: windowLoader.item ? windowLoader.item.implicitHeight : 220
        x: transientParent ? Math.round(transientParent.x + (transientParent.width - width) / 2) : 0
        y: transientParent ? Math.round(transientParent.y + (host.settings ? 24 : (transientParent.height - height) / 2)) : 0
        onActiveChanged: if (active && layer.onTop && windowLoader.item && !activeFocusItem) windowLoader.item.focusInitialItem()

        // The app's window doesn't see the keyboard's shortcut while this one is in front
        Shortcut {
            sequence: "Ctrl+O"
            onActivated: host.streamView.toggleMenu()
        }

        Loader {
            id: windowLoader
            anchors.fill: parent
            focus: true
            enabled: layer.onTop
            active: host.shown && host.separate
            sourceComponent: host.content
        }
    }
}
