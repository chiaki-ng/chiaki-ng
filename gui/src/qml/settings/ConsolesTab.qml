import QtQuick

import org.streetpea.chiaking

import "../controls" as C

SettingsTab {
    id: tab
    function address(mac) {
        return Chiaki.settings.streamerMode ? qsTr("hidden") : mac;
    }

    SettingsSection {
        title: qsTr("Add a Console")

        SettingRow {
            title: qsTr("Register a console")
            detail: qsTr("With a code from the console's settings, or through your PlayStation account")

            RowButton {
                text: qsTr("Register New")
                onClicked: root.showRegistDialog("255.255.255.255", true)
            }
            RowButton {
                text: qsTr("Register through PlayStation")
                onClicked: root.showAccountConsoles()
            }
        }
    }

    SettingsSection {
        title: qsTr("Registered Consoles")

        SettingRow {
            visible: registered.count === 0
            title: qsTr("No consoles yet")
        }
        KeptRows {
            id: registered
            key: "mac"
            list: Chiaki.settings.registeredHosts
            SettingRow {
                id: consoleRow
                required property string rowKey
                readonly property var modelData: registered.entries[rowKey]
                title: modelData.name
                detail: qsTr("%1 · %2").arg(modelData.ps5 ? "PS5" : "PS4").arg(tab.address(modelData.mac))

                C.CheckBox {
                    id: autoConnect
                    anchors.verticalCenter: parent.verticalCenter
                    firstInFocusChain: true
                    lastInFocusChain: true
                    text: qsTr("Auto-Connect")
                    font.pixelSize: Theme.fontCallout
                    checked: Chiaki.settings.autoConnectMac == consoleRow.modelData.mac
                    onToggled: Chiaki.settings.autoConnectMac = checked ? consoleRow.modelData.mac : ""
                    Keys.onPressed: (event) => consoleRow.handleKey(autoConnect, event)
                }
                RowButton {
                    anchors.verticalCenter: parent.verticalCenter
                    destructive: true
                    text: qsTr("Delete")
                    onClicked: root.showConfirmDialog(qsTr("Delete Console"), qsTr("Are you sure you want to delete this console?"), () => {
                        const at = Chiaki.settings.registeredHosts.findIndex((host) => host.mac === consoleRow.rowKey);
                        if (at >= 0)
                            Chiaki.settings.deleteRegisteredHost(at);
                    })
                }
            }
        }
    }

    SettingsSection {
        visible: hidden.count > 0
        title: qsTr("Hidden Consoles")

        KeptRows {
            id: hidden
            key: "mac"
            list: Chiaki.hiddenHosts
            SettingRow {
                id: hiddenConsole
                required property string rowKey
                readonly property var modelData: hidden.entries[rowKey]
                title: modelData.name
                detail: tab.address(modelData.mac)

                RowButton {
                    text: qsTr("Unhide")
                    onClicked: root.showConfirmDialog(qsTr("Unhide Console"), qsTr("Are you sure you want to unhide this console?"),
                        () => Chiaki.unhideHost(hiddenConsole.rowKey))
                }
            }
        }
    }
}
