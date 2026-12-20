import QtQuick

import org.streetpea.chiaking

// The stream's quality for one kind of console, at home or away
SettingsSection {
    id: section
    property bool ps5: true
    property bool local: true
    // How the settings' names end, such as LocalPS5
    readonly property string suffix: (local ? "Local" : "Remote") + (ps5 ? "PS5" : "PS4")
    readonly property var settings: Chiaki.settings
    readonly property int automaticRate: [2, 2, 6, 10, 15][settings["resolution" + suffix]] ?? 10
    readonly property int rate: settings["bitrate" + suffix]

    SettingCombo {
        title: qsTr("Resolution")
        defaultText: section.ps5 && section.local ? qsTr("1080p") : qsTr("720p")
        model: [qsTr("360p"), qsTr("540p"), qsTr("720p"), section.ps5 ? qsTr("1080p") : qsTr("1080p (PS4 Pro only)")]
        currentIndex: section.settings["resolution" + section.suffix] - 1
        onActivated: (index) => {
            section.settings["resolution" + section.suffix] = index + 1;
            section.settings["bitrate" + section.suffix] = 0;
        }
    }
    SettingCombo {
        title: qsTr("Frame rate")
        defaultText: qsTr("60 fps")
        model: [qsTr("30 fps"), qsTr("60 fps")]
        currentIndex: section.settings["fps" + section.suffix] / 30 - 1
        onActivated: (index) => section.settings["fps" + section.suffix] = (index + 1) * 30
    }
    SettingCheck {
        title: qsTr("Automatic bitrate")
        detail: qsTr("Goes by the resolution, %1 Mbps at this one").arg(section.automaticRate)
        defaultText: qsTr("On")
        checked: section.rate === 0
        // A set rate starts from the automatic one
        onToggled: (checked) => section.settings["bitrate" + section.suffix] = checked ? 0 : section.automaticRate * 1000
    }
    SettingSlider {
        visible: section.rate !== 0
        title: qsTr("Bitrate")
        detail: qsTr("More looks better and needs a faster network")
        from: 2
        to: 100
        stepSize: 1
        value: section.rate ? section.rate / 1000 : section.automaticRate
        valueText: qsTr("%1 Mbps").arg(Math.round(value))
        onMoved: (value) => section.settings["bitrate" + section.suffix] = value * 1000
    }
    SettingCombo {
        visible: section.ps5
        title: qsTr("Codec")
        detail: qsTr("HEVC looks better at the same bitrate")
        defaultText: qsTr("HEVC")
        model: [qsTr("H.264"), qsTr("HEVC")]
        currentIndex: section.settings["codec" + section.suffix] ?? 0
        onActivated: (index) => section.settings["codec" + section.suffix] = index
    }
    SettingCheck {
        visible: section.ps5
        title: qsTr("HDR")
        detail: enabled ? qsTr("Used when the screen supports it") : qsTr("Needs HEVC and the Vulkan renderer")
        enabled: section.ps5 && section.settings["codec" + section.suffix] === 1 && Chiaki.settings.rendererBackend !== 1 && Chiaki.window.runtimeRendererBackend !== 1
        checked: section.settings["hdr" + section.suffix] ?? false
        onToggled: (checked) => section.settings["hdr" + section.suffix] = checked
    }
}
