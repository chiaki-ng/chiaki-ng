import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Says that the console shows something Remote Play may not, and sends it to its home screen.
FocusScope {
    id: blocked
    property bool goingHome: false
    signal menuRequested()

    function focusInitialItem() {
        homeButton.forceActiveFocus(Qt.TabFocusReason);
    }

    function goHome() {
        if (goingHome)
            return;
        goingHome = true;
        waiting.restart();
        Chiaki.sessionGoHome();
    }

    onVisibleChanged: goingHome = false
    Keys.onEscapePressed: goHome()
    Keys.onDownPressed: menuRequested()

    // The console takes a few seconds. If it doesn't leave the screen it can be asked again.
    Timer {
        id: waiting
        interval: 10000
        onTriggered: blocked.goingHome = false
    }

    C.GlassPanel {
        anchors.centerIn: parent
        raised: true
        radius: Theme.radiusModal
        color: "#f0121a26"
        width: Math.min(560, parent.width - 80)
        height: layout.implicitHeight + 60

        ColumnLayout {
            id: layout
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                margins: 32
            }
            spacing: 10

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("This screen can't be shown")
                font.pixelSize: Theme.fontHeadline
                font.weight: Font.DemiBold
                color: Theme.text
            }

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("The console doesn't allow Remote Play to show what is on its screen now. Go to the home screen to keep playing.")
                font.pixelSize: Theme.fontBody
                color: Theme.secondaryText
            }

            C.GlassButton {
                id: homeButton
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 16
                implicitHeight: 48
                leftPadding: blocked.goingHome ? 34 : 0
                prominent: !blocked.goingHome
                text: blocked.goingHome ? qsTr("Going to the home screen") : qsTr("Go to the home screen")
                onClicked: blocked.goHome()

                BusyIndicator {
                    anchors {
                        left: parent.left
                        leftMargin: 12
                        verticalCenter: parent.verticalCenter
                    }
                    width: 30
                    height: 30
                    padding: 2
                    visible: blocked.goingHome
                    running: visible
                }
            }
        }
    }
}
