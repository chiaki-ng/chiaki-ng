import QtQuick

import org.streetpea.chiaking

import "controls" as C

// Offers something a new user may want, which can also be asked again at the next start.
C.MessageDialog {
    id: dialog
    property var remotePlay
    property var callback
    firstButton: noButton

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
            root.remindToSignIn();
        else
            Chiaki.settings.remotePlayAsk = false;
    }

    C.GlassButton {
        id: noButton
        implicitHeight: 48
        text: qsTr("No")
        onClicked: dialog.reject()
    }
    C.GlassButton {
        implicitHeight: 48
        text: qsTr("Later")
        onClicked: dialog.close()
    }
    C.GlassButton {
        prominent: true
        implicitHeight: 48
        text: dialog.remotePlay ? qsTr("Sign In") : qsTr("Add to Steam")
        onClicked: {
            dialog.answered = true;
            dialog.close();
            dialog.restoreFocus();
            dialog.callback();
        }
    }
}
