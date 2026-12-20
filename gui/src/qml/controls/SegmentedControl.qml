import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// A row of mutually exclusive choices on a glass capsule. Left and Right go along the choices, and Cross or a
// click makes the one with the focus the choice.
FocusScope {
    id: control
    property var model: []
    property int currentIndex: 0
    signal activated(int index)
    // Left and Right at the ends move on to what is beside the control, for rows with more than one
    property bool leavesAtEnds: false
    // Coming from elsewhere lands on the choice made
    readonly property bool focusGroup: true
    readonly property Item focusEntry: choices.count > 0 ? choices.itemAt(currentIndex) : null
    implicitHeight: 40
    implicitWidth: row.implicitWidth + 8

    function choose(index) {
        if (index < 0 || index >= model.length || index === currentIndex)
            return;
        currentIndex = index;
        activated(index);
    }

    // The choice made is the one that gets the focus next
    function settle() {
        const chosen = choices.itemAt(currentIndex);
        if (chosen)
            chosen.focus = true;
    }

    // Brings a choice into view, with some of the next one
    function show(choice) {
        const last = Math.max(0, row.width - view.width);
        view.contentX = Math.max(0, Math.min(last, Math.max(choice.x + choice.width + 40 - view.width, Math.min(view.contentX, choice.x - 40))));
    }

    function step(event, by) {
        let at = 0;
        while (at < choices.count && !choices.itemAt(at).activeFocus)
            at++;
        const next = choices.itemAt(at + by);
        event.accepted = !!next || !leavesAtEnds;
        if (next)
            next.forceActiveFocus(Qt.TabFocusReason);
    }

    onCurrentIndexChanged: settle()
    onActiveFocusChanged: if (!activeFocus) settle()
    Keys.onLeftPressed: (event) => step(event, -1)
    Keys.onRightPressed: (event) => step(event, 1)

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.control
        border.width: 1
        border.color: Theme.edge
        opacity: control.enabled ? 1 : 0.45
    }

    // Where there is no room for all of them, they scroll under the capsule's edge
    Flickable {
        id: view
        anchors.fill: parent
        anchors.margins: 4
        contentWidth: row.width
        contentHeight: height
        interactive: contentWidth > width
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        clip: interactive

    Row {
        id: row
        spacing: 2
        opacity: control.enabled ? 1 : 0.45
        Repeater {
            id: choices
            model: control.model
            onItemAdded: control.settle()
            delegate: AbstractButton {
                id: choice
                required property int index
                required property var modelData
                readonly property bool chosen: index === control.currentIndex
                objectName: control.objectName + "Choice"
                height: control.height - 8
                width: label.implicitWidth + 28
                text: modelData
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                // One stop for what goes by the order of the controls
                activeFocusOnTab: activeFocus || (chosen && !control.activeFocus)
                Accessible.role: Accessible.RadioButton
                Accessible.checked: chosen
                Keys.onReturnPressed: clicked()
                onClicked: control.choose(index)
                onActiveFocusChanged: if (activeFocus) control.show(choice)
                background: Rectangle {
                    radius: height / 2
                    color: choice.chosen ? Theme.selection : choice.activeFocus ? Theme.controlFocus : choice.hovered ? Theme.control : "transparent"
                    border.width: choice.activeFocus ? 2 : 0
                    border.color: Theme.accent
                }
                contentItem: Item {
                    Text {
                        id: label
                        anchors.centerIn: parent
                        text: choice.text
                        textFormat: Text.PlainText
                        font.pixelSize: Theme.fontCallout
                        font.weight: Font.DemiBold
                        color: choice.chosen ? Theme.accent : Theme.text
                    }
                }
            }
        }
    }
    }
}
