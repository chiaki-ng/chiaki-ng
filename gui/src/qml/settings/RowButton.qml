import QtQuick

import "../controls" as C

// A button in a setting's row
C.GlassButton {
    id: button
    implicitHeight: 42
    Keys.onPressed: (event) => {
        let row = button.parent;
        while (row && !row.settingRow)
            row = row.parent;
        if (row)
            row.handleKey(button, event);
    }
}
