import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// The screen while a connection is being made: what is happening, and a way out of it.
FocusScope {
    id: waiting
    property string title
    property string text
    property bool failed: false
    property bool canCancel: false
    property alias buttonText: button.text
    // Takes the focus for something shown in place of the button
    property var takeFocus: null
    // The button is pressed, also with Circle, Escape and the right mouse button
    signal cancelled()

    function restoreFocus() {
        if (takeFocus)
            takeFocus();
        else
            (canCancel ? button : waiting).forceActiveFocus(Qt.TabFocusReason);
    }

    StackView.onActivated: restoreFocus()
    // Once the button can take it
    onCanCancelChanged: Qt.callLater(() => { if (waiting.activeFocus) restoreFocus(); })
    Keys.onEscapePressed: if (canCancel) cancelled()

    Shortcut {
        sequence: "Ctrl+Q"
        enabled: waiting.canCancel
        onActivated: waiting.cancelled()
    }

    AmbientBackground {
        anchors.fill: parent
        quiet: true
    }

    MouseArea {
        anchors.fill: parent
        enabled: waiting.canCancel
        acceptedButtons: Qt.RightButton
        onClicked: waiting.cancelled()
    }

    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - 80, 640)
        spacing: 26

        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            source: "qrc:/icons/chiaking-logo-white.svg"
            sourceSize.height: 96
        }
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 56
            height: 56
            BusyIndicator {
                anchors.fill: parent
                padding: 0
                running: !waiting.failed && waiting.visible
                visible: running
                Material.accent: Theme.accent
            }
            C.Icon {
                anchors.centerIn: parent
                visible: waiting.failed
                name: "warning"
                size: 52
                color: Theme.danger
            }
        }
        Label {
            width: parent.width
            visible: text.length > 0
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: waiting.title
            textFormat: Text.PlainText
            font.pixelSize: Theme.fontHeadline
            font.weight: Font.DemiBold
            color: Theme.text
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: waiting.text
            textFormat: Text.PlainText
            font.pixelSize: Theme.fontBody
            color: Theme.secondaryText
        }
        C.GlassButton {
            id: button
            anchors.horizontalCenter: parent.horizontalCenter
            implicitHeight: 48
            // Keeps its place, so the text above doesn't jump
            opacity: waiting.canCancel ? 1 : 0
            enabled: waiting.canCancel
            text: qsTr("Cancel")
            onClicked: waiting.cancelled()
            Behavior on opacity { NumberAnimation { duration: Theme.motionFast } }
        }
    }
}
