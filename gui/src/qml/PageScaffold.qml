import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// A full-window page in the app's style: the ambient backdrop, a back button, a large title and the content.
FocusScope {
    id: page
    property alias title: titleLabel.text
    property alias subtitle: subtitleLabel.text
    // Items placed at the right of the title row
    property alias actions: actionRow.data
    property int contentWidth: 1120
    default property alias content: body.data
    // Moves focus between everything on the page by position; controls that take arrow keys of their own get
    // "navigate: mover.move"
    property alias mover: mover
    // Where the page opens
    property Item firstFocus

    // Whether nothing on the page but the back button has the focus, so it can still go to what was loaded
    function unvisited() {
        return StackView.status === StackView.Active && (mover.lost() || mover.focused === backButton);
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
        anchors.bottomMargin: 24
        anchors.leftMargin: Math.max(24, (parent.width - page.contentWidth) / 2)
        anchors.rightMargin: Math.max(24, (parent.width - page.contentWidth) / 2)
        spacing: 22

        RowLayout {
            Layout.fillWidth: true
            spacing: 18
            C.IconButton {
                id: backButton
                objectName: "Back"
                iconName: "back"
                fontSize: 18
                implicitWidth: 44
                implicitHeight: 44
                Accessible.name: qsTr("Back")
                onClicked: page.goBack()
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    id: titleLabel
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    color: Theme.text
                    elide: Text.ElideRight
                }
                Label {
                    id: subtitleLabel
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: text.length > 0
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontBody
                    color: Theme.secondaryText
                }
            }
            Row {
                id: actionRow
                spacing: 10
            }
        }

        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
