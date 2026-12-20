import QtQuick

import org.streetpea.chiaking

import "controls" as C

// Asks before something happens. It opens on No, the safe answer, and Circle leaves without either answer.
C.MessageDialog {
    id: dialog
    property var callback
    // Called by the No button, for questions where that is an answer of its own
    property var rejectCallback
    // Called when it closes without an answer, for questions that keep something waiting
    property var dismissCallback
    onClosed: if (!answered && dismissCallback) dismissCallback()
    // Says what it does, such as "Delete"; red for what can't be taken back
    property alias yesText: yesButton.text
    property alias destructive: yesButton.destructive
    property alias noText: noButton.text
    // An answer of its own between the two, where there is one
    property alias otherText: otherButton.text
    property var otherCallback
    firstButton: noButton

    function answer(action) {
        answered = true;
        close();
        restoreFocus();
        if (action)
            action();
    }

    C.GlassButton {
        id: noButton
        implicitHeight: 48
        onClicked: dialog.answer(dialog.rejectCallback)
    }
    C.GlassButton {
        id: otherButton
        visible: text.length > 0
        implicitHeight: 48
        onClicked: dialog.answer(dialog.otherCallback)
    }
    C.GlassButton {
        id: yesButton
        prominent: true
        implicitHeight: 48
        onClicked: dialog.answer(dialog.callback)
    }
}
