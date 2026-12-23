import QtQuick

import org.streetpea.chiaking

SettingsTab {
    SettingsSection {
        title: qsTr("Leaving a Stream")

        SettingCombo {
            title: qsTr("When you disconnect")
            detail: qsTr("What happens to the console")
            defaultText: qsTr("Ask")
            model: [qsTr("Do Nothing"), qsTr("Put in Rest Mode"), qsTr("Ask")]
            currentIndex: Chiaki.settings.disconnectAction
            onActivated: (index) => Chiaki.settings.disconnectAction = index
        }
        SettingCombo {
            title: qsTr("When this device goes to sleep")
            detail: qsTr("What happens to the console")
            defaultText: qsTr("Do Nothing")
            model: [qsTr("Do Nothing"), qsTr("Put in Rest Mode")]
            currentIndex: Chiaki.settings.suspendAction
            onActivated: (index) => Chiaki.settings.suspendAction = index
        }
    }

    SettingsSection {
        visible: Chiaki.settings.languages.length > 0
        title: qsTr("Language")

        SettingCombo {
            readonly property var choices: [{code: "", name: qsTr("As the system")}, {code: "en", name: "English"}].concat(Chiaki.settings.languages)
            title: qsTr("Language")
            detail: qsTr("chiaki-ng shows the new language the next time it opens")
            defaultText: qsTr("As the system")
            model: choices.map((c) => c.name)
            currentIndex: Math.max(0, choices.findIndex((c) => c.code === Chiaki.settings.language))
            onActivated: (index) => Chiaki.settings.language = choices[index].code
        }
    }

    SettingsSection {
        title: qsTr("Library")

        SettingCombo {
            title: qsTr("Menu position")
            detail: qsTr("The side of the window the library's menu is on")
            defaultText: qsTr("Left")
            model: [qsTr("Left"), qsTr("Right")]
            currentIndex: Chiaki.settings.railEdge === "right" ? 1 : 0
            onActivated: (index) => Chiaki.settings.railEdge = index === 1 ? "right" : "left"
        }
    }

    SettingsSection {
        title: qsTr("During a Stream")

        SettingCheck {
            title: qsTr("Open the stream menu with buttons")
            detail: qsTr("Pressing the buttons below together opens the menu")
            defaultText: qsTr("On")
            checked: Chiaki.settings.streamMenuEnabled
            onToggled: (checked) => Chiaki.settings.streamMenuEnabled = checked
        }
        ShortcutRow {
            visible: Chiaki.settings.streamMenuEnabled
            below: true
            title: qsTr("Stream menu buttons")
            defaultText: qsTr("L1 + R1 + L3 + R3")
            setting: "streamMenuShortcut"
        }
        SettingCombo {
            title: qsTr("Audio and video")
            detail: qsTr("Turn one off to use the stream for the other, or only as a controller")
            defaultText: qsTr("Audio and Video Enabled")
            model: [qsTr("Audio and Video Enabled"), qsTr("Audio Disabled"), qsTr("Video Disabled"), qsTr("Audio and Video Disabled")]
            currentIndex: Chiaki.settings.audioVideoDisabled
            onActivated: (index) => Chiaki.settings.audioVideoDisabled = index
        }
        SettingCheck {
            title: qsTr("Streamer mode")
            detail: qsTr("Hides addresses and other details that shouldn't be seen on a broadcast")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.streamerMode
            onToggled: (checked) => Chiaki.settings.streamerMode = checked
        }
    }

    SettingsSection {
        visible: typeof Chiaki.settings.steamDeckHaptics !== "undefined" || typeof Chiaki.settings.verticalDeck !== "undefined"
        title: qsTr("Steam Deck")

        SettingCheck {
            visible: typeof Chiaki.settings.steamDeckHaptics !== "undefined"
            title: qsTr("True haptics")
            detail: qsTr("Better quality, but noisier")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.steamDeckHaptics ?? false
            onToggled: (checked) => Chiaki.settings.steamDeckHaptics = checked
        }
        SettingCheck {
            visible: typeof Chiaki.settings.verticalDeck !== "undefined"
            title: qsTr("Held upright")
            detail: qsTr("Motion controls with the Steam Deck in vertical orientation")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.verticalDeck ?? false
            onToggled: (checked) => Chiaki.settings.verticalDeck = checked
        }
    }
}
