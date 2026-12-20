import QtQuick

import org.streetpea.chiaking

import "controls" as C

// Offers something a new user may want, which can also be asked again at the next start.
C.MessageDialog {
    id: dialog
    property var remotePlay
    property var callback
    firstButton: yesButton

    onRejected: {
        if (dialog.remotePlay)
            Chiaki.settings.remotePlayAsk = false;
        else
            Chiaki.settings.addSteamShortcutAsk = false;
    }
    onClosed: {
        if (answered || remotePlay || !Chiaki.settings.remotePlayAsk)
            return;
        if (!Chiaki.settings.psnRefreshToken || !Chiaki.settings.psnAuthToken || !Chiaki.settings.psnAuthTokenExpiry || !Chiaki.settings.psnAccountId)
            root.showRemindDialog(qsTr("Remote Play via PSN"), qsTr("Would you like to connect to PSN?\nThis enables:\n- Automatic registration\n- Playing outside of your home network without port forwarding?") + "\n\n" + qsTr("(Note: If you select no now and want to do this later, go to the Config section of the settings.)"), true, () => root.showSignIn(false));
        else
            Chiaki.settings.remotePlayAsk = false;
    }

    C.GlassButton {
        id: yesButton
        prominent: true
        text: qsTr("Yes")
        onClicked: {
            dialog.answered = true;
            dialog.close();
            dialog.restoreFocus();
            dialog.callback();
        }
    }
    C.GlassButton {
        text: qsTr("No")
        onClicked: dialog.reject()
    }
    C.GlassButton {
        text: qsTr("Remind Me Later")
        onClicked: dialog.close()
    }
}
