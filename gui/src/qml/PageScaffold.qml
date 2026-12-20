import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// A full-window page in the app's style: the ambient backdrop, a back button, a large title and the content.
FocusScope {
    id: page
    property alias title: header.title
    property alias subtitle: header.subtitle
    // Items placed at the right of the title row
    property alias actions: header.actions
    // The page's main action, which stays at the bottom right while the rest scrolls
    property alias footer: footerRow.data
    default property alias content: body.data
    // Moves focus between everything on the page by position; controls that take arrow keys of their own get
    // "navigate: mover.move"
    property alias mover: mover
    // Where the page opens
    property Item firstFocus

    // Whether nothing on the page but the back button has the focus, so it can still go to what was loaded
    function unvisited() {
        return StackView.status === StackView.Active && (mover.lost() || mover.focused === header.backButton);
    }

    // Focus on the first row of a list once it is there, or on the message's button that can do something about
    // its absence
    function enterList(list, message = null) {
        const otherwise = message ? message.button : null;
        const tried = !!message && message.tried;
        if (message)
            message.tried = false;
        if (!unvisited() && !tried)
            return;
        Qt.callLater(() => {
            list.forceLayout();
            const first = list.itemAtIndex(0);
            if (!first)
                mover.isStop(otherwise) && mover.take(otherwise);
            else
                mover.take(mover.isStop(first) ? first : mover.enter(first, mover.stops(first), mover.rectOf(first)));
        });
    }

    function restoreFocus() {
        if (!mover.restore())
            forceActiveFocus(Qt.TabFocusReason);
    }

    StackView.onActivated: restoreFocus()

    // Leaves the page; a page with its own levels, such as a list and its details, replaces this
    function goBack() {
        root.closeDialog();
    }

    Keys.onEscapePressed: goBack()
    Keys.onPressed: (event) => {
        if (event.key >= Qt.Key_Left && event.key <= Qt.Key_Down) {
            mover.move(event.key);
            event.accepted = true;
        }
    }

    C.FocusMover {
        id: mover
        area: column
        scope: page
        preferred: page.firstFocus
    }

    AmbientBackground {
        anchors.fill: parent
        quiet: true
    }

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.topMargin: 28
        // A message at the bottom of the window covers nothing
        anchors.bottomMargin: 24 + root.messageHeight
        anchors.leftMargin: Theme.pageMargin(parent.width)
        anchors.rightMargin: Theme.pageMargin(parent.width)
        spacing: 22

        PageHeader {
            id: header
            Layout.fillWidth: true
            onBack: page.goBack()
        }

        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
        }

        Row {
            id: footerRow
            Layout.alignment: Qt.AlignRight
            spacing: 12
            visible: children.length > 0
        }
    }
}
