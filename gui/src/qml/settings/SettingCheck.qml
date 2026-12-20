import QtQuick

import "../controls" as C

SettingRow {
    id: row
    property alias checked: box.checked
    signal toggled(bool checked)

    C.CheckBox {
        id: box
        Accessible.name: row.title
        firstInFocusChain: true
        lastInFocusChain: true
        rightPadding: 0
        onToggled: row.toggled(checked)
        Keys.onPressed: (event) => row.handleKey(box, event)
    }
}
