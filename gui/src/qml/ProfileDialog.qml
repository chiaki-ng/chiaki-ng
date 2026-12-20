import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "settings" as S

// Sets of settings and consoles that are kept apart
DialogView {
    id: dialog
    readonly property var names: Chiaki.settings.profiles
    readonly property string current: Chiaki.settings.currentProfile
    readonly property string chosen: names[choice.currentIndex] ?? "default"
    readonly property bool creating: chosen === "create new profile"
    readonly property bool deletable: !creating && chosen !== "default" && chosen !== current
    readonly property bool deleting: deletable && deleteBox.checked
    readonly property string newName: nameRow.text.trim()
    // Why the new name can't be used. Files are named after it, which not every system tells apart by upper case
    readonly property string refusal: {
        const name = newName.toLowerCase();
        if (name === "default" || name === "create new profile")
            return qsTr("This name is taken by the app");
        if (names.some((known) => known.toLowerCase() === name))
            return qsTr("There is already a profile with this name");
        if (/[\/\\:]/.test(name))
            return qsTr("A name can't have / \\ or : in it");
        return "";
    }

    title: qsTr("Profiles")
    header: qsTr("Each profile has its own settings, consoles and PlayStation accounts. Several accounts can also share one profile: add them on the account page.")
    buttonText: deleting ? qsTr("Delete Profile") : creating ? qsTr("Create Profile") : qsTr("Switch Profile")
    buttonEnabled: deleting || (creating ? newName.length > 0 && !refusal : chosen !== (current || "default"))
    onAccepted: {
        if (deleting)
            Chiaki.settings.deleteProfile(chosen);
        else if (creating)
            Chiaki.settings.currentProfile = newName;
        else
            Chiaki.settings.currentProfile = chosen === "default" ? "" : chosen;
        root.closePage(dialog);
    }

    Item {
        S.SettingsTab {
            anchors.fill: parent

            S.SettingsSection {
                S.SettingCombo {
                    id: choice
                    title: qsTr("Profile")
                    detail: qsTr("In use now: %1").arg(dialog.current || qsTr("Default"))
                    model: dialog.names.map((name) => name === "default" ? qsTr("Default") : name === "create new profile" ? qsTr("New profile…") : name)
                    currentIndex: Math.max(0, dialog.names.indexOf(dialog.current || "default"))
                    onActivated: (index) => {
                        currentIndex = index;
                        deleteBox.checked = false;
                    }
                }
                S.SettingText {
                    id: nameRow
                    visible: dialog.creating
                    title: qsTr("Name of the new profile")
                    detail: dialog.refusal
                }
                S.SettingCheck {
                    id: deleteBox
                    visible: dialog.deletable
                    title: qsTr("Delete this profile")
                    detail: qsTr("Its settings and registered consoles are gone for good")
                }
            }
        }
    }
}
