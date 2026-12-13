import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

// 4-digit PIN entry modelled on the PS5 passcode screen: move over the pad with the d-pad and
// press Cross, or press Options to type each digit with its own button. Digit keys also work.
FocusScope {
    id: pad
    property string text: ""
    readonly property bool acceptableInput: text.length === 4
    property bool buttonMode: false
    property int cursor: 0
    signal entered()
    signal canceled()

    readonly property var digits: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "", "0", ""]
    readonly property var buttons: ["◀", "▲", "▶", "▼", "R1", "R2", "L1", "L2", "△", "", "□", ""]
    readonly property var buttonKeys: [Qt.Key_Left, Qt.Key_Up, Qt.Key_Right, Qt.Key_Down, Qt.Key_PageDown,
        Qt.Key_F4, Qt.Key_PageUp, Qt.Key_F3, Qt.Key_Yes, 0, Qt.Key_No, 0]

    implicitWidth: layout.implicitWidth
    implicitHeight: layout.implicitHeight
    focus: true
    activeFocusOnTab: true

    function type(digit) {
        if (acceptableInput)
            return;
        text += digit;
        if (acceptableInput)
            entered();
    }

    function move(dx, dy) {
        let next = cursor + dx + dy * 3;
        if (next < 0 || next > 11 || (dx && Math.floor(next / 3) !== Math.floor(cursor / 3)))
            return;
        cursor = digits[next] ? next : 10;
    }

    Keys.onPressed: (event) => handleKey(event)

    function handleKey(event) {
        const arrow = [Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down].includes(event.key);
        if (event.isAutoRepeat && (buttonMode || !arrow)) {
            event.accepted = true;
            return;
        }
        const mapped = buttonMode ? buttonKeys.indexOf(event.key) : -1;
        if (mapped >= 0)
            type(digits[mapped]);
        else if (event.text >= "0" && event.text <= "9" && event.text.length === 1)
            type(event.text);
        else if (event.key === Qt.Key_Menu)
            buttonMode = !buttonMode;
        else if ((event.key === Qt.Key_Backspace || event.key === Qt.Key_Escape) && text.length)
            text = text.slice(0, -1);
        else if (event.key === Qt.Key_Escape)
            canceled();
        else if (arrow)
            move(event.key === Qt.Key_Left ? -1 : event.key === Qt.Key_Right ? 1 : 0,
                 event.key === Qt.Key_Up ? -1 : event.key === Qt.Key_Down ? 1 : 0);
        else if (!buttonMode && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter))
            type(digits[cursor]);
        else
            return;
        event.accepted = true;
    }

    ColumnLayout {
        id: layout
        anchors.fill: parent

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: [0, 1, 2, 3].map(i => i < pad.text.length ? (Chiaki.settings.streamerMode ? "●" : pad.text[i]) : "_").join("  ")
            font.pixelSize: 28
        }

        GridLayout {
            Layout.alignment: Qt.AlignHCenter
            columns: 3
            Repeater {
                model: pad.digits
                Button {
                    opacity: modelData ? 1 : 0
                    enabled: !!modelData
                    focusPolicy: Qt.NoFocus
                    highlighted: !pad.buttonMode && index === pad.cursor
                    text: pad.buttonMode ? modelData + "  " + pad.buttons[index] : modelData
                    Layout.preferredWidth: 90
                    onClicked: pad.type(modelData)
                }
            }
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: pad.buttonMode ? qsTr("Options: use the d-pad") : qsTr("Options: use controller buttons")
            opacity: 0.7
        }
    }
}
