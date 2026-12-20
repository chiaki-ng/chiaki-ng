import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// What friends' invitations and messages are shown for as they arrive, and who is muted.
PageScaffold {
    id: page
    title: qsTr("Alerts")
    subtitle: qsTr("What shows up as it arrives, in the library and over a stream. Everything stays listed under Notifications.")
    firstFocus: invitations
    readonly property var alerts: Chiaki.social.alerts

    function unmute(name, index) {
        alerts.setMuted(name, false);
        // The row is gone, so on to the one in its place
        Qt.callLater(() => {
            const next = rows.itemAt(Math.min(index, rows.count - 1));
            page.mover.take(next ? next.button : messages);
        });
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: column.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: C.ScrollBar {}

        ColumnLayout {
            id: column
            width: scroller.width
            spacing: 14

            SettingRow {
                title: qsTr("Alert me about")
                C.CheckBox {
                    id: invitations
                    text: qsTr("Invitations")
                    checked: page.alerts.invitations
                    onToggled: page.alerts.invitations = checked
                }
                C.CheckBox {
                    id: messages
                    text: qsTr("Messages")
                    checked: page.alerts.messages
                    onToggled: page.alerts.messages = checked
                }
                Item { Layout.fillWidth: true }
            }

            Label {
                Layout.fillWidth: true
                Layout.topMargin: 8
                visible: rows.count > 0
                text: qsTr("Muted")
                font.pixelSize: Theme.fontHeadline
                font.weight: Font.DemiBold
                color: Theme.text
            }
            Repeater {
                id: rows
                model: page.alerts.muted
                C.GlassPanel {
                    id: row
                    required property string modelData
                    required property int index
                    property alias button: unmute
                    Layout.fillWidth: true
                    implicitHeight: 64
                    radius: Theme.radiusMedium
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 22
                        anchors.rightMargin: 14
                        spacing: 12
                        Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: Chiaki.settings.streamerMode ? qsTr("A friend") : row.modelData
                            font.pixelSize: Theme.fontBody
                            color: Theme.text
                            elide: Text.ElideRight
                        }
                        C.GlassButton {
                            id: unmute
                            text: qsTr("Unmute")
                            Accessible.name: Chiaki.settings.streamerMode ? text : qsTr("Unmute %1").arg(row.modelData)
                            onClicked: page.unmute(row.modelData, row.index)
                        }
                    }
                }
            }
        }
    }
}
