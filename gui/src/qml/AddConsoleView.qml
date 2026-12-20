import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Chooses how to add a console: found on this network, by its address, or through the PlayStation account.
PageScaffold {
    id: page
    title: qsTr("Add Console")
    subtitle: qsTr("Register a console once and play on it from here.")
    readonly property bool signedIn: !!(Chiaki.settings.psnRefreshToken && Chiaki.settings.psnAccountId)

    firstFocus: networkTile

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 26

        Row {
            Layout.alignment: Qt.AlignHCenter
            spacing: 18
            C.EntryTile {
                id: networkTile
                size: 170
                prominent: true
                iconName: "home"
                text: qsTr("On This Network")
                onClicked: root.showRegistDialog("255.255.255.255", true)
            }
            C.EntryTile {
                size: 170
                iconName: "address"
                text: qsTr("By Address")
                onClicked: root.showManualHostDialog()
            }
            C.EntryTile {
                size: 170
                iconName: "globe"
                text: qsTr("Through PlayStation")
                onClicked: root.registerThroughAccount()
            }
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: Math.min(640, page.width - 56)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: page.signedIn
                ? qsTr("On this network and by address pair with the PIN the console shows in its Remote Play settings. Through PlayStation needs no PIN.")
                : qsTr("On this network and by address pair with the PIN the console shows in its Remote Play settings. Sign in to PlayStation to register without a PIN.")
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
        }
    }
}
