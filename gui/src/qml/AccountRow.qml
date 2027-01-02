import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

ColumnLayout {
    property string mac
    property var accounts: []
    property var picked: null
    property bool showArrows
    readonly property var account: accounts.find(a => a.profile === picked) || accounts.find(a => a.current) || accounts[0] || {profile: "", label: "", current: false}
    readonly property string selected: account.profile
    signal step(int dir)

    function next(dir) {
        const profiles = accounts.map(a => a.profile);
        return profiles[(profiles.indexOf(selected) + dir + profiles.length) % profiles.length];
    }

    Label {
        text: qsTr("Profile")
        opacity: 0.7
    }

    RowLayout {
        Layout.fillWidth: true
        ToolButton { text: "◀"; visible: accounts.length > 1; opacity: showArrows ? 1 : 0.4; focusPolicy: Qt.NoFocus; onClicked: step(-1) }
        Button {
            text: account.label
            font.bold: account.current
            highlighted: showArrows
            Layout.fillWidth: true
            Layout.minimumWidth: 100
            Layout.maximumWidth: 220
            focusPolicy: Qt.NoFocus
            onClicked: Chiaki.connectToHostAs(mac, selected)
            Material.roundedScale: Material.SmallScale
        }
        ToolButton { text: "▶"; visible: accounts.length > 1; opacity: showArrows ? 1 : 0.4; focusPolicy: Qt.NoFocus; onClicked: step(1) }
    }
}
