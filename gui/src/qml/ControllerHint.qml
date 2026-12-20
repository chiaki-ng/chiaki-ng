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

    // As the maker of the controller prints it: L1 is LB on an Xbox controller
    function printed() {
        const spot = {L1: "leftshoulder", R1: "rightshoulder", L3: "leftstick", R3: "rightstick"}[button];
        const all = Array.from(Chiaki.controllers);
        // The same one root.controllerButton goes by
        const pad = all.find(controller => controller.playStation) || all[0];
        if (!spot || !pad || pad.playStation || pad.handheld || pad.steamVirtual)
            return button;
        return Chiaki.settings.buttonName(pad.vidpid || "", pad.name || "", spot);
    }

    Image {
        visible: !parent.drawn
        source: parent.drawn ? "" : root.controllerButton(parent.button)
        sourceSize: Qt.size(22, 22)
        anchors.verticalCenter: parent.verticalCenter
    }
    Rectangle {
        visible: parent.drawn
        anchors.verticalCenter: parent.verticalCenter
        width: parent.button === "options" ? 28 : Math.max(28, name.implicitWidth + 12)
        height: 20
        radius: parent.button.endsWith("3") ? 10 : 6
        color: Theme.controlHover
        border.width: 1
        border.color: Theme.secondaryText
        Text {
            id: name
            anchors.centerIn: parent
            visible: parent.parent.button !== "options"
            text: parent.parent.drawn ? parent.parent.printed() : ""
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
        visible: text.length > 0
        anchors.verticalCenter: parent.verticalCenter
        font.pixelSize: Theme.fontCaption
        color: Theme.secondaryText
    }
}
