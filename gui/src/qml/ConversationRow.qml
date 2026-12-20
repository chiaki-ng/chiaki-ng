import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C
import "Ago.js" as Ago

// One conversation in the list: who it is with, who wrote last and when.
AbstractButton {
    id: row
    required property var conversation
    readonly property bool hidden: Chiaki.settings.streamerMode
    readonly property string name: (!hidden && conversation.title) || qsTr("Conversation")
    readonly property string detail: {
        const last = conversation.fromUser ? qsTr("You sent the last message")
            : conversation.sender ? (hidden ? qsTr("Last message from a friend") : qsTr("Last message from %1").arg(conversation.sender))
            : qsTr("New message");
        return [last, Ago.text(conversation.updated)].filter(t => t).join(" · ");
    }
    implicitHeight: 76
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    // One without a thread can't be read
    enabled: conversation.thread.length > 0
    Accessible.name: [name, detail, conversation.unread ? qsTr("Unread") : "", conversation.unsent ? qsTr("Not sent") : ""].filter(t => t).join(", ")
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()

    background: Rectangle {
        radius: Theme.radiusMedium
        color: row.visualFocus ? Theme.controlFocus : row.hovered ? Theme.controlHover : Theme.panel
        border.width: row.visualFocus ? 2 : 1
        border.color: row.visualFocus ? Theme.accent : Theme.edge
    }

    contentItem: RowLayout {
        spacing: 16
        FriendPicture {
            Layout.leftMargin: 16
            accounts: row.conversation.accounts
            group: row.conversation.isGroup
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: row.name
                font.pixelSize: Theme.fontBody
                font.weight: Font.DemiBold
                color: Theme.text
                elide: Text.ElideRight
            }
            Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: row.detail
                font.pixelSize: Theme.fontCaption
                color: Theme.secondaryText
                elide: Text.ElideRight
            }
        }
        Label {
            visible: row.conversation.unsent
            Layout.rightMargin: row.conversation.unread ? 0 : 18
            text: qsTr("Not sent")
            textFormat: Text.PlainText
            font.pixelSize: Theme.fontCaption
            font.weight: Font.DemiBold
            color: Theme.danger
        }
        Rectangle {
            visible: row.conversation.unread
            Layout.rightMargin: 20
            implicitWidth: 10
            implicitHeight: 10
            radius: 5
            color: Theme.accent
        }
    }
}
