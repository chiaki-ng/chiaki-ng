import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// What a page shows in place of its content: that it's loading, that there is nothing, or what went wrong,
// with a button where something can be done about it.
Column {
    id: message
    property string iconName
    property string text
    property bool busy: false
    property bool failed: false
    property alias buttonText: button.text
    property alias button: button
    signal clicked()
    // Pressed, so focus comes back to what it brings, or to the button if that failed again
    property bool tried: false
    spacing: 18

    BusyIndicator {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: message.busy
        running: visible
        Material.accent: Theme.accent
    }
    C.Icon {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: !message.busy && name.length > 0
        name: message.failed ? "warning" : message.iconName
        size: 52
        color: message.failed ? Theme.danger : Theme.tertiaryText
    }
    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(implicitWidth, 560)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: message.text
        textFormat: Text.PlainText
        font.pixelSize: Theme.fontBody
        color: Theme.secondaryText
    }
    C.GlassButton {
        id: button
        anchors.horizontalCenter: parent.horizontalCenter
        visible: text.length > 0 && !message.busy
        onClicked: {
            message.tried = true;
            message.clicked();
        }
    }
}
