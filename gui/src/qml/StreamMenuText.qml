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

    // Gone while nobody sees it, as one that is only hidden never finishes fading out
    Loader {
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        active: line.busy && line.visible
        sourceComponent: BusyIndicator {
            implicitWidth: 28
            implicitHeight: 28
            padding: 0
            Material.accent: Theme.accent
        }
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
