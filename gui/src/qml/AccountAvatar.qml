import QtQuick

import org.streetpea.chiaking

import "controls" as C

// An account's picture, or its first letter while there is none. Streamer mode shows neither.
Item {
    id: avatar
    property string name
    property string picture
    readonly property string letter: Chiaki.settings.streamerMode ? "" : name.charAt(0).toUpperCase()
    implicitWidth: 96
    implicitHeight: width

    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: Theme.slate
        C.Icon {
            anchors.centerIn: parent
            visible: avatar.letter.length === 0
            name: "person"
            size: avatar.width / 2
        }
        Text {
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: avatar.letter
            font.pixelSize: avatar.width * 0.42
            font.weight: Font.DemiBold
            color: Theme.text
        }
    }
    GameCover {
        anchors.fill: parent
        radius: width / 2
        placeholder: false
        source: avatar.picture
    }
}
