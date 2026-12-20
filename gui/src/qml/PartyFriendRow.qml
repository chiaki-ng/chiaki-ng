import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// A friend who can be invited, with a mark once picked.
AbstractButton {
    id: row
    required property var modelData
    property bool picked: false
    // What the stream menu gives the focus to
    readonly property Item control: row
    text: Chiaki.settings.streamerMode || !modelData.name ? qsTr("A friend") : modelData.name
    implicitHeight: 60
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.role: Accessible.CheckBox
    Accessible.checked: picked
    Keys.onPressed: (event) => {
        if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter)
            return;
        clicked();
        event.accepted = true;
    }
    background: Rectangle {
        radius: Theme.radiusSmall
        color: row.visualFocus ? Theme.controlFocus : row.hovered ? Theme.controlHover : row.picked ? Theme.selection : Theme.control
        border.width: row.visualFocus ? 2 : 1
        border.color: row.visualFocus ? Theme.accent : Theme.edge
    }
    contentItem: Item {
        Rectangle {
            id: face
            anchors {
                left: parent.left
                leftMargin: 12
                verticalCenter: parent.verticalCenter
            }
            width: 36
            height: 36
            radius: 18
            color: Theme.slate
            C.Icon {
                anchors.centerIn: parent
                name: "person"
                size: 20
            }
            GameCover {
                anchors.fill: parent
                placeholder: false
                radius: 18
                source: Chiaki.settings.streamerMode ? "" : row.modelData.avatar
            }
        }
        Column {
            anchors {
                left: face.right
                right: mark.left
                leftMargin: 12
                rightMargin: 12
                verticalCenter: parent.verticalCenter
            }
            spacing: 2
            Text {
                width: parent.width
                text: row.text
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: Theme.fontBody
                font.weight: Font.Medium
                color: Theme.text
            }
            Text {
                width: parent.width
                text: !row.modelData.online ? qsTr("Offline") : row.modelData.playing ? qsTr("Playing %1").arg(row.modelData.playing) : qsTr("Online")
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: Theme.fontCaption
                color: Theme.secondaryText
            }
        }
        Rectangle {
            id: mark
            anchors {
                right: parent.right
                rightMargin: 14
                verticalCenter: parent.verticalCenter
            }
            width: 24
            height: 24
            radius: 12
            color: row.picked ? Theme.accent : "transparent"
            border.width: row.picked ? 0 : 2
            border.color: Theme.tertiaryText
            C.Icon {
                anchors.centerIn: parent
                visible: row.picked
                name: "check"
                size: 16
                color: Theme.accentText
            }
        }
    }
}
