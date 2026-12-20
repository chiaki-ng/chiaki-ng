import QtQuick

import org.streetpea.chiaking

import "../controls" as C

SettingRow {
    id: row
    property alias from: slider.from
    property alias to: slider.to
    property alias stepSize: slider.stepSize
    property alias value: slider.value
    property string valueText: slider.value
    signal moved(real value)
    property real lastStep: 0
    property int held: 0

    // One step at first and several at a time while the button is held, so that no slider takes forever
    function step(way) {
        const now = Date.now();
        held = now - lastStep < 160 ? held + 1 : 0;
        lastStep = now;
        const size = slider.stepSize;
        const several = held > 3 ? Math.max(1, Math.round((slider.to - slider.from) / size / 25)) : 1;
        // From between two steps it goes to the one beside it
        const at = slider.value / size;
        const next = ((way > 0 ? Math.floor(at + 0.001) : Math.ceil(at - 0.001)) + way * several) * size;
        const limited = Math.max(slider.from, Math.min(slider.to, next));
        if (limited !== slider.value)
            moved(limited);
    }

    Text {
        anchors.verticalCenter: parent.verticalCenter
        width: 130
        horizontalAlignment: Text.AlignRight
        text: row.valueText
        font.pixelSize: Theme.fontCallout
        color: Theme.text
        opacity: row.enabled ? 1 : 0.45
    }
    C.Slider {
        id: slider
        width: 300
        Accessible.name: row.title
        firstInFocusChain: true
        lastInFocusChain: true
        onMoved: row.moved(value)
        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Up || event.key === Qt.Key_Down)
                row.handleKey(slider, event);
            else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                row.step(event.key === Qt.Key_Left ? -1 : 1);
                event.accepted = true;
            }
        }
    }
}
