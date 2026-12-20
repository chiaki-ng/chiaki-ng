import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The top of every page and dialog: the back button, the title with a line under it, and hints at the right
RowLayout {
    id: header
    property alias title: titleLabel.text
    property alias subtitle: subtitleLabel.text
    property alias actions: actionRow.data
    property alias backButton: backButton
    // Over a stream there is less room
    property bool small: false
    signal back()
    spacing: 18

    C.IconButton {
        id: backButton
        objectName: "Back"
        iconName: "back"
        fontSize: 18
        implicitWidth: 44
        implicitHeight: 44
        Accessible.name: qsTr("Back")
        onClicked: header.back()
    }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 4
        Label {
            id: titleLabel
            textFormat: Text.PlainText
            Layout.fillWidth: true
            font.pixelSize: header.small ? Theme.fontHeadline : Theme.fontTitle
            font.weight: Font.DemiBold
            color: Theme.text
            elide: Text.ElideRight
        }
        Label {
            id: subtitleLabel
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            elide: Text.ElideRight
            font.pixelSize: header.small ? Theme.fontCallout : Theme.fontBody
            color: Theme.secondaryText
        }
    }
    Row {
        id: actionRow
        spacing: 10
    }
}
