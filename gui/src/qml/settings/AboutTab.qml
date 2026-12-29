import QtQuick

import org.streetpea.chiaking

SettingsTab {
    Row {
        id: about
        width: parent.width
        spacing: 24
        Image {
            width: 110
            height: 110
            sourceSize: Qt.size(220, 220)
            fillMode: Image.PreserveAspectFit
            source: "qrc:/icons/chiaking-logo-white.svg"
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: about.width - 110 - about.spacing
            spacing: 4
            Text {
                // Beside chiaki-ng for Apple, the Swift app
                text: "chiaki-ng standalone"
                font.pixelSize: Theme.fontHeadline
                font.weight: Font.DemiBold
                color: Theme.text
            }
            Text {
                text: qsTr("Version %1").arg(Qt.application.version)
                font.pixelSize: Theme.fontBody
                color: Theme.secondaryText
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: qsTr("by Street Pea and the contributors to chiaki-ng. Fork of Chiaki by Florian Märkl")
                font.pixelSize: Theme.fontCallout
                color: Theme.secondaryText
            }
        }
    }

    SettingsSection {
        title: qsTr("Updates")

        SettingButton {
            readonly property var updates: Chiaki.updates
            title: qsTr("Check for updates")
            detail: {
                switch (updates.state) {
                case "checking":
                    return qsTr("Asking GitHub…");
                case "latest":
                    return qsTr("You have the latest version (%1)").arg(updates.latestVersion);
                case "available":
                    return updates.updatedBySystem ? qsTr("Version %1 is available. Update it from your software center").arg(updates.latestVersion)
                                                   : qsTr("Version %1 is available").arg(updates.latestVersion);
                case "failed":
                    return qsTr("Couldn't reach GitHub. Try again later");
                default:
                    return qsTr("Asks GitHub for the newest version, only when you choose this");
                }
            }
            text: updates.state === "available" && !updates.updatedBySystem ? qsTr("Download") : qsTr("Check Now")
            // Stays enabled while checking, so the focus isn't lost; a second press then does nothing
            onClicked: {
                if (updates.state === "available" && !updates.updatedBySystem)
                    Qt.openUrlExternally(updates.releaseUrl);
                else if (updates.state !== "checking")
                    updates.check(Chiaki.settings.updateBetas);
            }
        }
        SettingCheck {
            title: qsTr("Include betas")
            detail: qsTr("Tells you of beta versions as well as releases")
            checked: Chiaki.settings.updateBetas
            onToggled: (checked) => {
                Chiaki.settings.updateBetas = checked;
                // An answer found with the other choice no longer holds
                Chiaki.updates.reset();
            }
        }
    }

    SettingsSection {
        title: qsTr("Help and News")

        Repeater {
            model: [
                {title: qsTr("GitHub"), detail: qsTr("The chiaki-ng project"), text: qsTr("Open GitHub"), url: "https://github.com/chiaki-ng"},
                {title: qsTr("Discord"), detail: qsTr("Help, testing builds and release news"), text: qsTr("Join the Discord"), url: "https://discord.gg/tAMbRuwXDH"},
                {title: "Street Pea", detail: qsTr("The maintainer of chiaki-ng"), text: qsTr("Open Profile"), url: "https://github.com/streetpea"},
                {title: qsTr("Contributors"), detail: qsTr("Everyone who wrote a part of chiaki-ng"), text: qsTr("Show on GitHub"), url: "https://github.com/chiaki-ng/chiaki-ng/graphs/contributors"},
                {title: qsTr("Contact"), detail: qsTr("We prefer Discord"), text: qsTr("Send an email"), url: "mailto:streetpea@proton.me"}
            ]
            SettingButton {
                required property var modelData
                title: modelData.title
                detail: modelData.detail
                text: modelData.text
                onClicked: Qt.openUrlExternally(modelData.url)
            }
        }
    }

    SettingsSection {
        title: qsTr("Thanks to the Following Affiliated Projects")
        detail: qsTr("They collaborated on chiaki-ng, without whom this would not have been possible.")

        Repeater {
            model: [
                {name: "Chiaki", author: "thestr4ng3r", url: "https://git.sr.ht/~thestr4ng3r/chiaki"},
                {name: "Pylux", author: "Forward Technologies LLC", url: "https://github.com/ForWard-Technologies-LLC/Pylux"},
                {name: "Pxplay", author: "grill2010", url: "https://streamingdv.github.io/pxplay/"},
                {name: "akira", author: "xlanor", url: "https://github.com/chiaki-ng/akira"}
            ]
            SettingButton {
                required property var modelData
                title: modelData.name
                detail: qsTr("by %1").arg(modelData.author)
                text: qsTr("Open")
                onClicked: Qt.openUrlExternally(modelData.url)
            }
        }
        SettingRow {
            title: "Chiaki-TV"
            detail: qsTr("by %1").arg("TechAntoHere") + " " + qsTr("(to be released)")
        }
    }

    SettingsSection {
        title: qsTr("Pictures")

        SettingButton {
            title: qsTr("Controller drawings by Zacksly")
            detail: qsTr("Under CC BY 3.0, cropped and scaled for chiaki-ng")
            text: qsTr("Open")
            onClicked: Qt.openUrlExternally("https://zacksly.itch.io")
        }
    }

    SettingsSection {
        title: qsTr("License and Privacy")

        SettingButton {
            title: qsTr("GNU Affero General Public License, version 3")
            detail: qsTr("chiaki-ng is free and open source software developed by hobbyists and enthusiasts, with several exclusions to the license. It comes without any warranty. See GitHub for more.")
            text: qsTr("Read")
            onClicked: Qt.openUrlExternally("https://www.gnu.org/licenses/agpl-3.0.html")
        }
        SettingRow {
            title: qsTr("Privacy")
            detail: qsTr("chiaki-ng's developers collect nothing. Your account and consoles stay on this device and are sent only to PlayStation's servers and your own consoles.")
        }
    }
}
