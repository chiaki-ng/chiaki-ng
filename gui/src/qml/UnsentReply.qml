import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// A reply on its way, or one that couldn't be sent, to send again or discard.
Column {
    id: unsent
    required property var reply
    property bool hidden: false
    signal again()
    signal anyway()
    signal discard()
    spacing: 6

    readonly property bool focusGroup: true
    readonly property Item focusEntry: againButton
    readonly property real widest: Math.min(640, width * 0.82)
    readonly property string status: {
        switch (reply.failure) {
        case "": return qsTr("Sending");
        case "signIn": return qsTr("Sign in to PlayStation Network again to send messages.");
        case "refused": return qsTr("PlayStation Network didn't accept this message.");
        case "slowDown": return qsTr("PlayStation Network asked to slow down. Try again in a moment.");
        case "unknown": return qsTr("It isn't known whether this message arrived, and a lot was written since. Look for it above before you send it again.");
        default: return qsTr("Couldn't send. Your message is still here; try again.");
        }
    }

    Rectangle {
        anchors.right: parent.right
        anchors.rightMargin: 14
        width: Math.min(unsent.widest, Math.ceil(Math.max(words.implicitWidth, said.implicitWidth)) + 34)
        height: words.height + said.height + 23
        radius: Theme.radiusSmall + 2
        color: "transparent"
        border.width: 1
        border.color: unsent.reply.failure ? Theme.danger : Theme.edgeHover
        Label {
            id: words
            x: 16; y: 10
            width: parent.width - 32
            textFormat: Text.PlainText
            text: unsent.hidden ? qsTr("Hidden in streamer mode") : unsent.reply.text
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontCallout
            font.italic: unsent.hidden
            color: Theme.secondaryText
        }
        Label {
            id: said
            x: 16; y: words.y + words.height + 3
            width: parent.width - 32
            textFormat: Text.PlainText
            text: unsent.status
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
            color: unsent.reply.failure ? Theme.danger : Theme.tertiaryText
        }
    }
    Row {
        anchors.right: parent.right
        anchors.rightMargin: 14
        visible: unsent.reply.failure.length > 0
        spacing: 10
        C.GlassButton {
            id: againButton
            objectName: "Again"
            text: unsent.reply.failure === "unknown" ? qsTr("Send Anyway") : qsTr("Try Again")
            onClicked: unsent.reply.failure === "unknown" ? unsent.anyway() : unsent.again()
        }
        C.GlassButton {
            objectName: "Discard"
            iconName: "delete"
            text: qsTr("Discard")
            onClicked: unsent.discard()
        }
    }
}
