import QtQuick
import QtQuick.Shapes

import org.streetpea.chiaking

// The backdrop behind the library and the entry screens: a dark base lit by a slate glow at the lower left
// and a lime one at the upper right, with PlayStation shapes drifting slowly across it.
Rectangle {
    id: ambient
    // Fewer, fainter shapes behind busy screens such as the library
    property bool quiet: false
    color: Theme.base
    clip: true

    readonly property real span: Math.max(width, height)

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: -1
            fillGradient: RadialGradient {
                centerX: ambient.width * 0.05; centerY: ambient.height * 0.82
                focalX: centerX; focalY: centerY
                centerRadius: ambient.span * 0.85; focalRadius: 0
                GradientStop { position: 0; color: Qt.rgba(0.16, 0.35, 0.48, 0.36) }
                GradientStop { position: 1; color: "transparent" }
            }
            startX: 0; startY: 0
            PathLine { x: ambient.width; y: 0 }
            PathLine { x: ambient.width; y: ambient.height }
            PathLine { x: 0; y: ambient.height }
            PathLine { x: 0; y: 0 }
        }
        ShapePath {
            strokeWidth: -1
            fillGradient: RadialGradient {
                centerX: ambient.width * 0.95; centerY: ambient.height * 0.12
                focalX: centerX; focalY: centerY
                centerRadius: ambient.span * 0.65; focalRadius: 0
                GradientStop { position: 0; color: Qt.rgba(0.8, 0.87, 0.1, 0.1) }
                GradientStop { position: 1; color: "transparent" }
            }
            startX: 0; startY: 0
            PathLine { x: ambient.width; y: 0 }
            PathLine { x: ambient.width; y: ambient.height }
            PathLine { x: 0; y: ambient.height }
            PathLine { x: 0; y: 0 }
        }
    }

    Repeater {
        model: ambient.quiet ? 12 : 24
        delegate: Text {
            id: motif
            required property int index
            // Spread the shapes evenly, each with its own size, speed and starting point
            readonly property real seed: (index * 0.6180339887) % 1
            text: ["△", "○", "✕", "□"][index % 4]
            color: index % 3 === 0 ? Theme.accent : Theme.text
            opacity: (ambient.quiet ? 0.035 : 0.06) + seed * 0.03
            font.pixelSize: 28 + seed * 56
            rotation: seed * 360
            x: ((index * 0.37) % 1) * ambient.width
            y: ambient.height * seed
            // Drifts up and back down again, so the loop has no jump
            SequentialAnimation on y {
                loops: Animation.Infinite
                running: ambient.visible
                NumberAnimation {
                    to: ambient.height * motif.seed - ambient.height * 0.12
                    duration: 14000 + motif.seed * 6000
                    easing.type: Easing.InOutSine
                }
                NumberAnimation {
                    to: ambient.height * motif.seed
                    duration: 14000 + motif.seed * 6000
                    easing.type: Easing.InOutSine
                }
            }
        }
    }
}
