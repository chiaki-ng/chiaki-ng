import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// Waits for a console that was asked to wake.
WaitingView {
    id: view
    text: qsTr("Waiting for console...")
    canCancel: false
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
    StackView.onActivated: if (failed) failTimer.restart()

    Timer {
        id: failTimer
        interval: 2000
        onTriggered: {
            if (view.StackView.status !== StackView.Active)
                return;
            Chiaki.stopAutoConnect();
            root.showMainView();
        }
    }

    Connections {
        target: Chiaki

        function onWakeupStartFailed() {
            view.canCancel = false;
            view.failed = true;
            view.text = qsTr("The console didn't answer.");
            failTimer.start();
        }
    }
}
