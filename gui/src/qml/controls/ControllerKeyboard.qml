import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import ".." as App

// Types into a text field with a controller. The field keeps the focus, so a real keyboard goes on working beside
// it, and hands the controller's buttons to press(). It lies below the field, or above where there is more room.
Popup {
    id: keyboard
    required property Item field
    // Digits only, for fields that take nothing else
    property bool digits: false
    // "lower", "upper" or "symbols"
    property string page: "lower"
    property int row: 0
    property int column: 0
    // With Done, or else with Circle
    signal finished(bool done)

    readonly property int gap: 6
    readonly property int edge: 12
    readonly property int hintHeight: 30
    readonly property int fullKeyHeight: 42
    // What it needs with keys of their full height
    readonly property int fullHeight: heightWith(fullKeyHeight)
    property int keyHeight: fullKeyHeight
    readonly property real keysWidth: width - 2 * edge

    readonly property var letters: ({
        lower: ["qwertyuiop", "asdfghjkl", "zxcvbnm"],
        upper: ["QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"],
        symbols: ["1234567890", "@#$%&*-+=~", "/.:_!?',()"]
    })
    readonly property var actions: {
        const all = [
            {action: "shift", text: qsTr("Shift"), button: "L3", share: 1.35},
            {action: "symbols", text: page === "symbols" ? qsTr("ABC") : qsTr("123"), button: "R3", share: 1.3},
            {action: "space", text: qsTr("Space"), button: "pyramid", share: 2.1},
            {action: "clear", text: qsTr("Clear"), button: "", share: 1.1},
            {action: "delete", text: qsTr("Delete"), button: "box", share: 1.5},
            {action: "done", text: qsTr("Done"), button: "options", share: 1.5}];
        return digits ? all.slice(3) : all;
    }
    // The keys from top to bottom, each with its place in its row
    readonly property var rows: {
        const texts = digits ? ["12345", "67890"] : letters[page];
        const most = digits ? 5 : 10;
        const unit = (keysWidth - (most - 1) * gap) / most;
        const all = texts.map(keys => {
            const start = (keysWidth - keys.length * unit - (keys.length - 1) * gap) / 2;
            return keys.split("").map((text, i) => ({text: text, x: start + i * (unit + gap), width: unit}));
        });
        const shares = actions.reduce((sum, key) => sum + key.share, 0);
        const room = keysWidth - (actions.length - 1) * gap;
        let x = 0;
        all.push(actions.map(key => {
            const placed = Object.assign({x: x, width: room * key.share / shares}, key);
            x += placed.width + gap;
            return placed;
        }));
        return all;
    }

    function heightWith(height) {
        const count = digits ? 3 : 4;
        return count * height + (count - 1) * gap + hintHeight + 2 * edge;
    }

    function select(nextRow, nextColumn) {
        row = nextRow;
        column = nextColumn;
    }

    // To the key above or below that is nearest, and along a row to its end
    function move(across, down) {
        const next = rows[row + down];
        if (!next)
            return;
        if (!down) {
            column = Math.max(0, Math.min(column + across, next.length - 1));
            return;
        }
        const middle = key => key.x + key.width / 2;
        const from = middle(rows[row][column]);
        let best = 0;
        next.forEach((key, i) => { if (Math.abs(middle(key) - from) < Math.abs(middle(next[best]) - from)) best = i; });
        select(row + down, best);
    }

    // One of the controller's buttons, by the key it sends
    function press(key) {
        switch (key) {
        case Qt.Key_Up: move(0, -1); break;
        case Qt.Key_Down: move(0, 1); break;
        case Qt.Key_Left: move(-1, 0); break;
        case Qt.Key_Right: move(1, 0); break;
        case Qt.Key_Return: use(rows[row][column]); break;
        case Qt.Key_Escape: finished(false); break;
        case Qt.Key_No: act("delete"); break;
        case Qt.Key_Menu: act("done"); break;
        case Qt.Key_PageUp: field.cursorPosition = Math.max(0, field.cursorPosition - 1); break;
        case Qt.Key_PageDown: field.cursorPosition = Math.min(field.length, field.cursorPosition + 1); break;
        case Qt.Key_Yes: if (!digits) act("space"); break;
        case Qt.Key_F1: if (!digits) act("shift"); break;
        case Qt.Key_F2: if (!digits) act("symbols"); break;
        }
    }

    function use(key) {
        if (key.action)
            act(key.action);
        else
            type(key.text);
    }

    function act(action) {
        switch (action) {
        case "shift": page = page === "upper" ? "lower" : "upper"; break;
        case "symbols": page = page === "symbols" ? "lower" : "symbols"; break;
        case "space": type(" "); break;
        case "clear": change(() => field.remove(0, field.length)); break;
        case "delete":
            change(() => {
                if (field.selectedText.length > 0)
                    field.remove(field.selectionStart, field.selectionEnd);
                else if (field.cursorPosition > 0)
                    field.remove(field.cursorPosition - 1, field.cursorPosition);
            });
            break;
        case "done": finished(true); break;
        }
        // Another page can have shorter rows
        column = Math.min(column, rows[row].length - 1);
    }

    // The field itself refuses what its validator or its length doesn't allow
    function type(text) {
        change(() => {
            if (field.selectedText.length > 0)
                field.remove(field.selectionStart, field.selectionEnd);
            const at = field.cursorPosition;
            const before = field.length;
            field.insert(at, text);
            field.cursorPosition = at + field.length - before;
        });
        // A PIN that is complete leaves only Done to press
        if (digits && field.validator && field.validator.regularExpression !== undefined && field.acceptableInput)
            select(rows.length - 1, rows[rows.length - 1].length - 1);
    }

    function change(edit) {
        const before = field.text;
        edit();
        if (field.text !== before)
            field.textEdited();
    }

    // Beside the field, wherever the page or the window has moved it
    function place() {
        if (!parent || !field)
            return;
        const at = field.mapToItem(parent, 0, 0);
        const below = parent.height - at.y - field.height - 16;
        const above = at.y - 16;
        const under = below >= fullHeight || below >= above;
        const room = under ? below : above;
        const rowCount = digits ? 3 : 4;
        keyHeight = Math.max(20, Math.min(fullKeyHeight, Math.floor((room - heightWith(0)) / rowCount)));
        y = Math.round(under ? at.y + field.height + 8 : at.y - 8 - heightWith(keyHeight));
        x = Math.round(Math.max(12, Math.min(at.x + (field.width - width) / 2, parent.width - width - 12)));
    }

    parent: field.Overlay.overlay
    width: Math.min(digits ? 420 : 664, parent ? parent.width - 24 : 664)
    height: heightWith(keyHeight)
    padding: 0
    margins: -1
    focus: false
    modal: false
    closePolicy: Popup.NoAutoClose
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.motionFast } }
    exit: null
    onAboutToShow: place()

    Timer {
        interval: 60
        repeat: true
        running: keyboard.visible
        onTriggered: keyboard.place()
    }

    background: Rectangle {
        radius: Theme.radiusMedium
        color: Theme.sheet
        border.width: 1
        border.color: Theme.edgeHover
    }

    contentItem: Item {
        Row {
            x: keyboard.edge
            y: keyboard.edge - 4
            height: 22
            spacing: 18
            App.ControllerHint { button: "moon"; text: qsTr("Close") }
            Row {
                spacing: 4
                App.ControllerHint { button: "L1" }
                App.ControllerHint { button: "R1"; text: qsTr("Move in the text") }
            }
        }

        Repeater {
            model: keyboard.rows.length
            Item {
                id: keyRow
                required property int index
                x: keyboard.edge
                y: keyboard.edge + keyboard.hintHeight + index * (keyboard.keyHeight + keyboard.gap)
                width: keyboard.keysWidth
                height: keyboard.keyHeight
                Repeater {
                    model: keyboard.rows[keyRow.index]
                    AbstractButton {
                        id: key
                        required property int index
                        required property var modelData
                        readonly property bool selected: keyboard.row === keyRow.index && keyboard.column === index
                        readonly property bool held: modelData.action === "shift" && keyboard.page === "upper"
                        objectName: "Key"
                        x: modelData.x
                        width: modelData.width
                        height: keyRow.height
                        text: modelData.text
                        // The field keeps the focus
                        focusPolicy: Qt.NoFocus
                        hoverEnabled: true
                        onClicked: {
                            keyboard.select(keyRow.index, index);
                            keyboard.use(modelData);
                        }
                        background: Rectangle {
                            radius: 10
                            color: key.down || key.held ? Theme.selection : key.selected || key.hovered ? Theme.controlHover : Theme.control
                            border.width: key.selected ? 2 : 1
                            border.color: key.selected ? Theme.accent : Theme.edge
                        }
                        contentItem: Item {
                            App.ControllerHint {
                                id: hint
                                anchors {
                                    left: parent.left
                                    leftMargin: 8
                                    verticalCenter: parent.verticalCenter
                                }
                                button: key.modelData.button || ""
                                // A long name, such as Left Stick, would leave no room for the key's own
                                readonly property bool brief: printed() === button || printed().length < 4
                                visible: button.length > 0 && brief && Chiaki.controllers.length > 0 && key.width > 84
                            }
                            Text {
                                anchors {
                                    fill: parent
                                    leftMargin: hint.visible ? hint.width + 12 : 4
                                    rightMargin: hint.visible ? 8 : 4
                                }
                                text: key.text
                                textFormat: Text.PlainText
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                font.pixelSize: key.modelData.action ? Theme.fontCallout : Theme.fontBody
                                font.weight: Font.Medium
                                fontSizeMode: Text.HorizontalFit
                                minimumPixelSize: 9
                                elide: Text.ElideRight
                                color: key.selected ? Theme.accent : Theme.text
                            }
                        }
                    }
                }
            }
        }
    }
}
