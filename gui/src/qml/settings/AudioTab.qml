import QtQuick

import org.streetpea.chiaking

SettingsTab {
    readonly property bool speech: Chiaki.settings.speechProcessing ?? false
    onVisibleChanged: if (visible) Chiaki.settings.refreshAudioDevices()

    SettingsSection {
        title: qsTr("Sound")

        SettingCombo {
            title: qsTr("Output device")
            defaultText: qsTr("Auto")
            model: [qsTr("Auto")].concat(Chiaki.settings.availableAudioOutDevices)
            currentIndex: Math.max(0, model.indexOf(Chiaki.settings.audioOutDevice))
            onActivated: (index) => Chiaki.settings.audioOutDevice = index ? model[index] : ""
        }
        SettingSlider {
            title: qsTr("Volume")
            defaultText: "100%"
            from: 0
            to: 128
            stepSize: 1
            value: Chiaki.settings.audioVolume
            valueText: qsTr("%1%").arg((value / 128 * 100).toFixed(0))
            onMoved: (value) => Chiaki.settings.audioVolume = value
        }
        SettingSlider {
            title: qsTr("Buffer")
            detail: qsTr("Raise it if the sound crackles; it comes later then")
            defaultText: qsTr("50 ms")
            from: 1
            to: 10
            stepSize: 1
            value: Chiaki.settings.audioBufferSize / 1920 || 5
            valueText: qsTr("%1 ms").arg((value * 10).toFixed(0))
            onMoved: (value) => Chiaki.settings.audioBufferSize = value * 1920
        }
        SettingCheck {
            title: qsTr("3D audio")
            detail: qsTr("For headphones, from a PS5")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.audio3d
            onToggled: (checked) => Chiaki.settings.audio3d = checked
        }
    }

    SettingsSection {
        visible: Chiaki.partyVoice.available
        title: qsTr("Party Voice Chat")

        SettingCheck {
            title: qsTr("Hide my IP address")
            detail: qsTr("Connects through PlayStation's voice server only, never directly to the others in the party. Counts from the next voice chat")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.partyVoiceHidesAddress
            onToggled: (checked) => Chiaki.settings.partyVoiceHidesAddress = checked
        }
    }

    SettingsSection {
        title: qsTr("Microphone")

        SettingCombo {
            title: qsTr("Input device")
            defaultText: qsTr("Auto")
            model: [qsTr("Auto")].concat(Chiaki.settings.availableAudioInDevices)
            currentIndex: Math.max(0, model.indexOf(Chiaki.settings.audioInDevice))
            onActivated: (index) => Chiaki.settings.audioInDevice = index ? model[index] : ""
        }
        SettingCheck {
            title: qsTr("Start with the microphone on")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.startMicUnmuted
            onToggled: (checked) => Chiaki.settings.startMicUnmuted = checked
        }
        SettingCheck {
            visible: typeof Chiaki.settings.speechProcessing !== "undefined"
            title: qsTr("Speech processing")
            detail: qsTr("Takes background noise and echo out of your voice")
            defaultText: qsTr("Off")
            checked: speech
            onToggled: (checked) => Chiaki.settings.speechProcessing = checked
        }
        SettingSlider {
            visible: speech
            title: qsTr("Noise to suppress")
            defaultText: qsTr("6 dB")
            from: 0
            to: 60
            stepSize: 1
            value: Chiaki.settings.noiseSuppressLevel ?? 0
            valueText: qsTr("%1 dB").arg(value)
            onMoved: (value) => Chiaki.settings.noiseSuppressLevel = value
        }
        SettingSlider {
            visible: speech
            title: qsTr("Echo to suppress")
            defaultText: qsTr("30 dB")
            from: 0
            to: 60
            stepSize: 1
            value: Chiaki.settings.echoSuppressLevel ?? 0
            valueText: qsTr("%1 dB").arg(value)
            onMoved: (value) => Chiaki.settings.echoSuppressLevel = value
        }
    }

    SettingsSection {
        title: qsTr("Network")

        SettingCheck {
            title: qsTr("Reconnect after a dropped connection")
            defaultText: qsTr("On")
            checked: Chiaki.settings.reconnectAfterDrop
            onToggled: (checked) => Chiaki.settings.reconnectAfterDrop = checked
        }
        SettingSlider {
            title: qsTr("Weak Wi-Fi notice")
            detail: qsTr("Shown when this share of the packets is lost")
            defaultText: "3%"
            from: 0
            to: 100
            stepSize: 1
            value: Chiaki.settings.wifiDroppedNotif
            valueText: qsTr("%1%").arg(value)
            onMoved: (value) => Chiaki.settings.wifiDroppedNotif = value
        }
        SettingSlider {
            title: qsTr("Most packet loss to report")
            detail: qsTr("The console lowers its quality by what it is told; less keeps the quality up")
            defaultText: "5%"
            from: 0
            to: 100
            stepSize: 1
            value: Chiaki.settings.packetLossReportedMax
            valueText: qsTr("%1%").arg(value)
            onMoved: (value) => Chiaki.settings.packetLossReportedMax = value
        }
        SettingCheck {
            title: qsTr("Ask for a full frame after a broken one")
            detail: qsTr("Clears up the picture sooner when packets couldn't be repaired")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.iDROnFECFailureEnabled
            onToggled: (checked) => Chiaki.settings.iDROnFECFailureEnabled = checked
        }
    }

    SettingsSection {
        title: qsTr("Stream Stats")

        SettingCheck {
            title: qsTr("Show stats while playing")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.showStreamStats
            onToggled: (checked) => Chiaki.settings.showStreamStats = checked
        }
        SettingCheck {
            title: qsTr("Add connection details")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.detailedStreamStats
            onToggled: (checked) => Chiaki.settings.detailedStreamStats = checked
        }
    }
}
