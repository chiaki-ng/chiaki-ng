import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import ".." as App

SettingsTab {
    id: tab
    // What the last new key did to another button
    property string notice

    // A key can't press two buttons, so the one that had it gets the old key of the other
    function setKey(button, key) {
        // Copied, as the list is read anew after every change
        const all = JSON.parse(JSON.stringify(Chiaki.settings.controllerMapping));
        const mine = all.find((entry) => entry.buttonValue === button);
        const other = all.find((entry) => entry.buttonValue !== button && entry.key === key);
        notice = "";
        if (mine.key === key)
            return;
        const name = Chiaki.settings.changeControllerKey(button, key);
        if (other) {
            Chiaki.settings.changeControllerKey(other.buttonValue, mine.key);
            notice = qsTr("%1 pressed %2 before, which now has %3").arg(name).arg(other.buttonName).arg(mine.keyName || qsTr("no key"));
        }
    }

    SettingsSection {
        title: qsTr("Keyboard and Mouse")

        SettingCheck {
            title: qsTr("Keyboard as controller")
            detail: qsTr("The keys below press the controller's buttons")
            defaultText: qsTr("On")
            checked: Chiaki.settings.keyboardEnabled
            onToggled: (checked) => Chiaki.settings.keyboardEnabled = checked
        }
        SettingCheck {
            title: qsTr("Type on the PS5 instead")
            detail: qsTr("Keys go to the console as a keyboard, not as buttons")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.keyboardTypesOnConsole
            onToggled: (checked) => Chiaki.settings.keyboardTypesOnConsole = checked
        }
        SettingCheck {
            title: qsTr("Answer the console's text boxes here")
            detail: qsTr("Text the console asks for is typed in the app even while a controller is connected")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.consoleTextHere
            onToggled: (checked) => Chiaki.settings.consoleTextHere = checked
        }
        SettingCheck {
            title: qsTr("Mouse as touchpad")
            detail: qsTr("Clicking and dragging on the picture touches the controller's touchpad")
            checked: Chiaki.settings.mouseTouchEnabled
            onToggled: (checked) => Chiaki.settings.mouseTouchEnabled = checked
        }
    }

    SettingsSection {
        title: qsTr("Keys")

        SettingRow {
            id: keyRow
            below: true
            title: qsTr("Key for each button")
            detail: tab.notice || qsTr("Choose a button, then press the key you want for it")

            Grid {
                id: grid
                columns: 3
                spacing: 10
                KeptRows {
                    id: keys
                    key: "buttonValue"
                    list: Chiaki.settings.controllerMapping
                    App.MappingChip {
                        id: chip
                        required property string rowKey
                        required property int index
                        readonly property var modelData: keys.entries[rowKey]
                        width: (keyRow.width - 2 * grid.spacing) / 3
                        height: 42
                        info: ({label: modelData.buttonName, inputs: [modelData.keyName]})
                        listening: capture.visible && capture.value === modelData.buttonValue
                        onClicked: capture.show(modelData.buttonValue, modelData.buttonName, index)
                        Keys.onPressed: (event) => {
                            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                clicked();
                                event.accepted = true;
                            } else {
                                keyRow.handleKey(chip, event);
                            }
                        }
                    }
                }
            }
        }
        SettingButton {
            title: qsTr("Start over")
            detail: qsTr("Every button gets its first key back")
            text: qsTr("Reset All Keys")
            onClicked: root.showConfirmDialog(qsTr("Reset all keys?"), qsTr("Every button gets its first key back."), () => {
                tab.notice = "";
                Chiaki.settings.clearKeyMapping();
            }, null, null, {yes: qsTr("Reset"), destructive: true})
        }
    }

    SettingsSection {
        title: qsTr("Mouse Buttons")

        Repeater {
            // In Settings::MouseButtons' order
            model: [qsTr("Left button"), qsTr("Right button"), qsTr("Middle button"), qsTr("Back button"), qsTr("Forward button")]
            SettingCombo {
                id: mouseRow
                required property string modelData
                required property int index
                // The controller's buttons, by their names in the keys above
                readonly property var buttons: Chiaki.settings.controllerMapping
                title: modelData
                detail: index === 0 ? qsTr("Unless it presses a button, it touches the touchpad when Mouse as touchpad is on")
                    : qsTr("Unless it presses a button, it clicks the touchpad when Mouse as touchpad is on")
                defaultText: qsTr("Touchpad")
                model: [qsTr("Touchpad")].concat(buttons.map((entry) => entry.buttonName))
                currentIndex: {
                    const chosen = Chiaki.settings.mouseMapping[index];
                    return chosen ? buttons.findIndex((entry) => entry.buttonValue === chosen) + 1 : 0;
                }
                onActivated: (choice) => Chiaki.settings.changeMouseButton(index, choice ? buttons[choice - 1].buttonValue : 0)
            }
        }
    }

    CaptureDialog {
        id: capture
        property int value
        property string name
        property int index
        title: qsTr("Choose a Key")
        seconds: 10
        message: (Chiaki.controllers.length > 0 ? qsTr("Press a key for %1. A button on the controller cancels.")
                                                : qsTr("Press a key for %1. To keep the old one, wait or click Cancel.")).arg(name)

        function show(buttonValue, buttonName, position) {
            value = buttonValue;
            name = buttonName;
            index = position;
            open();
        }
        onKeyReleased: (event) => {
            if (!fromController(event))
                tab.setKey(value, event.key);
            close();
        }
        onClosed: Qt.callLater(() => keys.itemAt(index)?.forceActiveFocus(Qt.TabFocusReason))
    }
}
