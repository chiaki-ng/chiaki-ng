import QtQuick

import "../controls" as C

SettingRow {
    id: row
    property alias text: button.text
    property alias buttonEnabled: button.enabled
    readonly property alias button: button
    signal clicked()

    RowButton {
        id: button
        onClicked: row.clicked()
    }
}
