import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Chooses how to add a console: found on this network, by its address, or through the PlayStation account.
PageScaffold {
    id: page
    title: qsTr("Add console")
    subtitle: qsTr("Register a console once and play on it from here.")
    readonly property bool signedIn: !!(Chiaki.settings.psnRefreshToken && Chiaki.settings.psnAccountId)

    StackView.onActivated: networkTile.forceActiveFocus(Qt.TabFocusReason)

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 26

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 18
            C.EntryTile {
                id: networkTile
                size: 170
                prominent: true
                glyph: "⌂"
                text: qsTr("On this network")
                onClicked: root.showRegistDialog("255.255.255.255", true)
            }
            C.EntryTile {
                size: 170
                glyph: "⌖"
                text: qsTr("By address")
                onClicked: root.showManualHostDialog()
            }
            C.EntryTile {
                size: 170
                glyph: "◍"
                text: qsTr("Through PlayStation")
                onClicked: page.signedIn ? root.showAccountConsoles() : root.showSignIn(false)
            }
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: 640
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: page.signedIn
                ? qsTr("On this network and by address pair with the PIN the console shows under Settings > System > Remote Play > Link Device. Through PlayStation needs no PIN.")
                : qsTr("On this network and by address pair with the PIN the console shows under Settings > System > Remote Play > Link Device. Sign in to PlayStation to register without a PIN.")
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
        }
    }
}
