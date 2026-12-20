import QtQuick
import QtQuick.Effects

import org.streetpea.chiaking

import "controls" as C

// A game's square cover with rounded corners, or a gamepad while there is none. Streamer mode hides covers.
Item {
    id: cover
    property url source
    property int radius: 12
    property bool placeholder: true
    readonly property bool shown: picture.status === Image.Ready

    Rectangle {
        anchors.fill: parent
        radius: cover.radius
        visible: !cover.shown && cover.placeholder
        color: Qt.rgba(1, 1, 1, 0.06)
        border.width: 1
        border.color: Theme.edge
        C.Icon {
            anchors.centerIn: parent
            name: "gamepad"
            size: parent.width * 0.42
            color: Theme.tertiaryText
        }
    }

    Image {
        id: picture
        anchors.fill: parent
        source: Chiaki.settings.streamerMode ? "" : cover.source
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        sourceSize: Qt.size(cover.width * 2, cover.height * 2)
        visible: false
        layer.enabled: true
    }
    Rectangle {
        id: shape
        anchors.fill: parent
        radius: cover.radius
        visible: false
        layer.enabled: true
    }
    MultiEffect {
        anchors.fill: parent
        source: picture
        visible: cover.shown
        maskEnabled: true
        maskSource: shape
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1
    }
}
