import QtQuick

import org.streetpea.chiaking

import "../controls" as C

// Buttons pressed together, saved as 0 for none and then the buttons in order
SettingRow {
    id: row
    property int buttonCount: 4
    // The settings are named this with the button's number after it
    property string setting
    readonly property var names: [qsTr("Not Used"), qsTr("Cross"), qsTr("Circle"), qsTr("Square"), qsTr("Triangle"), qsTr("D-Pad Left"), qsTr("D-Pad Right"), qsTr("D-Pad Up"), qsTr("D-Pad Down"), qsTr("L1"), qsTr("R1"), qsTr("L3"), qsTr("R3"), qsTr("Options"), qsTr("Create"), qsTr("Touchpad"), qsTr("PS")]

    Repeater {
        model: row.buttonCount
        C.ComboBox {
            id: box
            required property int index
            readonly property string key: row.setting + (row.buttonCount > 1 ? index + 1 : "")
            // All in one line, also in a small window
            width: row.buttonCount > 1 ? Math.min(172, Math.floor((row.width - 12 * (row.buttonCount - 1)) / row.buttonCount)) : 320
            Accessible.name: row.title
            firstInFocusChain: true
            lastInFocusChain: true
            model: row.names
            currentIndex: Chiaki.settings[key]
            onActivated: (choice) => {
                Chiaki.settings[key] = choice;
                // Choosing sets the box's own index, which would no longer follow the setting
                Qt.callLater(follow);
            }
            function follow() {
                currentIndex = Qt.binding(() => Chiaki.settings[key]);
            }
            Keys.onPressed: (event) => {
                if (!popup.visible)
                    row.handleKey(box, event);
            }
        }
    }
}
