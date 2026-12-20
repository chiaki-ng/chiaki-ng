import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// A scope of its own, so that its keys still work when the focused control goes away
FocusScope {
    id: dialog
    property alias header: headerLabel.text
    property alias title: titleLabel.text
    property alias buttonText: okButton.text
    property alias buttonEnabled: okButton.enabled
    property alias buttonVisible: okButton.visible
    property Item restoreFocusItem
    property bool entered: false
    // Finds a place for the focus when the control that had it is gone
    property var recover: null
    default property Item mainItem: null

    signal accepted()
    signal rejected()

    function close() {
        root.closeDialog();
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
            // The chain goes on into the page behind when nothing here shows yet
            let item = mainItem.nextItemInFocusChain();
            let inside = item;
            while (inside && inside !== dialog)
                inside = inside.parent;
            if (inside)
                item.forceActiveFocus(Qt.TabFocusReason);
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
    }

    // The header: back on the left, the title beside it and the dialog's action on the right
    Item {
        id: toolBar
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }
        height: 96

        RowLayout {
            anchors {
                fill: parent
                leftMargin: 28
                rightMargin: 28
            }
            spacing: 18

            C.GlassButton {
                iconName: "back"
                fontSize: 18
                implicitWidth: 44
                focusPolicy: Qt.NoFocus
                Accessible.name: qsTr("Back")
                onClicked: {
                    dialog.rejected();
                    dialog.close();
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label {
                    textFormat: Text.PlainText
                    id: titleLabel
                    Layout.fillWidth: true
                    font.pixelSize: 30
                    font.weight: Font.DemiBold
                    color: Theme.text
                    elide: Text.ElideRight
                }
                Label {
                    textFormat: Text.PlainText
                    id: headerLabel
                    Layout.fillWidth: true
                    visible: text.length > 0
                    font.pixelSize: Theme.fontCallout
                    color: Theme.secondaryText
                    elide: Text.ElideRight
                }
            }

            C.GlassButton {
                id: okButton
                prominent: true
                fontSize: Theme.fontBody
                implicitHeight: 48
                focusPolicy: Qt.NoFocus
                onClicked: dialog.accepted()
                rightPadding: Chiaki.controllers.length > 0 ? 46 : 0
                // The controller's Options button does the same
                Image {
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    source: "qrc:/icons/options.svg"
                    sourceSize: Qt.size(24, 24)
                    visible: Chiaki.controllers.length > 0
                }
            }
        }
    }

    Item {
        id: contentItem
        anchors {
            top: toolBar.bottom
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
    }
}
