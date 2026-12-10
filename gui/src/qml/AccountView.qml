import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The signed-in PlayStation account: who it is, and signing in again or out.
PageScaffold {
    id: page
    title: Chiaki.settings.psnOnlineId || qsTr("PlayStation account")
    subtitle: qsTr("Signed in to PlayStation Network")
    contentWidth: 760

    StackView.onActivated: refreshButton.forceActiveFocus(Qt.TabFocusReason)

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 14

        C.GlassPanel {
            Layout.fillWidth: true
            implicitHeight: details.implicitHeight + 40
            radius: Theme.radiusMedium
            RowLayout {
                id: details
                anchors.fill: parent
                anchors.margins: 20
                spacing: 18
                Rectangle {
                    Layout.preferredWidth: 64
                    Layout.preferredHeight: 64
                    radius: 32
                    color: Theme.slate
                    Text {
                        anchors.centerIn: parent
                        text: (Chiaki.settings.psnOnlineId || "?").charAt(0).toUpperCase()
                        font.pixelSize: 28
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label {
                        text: Chiaki.settings.psnOnlineId || qsTr("PlayStation account")
                        font.pixelSize: Theme.fontHeadline
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                    Label {
                        text: qsTr("Account ID: %1").arg(Chiaki.settings.streamerMode ? qsTr("hidden in streamer mode") : Chiaki.settings.psnAccountId)
                        font.pixelSize: Theme.fontCaption
                        font.family: "monospace"
                        color: Theme.secondaryText
                    }
                }
            }
        }

        RowLayout {
            Layout.topMargin: 6
            spacing: 12
            C.GlassButton {
                id: refreshButton
                glyph: "↻"
                text: qsTr("Refresh consoles")
                KeyNavigation.right: signInAgainButton
                onClicked: {
                    Chiaki.refreshPsnToken();
                    Chiaki.loadRecentlyPlayed(true);
                }
            }
            C.GlassButton {
                id: signInAgainButton
                text: qsTr("Sign in again")
                KeyNavigation.left: refreshButton
                KeyNavigation.right: signOutButton
                onClicked: root.showSignIn(true)
            }
            C.GlassButton {
                id: signOutButton
                destructive: true
                text: qsTr("Sign out")
                KeyNavigation.left: signInAgainButton
                onClicked: root.showConfirmDialog(qsTr("Sign Out"), qsTr("Sign out of PlayStation? Consoles you registered stay registered, but playing away from home and registering without a PIN need you to sign in again."), () => {
                    Chiaki.settings.psnRefreshToken = "";
                    Chiaki.settings.psnAuthToken = "";
                    Chiaki.settings.psnAuthTokenExpiry = "";
                    Chiaki.settings.psnAccountId = "";
                    root.closeDialog();
                })
            }
        }
    }
}
