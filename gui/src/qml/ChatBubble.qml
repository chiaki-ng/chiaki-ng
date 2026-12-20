import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C
import "Ago.js" as Ago

// One message: the player's own at the right, others at the left. It takes the focus so a controller can read
// through the conversation, and its links are buttons below it.
Item {
    id: bubble
    required property string messageId
    required property string messageText
    required property bool isText
    required property string sender
    required property bool fromUser
    required property double sent
    required property var links
    // Streamer mode shows that something was written, but not what or by whom
    property bool hidden: false
    // The list it is in, which Up and Down scroll first when a message is taller than it
    property Flickable view
    signal linkChosen(string link)
    // Past the first or last of what can have the focus here: -1 for up, 1 for down
    signal passed(int step, var event)

    Keys.onPressed: (event) => {
        const last = buttons.count > 0 ? buttons.itemAt(buttons.count - 1) : body;
        if (event.key === Qt.Key_Up && body.activeFocus)
            passed(-1, event);
        else if (event.key === Qt.Key_Down && last && last.activeFocus)
            passed(1, event);
    }

    readonly property bool focusGroup: true
    readonly property Item focusEntry: body
    readonly property string shownSender: fromUser ? "" : hidden ? qsTr("A friend") : sender
    readonly property string shownText: !isText ? qsTr("Sent something that can't be shown here") : hidden ? qsTr("Hidden in streamer mode") : messageText
    readonly property real widest: Math.min(640, width * 0.82)
    implicitHeight: column.implicitHeight + 8

    Column {
        id: column
        anchors.right: bubble.fromUser ? parent.right : undefined
        anchors.rightMargin: 14
        x: bubble.fromUser ? 0 : 4
        spacing: 6

        FocusScope {
            id: body
            activeFocusOnTab: true
            anchors.right: bubble.fromUser ? parent.right : undefined
            width: Math.min(bubble.widest, Math.ceil(Math.max(senderLabel.implicitWidth, textLabel.implicitWidth, timeLabel.implicitWidth)) + 34)
            height: lines.implicitHeight + 20
            Keys.onPressed: (event) => {
                if (!bubble.view || height <= bubble.view.height || (event.key !== Qt.Key_Up && event.key !== Qt.Key_Down))
                    return;
                const top = mapToItem(bubble.view, 0, 0).y;
                const beyond = event.key === Qt.Key_Up ? -top : top + height - bubble.view.height;
                if (beyond < 2)
                    return;
                const step = Math.min(beyond, bubble.view.height * 0.6);
                bubble.view.contentY += event.key === Qt.Key_Up ? -step : step;
                event.accepted = true;
            }
            Accessible.role: Accessible.StaticText
            Accessible.name: [bubble.fromUser ? qsTr("You") : bubble.shownSender, bubble.shownText, timeLabel.text].filter(t => t).join(", ")

            Rectangle {
                anchors.fill: parent
                radius: Theme.radiusSmall + 2
                color: bubble.fromUser ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.28) : Theme.control
                border.width: body.activeFocus ? 2 : 0
                border.color: Theme.accent
            }
            ColumnLayout {
                id: lines
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16; topMargin: 10 }
                spacing: 3
                Label {
                    id: senderLabel
                    Layout.fillWidth: true
                    visible: text.length > 0
                    textFormat: Text.PlainText
                    text: bubble.shownSender
                    font.pixelSize: Theme.fontCaption
                    font.weight: Font.DemiBold
                    color: Theme.secondaryText
                    elide: Text.ElideRight
                }
                Label {
                    id: textLabel
                    Layout.fillWidth: true
                    // What someone else wrote is never taken for anything but text
                    textFormat: Text.PlainText
                    text: bubble.shownText
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontCallout
                    font.italic: !bubble.isText || bubble.hidden
                    color: bubble.isText && !bubble.hidden ? Theme.text : Theme.secondaryText
                }
                Label {
                    id: timeLabel
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: Ago.text(bubble.sent)
                    font.pixelSize: Theme.fontCaption - 1
                    color: Theme.tertiaryText
                }
            }
        }
        Repeater {
            id: buttons
            model: bubble.hidden ? [] : bubble.links
            C.GlassButton {
                required property string modelData
                anchors.right: bubble.fromUser ? parent.right : undefined
                width: Math.min(implicitWidth, bubble.widest)
                implicitHeight: 38
                iconName: "globe"
                text: qsTr("Open %1").arg(shortened(modelData))
                FontMetrics {
                    id: metrics
                    font.pixelSize: Theme.fontCallout
                    font.weight: Font.DemiBold
                }
                // The end of the host says whose site it is, so that is what stays
                function shortened(link) {
                    const plain = link.replace(/^https?:\/\//i, "");
                    const host = plain.split(/[\/?#]/)[0];
                    const room = bubble.widest - 80 - metrics.advanceWidth(qsTr("Open %1").arg(""));
                    if (metrics.advanceWidth(plain) <= room)
                        return plain;
                    if (metrics.advanceWidth(host + "…") > room)
                        return metrics.elidedText(host, Text.ElideLeft, room);
                    return metrics.elidedText(plain, Text.ElideRight, room);
                }
                onClicked: bubble.linkChosen(modelData)
            }
        }
    }
}
