import QtQuick

import org.streetpea.chiaking

import "controls" as C

// Asks before something happens. It opens on No, the safe answer, and Circle leaves without either answer.
C.MessageDialog {
    id: dialog
    property var callback
    // Called by the No button, for questions where that is an answer of its own
    property var rejectCallback
    property alias yesText: yesButton.text
    property alias noText: noButton.text
    firstButton: noButton

    function answer(action) {
        answered = true;
        close();
        restoreFocus();
        if (action)
            action();
    }

    C.GlassButton {
        id: yesButton
        prominent: true
        text: qsTr("Yes")
        onClicked: dialog.answer(dialog.callback)
    }
    C.GlassButton {
        id: noButton
        text: qsTr("No")
        onClicked: dialog.answer(dialog.rejectCallback)
    }
}
