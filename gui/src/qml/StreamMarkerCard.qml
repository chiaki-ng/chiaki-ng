import QtQuick

import org.streetpea.chiaking

import "controls" as C

// Moves the marker that measures the picture's brightness with the directions, faster while one is held.
FocusScope {
    id: card
    property int held: 0
    property real last: 0
    // Leaves the top to the marker when it is there
    property bool atBottom: false
    signal done()
    implicitWidth: 640
    implicitHeight: 76

    function focusInitialItem() {
        doneButton.forceActiveFocus(Qt.TabFocusReason);
    }

    function move(x, y) {
        const now = Date.now();
        held = now - last < 150 ? held + 1 : 0;
        last = now;
        const step = Math.min(0.01 + held * 0.002, 0.04);
        atBottom = Chiaki.window.moveMarker(x * step, y * step).y < 0.2;
    }

    Component.onCompleted: atBottom = Chiaki.window.moveMarker(0, 0).y < 0.2

    Keys.onLeftPressed: move(-1, 0)
    Keys.onRightPressed: move(1, 0)
    Keys.onUpPressed: move(0, -1)
    Keys.onDownPressed: move(0, 1)
    Keys.onEscapePressed: done()

    C.GlassPanel {
        anchors.fill: parent
        raised: true
        color: "#f0121a26"

        Text {
            anchors {
                left: parent.left
                right: doneButton.left
                verticalCenter: parent.verticalCenter
                leftMargin: 24
                rightMargin: 16
            }
            text: {
                const spot = Chiaki.window.pictureLevels.find(row => row.marker);
                return spot ? qsTr("%1 at the marker. Move it with the directions.").arg(spot.value) : qsTr("Move the marker with the directions.");
            }
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontBody
            color: Theme.text
        }
        C.GlassButton {
            id: doneButton
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
                rightMargin: 16
            }
            implicitHeight: 44
            prominent: true
            text: qsTr("Done")
            onClicked: card.done()
        }
    }
}
