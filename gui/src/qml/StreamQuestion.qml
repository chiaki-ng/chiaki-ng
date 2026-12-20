import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// A question over the stream, answered with one of a row of tiles. The first is the safe one: Circle
// gives it, and it has the focus unless another is named.
FocusScope {
    id: question
    property string title
    property string text
    // Each has text, icon and, for what can't be taken back, destructive
    property var choices: []
    property int initial: 0
    signal answered(int index)

    implicitWidth: Math.max(440, choices.length * 186 + 46)
    implicitHeight: layout.implicitHeight + 48

    function focusInitialItem() {
        tiles.itemAt(initial).forceActiveFocus(Qt.TabFocusReason);
    }

    Keys.onPressed: (event) => {
        let at = -1;
        for (let i = 0; i < tiles.count; ++i)
            if (tiles.itemAt(i).activeFocus)
                at = i;
        if (event.key === Qt.Key_Left && at > 0)
            tiles.itemAt(at - 1).forceActiveFocus(Qt.TabFocusReason);
        else if (event.key === Qt.Key_Right && at < tiles.count - 1)
            tiles.itemAt(at + 1).forceActiveFocus(Qt.TabFocusReason);
        else if (event.key === Qt.Key_Escape)
            question.answered(0);
        // Nothing behind a question may react
        event.accepted = true;
    }

    C.GlassPanel {
        anchors.fill: parent
        raised: true
        radius: Theme.radiusModal
    }

    ColumnLayout {
        id: layout
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            margins: 24
        }
        spacing: 6

        Text {
            Layout.fillWidth: true
            text: question.title
            textFormat: Text.PlainText
            font.pixelSize: Theme.fontHeadline
            font.weight: Font.DemiBold
            color: Theme.text
            wrapMode: Text.WordWrap
        }
        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: question.text
            textFormat: Text.PlainText
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 14
            spacing: 10
            Repeater {
                id: tiles
                model: question.choices
                delegate: AbstractButton {
                    id: tile
                    required property int index
                    required property var modelData
                    readonly property color tint: modelData.destructive ? Theme.danger : Theme.text
                    text: modelData.text
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    implicitHeight: 92
                    focusPolicy: Qt.StrongFocus
                    hoverEnabled: true
                    onClicked: question.answered(index)
                    Keys.onReturnPressed: clicked()
                    Keys.onEnterPressed: clicked()
                    background: Rectangle {
                        radius: 16
                        color: tile.activeFocus || tile.hovered ? Theme.controlHover : Theme.control
                        border.width: tile.activeFocus ? 2.5 : 1
                        border.color: tile.activeFocus ? Theme.accent : Theme.edge
                    }
                    contentItem: Column {
                        padding: 14
                        spacing: 10
                        C.Icon {
                            name: tile.modelData.icon
                            size: 24
                            color: tile.modelData.destructive ? Theme.danger : Theme.accent
                        }
                        Text {
                            width: parent.width - 28
                            text: tile.text
                            textFormat: Text.PlainText
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                            color: tile.tint
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }
}
