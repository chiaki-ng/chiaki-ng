import QtQuick

import "../controls" as C

SettingRow {
    id: row
    property alias model: box.model
    property int currentIndex: 0
    // As much of it as leaves room for the name
    property int comboWidth: 320
    property alias popup: box.popup
    signal activated(int index)

    C.ComboBox {
        id: box
        width: Math.min(row.comboWidth, row.width * 0.55)
        currentIndex: row.currentIndex
        // Another model starts at its first entry, whatever was chosen
        onModelChanged: follow()
        Accessible.name: row.title
        firstInFocusChain: true
        lastInFocusChain: true
        // As wide as its entries, but not past the edge of the page
        Connections {
            target: box.popup
            function onAboutToShow() { box.popup.width = Math.max(box.width, Math.min(box.implicitWidth, 700, row.width)); }
        }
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
