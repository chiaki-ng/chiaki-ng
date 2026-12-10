import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// Edits one registered console: its name, whether it connects at launch, its login PIN, the Takion version it
// streams with, and forgetting it.
PageScaffold {
    id: page
    // The console's entry of Chiaki.hosts and its index there
    required property var host
    required property int hostIndex
    readonly property string mac: host.mac || ""
    readonly property var takion: Chiaki.takionVersions(host.ps5)
    // Follows renames made here, since host is the entry as it was when the page opened
    property string name: host.name || ""
    title: name || (host.ps5 ? qsTr("PlayStation 5") : qsTr("PlayStation 4"))
    subtitle: qsTr("Console settings")
    contentWidth: 860

    StackView.onActivated: nameField.forceActiveFocus(Qt.TabFocusReason)

    component Row_: C.GlassPanel {
        default property alias content: inner.data
        property alias title: heading.text
        property alias note: noteLabel.text
        Layout.fillWidth: true
        implicitHeight: column.implicitHeight + 36
        radius: Theme.radiusMedium
        ColumnLayout {
            id: column
            anchors.fill: parent
            anchors.margins: 18
            spacing: 10
            Label {
                id: heading
                font.pixelSize: Theme.fontCallout
                font.weight: Font.DemiBold
                color: Theme.secondaryText
            }
            RowLayout {
                id: inner
                Layout.fillWidth: true
                spacing: 12
            }
            Label {
                id: noteLabel
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.WordWrap
                font.pixelSize: Theme.fontCaption
                color: Theme.tertiaryText
            }
        }
    }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            width: parent.width
            spacing: 14

            Row_ {
                title: qsTr("Name")
                C.TextField {
                    id: nameField
                    Layout.fillWidth: true
                    text: page.host.name || ""
                    KeyNavigation.right: renameButton
                    KeyNavigation.down: connectAtLaunch
                    onAccepted: if (renameButton.enabled) renameButton.clicked()
                }
                C.GlassButton {
                    id: renameButton
                    text: qsTr("Rename")
                    enabled: nameField.text.trim().length > 0 && nameField.text.trim() !== page.name
                    KeyNavigation.left: nameField
                    KeyNavigation.down: connectAtLaunch
                    Keys.onUpPressed: nameField.forceActiveFocus(Qt.TabFocusReason)
                    onClicked: {
                        if (Chiaki.renameConsole(page.mac, nameField.text))
                            page.name = nameField.text.trim();
                    }
                }
            }

            Row_ {
                title: qsTr("Connect at launch")
                note: qsTr("Starts streaming from this console as soon as chiaki-ng opens.")
                C.CheckBox {
                    id: connectAtLaunch
                    text: qsTr("Connect to this console when chiaki-ng starts")
                    checked: Chiaki.settings.autoConnectMac.toLowerCase() === page.mac.toLowerCase()
                    onToggled: Chiaki.settings.autoConnectMac = checked ? page.mac : ""
                    KeyNavigation.up: nameField
                    KeyNavigation.down: pinButton
                }
            }

            Row_ {
                title: qsTr("Login PIN")
                note: qsTr("Sent for you when the console asks for its login passcode.")
                C.GlassButton {
                    id: pinButton
                    text: qsTr("Set login PIN")
                    // Found again by hardware id: the host list may have changed since the page opened
                    onClicked: {
                        for (let i = 0; i < Chiaki.hosts.length; i++) {
                            if (Chiaki.hosts[i].registered && (Chiaki.hosts[i].mac || "").toLowerCase() === page.mac.toLowerCase()) {
                                root.showConsolePinDialog(i);
                                return;
                            }
                        }
                    }
                    KeyNavigation.up: connectAtLaunch
                    KeyNavigation.down: takionBox
                }
            }

            Row_ {
                title: qsTr("Takion version")
                note: qsTr("The stream protocol version. Leave it on Automatic unless a newer firmware stops streams working.")
                C.ComboBox {
                    id: takionBox
                    Layout.preferredWidth: 360
                    readonly property var versions: page.takion.versions || []
                    model: [qsTr("Automatic (%1)").arg(page.takion.built)].concat(versions.map(v => String(v)))
                    currentIndex: {
                        const chosen = Chiaki.consoleTakionVersion(page.mac);
                        const at = versions.indexOf(chosen);
                        return at < 0 ? 0 : at + 1;
                    }
                    onActivated: (index) => Chiaki.setConsoleTakionVersion(page.mac, index === 0 ? 0 : versions[index - 1])
                    Keys.onReturnPressed: {
                        if (popup.visible) {
                            activated(highlightedIndex);
                            popup.close();
                        } else
                            popup.open();
                    }
                    KeyNavigation.up: pinButton
                    KeyNavigation.down: forgetButton
                }
            }

            Row_ {
                title: qsTr("Hardware ID")
                visible: page.mac.length > 0
                Label {
                    text: Chiaki.settings.streamerMode ? qsTr("Hidden in streamer mode") : page.mac.toUpperCase()
                    font.pixelSize: Theme.fontBody
                    font.family: "monospace"
                    color: Theme.text
                }
            }

            Row_ {
                title: qsTr("Forget")
                note: qsTr("Removes the registration. Register the console again to play on it.")
                C.GlassButton {
                    id: forgetButton
                    destructive: true
                    text: qsTr("Forget this console")
                    KeyNavigation.up: takionBox
                    onClicked: root.showConfirmDialog(qsTr("Forget Console"), qsTr("Forget %1? You'll need to register it again to play on it.").arg(page.title), () => {
                        const registered = Chiaki.settings.registeredHosts;
                        for (let i = 0; i < registered.length; i++) {
                            if (registered[i].mac.toLowerCase() === page.mac.toLowerCase()) {
                                Chiaki.settings.deleteRegisteredHost(i);
                                break;
                            }
                        }
                        root.closeDialog();
                    })
                }
            }
        }
    }
}
