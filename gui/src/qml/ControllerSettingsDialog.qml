import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "settings" as S

// What one controller does differently from the others
DialogView {
    id: dialog
    property string vidpid
    property string model
    property var own: Chiaki.settings.controllerPreferences(vidpid)
    readonly property var connected: Chiaki.controllers.find((c) => c.vidpid === vidpid) ?? null
    readonly property bool dualSense: vidpid === "0x054c:0x0ce6" || vidpid === "0x054c:0x0df2"
    // A player's in a stream, from 0 for player one, whose own buttons can be changed here; -1 for none
    property int player: -1
    signal buttonsWanted()

    title: own.nickname || model || qsTr("Controller")
    header: connected ? qsTr("Connected") : qsTr("Not connected")
    buttonVisible: false
    StackView.onActivated: page.visible ? tab.enter() : undefined

    function save(key, value) {
        if (model)
            Chiaki.settings.setControllerPreference(vidpid, "model", model);
        Chiaki.settings.setControllerPreference(vidpid, key, value);
    }

    // A yes or no that can also be left to the setting for all controllers
    component Choice: S.SettingCombo {
        property string key
        property bool every
        model: [every ? qsTr("As all controllers (On)") : qsTr("As all controllers (Off)"), qsTr("On"), qsTr("Off")]
        currentIndex: dialog.own[key] === undefined ? 0 : String(dialog.own[key]) === "true" ? 1 : 2
        onActivated: (index) => dialog.save(key, [undefined, true, false][index])
    }

    Item {
        id: page

        Connections {
            target: Chiaki.settings
            function onControllerPreferencesChanged() {
                dialog.own = Chiaki.settings.controllerPreferences(dialog.vidpid);
            }
        }

        S.SettingsTab {
            id: tab
            anchors.fill: parent

            S.SettingsSection {
                title: qsTr("Details")
                S.SettingText {
                    title: qsTr("Nickname")
                    detail: qsTr("Controllers of the same model share these settings")
                    maximumLength: 40
                    Component.onCompleted: text = dialog.own.nickname ?? ""
                    onEdited: (text) => dialog.save("nickname", text.trim() || undefined)
                }
            }

            S.SettingsSection {
                title: qsTr("Buttons")
                visible: dialog.player >= 0
                S.SettingButton {
                    readonly property bool own: Chiaki.settings.playerOwnButtons[dialog.player] ?? false
                    title: qsTr("This player's buttons")
                    detail: own ? qsTr("Has buttons of their own") : qsTr("Uses the controller's buttons")
                    text: qsTr("Change Buttons")
                    onClicked: dialog.buttonsWanted()
                }
            }

            S.SettingsSection {
                title: qsTr("Sticks")
                S.SettingCombo {
                    readonly property var percents: [undefined, 0, 5, 8, 12, 15, 20, 25, 30, 40, 50]
                    title: qsTr("Dead zone")
                    detail: qsTr("Ignores small movements near the middle, for sticks that drift")
                    model: percents.map((p) => p === undefined
                        ? qsTr("As all controllers (%1)").arg(Chiaki.settings.stickDeadZone ? qsTr("%1%").arg(Chiaki.settings.stickDeadZone) : qsTr("Off"))
                        : p ? qsTr("%1%").arg(p) : qsTr("Off"))
                    currentIndex: dialog.own.dead_zone === undefined ? 0 : Math.max(0, percents.indexOf(Number(dialog.own.dead_zone)))
                    onActivated: (index) => dialog.save("dead_zone", percents[index])
                }
                Choice {
                    key: "invert_right_stick"
                    every: Chiaki.settings.invertRightStick
                    title: qsTr("Invert the right stick")
                    detail: qsTr("Up looks down and down looks up")
                }
                Choice {
                    key: "swap_sticks"
                    every: Chiaki.settings.swapSticks
                    title: qsTr("Swap the sticks")
                }
            }

            S.SettingsSection {
                title: qsTr("Vibration")
                detail: qsTr("These come on top of what is set on the console")
                S.SettingSlider {
                    title: qsTr("Rumble strength")
                    defaultText: qsTr("100%")
                    from: 0
                    to: 100
                    stepSize: 5
                    value: Number(dialog.own.rumble_strength ?? 100)
                    valueText: value > 0 ? qsTr("%1%").arg(value.toFixed(0)) : qsTr("Off")
                    onMoved: (value) => dialog.save("rumble_strength", value === 100 ? undefined : Math.round(value))
                }
                S.SettingCombo {
                    readonly property var percents: [undefined, 0, 25, 50, 75, 100, 125, 150, 200, 240]
                    title: qsTr("Haptics strength")
                    detail: dialog.dualSense ? qsTr("For the haptics of the game") : qsTr("For the rumble that stands in for haptics")
                    model: percents.map((p) => p === undefined ? qsTr("As all controllers") : p ? qsTr("%1%").arg(p) : qsTr("Off"))
                    currentIndex: dialog.own.haptic_strength === undefined ? 0 : Math.max(0, percents.indexOf(Number(dialog.own.haptic_strength)))
                    onActivated: (index) => dialog.save("haptic_strength", percents[index])
                }
                S.SettingCombo {
                    visible: dialog.dualSense
                    title: qsTr("Trigger strength")
                    detail: qsTr("How hard the triggers push back, never more than the PS5 is set to")
                    defaultText: qsTr("Strong")
                    model: [qsTr("Strong"), qsTr("Medium"), qsTr("Weak"), qsTr("Off")]
                    currentIndex: Number(dialog.own.trigger_strength ?? 0)
                    onActivated: (index) => dialog.save("trigger_strength", index || undefined)
                }
                S.SettingButton {
                    title: qsTr("Try the rumble")
                    detail: dialog.connected ? "" : qsTr("Connect the controller first")
                    text: qsTr("Test Rumble")
                    buttonEnabled: !!dialog.connected
                    onClicked: dialog.connected?.testRumble?.(Number(dialog.own.rumble_strength ?? 100))
                }
            }

            S.SettingsSection {
                title: qsTr("Light")
                S.SettingCombo {
                    readonly property var colors: [undefined, -1, 0x0050ff, 0xff2020, 0x20d040, 0xff40a0, 0x8a40ff, 0xff8000, 0x00d0e0, 0xffffff, 0]
                    title: qsTr("Light bar")
                    detail: qsTr("For controllers that have one")
                    model: [qsTr("As all controllers"), qsTr("Follow the game"), qsTr("Blue"), qsTr("Red"), qsTr("Green"), qsTr("Pink"), qsTr("Purple"), qsTr("Orange"), qsTr("Cyan"), qsTr("White"), qsTr("Off")]
                    currentIndex: dialog.own.light_bar === undefined ? 0 : Math.max(0, colors.indexOf(Number(dialog.own.light_bar)))
                    onActivated: (index) => dialog.save("light_bar", colors[index])
                }
            }

            S.SettingsSection {
                title: qsTr("Start Over")
                S.SettingButton {
                    title: qsTr("Use the settings for all controllers")
                    detail: qsTr("Forgets the nickname and everything chosen here. The buttons stay as they are")
                    text: qsTr("Clear These Settings")
                    buttonEnabled: Object.keys(dialog.own).length > 0
                    onClicked: {
                        Chiaki.settings.clearControllerPreferences(dialog.vidpid);
                        tab.enter();
                    }
                }
            }
        }
    }
}
