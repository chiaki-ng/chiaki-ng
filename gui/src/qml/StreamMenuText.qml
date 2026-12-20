import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

// A line in a stream menu panel that only says something.
Item {
    id: line
    property string text
    property bool busy: false
    implicitHeight: Math.max(busy ? 40 : 0, words.implicitHeight + 16)

    BusyIndicator {
        id: wheel
        x: 10
        width: 28
        height: 28
        padding: 0
        anchors.verticalCenter: parent.verticalCenter
        visible: line.busy
        running: visible
        Material.accent: Theme.accent
    }
    Text {
        id: words
        anchors { left: parent.left; right: parent.right; leftMargin: line.busy ? 50 : 14; rightMargin: 14; verticalCenter: parent.verticalCenter }
        textFormat: Text.PlainText
        text: line.text
        wrapMode: Text.WordWrap
        font.pixelSize: Theme.fontCallout
        color: Theme.secondaryText
    }
}
