import QtQuick

import "../controls" as C

SettingRow {
    id: row
    property alias text: field.text
    property alias placeholderText: field.placeholderText
    property alias maximumLength: field.maximumLength
    readonly property alias field: field
    // The text as it is typed
    signal edited(string text)

    C.TextField {
        id: field
        width: 320
        Accessible.name: row.title
        firstInFocusChain: true
        lastInFocusChain: true
        onTextEdited: row.edited(text)
        Keys.onPressed: (event) => {
            if (readOnly)
                row.handleKey(field, event);
        }
    }
}
