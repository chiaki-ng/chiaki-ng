import QtQuick

import "../controls" as C

SettingRow {
    id: row
    property alias model: box.model
    property int currentIndex: 0
    property alias comboWidth: box.width
    property alias popup: box.popup
    signal activated(int index)

    C.ComboBox {
        id: box
        width: 320
        currentIndex: row.currentIndex
        // Another model starts at its first entry, whatever was chosen
        onModelChanged: follow()
        Accessible.name: row.title
        firstInFocusChain: true
        lastInFocusChain: true
        popup.width: Math.max(width, Math.min(implicitWidth, 700))
        popup.x: width - popup.width
        onActivated: (index) => {
            row.activated(index);
            // Choosing sets the box's own index, which would no longer follow the setting
            Qt.callLater(follow);
        }
        function follow() {
            currentIndex = Qt.binding(() => row.currentIndex);
        }
        Keys.onPressed: (event) => {
            if (!popup.visible)
                row.handleKey(box, event);
        }
    }
}
