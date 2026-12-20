import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// What a button of the controller does on this screen.
Row {
    // One of the buttons root.controllerButton knows, or a name for those drawn here, such as L1
    property string button
    property alias text: label.text
    readonly property bool drawn: ["L1", "R1", "L3", "R3", "options"].includes(button)
    visible: Chiaki.controllers.length > 0
    spacing: 8
    Image {
        visible: !parent.drawn
        source: parent.drawn ? "" : root.controllerButton(parent.button)
        sourceSize: Qt.size(22, 22)
        anchors.verticalCenter: parent.verticalCenter
    }
    Rectangle {
        visible: parent.drawn
        anchors.verticalCenter: parent.verticalCenter
        width: 28
        height: 20
        radius: parent.button.endsWith("3") ? 10 : 6
        color: Theme.controlHover
        border.width: 1
        border.color: Theme.secondaryText
        Text {
            anchors.centerIn: parent
            visible: parent.parent.button !== "options"
            text: parent.parent.button
            font.pixelSize: 11
            font.weight: Font.Bold
            color: Theme.text
        }
        Column {
            anchors.centerIn: parent
            visible: parent.parent.button === "options"
            spacing: 2
            Repeater {
                model: 3
                Rectangle { width: 12; height: 2; radius: 1; color: Theme.text }
            }
        }
    }
    Label {
        id: label
        anchors.verticalCenter: parent.verticalCenter
        font.pixelSize: Theme.fontCaption
        color: Theme.secondaryText
    }
}
