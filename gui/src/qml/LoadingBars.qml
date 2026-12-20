import QtQuick

import org.streetpea.chiaking

// How far a start has come: the steps done are filled, and the one it is at pulses
Row {
    id: bars
    property int stage: 0
    property bool running: true
    spacing: 8
    Repeater {
        model: 4
        delegate: Rectangle {
            required property int index
            readonly property bool current: index === bars.stage
            width: current ? 64 : 36
            height: 6
            radius: 3
            color: index <= bars.stage ? Theme.accent : Theme.controlHover
            Behavior on width { NumberAnimation { duration: Theme.motion } }
            Behavior on color { ColorAnimation { duration: Theme.motion } }
            SequentialAnimation on opacity {
                running: current && bars.running && bars.visible
                loops: Animation.Infinite
                alwaysRunToEnd: true
                NumberAnimation { to: 0.45; duration: 700 }
                NumberAnimation { to: 1; duration: 700 }
            }
        }
    }
}
