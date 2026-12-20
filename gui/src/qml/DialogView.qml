import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// A scope of its own, so that its keys still work when the focused control goes away
FocusScope {
    id: dialog
    property alias header: toolBar.subtitle
    property alias title: toolBar.title
    property alias buttonText: okButton.text
    property alias buttonEnabled: okButton.enabled
    property alias buttonVisible: okButton.visible
    property Item restoreFocusItem
    property bool entered: false
    // Finds a place for the focus when the control that had it is gone
    property var recover: null
    default property Item mainItem: null
    // Over a stream it is a panel, closed by whoever opened it
    property bool overStream: false
    property var closer: null

    // What is left beside the column of every page
    readonly property int side: overStream ? 28 : Theme.pageMargin(width)
    // The control that Down went to the main action from
    property Item beforeAction: null

    signal accepted()
    signal rejected()

    function close() {
        if (closer)
            closer();
        else
            root.closeDialog();
    }

    // Down past the last control goes to the main action
    function focusAction() {
        if (!okButton.visible || !okButton.enabled)
            return false;
        beforeAction = Window.window.activeFocusItem;
        okButton.forceActiveFocus(Qt.TabFocusReason);
        return true;
    }

    function focusInitialItem() {
        // The chain goes on into the page behind when nothing here shows yet
        const item = mainItem.nextItemInFocusChain();
        let inside = item;
        while (inside && inside !== dialog)
            inside = inside.parent;
        if (inside)
            item.forceActiveFocus(Qt.TabFocusReason);
    }

    Keys.onEscapePressed: close()

    Keys.onMenuPressed: {
        if (okButton.enabled)
            okButton.clicked()
    }

    StackView.onDeactivating: {
        restoreFocusItem = Window.window.activeFocusItem;
    }

    StackView.onActivated: {
        const again = entered;
        entered = true;
        if (!restoreFocusItem && again && recover) {
            dialog.forceActiveFocus(Qt.TabFocusReason);
            recover();
        } else if (!restoreFocusItem) {
            focusInitialItem();
        } else {
            restoreFocusItem.forceActiveFocus(Qt.TabFocusReason);
            restoreFocusItem = null;
        }
    }

    onMainItemChanged: {
        if (mainItem) {
            mainItem.parent = contentItem;
            mainItem.anchors.fill = contentItem;
        }
    }

    AmbientBackground {
        anchors.fill: parent
        quiet: true
        visible: !dialog.overStream
    }

    C.GlassPanel {
        anchors.fill: parent
        visible: dialog.overStream
        raised: true
        radius: Theme.radiusModal
        color: "#f0121a26"
    }

    // As on every page: back and the title at the top, the main action at the bottom right
    PageHeader {
        id: toolBar
        small: dialog.overStream
        // Circle goes back
        backButton.focusPolicy: Qt.NoFocus
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
            topMargin: dialog.overStream ? 18 : 28
            leftMargin: dialog.side
            rightMargin: dialog.side
        }
        onBack: {
            dialog.rejected();
            dialog.close();
        }
    }

    Item {
        id: contentItem
        anchors {
            top: toolBar.bottom
            left: parent.left
            right: parent.right
            bottom: okButton.visible ? okButton.top : parent.bottom
            topMargin: dialog.overStream ? 14 : 18
            // A list that scrolls ends above the panel's round corners
            bottomMargin: okButton.visible ? 14 : dialog.overStream ? Theme.radiusModal : root.messageHeight
        }
    }

    C.GlassButton {
        id: okButton
        prominent: true
        fontSize: Theme.fontBody
        implicitHeight: 48
        anchors {
            right: parent.right
            bottom: parent.bottom
            rightMargin: dialog.side
            bottomMargin: 24 + (dialog.overStream ? 0 : root.messageHeight)
        }
        onClicked: dialog.accepted()
        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Up && dialog.beforeAction)
                dialog.beforeAction.forceActiveFocus(Qt.TabFocusReason);
            event.accepted = event.accepted || (event.key >= Qt.Key_Left && event.key <= Qt.Key_Down);
        }
        // The controller's Options button does the same
        rightPadding: Chiaki.controllers.length > 0 ? 28 : 0
        Image {
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            source: "qrc:/icons/options.svg"
            sourceSize: Qt.size(24, 24)
            opacity: okButton.enabled ? 1 : 0.45
            visible: Chiaki.controllers.length > 0
        }
    }
}
