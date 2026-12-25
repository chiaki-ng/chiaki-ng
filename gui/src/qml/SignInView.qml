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
    // For another account beside those that are there
    property bool adding: false
    readonly property var qr: Chiaki.qrSignIn
    readonly property bool signsIn: true
    readonly property bool compact: height < 900
    // As on a small window, where the mark and the sizes give way to the code
    readonly property bool tight: height < 700
    // Every sign-in starts with who it goes through; the code and the browser come after that
    property bool understood: false
    // Set once the web browser sign-in that was open on top has worked
    property bool browserSignedIn: false
    // What signing in was for, such as choosing a console of the account
    property var then: null
    // Nothing around the code but what is needed to use it
    readonly property bool tiny: height < 560

    // Who was there before
    property var before
    Component.onCompleted: before = root.accountsNow()

    // Signed in: on to what that was for, or back to the consoles. Another account added returns to the accounts.
    function leave() {
        const next = then;
        if (next || adding)
            root.closePage(signIn);
        else
            root.showMainView();
        if (next)
            next();
    }

    function close() {
        qr.cancel();
        root.closeDialog();
    }

    // Continues once the notice is read
    function start() {
        understood = true;
        mover.forget();
        browserTile.forceActiveFocus(Qt.TabFocusReason);
        askForCode();
    }

    function askForCode() {
        if (qr.step === "idle" || qr.step === "failed" || qr.step === "signedIn")
            Chiaki.startQrSignIn(adding);
    }

    function restoreFocus() {
        mover.restore(understood ? browserTile : understandButton);
    }

    Keys.onEscapePressed: close()
    Keys.onPressed: (event) => {
        if (event.key >= Qt.Key_Left && event.key <= Qt.Key_Down) {
            // What is above the buttons scrolls where it doesn't fit
            if (!mover.move(event.key)) {
                const view = understood ? codeView : noticeView;
                const step = event.key === Qt.Key_Up ? -80 : event.key === Qt.Key_Down ? 80 : 0;
                view.contentY = Math.max(0, Math.min(view.contentHeight - view.height, view.contentY + step));
            }
            event.accepted = true;
        }
    }

    C.FocusMover {
        id: mover
        area: signIn
        scope: signIn
    }

    StackView.onActivated: {
        if (browserSignedIn) {
            leave();
            return;
        }
        if (understood)
            askForCode();
        restoreFocus();
    }

    // A code that failed is replaced with New Code
    readonly property string step: qr.step
    onStepChanged: {
        if (step === "failed" && understood && StackView.status === StackView.Active)
            Qt.callLater(() => mover.isStop(newCodeTile) && mover.take(newCodeTile));
    }

    Connections {
        target: signIn.qr
        function onSignedIn(online_id, account_id) {
            Chiaki.settings.remotePlayAsk = false;
            // Another account than the one asked for is said in any case
            const other = root.signedInText(signIn.before, signIn.adding, account_id);
            if (signIn.then) {
                signIn.leave();
                if (other)
                    root.showInfoDialog(qsTr("Signed In"), other);
                return;
            }
            signIn.leave();
            root.showInfoDialog(qsTr("Signed In"), other
                || (online_id && !Chiaki.settings.streamerMode ? qsTr("Signed in to PlayStation Network as %1.").arg(online_id) : qsTr("Signed in to PlayStation Network.")));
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
        height: Math.min(parent.height - 24, notice.implicitHeight + noticeButtons.height + 2 * edge + 26)
        readonly property int edge: signIn.tiny ? 20 : 36
        radius: Theme.radiusModal
        color: Theme.panelRaised
        border.color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.45)
        Flickable {
            id: noticeView
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                bottom: noticeButtons.top
                margins: parent.edge
                bottomMargin: 26
            }
            contentHeight: notice.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            ScrollBar.vertical: C.ScrollBar {}
            ColumnLayout {
                id: notice
                width: noticeView.width
                spacing: signIn.tiny ? 12 : 18
                // Why this came up by itself
                Label {
                    Layout.fillWidth: true
                    visible: signIn.expired
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: qsTr("Your PlayStation sign-in expired. Sign in again to play over the internet and to register consoles through PlayStation.")
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
                C.Icon {
                    Layout.alignment: Qt.AlignHCenter
                    visible: !signIn.tiny
                    name: "warning"
                    size: 52
                    color: Theme.warning
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: qsTr("chiaki-ng is an independent, unofficial client.")
                    font.pixelSize: Theme.fontHeadline
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    lineHeight: 1.2
                    text: qsTr("Signing in gives chiaki-ng access to your PlayStation account for remote play, your library and notifications. Your sign-in is kept only on this device and is sent only to PlayStation's own servers, never to chiaki-ng's developers or anyone else. The source code is available for you to audit under the terms of the AGPLv3.")
                    font.pixelSize: Theme.fontBody
                    color: Theme.secondaryText
                }
            }
        }
        Flow {
            id: noticeButtons
            // In the middle, or one under the other
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: parent.edge
            width: Math.min(parent.width - 2 * parent.edge, understandButton.width + noticeBack.width + 15)
            spacing: 14
            C.GlassButton {
                id: understandButton
                prominent: true
                implicitHeight: 48
                iconName: "check"
                text: qsTr("I Understand, Sign In")
                onClicked: signIn.start()
            }
            C.GlassButton {
                id: noticeBack
                implicitHeight: 48
                text: qsTr("Back")
                onClicked: signIn.close()
            }
        }
    }

    Flickable {
        id: codeView
        visible: signIn.understood
        readonly property int room: parent.height - 32 - codeButtons.height - code.spacing
        height: Math.min(contentHeight, room)
        width: Math.min(parent.width - 48, 640)
        x: (parent.width - width) / 2
        y: (parent.height - height - codeButtons.height - code.spacing) / 2
        contentHeight: code.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: C.ScrollBar {}
        ColumnLayout {
            id: code
            width: codeView.width
            spacing: signIn.compact ? 14 : 22

            Image {
                visible: !signIn.tight
                Layout.alignment: Qt.AlignHCenter
                source: "qrc:/icons/chiaking-logo-white.svg"
                sourceSize.height: signIn.compact ? 64 : 96
                fillMode: Image.PreserveAspectFit
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: signIn.expired ? qsTr("Sign in to PlayStation again") : signIn.adding ? qsTr("Add a PlayStation account") : qsTr("Sign in to PlayStation")
                font.pixelSize: signIn.compact ? Theme.fontHeadline : 32
                font.weight: Font.DemiBold
                color: Theme.text
            }

            Label {
                Layout.fillWidth: true
                visible: !signIn.tiny
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: signIn.expired ? qsTr("Your PlayStation sign-in expired. Sign in again to play over the internet and to register consoles through PlayStation.")
                                     : signIn.adding ? qsTr("The accounts that are here stay signed in.")
                                     : qsTr("Signing in lets you play outside your home network and register consoles without a PIN.")
                font.pixelSize: Theme.fontBody
                color: Theme.secondaryText
            }

            // The code, or what is happening instead
            Rectangle {
                id: codeCard
                Layout.alignment: Qt.AlignHCenter
                readonly property int side: signIn.tiny ? 160 : signIn.tight ? 190 : signIn.compact ? 220 : 300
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

        }
    }

    Row {
        id: codeButtons
        anchors.horizontalCenter: parent.horizontalCenter
        y: codeView.y + codeView.height + code.spacing
        visible: signIn.understood
        spacing: 14
        C.EntryTile {
            id: newCodeTile
            visible: signIn.qr.step === "failed"
            prominent: true
            size: signIn.compact ? 92 : 108
            iconName: "refresh"
            text: qsTr("New Code")
            onClicked: Chiaki.startQrSignIn(signIn.adding)
        }
        C.EntryTile {
            id: browserTile
            size: signIn.compact ? 92 : 108
            iconName: "globe"
            text: qsTr("Web Browser")
            onClicked: {
                signIn.qr.cancel();
                root.showPSNTokenDialog(signIn.expired, () => signIn.browserSignedIn = true, signIn.adding);
            }
        }
        C.EntryTile {
            visible: signIn.adding
            size: signIn.compact ? 92 : 108
            iconName: "person"
            text: qsTr("Account ID")
            onClicked: {
                signIn.qr.cancel();
                root.showAccountId(() => signIn.browserSignedIn = true);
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
