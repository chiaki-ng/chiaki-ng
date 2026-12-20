import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// A friend who can be chosen: the picture, the name, what they do now and a mark when chosen.
Item {
    id: row
    required property var someone
    property bool chosen: false
    property bool hidden: false
    signal picked()
    // What the stream menu gives the focus
    readonly property Item control: button
    readonly property string name: hidden ? qsTr("A friend") : someone.name || qsTr("Friend")
    readonly property string status: !someone.online ? qsTr("Offline") : someone.playing && !hidden ? qsTr("Playing %1").arg(someone.playing) : qsTr("Online")
    implicitHeight: 56

    AbstractButton {
        id: button
        anchors.fill: parent
        objectName: row.name
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        checked: row.chosen
        onClicked: row.picked()
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        Accessible.role: Accessible.CheckBox
        Accessible.name: [row.name, row.status].join(", ")
        Accessible.checked: row.chosen

        background: Rectangle {
            radius: Theme.radiusSmall
            color: button.activeFocus ? Theme.control : button.hovered ? Theme.controlHover : "transparent"
            border.width: button.activeFocus ? 2 : 0
            border.color: Theme.accent
        }
        contentItem: Item {
            FriendPicture {
                id: picture
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                size: 36
                source: row.someone.picture ?? ""
            }
            Column {
                anchors { left: picture.right; right: mark.left; verticalCenter: parent.verticalCenter; leftMargin: 12; rightMargin: 12 }
                spacing: 2
                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    text: row.name
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.Medium
                    color: Theme.text
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    text: row.status
                    font.pixelSize: Theme.fontCaption
                    color: Theme.secondaryText
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                id: mark
                anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                width: 24
                height: 24
                radius: 12
                color: row.chosen ? Theme.accent : "transparent"
                border.width: row.chosen ? 0 : 2
                border.color: Theme.secondaryText
                C.Icon {
                    anchors.centerIn: parent
                    visible: row.chosen
                    name: "check"
                    size: 16
                    color: Theme.accentText
                }
            }
        }
    }
}
