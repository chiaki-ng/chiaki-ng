import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// One titled group of controls on a glass card, with a line explaining it.
C.GlassPanel {
    default property alias content: inner.data
    property alias title: heading.text
    property alias note: noteLabel.text
    // Shown in place of the note while something is wrong
    property string problem
    Layout.fillWidth: true
    implicitHeight: column.implicitHeight + 36
    radius: Theme.radiusMedium
    ColumnLayout {
        id: column
        // From the top, so the fields of two beside each other are level
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
        }
        anchors.margins: 18
        anchors.leftMargin: 22
        anchors.rightMargin: 22
        spacing: 10
        Label {
            id: heading
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontBody
            font.weight: Font.DemiBold
            color: Theme.text
        }
        RowLayout {
            id: inner
            Layout.fillWidth: true
            spacing: 12
            visible: children.length > 0
        }
        Label {
            id: noteLabel
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: text.length > 0 && parent.parent.problem.length === 0
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
            color: Theme.secondaryText
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: parent.parent.problem
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
            color: Theme.danger
        }
    }
}
