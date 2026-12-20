import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// A thin bar beside a list that is longer than its view. The list fades out where it goes on.
ScrollBar {
    id: bar
    // What is behind the list
    property color backdrop: Theme.base
    readonly property Flickable view: parent as Flickable
    readonly property bool needed: size < 1
    policy: needed ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
    // Only shows where the list is; the controller scrolls by moving the focus
    focusPolicy: Qt.NoFocus
    padding: 2

    contentItem: Rectangle {
        implicitWidth: 4
        implicitHeight: 40
        radius: width / 2
        color: bar.pressed || bar.hovered ? Theme.secondaryText : Theme.edgeHover
    }
    background: Item {}

    // Over a stream the list lies on a panel of another colour
    Component.onCompleted: {
        for (let item = parent; item; item = item.parent) {
            if (item.overStream === true)
                backdrop = "#121a26";
        }
    }

    component Fade: Rectangle {
        property bool atStart: false
        readonly property color clear: Qt.rgba(bar.backdrop.r, bar.backdrop.g, bar.backdrop.b, 0)
        parent: bar.view
        x: 0
        y: atStart ? 0 : parent.height - height
        z: 2
        width: parent ? parent.width : 0
        height: 22
        opacity: 0
        visible: opacity > 0
        gradient: Gradient {
            GradientStop { position: 0; color: atStart ? bar.backdrop : clear }
            GradientStop { position: 1; color: atStart ? clear : bar.backdrop }
        }
        Behavior on opacity { NumberAnimation { duration: Theme.motionFast } }
    }
    data: [
        Fade {
            atStart: true
            opacity: bar.needed && bar.position > 0.002 ? 0.85 : 0
        },
        Fade { opacity: bar.needed && bar.position + bar.size < 0.998 ? 0.85 : 0 }
    ]
}
