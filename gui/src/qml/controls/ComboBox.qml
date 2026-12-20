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
    }

    Keys.onReleased: (event) => {
        if (event.key == Qt.Key_Return)
            event.accepted = true;
    }
}
