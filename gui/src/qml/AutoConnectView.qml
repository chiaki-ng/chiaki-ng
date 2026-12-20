import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// Waits for a console that was asked to wake.
WaitingView {
    id: view
    title: failed ? qsTr("Couldn't wake the console") : qsTr("Waking your console")
    text: qsTr("Waiting for it to answer")
    canCancel: false
    // A sign-in that is needed waits until the stream is over, which would take the screen from it
    readonly property bool waitsForConsole: true
    // The session that was waiting has ended while something lay over this
    property bool ended: false
    onCancelled: {
        canCancel = false;
        text = qsTr("Cancelling");
        failTimer.start();
    }

    Timer {
        interval: 1500
        running: true
        onTriggered: view.canCancel = true
    }

    // Something else can have been over this
    StackView.onActivated: {
        if (ended)
            root.showMainView();
        else if (failed)
            failTimer.restart();
    }

    Timer {
        id: failTimer
        interval: 2000
        onTriggered: {
            if (view.StackView.status !== StackView.Active)
                return;
            const waiting = Chiaki.session;
            Chiaki.stopAutoConnect();
            // A session that was waiting shows the main view once it has ended
            if (!waiting)
                root.showMainView();
        }
    }

    Connections {
        target: Chiaki

        function onSessionChanged() {
            if (Chiaki.session)
                return;
            if (view.StackView.status === StackView.Active)
                root.showMainView();
            else
                view.ended = true;
        }

        function onWakeupStartFailed() {
            view.canCancel = false;
            view.failed = true;
            view.text = qsTr("The console didn't answer.");
            failTimer.start();
        }
    }
}
