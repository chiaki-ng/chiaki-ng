import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// One of several PlayStation accounts: its picture, its name and whether it is the one in use.
AbstractButton {
    id: tile
    required property var account
    required property int index
    readonly property string note: account.inUse ? qsTr("In use") : account.state === "expired" ? qsTr("Sign in again") : account.state === "idOnly" ? qsTr("ID only") : ""
    text: root.accountName(account, index)
    implicitWidth: 132
    implicitHeight: 138
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    z: visualFocus ? 1 : 0
    scale: down ? 0.97 : visualFocus ? Theme.growth(width, height) : 1
    Behavior on scale { NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic } }
    Accessible.role: Accessible.RadioButton
    Accessible.name: text
    Accessible.description: note
    Accessible.checked: account.inUse

    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()

    background: Rectangle {
        radius: Theme.radiusMedium
        color: tile.visualFocus ? Theme.controlFocus : tile.hovered ? Theme.controlHover : Theme.control
        border.width: tile.visualFocus || tile.account.inUse ? 2 : 1
        border.color: tile.visualFocus ? Theme.accent : tile.account.inUse ? Theme.text : Theme.edge
    }

    contentItem: Item {
        Column {
            anchors.centerIn: parent
            spacing: 6
            AccountAvatar {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 52
                height: 52
                name: tile.account.name
                picture: tile.account.picture
            }
            Text {
                width: tile.width - 16
                horizontalAlignment: Text.AlignHCenter
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: tile.text
                font.pixelSize: Theme.fontCaption + 1
                font.weight: Font.DemiBold
                color: Theme.text
            }
            // Keeps its line, so that all names are level
            Item {
                width: tile.width - 16
                height: 16
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 4
                    C.Icon {
                        visible: tile.account.inUse
                        name: "check"
                        size: 14
                    }
                    Text {
                        width: Math.min(implicitWidth, tile.width - 16 - (tile.account.inUse ? 18 : 0))
                        elide: Text.ElideRight
                        text: tile.note
                        font.pixelSize: Theme.fontCaption - 1
                        color: tile.account.state === "expired" && !tile.account.inUse ? Theme.warning : Theme.secondaryText
                    }
                }
            }
        }
    }
}
