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
            detail: qsTr("With the PIN from the console's settings, or through your PlayStation account")

            RowButton {
                text: qsTr("Register New")
                onClicked: root.showRegistDialog("255.255.255.255", true)
            }
            RowButton {
                text: qsTr("Register Through PlayStation")
                onClicked: root.registerThroughAccount()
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
                title: root.shownName(modelData.name, modelData.ps5)
                detail: qsTr("%1 · %2").arg(modelData.ps5 ? "PS5" : "PS4").arg(tab.address(modelData.mac))

                C.CheckBox {
                    id: autoConnect
                    anchors.verticalCenter: parent.verticalCenter
                    firstInFocusChain: true
                    lastInFocusChain: true
                    text: qsTr("Connect at launch")
                    checked: Chiaki.settings.autoConnectMac == consoleRow.modelData.mac
                    onToggled: Chiaki.settings.autoConnectMac = checked ? consoleRow.modelData.mac : ""
                    Keys.onPressed: (event) => consoleRow.handleKey(autoConnect, event)
                }
                RowButton {
                    anchors.verticalCenter: parent.verticalCenter
                    destructive: true
                    text: qsTr("Forget")
                    onClicked: root.showConfirmDialog(qsTr("Forget %1?").arg(consoleRow.title), qsTr("You'll need to register it again to play on it."), () => {
                        const at = Chiaki.settings.registeredHosts.findIndex((host) => host.mac === consoleRow.rowKey);
                        if (at >= 0)
                            Chiaki.settings.deleteRegisteredHost(at);
                    }, null, null, {yes: qsTr("Forget"), destructive: true})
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
                title: root.shownName(modelData.name, modelData.ps5 !== false)
                detail: tab.address(modelData.mac)

                RowButton {
                    text: qsTr("Show Again")
                    onClicked: root.showConfirmDialog(qsTr("Show %1 again?").arg(hiddenConsole.title), qsTr("It comes back to the library when it is found."),
                        () => Chiaki.unhideHost(hiddenConsole.rowKey), null, null, {yes: qsTr("Show")})
                }
            }
        }
    }
}
