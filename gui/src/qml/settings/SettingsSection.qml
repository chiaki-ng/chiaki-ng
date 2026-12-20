import QtQuick

import org.streetpea.chiaking

import "../controls" as C

// Rows that belong together, under a heading
Column {
    id: section
    property string title
    property string detail
    default property alias rows: column.data
    width: parent?.width ?? 0
    spacing: 10

    Text {
        textFormat: Text.PlainText
        visible: section.title.length > 0
        leftPadding: 4
        text: section.title
        font.pixelSize: 20
        font.weight: Font.DemiBold
        color: Theme.text
    }
    Text {
        textFormat: Text.PlainText
        visible: section.detail.length > 0
        leftPadding: 4
        width: parent.width
        wrapMode: Text.Wrap
        text: section.detail
        font.pixelSize: Theme.fontCallout
        color: Theme.secondaryText
    }
    C.GlassPanel {
        width: parent.width
        height: column.height + 12
        radius: Theme.radiusMedium
        Column {
            id: column
            x: 20
            y: 6
            width: parent.width - 40
        }
    }
}
