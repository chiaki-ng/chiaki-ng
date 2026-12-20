import QtQuick

import org.streetpea.chiaking

SettingsTab {
    SettingsSection {
        title: qsTr("Settings File")

        SettingButton {
            title: qsTr("Current profile: %1").arg(Chiaki.settings.currentProfile || qsTr("default"))
            detail: qsTr("Each profile has its own settings and consoles")
            text: qsTr("Manage Profiles")
            onClicked: root.showProfileDialog()
        }
        SettingButton {
            title: qsTr("Export settings")
            detail: qsTr("The file holds your consoles' keys and your PlayStation sign-in, so don't share it")
            text: qsTr("Export to File")
            onClicked: Chiaki.settings.exportSettings()
        }
        SettingButton {
            title: qsTr("Import settings")
            detail: qsTr("Replaces what is set here")
            text: qsTr("Import From File")
            onClicked: Chiaki.settings.importSettings()
        }
    }

    SettingsSection {
        title: qsTr("Logs")

        SettingButton {
            title: qsTr("Live log")
            detail: qsTr("What the app is doing right now")
            text: qsTr("Show Log")
            onClicked: root.showLogView()
        }
        SettingButton {
            id: report
            property string saved: ""
            property bool failed: false
            title: qsTr("Error report")
            detail: saved ? qsTr("Saved as %1").arg(root.shownPath(saved)) : failed ? qsTr("It could not be saved")
                : qsTr("One file with the logs to attach to a bug report. Sign-in, ids, addresses and console names are taken out")
            text: qsTr("Save Report")
            onClicked: {
                saved = Chiaki.settings.logs.saveReport();
                failed = !saved;
            }
        }
        SettingButton {
            title: qsTr("Log folder")
            detail: root.shownPath(Chiaki.settings.logDirectory)
            text: qsTr("Open")
            onClicked: Qt.openUrlExternally("file://" + Chiaki.settings.logDirectory)
        }
        SettingCheck {
            title: qsTr("Remove private details")
            detail: qsTr("Addresses and ids are taken out of the logs")
            defaultText: qsTr("On")
            checked: Chiaki.settings.logSanitize
            onToggled: (checked) => Chiaki.settings.logSanitize = checked
        }
        SettingCheck {
            title: qsTr("Verbose logging")
            detail: qsTr("Writes much more, which can slow the stream down")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.logVerbose
            onToggled: (checked) => Chiaki.settings.logVerbose = checked
        }
    }
}
