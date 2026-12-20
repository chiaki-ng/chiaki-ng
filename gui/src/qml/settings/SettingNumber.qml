import QtQuick

import "../controls" as C

// A whole number that is typed. Anything else, or one that is too small or too large, leaves the old one
SettingRow {
    id: row
    property int value
    property int least: 0
    property int most: 9999
    signal edited(int value)

    C.TextField {
        id: field
        width: 160
        horizontalAlignment: Text.AlignRight
        Accessible.name: row.title
        firstInFocusChain: true
        lastInFocusChain: true
        text: row.value
        onEditingFinished: {
            const number = /^\s*\d+\s*$/.test(text) ? Number(text) : -1;
            if (number >= row.least && number <= row.most && number !== row.value)
                row.edited(number);
            // Typing ended the binding
            text = Qt.binding(() => row.value);
        }
        Keys.onPressed: (event) => {
            if (readOnly)
                row.handleKey(field, event);
        }
    }
}
