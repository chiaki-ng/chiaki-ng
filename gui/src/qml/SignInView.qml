import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// Signs in to PlayStation Network with a QR code scanned on another device, or with a web browser.
FocusScope {
    id: signIn
    // The saved sign-in stopped working and has to be renewed
    property bool expired: false
    readonly property var qr: Chiaki.qrSignIn
    readonly property bool compact: height < 900
    // Every sign-in starts with who it goes through; the code and the browser come after that
    property bool understood: false
    // Set while the web browser sign-in is open on top
    property bool usedBrowser: false

    function close() {
        qr.cancel();
        root.closeDialog();
    }

    // Continues once the notice is read
    function start() {
        understood = true;
        mover.forget();
        browserTile.forceActiveFocus(Qt.TabFocusReason);
        if (qr.step === "idle" || qr.step === "failed" || qr.step === "signedIn")
            Chiaki.startQrSignIn();
    }

    function restoreFocus() {
        mover.restore(understood ? browserTile : understandButton);
    }

    Keys.onEscapePressed: close()
    Keys.onPressed: (event) => {
        if (event.key >= Qt.Key_Left && event.key <= Qt.Key_Down) {
            mover.move(event.key);
            event.accepted = true;
        }
    }

    C.FocusMover {
        id: mover
        area: signIn
        scope: signIn
    }

    StackView.onActivated: {
        // The browser sign-in sets remotePlayAsk when it opens and clears it once it has signed in
        if (usedBrowser) {
            usedBrowser = false;
            if (!Chiaki.settings.remotePlayAsk) {
                root.closeDialog();
                return;
            }
        }
        if (understood)
            start();
        else
            restoreFocus();
    }

    Connections {
        target: signIn.qr
        function onSignedIn(online_id) {
            Chiaki.settings.remotePlayAsk = false;
            root.closeDialog();
            root.showInfoDialog(qsTr("Signed in"), online_id && !Chiaki.settings.streamerMode ? qsTr("Signed in to PlayStation Network as %1.").arg(online_id)
                                                             : qsTr("Signed in to PlayStation Network."));
        }
    }

    AmbientBackground {
        anchors.fill: parent
    }

    // What signing in through this app means, before anything is asked of PlayStation
    C.GlassPanel {
        anchors.centerIn: parent
        visible: !signIn.understood
        width: Math.min(parent.width - 48, 720)
        height: notice.implicitHeight + 72
        radius: Theme.radiusModal
        color: Theme.panelRaised
        border.color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.45)
        ColumnLayout {
            id: notice
            anchors.fill: parent
            anchors.margins: 36
            spacing: 18
            C.Icon {
                Layout.alignment: Qt.AlignHCenter
                name: "warning"
                size: 52
                color: Theme.warning
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("This application is an independent, unofficial client.")
                font.pixelSize: Theme.fontHeadline
                font.weight: Font.DemiBold
                color: Theme.text
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                lineHeight: 1.2
                text: qsTr("chiaki-ng is an independent, unofficial client. Signing in gives it access to your PlayStation account for remote play, your library and notifications. Your sign-in is kept only on this device and is sent only to PlayStation's own servers, never to chiaki-ng's developers or anyone else. The source code is available for you to audit under the terms of the AGPLv3.")
                font.pixelSize: Theme.fontBody
                color: Theme.secondaryText
            }
            Row {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 8
                spacing: 14
                C.GlassButton {
                    id: understandButton
                    prominent: true
                    implicitHeight: 48
                    iconName: "check"
                    text: qsTr("I understand, continue to sign in")
                    onClicked: signIn.start()
                }
                C.GlassButton {
                    implicitHeight: 48
                    text: qsTr("Back")
                    onClicked: signIn.close()
                }
            }
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        visible: signIn.understood
        width: Math.min(parent.width - 48, 640)
        spacing: signIn.compact ? 14 : 22

        Image {
            Layout.alignment: Qt.AlignHCenter
            source: "qrc:/icons/chiaking-logo-white.svg"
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
                iconName: "refresh"
                text: qsTr("New code")
                onClicked: Chiaki.startQrSignIn()
            }
            C.EntryTile {
                id: browserTile
                size: signIn.compact ? 92 : 108
                iconName: "globe"
                text: qsTr("Web browser")
                onClicked: {
                    signIn.qr.cancel();
                    signIn.usedBrowser = true;
                    root.showPSNTokenDialog("", signIn.expired);
                }
            }
            C.EntryTile {
                size: signIn.compact ? 92 : 108
                iconName: "back"
                text: qsTr("Back")
                onClicked: signIn.close()
            }
        }
    }
}
