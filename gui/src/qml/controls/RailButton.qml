import QtQuick
import QtQuick.Controls
import QtQuick.Effects

import org.streetpea.chiaking

// One entry of the library rail: an icon, and its label while the rail is open.
AbstractButton {
    id: item
    property url iconSource
    property string glyph
    // One of the icons in res/ui, shown in place of iconSource and the glyph
    property string iconName
    property bool expanded: false
    property bool selected: false
    property string badge
    // For one that turns something on and off instead of opening a page
    property bool isSwitch: false
    property bool on: false
    implicitHeight: 48
    // Reached with the keyboard and controller from the library, not by clicking
    focusPolicy: Qt.TabFocus
    hoverEnabled: true
    // Told to give focus back to the library
    signal leave()
    // Whether the rail is on the window's left, so Right goes back to the cards
    property bool onLeft: false

    // The visible rail entries around this one
    function step(by) {
        const items = parent.children.filter(child => child.visible && child.iconSource !== undefined);
        const at = items.indexOf(item);
        const next = items[at + by];
        if (next)
            next.forceActiveFocus(Qt.TabFocusReason);
    }

    // The rail keeps every key, so none reaches a card hidden behind it
    Keys.onPressed: (event) => {
        switch (event.key) {
        case Qt.Key_Up: step(-1); break;
        case Qt.Key_Down: step(1); break;
        case Qt.Key_Left: if (!onLeft) leave(); break;
        case Qt.Key_Right: if (onLeft) leave(); break;
        case Qt.Key_Escape: leave(); break;
        case Qt.Key_Return:
        case Qt.Key_Enter: clicked(); break;
        }
        event.accepted = true;
    }

    ToolTip.visible: hovered && !expanded
    ToolTip.text: text
    ToolTip.delay: 400

    background: Rectangle {
        radius: 13
        color: item.activeFocus ? Theme.controlFocus : item.selected ? Theme.selection : item.hovered ? Theme.control : "transparent"
        border.width: item.activeFocus ? 2 : 0
        border.color: Theme.accent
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
                visible: item.iconSource.toString().length > 0 && item.iconName.length === 0
                source: item.iconSource
                sourceSize: Qt.size(22, 22)
                layer.enabled: visible
                layer.effect: MultiEffect {
                    colorization: 1
                    colorizationColor: item.selected ? Theme.accent : Theme.text
                    brightness: 1
                }
            }
            Icon {
                id: lineIcon
                anchors.centerIn: parent
                visible: item.iconName.length > 0
                name: item.iconName
                size: 23
                color: item.selected ? Theme.accent : Theme.text
            }
            Text {
                anchors.centerIn: parent
                visible: !icon.visible && !lineIcon.visible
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
            anchors.right: item.isSwitch ? track.left : parent.right
            anchors.rightMargin: item.isSwitch ? 8 : 0
            anchors.verticalCenter: parent.verticalCenter
            opacity: item.expanded ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.motionFast } }
            text: item.text
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.pixelSize: Theme.fontCallout
            font.weight: Font.Medium
            color: item.selected ? Theme.accent : Theme.text
        }
        Rectangle {
            id: track
            visible: item.isSwitch && item.expanded
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            width: 36
            height: 20
            radius: 10
            color: item.on ? Theme.accent : Theme.controlHover
            Rectangle {
                width: 14
                height: 14
                radius: 7
                y: 3
                x: item.on ? parent.width - width - 3 : 3
                color: item.on ? Theme.accentText : Theme.text
                Behavior on x { NumberAnimation { duration: Theme.motionFast } }
            }
        }
    }
}
