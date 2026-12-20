import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// Asks for a line of text over the stream, or for digits, which a controller can pick from a pad.
FocusScope {
    id: question
    property string title
    property string text
    // How many digits are asked for; 0 takes any text
    property int digits: 0
    property bool secret: false
    // In a window of its own, which has to be large enough for the controller's keyboard too
    property bool ownWindow: false
    property alias value: field.text
    readonly property bool editing: field.activeFocus
    readonly property bool acceptable: digits === 0 || (field.text.length === digits && /^[0-9]*$/.test(field.text))
    readonly property bool showsPad: digits > 0 && Chiaki.controllers.length > 0
    signal answered(string value)
    signal rejected()
    signal edited(string value)

    readonly property int keyboardRoom: ownWindow && field.keyboard ? field.keyboard.fullHeight + 16 : 0
    implicitWidth: keyboardRoom ? 664 : 460
    implicitHeight: layout.implicitHeight + 48 + keyboardRoom

    function focusInitialItem() {
        if (showsPad)
            pad.itemAt(0).forceActiveFocus(Qt.TabFocusReason);
        else
            field.forceActiveFocus(Qt.TabFocusReason);
    }

    // The pad goes away with the controller, and what is typed then belongs to the field
    onShowsPadChanged: Qt.callLater(keepFocus)
    function keepFocus() {
        if (activeFocus && !rows().some(row => row.some(item => item.activeFocus)))
            field.forceActiveFocus(Qt.TabFocusReason);
    }

    function accept() {
        if (acceptable)
            answered(field.text);
    }

    // The rows from top to bottom, each from left to right
    function rows() {
        const all = [[field]];
        if (showsPad)
            for (let row = 0; row < 2; ++row)
                all.push([0, 1, 2, 3, 4].map(column => pad.itemAt(row * 5 + column)));
        const buttons = [cancelButton];
        if (eraseButton.visible)
            buttons.push(eraseButton);
        if (okButton.enabled)
            buttons.push(okButton);
        all.push(buttons);
        return all;
    }

    function move(across, down) {
        const all = rows();
        for (let row = 0; row < all.length; ++row) {
            const column = all[row].findIndex(item => item.activeFocus);
            if (column < 0)
                continue;
            const next = all[row + down];
            if (!next)
                return;
            const target = down === 0 ? column + across
                : Math.round(column * (next.length - 1) / Math.max(1, all[row].length - 1));
            // From the field, OK is what most want next
            const item = next[down > 0 && all[row].length === 1 && next.length < 4 ? next.length - 1 : target];
            if (item)
                item.forceActiveFocus(Qt.TabFocusReason);
            return;
        }
        focusInitialItem();
    }

    // A digit, from the pad or typed while the pad has the focus
    function add(digit) {
        if (field.text.length < digits)
            field.text += digit;
        // The last digit leaves only OK to press
        if (acceptable)
            okButton.forceActiveFocus(Qt.TabFocusReason);
    }

    Keys.onPressed: (event) => {
        if (showsPad && /^[0-9]$/.test(event.text)) {
            add(event.text);
            event.accepted = true;
            return;
        }
        switch (event.key) {
        case Qt.Key_Up: move(0, -1); break;
        case Qt.Key_Down: move(0, 1); break;
        case Qt.Key_Left: move(-1, 0); break;
        case Qt.Key_Right: move(1, 0); break;
        case Qt.Key_Escape: rejected(); break;
        case Qt.Key_Menu: accept(); break;
        }
        event.accepted = true;
    }

    C.GlassPanel {
        anchors.fill: parent
        raised: true
        radius: Theme.radiusModal
    }

    ColumnLayout {
        id: layout
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            margins: 24
        }
        spacing: 6

        Text {
            Layout.fillWidth: true
            text: question.title
            textFormat: Text.PlainText
            font.pixelSize: Theme.fontHeadline
            font.weight: Font.DemiBold
            color: Theme.text
            wrapMode: Text.WordWrap
        }
        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: question.text
            textFormat: Text.PlainText
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
            wrapMode: Text.WordWrap
        }

        C.TextField {
            id: field
            typesAtOnce: true
            controllerKeyboard: !question.showsPad
            implicitHeight: question.digits ? 52 : 44
            Layout.fillWidth: true
            Layout.topMargin: 12
            font.pixelSize: question.digits ? 26 : Theme.fontCallout
            font.letterSpacing: question.digits ? 8 : 0
            horizontalAlignment: question.digits ? TextInput.AlignHCenter : TextInput.AlignLeft
            echoMode: question.secret ? TextInput.Password : TextInput.Normal
            inputMethodHints: question.digits ? Qt.ImhDigitsOnly : Qt.ImhNone
            maximumLength: question.digits || 32767
            onTextEdited: question.edited(text)
            onAccepted: question.accept()
        }

        GridLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 8
            visible: question.showsPad
            columns: 5
            columnSpacing: 10
            rowSpacing: 10
            Repeater {
                id: pad
                model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"]
                delegate: C.GlassButton {
                    required property string modelData
                    text: modelData
                    fontSize: 20
                    implicitWidth: 64
                    implicitHeight: 48
                    onClicked: question.add(modelData)
                }
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignRight
            Layout.topMargin: 14
            spacing: 10
            C.GlassButton {
                id: cancelButton
                text: qsTr("Cancel")
                onClicked: question.rejected()
            }
            C.GlassButton {
                id: eraseButton
                visible: question.showsPad
                text: qsTr("Erase")
                onClicked: field.text = field.text.slice(0, -1)
            }
            C.GlassButton {
                id: okButton
                text: qsTr("OK")
                prominent: true
                enabled: question.acceptable
                onClicked: question.accept()
            }
        }
    }
}
