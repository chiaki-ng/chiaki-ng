import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// A square choice on the entry screens, such as "QR code" or "Web browser". The prominent tile is filled
// with the accent colour. Arrow keys and the controller's d-pad move between tiles; Return chooses one.
AbstractButton {
    id: tile
    property string glyph
    // One of the icons in res/ui, shown in place of the glyph
    property string iconName
    readonly property int symbolHeight: iconName.length > 0 ? icon.height : glyphText.implicitHeight
    property bool prominent: false
    property int size: 108
    implicitWidth: size
    implicitHeight: size
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true

    Keys.onPressed: (event) => {
        switch (event.key) {
        case Qt.Key_Left:
        case Qt.Key_Up: {
            let item = nextItemInFocusChain(false);
            if (item)
                item.forceActiveFocus(Qt.TabFocusReason);
            event.accepted = true;
            break;
        }
        case Qt.Key_Right:
        case Qt.Key_Down: {
            let item = nextItemInFocusChain();
            if (item)
                item.forceActiveFocus(Qt.TabFocusReason);
            event.accepted = true;
            break;
        }
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (enabled)
                clicked();
            event.accepted = true;
            break;
        }
    }

    background: Rectangle {
        radius: Theme.radiusMedium
        color: tile.prominent ? Theme.accent : (tile.hovered || tile.visualFocus ? Theme.controlHover : Theme.control)
        border.width: tile.visualFocus ? 2 : 1
        border.color: tile.visualFocus ? Theme.accent : Theme.edge
        opacity: tile.enabled ? 1 : 0.45
        // Around the tile, so it shows on the accent colour too
        Rectangle {
            anchors.fill: parent
            anchors.margins: -5
            visible: tile.visualFocus
            radius: parent.radius + 5
            color: "transparent"
            border.width: 2
            border.color: tile.prominent ? Theme.text : Theme.accent
        }
        scale: tile.down ? 0.97 : 1
        Behavior on scale { NumberAnimation { duration: Theme.motionFast } }
    }

    contentItem: Column {
        opacity: tile.enabled ? 1 : 0.45
        spacing: 8
        topPadding: (tile.height - tile.symbolHeight - label.implicitHeight - 8) / 2
        Icon {
            id: icon
            anchors.horizontalCenter: parent.horizontalCenter
            visible: tile.iconName.length > 0
            name: tile.iconName
            size: tile.size >= 150 ? 44 : 32
            color: tile.prominent ? Theme.accentText : Theme.text
        }
        Text {
            id: glyphText
            anchors.horizontalCenter: parent.horizontalCenter
            text: tile.glyph
            visible: text.length > 0 && tile.iconName.length === 0
            font.pixelSize: 30
            color: tile.prominent ? Theme.accentText : Theme.text
        }
        Text {
            id: label
            width: tile.width - 16
            anchors.horizontalCenter: parent.horizontalCenter
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            text: tile.text
            font.pixelSize: Theme.fontCaption + 1
            font.weight: Font.DemiBold
            color: tile.prominent ? Theme.accentText : Theme.text
        }
    }
}
