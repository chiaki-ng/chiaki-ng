import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Connects to a console through PlayStation, or registers one that way.
WaitingView {
    id: view
    property bool cancelling: false
    property bool registOnly: false
    takeFocus: failure.failed ? failure.focusAction : null
    text: qsTr("Contacting the console through PlayStation...")

    onCancelled: {
        canCancel = false;
        cancelling = true;
        text = qsTr("Cancelling the connection...");
        Chiaki.psnCancel(false);
    }

    function fail(message) {
        // A session says itself why it failed
        if (Chiaki.session || failure.failed)
            return;
        canCancel = false;
        if (!cancelling) {
            failed = true;
            text = message;
        }
        failTimer.start();
    }

    Timer {
        interval: 1500
        running: true
        onTriggered: if (!view.cancelling && !view.failed && !failure.failed) view.canCancel = true
    }

    Timer {
        id: failTimer
        interval: 2000
        onTriggered: root.showMainView()
    }

    // Why it failed and what to do about it, in place of the progress. It stays until it has been read.
    Rectangle {
        anchors.fill: parent
        visible: failure.failed
        color: Theme.base
        StreamLoading {
            id: failure
            anchors.fill: parent
            onDismissed: {
                Chiaki.dismissStreamMessage();
                root.showMainView();
            }
            onRetried: Chiaki.restartSession()
            onRetriedWithSaved: Chiaki.restartWithSavedSettings()
        }
    }

    C.MessageDialog {
        id: pinDialog
        property bool entered: false
        property bool abandoned: false
        firstButton: pinField
        // The session it was for is over
        function abandon() {
            if (!visible)
                return;
            abandoned = true;
            close();
        }
        function submit() {
            entered = true;
            close();
        }
        onAboutToShow: {
            entered = false;
            abandoned = false;
            title = qsTr("Console Login PIN");
            text = qsTr("Enter the four digits your user on the console is locked with.");
            pinField.clear();
            Chiaki.window.grabInput();
        }
        onOpened: pinField.readOnly = false
        onClosed: {
            Chiaki.window.releaseInput();
            if (abandoned)
                return;
            if (entered)
                Chiaki.enterPin(pinField.text);
            else
                Chiaki.stopSession(false);
        }
        C.TextField {
            id: pinField
            width: 160
            horizontalAlignment: TextInput.AlignHCenter
            echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
            validator: RegularExpressionValidator { regularExpression: /[0-9]{4}/ }
            inputMethodHints: Qt.ImhDigitsOnly
            navigate: (key) => {
                if (key === Qt.Key_Right || key === Qt.Key_Down)
                    (pinOk.enabled ? pinOk : pinCancel).forceActiveFocus(Qt.TabFocusReason);
            }
            onAccepted: pinDialog.submit()
        }
        C.GlassButton {
            id: pinOk
            anchors.verticalCenter: pinField.verticalCenter
            prominent: true
            text: qsTr("OK")
            enabled: pinField.acceptableInput
            onClicked: pinDialog.submit()
        }
        C.GlassButton {
            id: pinCancel
            anchors.verticalCenter: pinField.verticalCenter
            text: qsTr("Cancel")
            onClicked: pinDialog.close()
        }
    }

    Connections {
        target: Chiaki

        function onConnectStateChanged() {
            switch (Chiaki.connectState) {
            case Chiaki.PsnConnectState.WaitingForInternet:
                view.text = qsTr("Waiting for an internet connection...");
                break;
            case Chiaki.PsnConnectState.LinkingConsole:
                view.text = view.registOnly ? qsTr("Registering the console with chiaki-ng...") : qsTr("Linking chiaki-ng with the console...");
                view.canCancel = false;
                break;
            case Chiaki.PsnConnectState.RegisteringConsole:
                view.registOnly = true;
                break;
            case Chiaki.PsnConnectState.RegistrationFinished:
                view.text = qsTr("The console is registered.");
                failTimer.restart();
                break;
            case Chiaki.PsnConnectState.DataConnectionStart:
                view.text = qsTr("Console linked. Opening the connection for the stream...");
                view.canCancel = true;
                break;
            case Chiaki.PsnConnectState.DataConnectionFinished:
                view.canCancel = false;
                break;
            case Chiaki.PsnConnectState.ConnectFailed:
                view.fail(qsTr("The connection through PlayStation failed."));
                break;
            case Chiaki.PsnConnectState.ConnectFailedStart:
                view.fail(qsTr("PlayStation couldn't reach the console. Please try again."));
                break;
            case Chiaki.PsnConnectState.ConnectFailedConsoleUnreachable:
                view.fail(qsTr("The console couldn't be reached over the connection. This network probably doesn't allow it."));
                break;
            }
        }

        function onSessionChanged() {
            if (Chiaki.session)
                return;
            if (!failure.failed && !failTimer.running)
                root.showMainView();
        }

        function onSessionError(title, text) {
            pinDialog.abandon();
            view.canCancel = false;
            failure.errorTitle = title;
            failure.errorText = text;
            failure.newSettings = Chiaki.triesNewSettings;
            failure.focusAction();
        }

        function onSessionPinDialogRequested() {
            if (!pinDialog.visible)
                pinDialog.open();
        }
    }
}
