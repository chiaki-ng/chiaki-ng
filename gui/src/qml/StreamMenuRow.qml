import QtQuick
import QtQuick.Layouts

import org.streetpea.chiaking

// One line of a stream menu panel: what it is on the left, its one control on the right.
Rectangle {
    id: row
    property string label
    property string detail
    default property alias content: slot.data
    // What takes the focus, which a wider item can name as its stop
    readonly property Item control: !slot.children.length ? null : slot.children[0].stop ? slot.children[0].stop : slot.children[0]
    onControlChanged: if (control) control.objectName = label
    implicitHeight: Math.max(50, texts.implicitHeight + 14)
    radius: Theme.radiusSmall
    color: control && control.activeFocus ? Theme.control : "transparent"

    Column {
        id: texts
        anchors {
            left: parent.left
            right: slot.left
            verticalCenter: parent.verticalCenter
            leftMargin: 14
            rightMargin: 16
        }
        spacing: 2
        Text {
            id: name
            width: parent.width
            text: row.label
            font.pixelSize: Theme.fontBody
            font.weight: Font.Medium
            color: Theme.text
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            visible: text.length > 0
            text: row.detail
            font.pixelSize: Theme.fontCaption
            color: Theme.secondaryText
            wrapMode: Text.WordWrap
        }
    }

    Item {
        id: slot
        // What a control may take and leave the name to be read
        readonly property real room: row.width - 40 - Math.min(name.implicitWidth, row.width * 0.45)
        anchors {
            right: parent.right
            verticalCenter: parent.verticalCenter
            rightMargin: 10
        }
        width: childrenRect.width
        height: childrenRect.height
    }
}
