import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// A pill-shaped button on glass; the prominent one is filled with the accent colour.
AbstractButton {
    id: button
    property bool prominent: false
    property bool destructive: false
    property string glyph
    // One of the icons in res/ui, shown in place of the glyph
    property string iconName
    readonly property color contentColor: prominent ? Theme.accentText : destructive ? Theme.danger : Theme.text
    property int fontSize: Theme.fontCallout
    implicitHeight: 44
    padding: 0
    implicitWidth: Math.max(implicitHeight, row.implicitWidth + 36 + leftPadding + rightPadding)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true

    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            if (enabled)
                clicked();
            event.accepted = true;
        }
    }

    background: Rectangle {
        radius: height / 2
        color: button.prominent ? Theme.accent
             : button.hovered || button.visualFocus ? Theme.controlHover : Theme.control
        border.width: button.visualFocus ? 2 : 1
        border.color: button.visualFocus ? (button.prominent ? Theme.text : Theme.accent) : Theme.edge
        opacity: button.enabled ? 1 : 0.45
        scale: button.down ? 0.97 : 1
        Behavior on scale { NumberAnimation { duration: Theme.motionFast } }
    }

    contentItem: Item {
        implicitWidth: row.implicitWidth
        opacity: button.enabled ? 1 : 0.45
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8
            Icon {
                visible: button.iconName.length > 0
                name: button.iconName
                size: button.fontSize + 4
                color: button.contentColor
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                visible: button.glyph.length > 0 && button.iconName.length === 0
                text: button.glyph
                font.pixelSize: button.fontSize + 2
                color: button.prominent ? Theme.accentText : button.destructive ? Theme.danger : Theme.text
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                visible: button.text.length > 0
                text: button.text
                textFormat: Text.PlainText
                font.pixelSize: button.fontSize
                font.weight: Font.DemiBold
                color: button.prominent ? Theme.accentText : button.destructive ? Theme.danger : Theme.text
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
