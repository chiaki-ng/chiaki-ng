import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// Signs in to PlayStation Network with a QR code scanned on another device, or with a web browser.
Item {
    id: signIn
    // The saved sign-in stopped working and has to be renewed
    property bool expired: false
    readonly property var qr: Chiaki.qrSignIn
    readonly property bool compact: height < 760
    // Set while the web browser sign-in is open on top
    property bool usedBrowser: false

    function close() {
        qr.cancel();
        root.closeDialog();
    }

    Keys.onEscapePressed: close()

    StackView.onActivated: {
        // The browser sign-in sets remotePlayAsk when it opens and clears it once it has signed in
        if (usedBrowser) {
            usedBrowser = false;
            if (!Chiaki.settings.remotePlayAsk) {
                root.closeDialog();
                return;
            }
        }
        if (qr.step === "idle" || qr.step === "failed" || qr.step === "signedIn")
            Chiaki.startQrSignIn();
        browserTile.forceActiveFocus(Qt.TabFocusReason);
    }

    Connections {
        target: signIn.qr
        function onSignedIn(online_id) {
            Chiaki.settings.remotePlayAsk = false;
            root.closeDialog();
            root.showInfoDialog(qsTr("Signed in"), online_id ? qsTr("Signed in to PlayStation Network as %1.").arg(online_id)
                                                             : qsTr("Signed in to PlayStation Network."));
        }
    }

    AmbientBackground {
        anchors.fill: parent
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 640)
        spacing: signIn.compact ? 14 : 22

        Image {
            Layout.alignment: Qt.AlignHCenter
            source: "qrc:/icons/chiaking-logo.svg"
            sourceSize.height: signIn.compact ? 64 : 96
            fillMode: Image.PreserveAspectFit
        }

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: signIn.expired ? qsTr("Sign in to PlayStation again") : qsTr("Sign in to PlayStation")
            font.pixelSize: signIn.compact ? Theme.fontHeadline : 32
            font.weight: Font.DemiBold
            color: Theme.text
        }

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: signIn.expired ? qsTr("Your PlayStation sign-in expired. Sign in again to play over the internet and to register consoles through PlayStation.")
                                 : qsTr("Signing in lets you play outside your home network and register consoles without a PIN.")
            font.pixelSize: Theme.fontBody
            color: Theme.secondaryText
        }

        // The code, or what is happening instead
        Rectangle {
            id: codeCard
            Layout.alignment: Qt.AlignHCenter
            readonly property int side: signIn.compact ? 220 : 300
            implicitWidth: side
            implicitHeight: side
            radius: Theme.radiusMedium
            color: signIn.qr.step === "awaitingApproval" ? "white" : Theme.panel
            border.width: 1
            border.color: Theme.edge

            Image {
                anchors.fill: parent
                anchors.margins: 6
                visible: signIn.qr.step === "awaitingApproval" && signIn.qr.approvalUrl.length > 0
                source: visible ? "image://qr/" + encodeURIComponent(signIn.qr.approvalUrl) : ""
                sourceSize.width: codeCard.side * 2
                sourceSize.height: codeCard.side * 2
                fillMode: Image.PreserveAspectFit
                smooth: false
                cache: false
            }

            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width - 32
                visible: signIn.qr.step !== "awaitingApproval"
                spacing: 14
                BusyIndicator {
                    Layout.alignment: Qt.AlignHCenter
                    running: visible
                    visible: signIn.qr.step === "preparing" || signIn.qr.step === "signingIn" || signIn.qr.step === "idle"
                    Material.accent: Theme.accent
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: {
                        switch (signIn.qr.step) {
                        case "signingIn": return qsTr("Signing in");
                        case "failed": return signIn.qr.failure;
                        case "signedIn": return qsTr("Signed in");
                        default: return qsTr("Preparing a sign-in code");
                        }
                    }
                    font.pixelSize: Theme.fontCallout
                    color: signIn.qr.step === "failed" ? Theme.danger : Theme.secondaryText
                }
            }
        }

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            visible: signIn.qr.step === "awaitingApproval"
            text: qsTr("Scan this code with your phone, sign in to PlayStation there and approve this device.")
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
        }

        // The six digits, for a phone that cannot scan the code
        ColumnLayout {
            Layout.alignment: Qt.AlignHCenter
            visible: signIn.qr.step === "awaitingApproval" && signIn.qr.userCode.length > 0
            spacing: 2
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("PlayStation sign-in code")
                font.pixelSize: Theme.fontCaption
                font.weight: Font.DemiBold
                font.letterSpacing: 1.2
                color: Theme.tertiaryText
            }
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: signIn.qr.userCode.replace(/(\d{3})(\d{3})/, "$1 $2")
                font.pixelSize: 30
                font.weight: Font.DemiBold
                font.letterSpacing: 4
                color: Theme.text
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 14
            C.EntryTile {
                id: newCodeTile
                visible: signIn.qr.step === "failed"
                prominent: true
                size: signIn.compact ? 92 : 108
                glyph: "↻"
                text: qsTr("New code")
                onClicked: Chiaki.startQrSignIn()
            }
            C.EntryTile {
                id: browserTile
                size: signIn.compact ? 92 : 108
                glyph: "◍"
                text: qsTr("Web browser")
                onClicked: {
                    signIn.qr.cancel();
                    signIn.usedBrowser = true;
                    root.showPSNTokenDialog("", signIn.expired);
                }
            }
            C.EntryTile {
                size: signIn.compact ? 92 : 108
                glyph: "‹"
                text: qsTr("Back")
                onClicked: signIn.close()
            }
        }
    }
}
