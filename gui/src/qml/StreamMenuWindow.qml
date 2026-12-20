import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Window

import org.streetpea.chiaking

Window {
    id: streamMenuWindow

    // Slides in when shown and goes away once it has slid out
    property bool shown: false
    property int shownY: 0
    readonly property Item menuItem: menu

    signal closeRequested()
    signal toggleRequested()
    signal displaySettingsRequested()
    signal placeboSettingsRequested()
    signal markerRequested()
    signal mainViewRequested()
    signal reconnectRequested(var changes)

    visible: shown || slide.running
    y: shown ? shownY : shownY + height
    property bool menuOpen: shown
    flags: Qt.Tool | Qt.FramelessWindowHint
    color: "transparent"
    modality: Qt.NonModal

    function focusInitialItem() {
        menu.focusInitialItem();
    }

    onActiveChanged: if (active && shown && !activeFocusItem) focusInitialItem()

    Shortcut {
        sequence: "Ctrl+O"
        onActivated: streamMenuWindow.toggleRequested()
    }

    Behavior on y {
        NumberAnimation {
            id: slide
            duration: 250
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.base
    }

    StreamMenu {
        id: menu
        anchors.fill: parent
        focus: true
        enabled: streamMenuWindow.shown
        open: streamMenuWindow.menuOpen
        onCloseRequested: streamMenuWindow.closeRequested()
        onDisplaySettingsRequested: streamMenuWindow.displaySettingsRequested()
        onPlaceboSettingsRequested: streamMenuWindow.placeboSettingsRequested()
        onMarkerRequested: streamMenuWindow.markerRequested()
        onMainViewRequested: streamMenuWindow.mainViewRequested()
        onReconnectRequested: (changes) => streamMenuWindow.reconnectRequested(changes)
    }
}
