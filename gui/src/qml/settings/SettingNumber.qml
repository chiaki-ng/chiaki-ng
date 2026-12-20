import QtQuick

import "../controls" as C

// A whole number that is typed. Anything else, or one that is too small or too large, leaves the old one and says so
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
        inputMethodHints: Qt.ImhDigitsOnly
        Accessible.name: row.title
        firstInFocusChain: true
        lastInFocusChain: true
        text: row.value
        onEditingFinished: {
            const number = /^\s*\d+\s*$/.test(text) ? Number(text) : -1;
            const fits = number >= row.least && number <= row.most;
            row.problem = fits ? "" : qsTr("It has to be a number from %1 to %2, so it stays at %3").arg(row.least).arg(row.most).arg(row.value);
            if (fits && number !== row.value)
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
