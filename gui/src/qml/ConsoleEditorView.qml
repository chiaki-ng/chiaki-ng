import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// Edits one registered console: its name and address, whether it connects at launch, its login PIN, the protocol
// it streams with, and forgetting it. Everything is saved as it is changed, what is typed when its field is left.
PageScaffold {
    id: page
    // The console's entry of Chiaki.hosts as it was when the page opened
    required property var host
    readonly property string mac: host.mac || ""
    readonly property var takion: Chiaki.takionVersions(host.ps5)
    // Follows renames made here, since host is the entry as it was when the page opened
    property string name: host.name || ""
    title: root.shownName(name, host.ps5)
    subtitle: qsTr("Console settings")

    firstFocus: nameField

    // The console as it is now: the list may have changed since
    readonly property var live: Chiaki.hosts.find(other => other.id === page.host.id) || null
    readonly property bool pinSaved: !!live && !!live.pinSaved
    property string address: Chiaki.consoleAddress(mac)

    function saveName() {
        const typed = nameField.text.trim();
        // A console always has a name
        if (!typed)
            nameField.text = name;
        else if (typed !== name && Chiaki.renameConsole(mac, typed))
            name = typed;
    }

    function saveAddress() {
        const typed = addressField.text.trim();
        if (typed === address)
            return true;
        if (!Chiaki.setConsoleAddress(mac, typed)) {
            addressRow.problem = qsTr("This can't be an address. Enter an IP address or a host name.");
            return false;
        }
        address = typed;
        return true;
    }

    // An address that can't be is said once before it is given up
    property bool warned: false
    function goBack() {
        saveName();
        if (!saveAddress() && !warned) {
            warned = true;
            mover.take(addressField);
            return;
        }
        root.closePage(page);
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: rows.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: C.ScrollBar {}

        ColumnLayout {
            id: rows
            width: scroller.width
            spacing: 14

            SettingRow {
                title: qsTr("Name")
                C.TextField {
                    id: nameField
                    Layout.fillWidth: true
                    text: page.host.name || ""
                    navigate: page.mover.move
                    echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
                    onEditingFinished: page.saveName()
                    onActiveFocusChanged: if (!activeFocus) page.saveName()
                }
            }

            SettingRow {
                title: qsTr("Connect at launch")
                note: qsTr("Starts streaming from this console as soon as chiaki-ng opens.")
                C.CheckBox {
                    id: connectAtLaunch
                    text: qsTr("Connect to this console when chiaki-ng starts")
                    checked: Chiaki.settings.autoConnectMac.toLowerCase() === page.mac.toLowerCase()
                    onToggled: Chiaki.settings.autoConnectMac = checked ? page.mac : ""
                }
            }

            SettingRow {
                id: addressRow
                title: qsTr("Local address")
                note: qsTr("Such as 192.168.1.50 or console.local. Only needed when the console isn't found by itself; leave it empty to look for it.")
                C.TextField {
                    id: addressField
                    Layout.fillWidth: true
                    text: page.address
                    echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
                    navigate: page.mover.move
                    onTextEdited: {
                        addressRow.problem = "";
                        page.warned = false;
                    }
                    onEditingFinished: page.saveAddress()
                    onActiveFocusChanged: if (!activeFocus) page.saveAddress()
                }
            }

            SettingRow {
                title: qsTr("Login PIN")
                note: page.pinSaved ? qsTr("Saved, and sent for you when the console asks for it.")
                                    : qsTr("Not saved. Set it to have it sent for you when the console asks for it.")
                C.GlassButton {
                    iconName: "lock"
                    text: page.pinSaved ? qsTr("Change PIN") : qsTr("Set PIN")
                    enabled: !!page.live
                    onClicked: root.showConsolePinDialog(page.host.id)
                }
                C.GlassButton {
                    visible: page.pinSaved
                    destructive: true
                    iconName: "delete"
                    text: qsTr("Forget PIN")
                    onClicked: Chiaki.forgetConsolePin(page.mac)
                }
            }

            SettingRow {
                title: qsTr("Stream protocol")
                note: qsTr("The version of Sony's protocol that streams use. Leave it on Automatic unless a newer firmware stops streams working.")
                C.ComboBox {
                    id: takionBox
                    Layout.preferredWidth: 360
                    navigate: page.mover.move
                    readonly property var versions: page.takion.versions || []
                    model: [qsTr("Automatic (%1)").arg(page.takion.built)].concat(versions.map(v => String(v)))
                    function saved() {
                        const at = versions.indexOf(Chiaki.consoleTakionVersion(page.mac));
                        return at < 0 ? 0 : at + 1;
                    }
                    currentIndex: saved()
                    onActivated: (index) => {
                        Chiaki.setConsoleTakionVersion(page.mac, index === 0 ? 0 : versions[index - 1]);
                        // Choosing sets the box's own index, which would no longer follow what is saved
                        Qt.callLater(() => currentIndex = Qt.binding(saved));
                    }
                }
            }

            SettingRow {
                title: qsTr("Hardware ID")
                visible: page.mac.length > 0
                Label {
                    text: Chiaki.settings.streamerMode ? qsTr("Hidden in streamer mode") : page.mac.toUpperCase()
                    font.pixelSize: Theme.fontBody
                    font.family: "monospace"
                    color: Theme.text
                }
            }

            SettingRow {
                title: qsTr("Forget console")
                note: qsTr("Removes the registration. Register the console again to play on it.")
                C.GlassButton {
                    id: forgetButton
                    destructive: true
                    iconName: "delete"
                    text: qsTr("Forget Console")
                    onClicked: root.showConfirmDialog(qsTr("Forget %1?").arg(page.title), qsTr("You'll need to register it again to play on it."), () => {
                        const registered = Chiaki.settings.registeredHosts;
                        for (let i = 0; i < registered.length; i++) {
                            if (registered[i].mac.toLowerCase() === page.mac.toLowerCase()) {
                                Chiaki.settings.deleteRegisteredHost(i);
                                break;
                            }
                        }
                        root.closePage(page);
                    }, null, null, {yes: qsTr("Forget"), destructive: true})
                }
            }
        }
    }
}
