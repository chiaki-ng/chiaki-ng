import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// A round button with only an icon; its name shows beside it on hover and while a controller is on it.
GlassButton {
    id: button
    property string name
    implicitWidth: 40
    implicitHeight: 40
    Accessible.name: name

    ToolTip {
        visible: (button.hovered || button.visualFocus) && button.name.length > 0
        delay: button.visualFocus ? 0 : 400
        margins: 8
        // Below, or above where the window ends, so it never lies over the button itself
        property bool above: false
        onAboutToShow: above = button.mapToItem(button.Overlay.overlay, 0, button.height).y + implicitHeight + 14 > button.Window.height
        y: above ? -height - 6 : button.height + 6
        padding: 0
        leftPadding: 12; rightPadding: 12; topPadding: 6; bottomPadding: 6
        contentItem: Text {
            text: button.name
            textFormat: Text.PlainText
            font.pixelSize: Theme.fontCaption
            color: Theme.text
        }
        background: Rectangle {
            radius: 8
            color: Theme.sheet
            border.width: 1
            border.color: Theme.edge
        }
    }
}
