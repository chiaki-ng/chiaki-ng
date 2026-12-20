import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Adds a console by its address, for one that isn't found by itself.
PageScaffold {
    id: page
    title: qsTr("Add by Address")
    subtitle: qsTr("For a console that isn't found by itself, such as one on another network.")
    firstFocus: hostField

    // What the address belongs to: a registered console, or a new one that pairs when you first play on it
    readonly property var choices: {
        const list = [];
        const registered = Chiaki.settings.registeredHosts;
        for (let i = 0; i < registered.length; ++i)
            list.push({ name: Chiaki.settings.streamerMode ? root.shownName("", registered[i].ps5) : "%1 (%2)".arg(registered[i].name).arg(registered[i].mac.toUpperCase()), mac: registered[i].mac });
        list.push({ name: qsTr("A new console, registered when I first play"), mac: "" });
        return list;
    }
    // The hardware id of the chosen console, or empty for a new one, which it is unless chosen, so an address is
    // never given to the wrong console unnoticed
    property string chosen
    readonly property bool canAdd: /^[^\s\/]+$/.test(hostField.text.trim())

    Keys.onMenuPressed: add()

    function add() {
        if (!canAdd)
            return;
        const address = hostField.text.trim(), mac = chosen;
        Chiaki.addManualHost(mac, address);
        root.showNewConsole(host => mac ? host.mac === mac : host.manual && host.address === address);
    }

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 14

        SettingRow {
            title: qsTr("Address")
            note: qsTr("Such as 192.168.1.50 or console.local. The console shows it under Settings > Network > View Connection Status.")
            C.TextField {
                id: hostField
                Layout.fillWidth: true
                echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
                navigate: page.mover.move
            }
        }

        SettingRow {
            title: qsTr("Console")
            C.ComboBox {
                id: consoleCombo
                Layout.fillWidth: true
                textRole: "name"
                model: page.choices
                function place() {
                    const at = page.choices.findIndex(choice => choice.mac === page.chosen);
                    return at < 0 ? page.choices.length - 1 : at;
                }
                currentIndex: place()
                onActivated: (index) => {
                    page.chosen = page.choices[index].mac;
                    // The list may change while this is open
                    Qt.callLater(() => currentIndex = Qt.binding(place));
                }
                navigate: page.mover.move
            }
        }

    }

    footer: C.GlassButton {
        prominent: true
        implicitHeight: 48
        iconName: "plus"
        text: qsTr("Add")
        enabled: page.canAdd
        onClicked: page.add()
    }
}
