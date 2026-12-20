import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The log as it is written
DialogView {
    id: dialog
    readonly property var logs: Chiaki.settings.logs
    property string note

    title: qsTr("Live Log")
    header: note || (logs.live ? qsTr("Live") : qsTr("Paused")) + " · " + qsTr("Private details are taken out")
    buttonText: qsTr("Save Report")
    onAccepted: {
        const path = logs.saveReport();
        note = path ? qsTr("Saved as %1").arg(root.shownPath(path)) : qsTr("The report could not be saved");
    }
    onNoteChanged: if (note) noteTimer.restart()
    Component.onCompleted: logs.live = true
    Component.onDestruction: logs.live = false

    Item {
        Timer {
            id: noteTimer
            interval: 5000
            onTriggered: dialog.note = ""
        }

        Row {
            id: bar
            x: dialog.side
            y: 4
            spacing: 12

            component BarButton: C.GlassButton {
                implicitHeight: 42
                Keys.onPressed: (event) => {
                    const at = bar.buttons.indexOf(this);
                    if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                        bar.buttons[at + (event.key === Qt.Key_Left ? -1 : 1)]?.forceActiveFocus(Qt.TabFocusReason);
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Down) {
                        list.forceActiveFocus(Qt.TabFocusReason);
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Up) {
                        event.accepted = true;
                    }
                }
            }
            readonly property var buttons: [pause, copy, follow]

            BarButton {
                id: pause
                text: dialog.logs.live ? qsTr("Pause") : qsTr("Resume")
                onClicked: {
                    dialog.logs.live = !dialog.logs.live;
                    dialog.note = "";
                }
            }
            BarButton {
                id: copy
                text: qsTr("Copy All")
                onClicked: {
                    dialog.logs.copy();
                    dialog.note = qsTr("Copied");
                }
            }
            BarButton {
                id: follow
                text: list.follow ? qsTr("Stop Following") : qsTr("Follow")
                onClicked: {
                    list.follow = !list.follow;
                    if (list.follow)
                        list.positionViewAtEnd();
                }
            }
        }

        C.GlassPanel {
            anchors {
                fill: parent
                topMargin: 60
                leftMargin: dialog.side
                rightMargin: dialog.side
            }
            radius: Theme.radiusMedium
            highlighted: list.activeFocus

            Text {
                visible: list.count === 0
                anchors.centerIn: parent
                text: qsTr("Nothing has been logged yet")
                color: Theme.secondaryText
                font.pixelSize: Theme.fontBody
            }

            // Up and down scroll it, and at its top lead back to the buttons
            ListView {
                id: list
                property bool follow: true
                anchors.fill: parent
                anchors.margins: 14
                clip: true
                activeFocusOnTab: true
                // No line is the current one, or it would take the focus
                currentIndex: -1
                keyNavigationEnabled: false
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Log")
                boundsBehavior: Flickable.StopAtBounds
                model: dialog.logs
                spacing: 4
                ScrollBar.vertical: C.ScrollBar {}
                onCountChanged: if (follow) Qt.callLater(positionViewAtEnd)
                onMovementStarted: follow = false

                function scroll(by) {
                    follow = false;
                    const last = originY + Math.max(0, contentHeight - height);
                    contentY = Math.max(originY, Math.min(last, contentY + by));
                    follow = by > 0 && contentY >= last;
                }
                Keys.onPressed: (event) => {
                    if (event.key === Qt.Key_Up) {
                        if (atYBeginning)
                            pause.forceActiveFocus(Qt.TabFocusReason);
                        else
                            scroll(-120);
                    } else if (event.key === Qt.Key_Down) {
                        if (atYEnd && dialog.focusAction())
                            event.accepted = true;
                        scroll(120);
                    } else if (event.key === Qt.Key_PageUp) {
                        scroll(-height);
                    } else if (event.key === Qt.Key_PageDown) {
                        scroll(height);
                    } else {
                        return;
                    }
                    event.accepted = true;
                }
                delegate: Text {
                    required property string line
                    width: ListView.view.width - 14
                    text: line
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    font.family: Qt.platform.os === "osx" ? "Menlo" : Qt.platform.os === "windows" ? "Consolas" : "monospace"
                    font.pixelSize: 12
                    color: Theme.text
                }
            }
        }
    }
}
