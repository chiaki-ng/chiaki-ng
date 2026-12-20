import QtQuick

import org.streetpea.chiaking

import "controls" as C

// A friend's picture in a circle, or an icon while there is none. Streamer mode hides pictures.
Rectangle {
    id: picture
    property url source
    // Account ids of who it stands for, to look the picture up
    property var accounts: []
    property bool group: false
    property int size: 44
    implicitWidth: size
    implicitHeight: size
    radius: size / 2
    color: Qt.rgba(0.8, 0.86, 0.16, 0.22)

    C.Icon {
        anchors.centerIn: parent
        visible: !cover.shown
        name: picture.group ? "group" : "person"
        size: picture.size * 0.55
    }
    GameCover {
        id: cover
        anchors.fill: parent
        radius: picture.radius
        placeholder: false
        // A group has no picture of its own
        source: picture.source.toString() || (!picture.group && picture.accounts.length === 1 && Chiaki.social.friends.pictures[picture.accounts[0]]) || ""
    }
}
