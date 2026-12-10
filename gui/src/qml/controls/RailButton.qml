import QtQuick
import QtQuick.Controls
import QtQuick.Effects

import org.streetpea.chiaking

// One entry of the library rail: an icon, and its label while the rail is open.
AbstractButton {
    id: item
    property url iconSource
    property string glyph
    property bool expanded: false
    property bool selected: false
    property string badge
    implicitHeight: 48
    focusPolicy: Qt.NoFocus
    hoverEnabled: true

    ToolTip.visible: hovered && !expanded
    ToolTip.text: text
    ToolTip.delay: 400

    background: Rectangle {
        radius: 13
        color: item.selected ? Theme.selection : item.hovered ? Theme.control : "transparent"
    }

    contentItem: Item {
        Item {
            id: iconBox
            width: 28
            height: 28
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            Image {
                id: icon
                anchors.centerIn: parent
                visible: item.iconSource.toString().length > 0
                source: item.iconSource
                sourceSize: Qt.size(22, 22)
                layer.enabled: visible
                layer.effect: MultiEffect {
                    colorization: 1
                    colorizationColor: item.selected ? Theme.accent : Theme.text
                    brightness: 1
                }
            }
            Text {
                anchors.centerIn: parent
                visible: !icon.visible
                text: item.glyph
                font.pixelSize: 20
                color: item.selected ? Theme.accent : Theme.text
            }
            Rectangle {
                visible: item.badge.length > 0
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: -4
                width: Math.max(16, badgeText.implicitWidth + 8)
                height: 16
                radius: 8
                color: Theme.danger
                Text {
                    id: badgeText
                    anchors.centerIn: parent
                    text: item.badge
                    font.pixelSize: 10
                    font.weight: Font.Bold
                    color: "white"
                }
            }
        }
        Text {
            anchors.left: iconBox.right
            anchors.leftMargin: 14
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            opacity: item.expanded ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.motionFast } }
            text: item.text
            elide: Text.ElideRight
            font.pixelSize: Theme.fontCallout
            font.weight: Font.Medium
            color: item.selected ? Theme.accent : Theme.text
        }
    }
}
