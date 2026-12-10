import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// A row of mutually exclusive choices on a glass capsule. Left and Right move the choice.
FocusScope {
    id: control
    property var model: []
    property int currentIndex: 0
    signal activated(int index)
    implicitHeight: 40
    implicitWidth: row.implicitWidth + 8
    activeFocusOnTab: true

    function choose(index) {
        if (index < 0 || index >= model.length || index === currentIndex)
            return;
        currentIndex = index;
        activated(index);
    }

    Keys.onLeftPressed: choose(currentIndex - 1)
    Keys.onRightPressed: choose(currentIndex + 1)

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.control
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? Theme.accent : Theme.edge
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 2
        Repeater {
            model: control.model
            delegate: Rectangle {
                required property int index
                required property var modelData
                height: control.height - 8
                width: label.implicitWidth + 28
                radius: height / 2
                color: index === control.currentIndex ? Theme.selection : mouse.containsMouse ? Theme.control : "transparent"
                Text {
                    id: label
                    anchors.centerIn: parent
                    text: parent.modelData
                    font.pixelSize: Theme.fontCallout
                    font.weight: Font.DemiBold
                    color: parent.index === control.currentIndex ? Theme.accent : Theme.text
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        control.forceActiveFocus(Qt.MouseFocusReason);
                        control.choose(parent.index);
                    }
                }
            }
        }
    }
}
