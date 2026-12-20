import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// What fills the stream's place while there is no picture: how far the start has come, why it
// failed, or that the picture is turned off.
FocusScope {
    id: loading
    property bool busy: false
    property string errorTitle
    property string errorText
    readonly property bool failed: errorTitle.length > 0
    signal cancelled()
    signal dismissed()
    signal retried()
    signal retriedWithSaved()
    // Whether the start that failed used settings that were only being tried
    property bool newSettings: false

    function focusAction() {
        (failed ? retry : action).forceActiveFocus(Qt.TabFocusReason);
    }

    AmbientBackground {
        anchors.fill: parent
        quiet: true
    }

    C.GlassPanel {
        anchors.centerIn: parent
        raised: true
        radius: Theme.radiusModal
        width: Math.min(loading.newSettings ? 720 : 620, parent.width - 80)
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

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: loading.failed ? loading.errorTitle
                    : loading.busy ? qsTr("Starting your stream")
                    : (Chiaki.settings.audioVideoDisabled & 0x01) ? qsTr("Audio and video are off") : qsTr("Video is off")
                font.pixelSize: 28
                font.weight: Font.DemiBold
                color: Theme.text
            }

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                visible: text.length > 0
                text: loading.failed ? loading.errorText
                    : loading.busy ? (Chiaki.session && !Chiaki.settings.streamerMode ? Chiaki.session.host : "")
                    : qsTr("You turned this off in the settings. To get it back, choose Audio and Video Enabled under Audio and video in the General tab.")
                font.pixelSize: Theme.fontBody
                color: Theme.secondaryText
            }

            // How far the start has come
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 18
                visible: loading.busy && !loading.failed
                spacing: 8
                Repeater {
                    model: 4
                    delegate: Rectangle {
                        required property int index
                        readonly property int stage: Chiaki.session ? Chiaki.session.connected ? 4 : Chiaki.session.connectStage : 0
                        Layout.preferredWidth: index === stage ? 64 : 36
                        Layout.preferredHeight: 6
                        radius: 3
                        color: index <= stage ? Theme.accent : Theme.controlHover
                        Behavior on Layout.preferredWidth { NumberAnimation { duration: Theme.motion } }
                        Behavior on color { ColorAnimation { duration: Theme.motion } }
                        SequentialAnimation on opacity {
                            running: index === stage && loading.busy && loading.visible
                            loops: Animation.Infinite
                            alwaysRunToEnd: true
                            NumberAnimation { to: 0.45; duration: 700 }
                            NumberAnimation { to: 1; duration: 700 }
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                Layout.topMargin: 4
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                visible: loading.busy && !loading.failed
                text: !Chiaki.session ? "" : Chiaki.session.connected ? qsTr("Waiting for the picture")
                    : Chiaki.session.connectStep || qsTr("Connecting")
                font.pixelSize: Theme.fontBody
                color: Theme.text
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 20
                spacing: 12

                C.GlassButton {
                    id: action
                    visible: loading.busy || loading.failed
                    implicitHeight: 48
                    implicitWidth: Math.max(160, implicitContentWidth + 48)
                    text: loading.failed ? qsTr("Back") : qsTr("Cancel")
                    onClicked: loading.failed ? loading.dismissed() : loading.cancelled()
                    Keys.onRightPressed: if (loading.failed) (saved.visible ? saved : retry).forceActiveFocus(Qt.TabFocusReason)
                }

                C.GlassButton {
                    id: saved
                    visible: loading.failed && loading.newSettings
                    implicitHeight: 48
                    implicitWidth: Math.max(160, implicitContentWidth + 48)
                    text: qsTr("Use the previous settings")
                    onClicked: loading.retriedWithSaved()
                    Keys.onLeftPressed: action.forceActiveFocus(Qt.TabFocusReason)
                    Keys.onRightPressed: retry.forceActiveFocus(Qt.TabFocusReason)
                }

                C.GlassButton {
                    id: retry
                    visible: loading.failed
                    prominent: true
                    implicitHeight: 48
                    implicitWidth: Math.max(160, implicitContentWidth + 48)
                    text: qsTr("Try Again")
                    onClicked: loading.retried()
                    Keys.onLeftPressed: (saved.visible ? saved : action).forceActiveFocus(Qt.TabFocusReason)
                }
            }

            Text {
                Layout.fillWidth: true
                Layout.topMargin: 14
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                visible: !loading.failed
                text: {
                    const lines = [];
                    if (loading.busy && Chiaki.settings.audioVideoDisabled === 0x01)
                        lines.push(qsTr("Audio is off in the settings."));
                    lines.push(qsTr("%1 opens the stream menu").arg(Chiaki.controllers.length ? Chiaki.settings.stringForStreamMenuShortcut() : "Ctrl+O"));
                    if (Chiaki.settings.dpadTouchEnabled)
                        lines.push(qsTr("%1 switches the D-pad between buttons and touch").arg(Chiaki.settings.stringForDpadShortcut()));
                    return lines.join("\n");
                }
                font.pixelSize: Theme.fontCaption
                lineHeight: 1.3
                color: Theme.secondaryText
            }
        }
    }

    Keys.onEscapePressed: failed ? dismissed() : cancelled()
}
