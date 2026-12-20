import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// Waits for a console that was asked to wake.
WaitingView {
    id: view
    text: qsTr("Waiting for console...")
    canCancel: false
    // The session that was waiting has ended while something lay over this
    property bool ended: false
    onCancelled: {
        canCancel = false;
        text = qsTr("Cancelling connection...");
        failTimer.start();
    }

    Timer {
        interval: 1500
        running: true
        onTriggered: view.canCancel = true
    }

    // A sign-in asked for meanwhile lies over this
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
