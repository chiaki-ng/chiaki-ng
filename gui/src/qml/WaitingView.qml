import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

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
    // A question is over it
    property bool covered: false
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
        enabled: waiting.canCancel && !waiting.covered
        acceptedButtons: Qt.RightButton
        onClicked: waiting.cancelled()
    }

    // The same card as while the stream starts, which comes next
    C.GlassPanel {
        anchors.centerIn: parent
        visible: !waiting.covered
        raised: true
        radius: Theme.radiusModal
        width: Math.min(620, parent.width - 80)
        height: layout.implicitHeight + 64

        ColumnLayout {
            id: layout
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                margins: 36
            }
            spacing: 10

            C.Icon {
                Layout.alignment: Qt.AlignHCenter
                visible: waiting.failed
                name: "warning"
                size: 44
                color: Theme.danger
            }
            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: waiting.title
                textFormat: Text.PlainText
                font.pixelSize: 28
                font.weight: Font.DemiBold
                color: Theme.text
            }
            LoadingBars {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 18
                visible: !waiting.failed
                running: waiting.visible
            }
            Text {
                Layout.fillWidth: true
                Layout.topMargin: 4
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: waiting.text
                textFormat: Text.PlainText
                font.pixelSize: Theme.fontBody
                color: waiting.failed ? Theme.secondaryText : Theme.text
            }
            C.GlassButton {
                id: button
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 20
                implicitHeight: 48
                implicitWidth: Math.max(160, implicitContentWidth + 48)
                // Keeps its place, so the text above doesn't jump
                opacity: waiting.canCancel ? 1 : 0
                enabled: waiting.canCancel && !waiting.covered
                text: qsTr("Cancel")
                onClicked: waiting.cancelled()
                Behavior on opacity { NumberAnimation { duration: Theme.motionFast } }
            }
        }
    }
}
