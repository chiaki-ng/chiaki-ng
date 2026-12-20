import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Connects to a console through PlayStation, or registers one that way.
WaitingView {
    id: view
    property bool cancelling: false
    property bool registOnly: false
    covered: pinDialog.shown
    takeFocus: pinDialog.shown ? pinDialog.focusInside : failure.failed ? failure.focusAction : null
    title: failed ? (registOnly ? qsTr("Couldn't register the console") : qsTr("Couldn't start the stream"))
        : registOnly ? qsTr("Registering your console") : qsTr("Starting your stream")
    text: qsTr("Contacting the console through PlayStation")

    onCancelled: {
        canCancel = false;
        cancelling = true;
        text = qsTr("Cancelling");
        Chiaki.psnCancel(false);
    }

    // Closes once it is on top. A sign-in that expired meanwhile lies over it, and closing this one then would
    // take that away and leave this, where nothing can be pressed.
    property bool finished: false
    function leave() {
        finished = true;
        if (StackView.status === StackView.Active)
            root.showMainView();
    }
    StackView.onActivated: if (finished) root.showMainView()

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
        onTriggered: view.leave()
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
                view.leave();
            }
            onRetried: Chiaki.restartSession()
            onRetriedWithSaved: Chiaki.restartWithSavedSettings()
        }
    }

    // The PIN of the user on the console, asked as over a stream
    FocusScope {
        id: pinDialog
        property bool shown: false
        property bool incorrect: false
        anchors.fill: parent
        visible: shown
        function open() {
            if (shown)
                return;
            shown = true;
            Chiaki.window.grabInput();
            view.restoreFocus();
        }
        // Also when the session it was for is over
        function close() {
            if (!shown)
                return;
            shown = false;
            Chiaki.window.releaseInput();
            view.restoreFocus();
        }
        // Keeps its place in the pad when the view behind changes
        function focusInside() {
            if (!activeFocus && pinLoader.item)
                pinLoader.item.focusInitialItem();
        }
        Component.onDestruction: close()
        Rectangle {
            anchors.fill: parent
            color: Theme.dimHeavy
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
            onWheel: {}
        }
        Loader {
            id: pinLoader
            anchors.centerIn: parent
            active: pinDialog.shown
            sourceComponent: StreamTextQuestion {
                title: qsTr("Console login PIN")
                text: pinDialog.incorrect ? qsTr("That PIN wasn't right. Try again.") : qsTr("Enter the 4 digits your user on the console signs in with.")
                digits: 4
                secret: Chiaki.settings.streamerMode
                onAnswered: (value) => {
                    pinDialog.close();
                    Chiaki.enterPin(value);
                }
                onRejected: {
                    pinDialog.close();
                    Chiaki.stopSession(false);
                }
            }
        }
    }

    Connections {
        target: Chiaki

        function onConnectStateChanged() {
            switch (Chiaki.connectState) {
            case Chiaki.PsnConnectState.WaitingForInternet:
                view.text = qsTr("Waiting for an internet connection");
                break;
            case Chiaki.PsnConnectState.LinkingConsole:
                view.text = view.registOnly ? qsTr("Saving the registration") : qsTr("Linking chiaki-ng with the console");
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
                view.text = qsTr("Opening the connection for the stream");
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
                view.leave();
        }

        function onSessionError(title, text) {
            pinDialog.close();
            view.canCancel = false;
            failure.errorTitle = title;
            failure.errorText = text;
            failure.newSettings = Chiaki.triesNewSettings;
            failure.focusAction();
        }

        function onSessionPinDialogRequested(incorrect) {
            pinDialog.incorrect = incorrect;
            pinDialog.open();
        }
    }
}
