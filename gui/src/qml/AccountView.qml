import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The signed-in PlayStation account: who it is, and signing in again or out.
PageScaffold {
    id: page
    readonly property string shownName: Chiaki.settings.streamerMode ? "" : Chiaki.settings.psnOnlineId
    readonly property var details: Chiaki.accountDetails
    // Closed for the sign-in when that expires
    readonly property bool needsSignIn: true
    // Whether PlayStation is being asked for the consoles, and what came of it
    property bool refreshing: false
    property string refreshResult: ""
    title: qsTr("PlayStation Account")
    firstFocus: refreshButton

    StackView.onActivated: Chiaki.loadAccountDetails()

    function plusText() {
        switch (details.tier) {
        case "premium": return qsTr("PlayStation Plus Premium");
        case "extra": return qsTr("PlayStation Plus Extra");
        case "essential": return qsTr("PlayStation Plus Essential");
        default: return details.plus === true ? qsTr("PlayStation Plus") : details.plus === false ? qsTr("No PlayStation Plus") : "";
        }
    }

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 18

        C.GlassPanel {
            Layout.fillWidth: true
            implicitHeight: identity.implicitHeight + 56
            radius: Theme.radiusLarge
            RowLayout {
                id: identity
                anchors.fill: parent
                anchors.margins: 28
                spacing: 24
                Item {
                    Layout.preferredWidth: 96
                    Layout.preferredHeight: 96
                    Rectangle {
                        anchors.fill: parent
                        radius: width / 2
                        color: Theme.slate
                        C.Icon {
                            anchors.centerIn: parent
                            visible: initial.text.length === 0
                            name: "person"
                            size: 48
                        }
                        Text {
                            id: initial
                            anchors.centerIn: parent
                            text: page.shownName.charAt(0).toUpperCase()
                            font.pixelSize: 40
                            font.weight: Font.DemiBold
                            color: Theme.text
                        }
                    }
                    GameCover {
                        anchors.fill: parent
                        radius: width / 2
                        placeholder: false
                        source: Chiaki.settings.streamerMode ? "" : page.details.avatar || ""
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Label {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: Chiaki.settings.streamerMode ? qsTr("Name hidden in streamer mode") : page.shownName || qsTr("Signed In")
                        font.pixelSize: Theme.fontHeadline + 2
                        font.weight: Font.DemiBold
                        color: Theme.text
                        elide: Text.ElideRight
                    }
                    Rectangle {
                        visible: plusLabel.text.length > 0
                        implicitWidth: plusLabel.implicitWidth + 24
                        implicitHeight: 28
                        radius: 14
                        color: page.details.plus ? Qt.rgba(0.95, 0.76, 0.27, 0.16) : Theme.control
                        Text {
                            id: plusLabel
                            anchors.centerIn: parent
                            text: page.plusText()
                            font.pixelSize: Theme.fontCaption
                            font.weight: Font.DemiBold
                            color: page.details.plus ? "#f2c94c" : Theme.secondaryText
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: Chiaki.settings.psnAccountId.length > 0
                        text: qsTr("Account ID: %1").arg(Chiaki.settings.streamerMode ? qsTr("hidden in streamer mode") : Chiaki.settings.psnAccountId)
                        font.pixelSize: Theme.fontCaption
                        color: Theme.tertiaryText
                        elide: Text.ElideRight
                    }
                }
            }
        }

        // Trophies, games and invitations come only with a QR code sign-in
        Label {
            Layout.fillWidth: true
            visible: !Chiaki.psnPagesAvailable
            wrapMode: Text.WordWrap
            text: qsTr("Sign in again with a QR code to see trophies, recently played games and invitations here.")
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
        }

        Flow {
            Layout.fillWidth: true
            spacing: 12
            C.GlassButton {
                id: refreshButton
                iconName: "refresh"
                text: page.refreshing ? qsTr("Refreshing…") : qsTr("Refresh Consoles")
                onClicked: {
                    if (page.refreshing)
                        return;
                    page.refreshResult = "";
                    page.refreshing = true;
                    Chiaki.refreshPsnToken();
                    Chiaki.loadRecentlyPlayed(true);
                }
            }
            C.GlassButton {
                iconName: "qr"
                text: qsTr("Sign In Again")
                onClicked: root.showSignIn(false)
            }
            C.GlassButton {
                destructive: true
                iconName: "signout"
                text: qsTr("Sign Out")
                onClicked: root.showConfirmDialog(qsTr("Sign out of PlayStation?"), qsTr("Your consoles stay registered. Playing away from home and registering without a PIN need you to sign in again."), () => {
                    Chiaki.signOut();
                    root.closePage(page);
                }, null, null, {yes: qsTr("Sign Out"), destructive: true})
            }
        }

        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.WordWrap
            text: page.refreshResult
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
        }
        Connections {
            target: Chiaki
            function onPsnHostsRefreshed(answered, count) {
                if (!page.refreshing)
                    return;
                page.refreshing = false;
                page.refreshResult = !answered ? qsTr("PlayStation didn't answer. Check the internet connection and try again.")
                    : count === 0 ? qsTr("PlayStation lists no PS5 on this account.")
                    : count === 1 ? qsTr("PlayStation lists 1 PS5 on this account.") : qsTr("PlayStation lists %1 PS5s on this account.").arg(count);
            }
        }
    }
}
