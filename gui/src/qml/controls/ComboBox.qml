import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

ComboBox {
    id: control
    property bool firstInFocusChain: false
    property bool lastInFocusChain: false
    implicitContentWidthPolicy: ComboBox.WidestText
    // Set on pages that move focus by position: called with an arrow key in place of following the focus chain
    property var navigate: null
    implicitHeight: 44
    topInset: 0
    bottomInset: 0
    topPadding: 0
    bottomPadding: 0
    leftPadding: 16
    rightPadding: 40
    font.pixelSize: Theme.fontCallout

    // A small glass menu, as the fields beside it
    background: Rectangle {
        implicitWidth: 120
        implicitHeight: 44
        radius: 14
        color: control.visualFocus ? Theme.controlFocus : control.hovered || control.popup.visible ? Theme.controlHover : Theme.control
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? Theme.accent : Theme.edge
        opacity: control.enabled ? 1 : 0.45
    }

    // WidestText only measures the entries for a text input
    contentItem: TextInput {
        text: control.displayText
        enabled: false
        readOnly: true
        autoScroll: false
        clip: true
        font: control.font
        color: Theme.text
        verticalAlignment: TextInput.AlignVCenter
        opacity: control.enabled ? 1 : 0.45
    }

    indicator: Icon {
        x: control.width - width - 14
        y: Math.round((control.height - height) / 2)
        name: "back"
        size: 14
        rotation: -90
        color: Theme.secondaryText
        opacity: control.enabled ? 1 : 0.45
    }

    popup.leftPadding: 6
    popup.rightPadding: 6
    popup.background: Rectangle {
        radius: 14
        color: Theme.sheet
        border.width: 1
        border.color: Theme.edgeHover
    }

    Keys.onPressed: (event) => {
        if (navigate && !popup.visible && event.key >= Qt.Key_Left && event.key <= Qt.Key_Down) {
            navigate(event.key);
            event.accepted = true;
            return;
        }
        switch (event.key) {
        case Qt.Key_Up:
            if (!popup.visible) {
                let item = nextItemInFocusChain(false);
                if (!firstInFocusChain && item)
                    item.forceActiveFocus(Qt.TabFocusReason);
                event.accepted = true;
            }
            break;
        case Qt.Key_Down:
            if (!popup.visible) {
                let item = nextItemInFocusChain();
                if (!lastInFocusChain && item)
                    item.forceActiveFocus(Qt.TabFocusReason);
                event.accepted = true;
            }
            break;
        case Qt.Key_Return:
            if (popup.visible) {
                currentIndex = highlightedIndex;
                activated(highlightedIndex);
                popup.close();
            } else {
                popup.open();
            }
            event.accepted = true;
            break;
        }
    }

    // Entries can be names other people chose
    delegate: ItemDelegate {
        id: entry
        required property int index
        width: ListView.view ? ListView.view.width : implicitWidth
        implicitHeight: 44
        leftPadding: 10
        rightPadding: 10
        highlighted: control.highlightedIndex === index
        hoverEnabled: control.hoverEnabled
        text: control.textAt(index)
        contentItem: Text {
            text: entry.text
            textFormat: Text.PlainText
            font.pixelSize: control.font.pixelSize
            font.weight: control.currentIndex === entry.index ? Font.DemiBold : Font.Normal
            color: control.currentIndex === entry.index ? Theme.accent : Theme.text
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 10
            color: entry.highlighted ? Theme.selection : "transparent"
        }
    }

    Keys.onReleased: (event) => {
        if (event.key == Qt.Key_Return)
            event.accepted = true;
    }

    // Over a stream the list stays inside the dialog
    popup.onAboutToShow: {
        let dialog = parent;
        while (dialog && !dialog.overStream)
            dialog = dialog.parent;
        if (!dialog)
            return;
        if (popup.background.color !== undefined)
            popup.background.color = "#1d2735";
        const top = dialog.mapToItem(popup.parent.Overlay.overlay, 0, 0).y;
        popup.topMargin = top + 12;
        popup.bottomMargin = Window.height - top - dialog.height + 12;
    }
}
