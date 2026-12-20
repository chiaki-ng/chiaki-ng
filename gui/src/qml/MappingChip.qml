import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// One of the console's controls on the mapping board: its name and the controller's buttons that drive it
AbstractButton {
    id: chip
    property var info: ({})
    property bool leading: false
    property bool listening: false
    property bool lit: false
    readonly property bool unset: !info.inputs || info.inputs.length === 0

    text: info.label ?? ""
    implicitHeight: 38
    implicitWidth: 190
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.name: unset ? qsTr("%1, no button").arg(info.label) : qsTr("%1, %2").arg(info.label).arg(info.inputs.join(", "))

    background: Rectangle {
        radius: 11
        color: chip.lit ? Theme.accent : chip.listening ? Theme.selection : chip.hovered || chip.visualFocus ? Theme.controlHover : Theme.control
        border.width: chip.visualFocus || chip.listening || chip.info.changed ? 2 : 1
        border.color: chip.visualFocus && chip.lit ? Theme.text : chip.visualFocus || chip.listening ? Theme.accent : chip.info.changed ? Theme.focusRing : Theme.edge
    }

    contentItem: Item {
        // The console's control is next to the picture and the controller's button on the outer side
        Row {
            id: name
            anchors.verticalCenter: parent.verticalCenter
            x: chip.leading ? parent.width - width - 12 : 12
            layoutDirection: chip.leading ? Qt.RightToLeft : Qt.LeftToRight
            spacing: 7
            ButtonGlyph {
                anchors.verticalCenter: parent.verticalCenter
                symbol: chip.info.symbol ?? ""
                color: chip.lit ? Theme.accentText : Theme.secondaryText
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, chip.width * 0.55)
                textFormat: Text.PlainText
                text: chip.text
                elide: Text.ElideRight
                font.pixelSize: Theme.fontCaption
                font.weight: Font.DemiBold
                color: chip.lit ? Theme.accentText : Theme.text
            }
        }
        Row {
            id: inputs
            anchors.verticalCenter: parent.verticalCenter
            x: chip.leading ? 12 : parent.width - width - 12
            spacing: 7
            readonly property color tint: chip.lit ? Theme.accentText : chip.listening ? Theme.accent : chip.unset ? Theme.resting : Theme.secondaryText
            readonly property var names: chip.listening ? [qsTr("Press…")] : chip.unset ? [qsTr("Not set")] : chip.info.inputs
            readonly property real room: chip.width - name.width - 36
            Repeater {
                model: inputs.names.length
                Row {
                    id: entry
                    anchors.verticalCenter: parent?.verticalCenter
                    required property int index
                    readonly property string symbol: chip.listening || chip.unset ? "" : chip.info.symbols?.[index] ?? ""
                    spacing: 7
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: entry.index > 0
                        text: "·"
                        font.pixelSize: Theme.fontCaption
                        color: inputs.tint
                    }
                    ButtonGlyph {
                        anchors.verticalCenter: parent.verticalCenter
                        symbol: entry.symbol
                        color: inputs.tint
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !entry.symbol
                        width: Math.min(implicitWidth, inputs.room / inputs.names.length)
                        textFormat: Text.PlainText
                        text: inputs.names[entry.index] ?? ""
                        elide: Text.ElideRight
                        font.pixelSize: Theme.fontCaption
                        color: inputs.tint
                    }
                }
            }
        }
    }
}
