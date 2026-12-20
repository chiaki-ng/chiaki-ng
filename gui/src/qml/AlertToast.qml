import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// What a friend just sent, for a moment at the top right. It only shows: no focus, no clicks, so a game under it
// loses nothing.
Rectangle {
    id: toast
    readonly property var alert: Chiaki.social.alerts.shown
    readonly property bool hidden: Chiaki.settings.streamerMode
    readonly property string name: !hidden && alert.sender || qsTr("A friend")
    readonly property string detail: !hidden && alert.session || ""
    readonly property int room: Math.min(360, parent.width - 48) - 78
    objectName: "AlertToast"
    property bool listed: false
    visible: alert.kind !== undefined && !listed
    enabled: false
    width: Math.max(220, words.width + 78)
    height: Math.max(60, words.height + 28)
    radius: Theme.radiusMedium
    color: "#fa121a26"
    border.width: 1
    border.color: Theme.edge
    Accessible.role: Accessible.AlertMessage
    Accessible.name: [headline.text, detail].filter(t => t).join(", ")

    // Over a stream the picture is drawn without this until it is told
    onVisibleChanged: Chiaki.window.requestOverlayUpdate()
    onAlertChanged: Chiaki.window.requestOverlayUpdate()
    onHeightChanged: if (visible) Chiaki.window.requestOverlayUpdate()
    onYChanged: if (visible) Chiaki.window.requestOverlayUpdate()

    Rectangle {
        id: badge
        x: 14
        anchors.verticalCenter: parent.verticalCenter
        width: 36
        height: 36
        radius: 18
        color: Qt.rgba(0.8, 0.86, 0.16, 0.25)
        C.Icon {
            anchors.centerIn: parent
            name: toast.alert.kind === "message" ? "message" : toast.alert.kind === "party" ? "party" : "gamepad"
            size: 20
        }
    }
    Column {
        id: words
        x: 62
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(headline.width, more.visible ? more.width : 0)
        spacing: 2
        Text {
            id: headline
            width: Math.min(implicitWidth, toast.room)
            textFormat: Text.PlainText
            text: {
                switch (toast.alert.kind) {
                case "game": return qsTr("%1 invited you to play").arg(toast.name);
                case "party": return qsTr("%1 invited you to a party").arg(toast.name);
                case "message": return toast.alert.count > 1 ? qsTr("%1 sent you %2 messages").arg(toast.name).arg(toast.alert.count) : qsTr("%1 sent you a message").arg(toast.name);
                default: return "";
                }
            }
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.pixelSize: Theme.fontCallout
            font.weight: Font.DemiBold
            color: Theme.text
        }
        Text {
            id: more
            visible: text.length > 0
            width: Math.min(implicitWidth, toast.room)
            textFormat: Text.PlainText
            text: toast.detail
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.pixelSize: Theme.fontCaption
            color: Theme.secondaryText
        }
    }
}
