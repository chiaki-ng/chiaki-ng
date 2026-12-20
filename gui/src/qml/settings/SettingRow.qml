import QtQuick

import org.streetpea.chiaking

// A setting's name, what it does and what it is when nobody changed it, with its control on the right
Item {
    id: row
    readonly property bool settingRow: true
    property string title
    property string detail
    property string defaultText
    // What is wrong with what was entered
    property string problem
    // For controls too wide to sit beside the text
    property bool below: false
    default property alias control: holder.data

    width: parent?.width ?? 0
    implicitHeight: below ? texts.height + holder.height + 34 : Math.max(texts.height + 24, holder.height + 12, 60)
    height: implicitHeight

    // Keys a control didn't use: up and down go to the next row, left and right along this one
    function handleKey(item, event) {
        const steps = {[Qt.Key_Up]: [0, -1], [Qt.Key_Down]: [0, 1], [Qt.Key_Left]: [-1, 0], [Qt.Key_Right]: [1, 0]};
        const step = steps[event.key];
        if (!step)
            return;
        let tab = row.parent;
        while (tab && !tab.settingsTab)
            tab = tab.parent;
        if (tab)
            tab.move(item, step[0], step[1]);
        event.accepted = true;
    }

    Rectangle {
        visible: row.y > 1
        width: parent.width
        height: 1
        color: Theme.edge
    }

    Column {
        id: texts
        y: row.below ? 12 : Math.round((row.height - height) / 2)
        width: row.below ? row.width : row.width - holder.width - 24
        spacing: 3
        opacity: row.enabled ? 1 : 0.45
        Text {
            textFormat: Text.PlainText
            width: parent.width
            text: row.title
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontBody
            color: Theme.text
        }
        Text {
            textFormat: Text.PlainText
            visible: text.length > 0
            width: parent.width
            text: [row.detail, row.defaultText ? qsTr("Default: %1").arg(row.defaultText) : ""].filter(Boolean).join(" · ")
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontCaption
            color: Theme.secondaryText
        }
        Text {
            textFormat: Text.PlainText
            visible: text.length > 0
            width: parent.width
            text: row.problem
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontCaption
            color: Theme.danger
        }
    }

    Row {
        id: holder
        x: row.below ? 0 : row.width - width
        y: row.below ? texts.y + texts.height + 10 : Math.round((row.height - height) / 2)
        spacing: 12
    }
}
