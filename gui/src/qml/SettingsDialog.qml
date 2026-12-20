import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "settings" as S

DialogView {
    id: dialog
    title: qsTr("Settings")
    buttonVisible: false
    recover: () => pages.children[bar.currentIndex]?.recover()

    function enterTab() {
        pages.children[bar.currentIndex]?.enter();
    }

    Keys.onPressed: (event) => {
        if (event.modifiers)
            return;
        // An open list has the keys
        for (let item = Window.window.activeFocusItem; item && item !== dialog; item = item.parent) {
            if (item.popup?.visible) {
                event.accepted = event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown;
                return;
            }
        }
        switch (event.key) {
        case Qt.Key_PageUp:
            bar.decrementCurrentIndex();
            event.accepted = true;
            break;
        case Qt.Key_PageDown:
            bar.incrementCurrentIndex();
            event.accepted = true;
            break;
        }
    }

    Item {
        TabBar {
            id: bar
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
                topMargin: 6
                leftMargin: 28
                rightMargin: 28
            }
            leftPadding: hintsShown ? 40 : 6
            rightPadding: leftPadding
            readonly property bool hintsShown: Chiaki.controllers.length > 0
            // A glass capsule, as the rest of the app's tab strips
            background: Rectangle {
                radius: Theme.radiusMedium
                color: Theme.control
                border.width: 1
                border.color: Theme.edge

                Image {
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    visible: bar.hintsShown
                    opacity: bar.currentIndex > 0 ? 1 : 0.35
                    width: 28
                    height: 28
                    sourceSize: Qt.size(56, 56)
                    source: "qrc:/icons/l1.svg"
                }
                Image {
                    x: parent.width - width - 8
                    anchors.verticalCenter: parent.verticalCenter
                    visible: bar.hintsShown
                    opacity: bar.currentIndex < bar.count - 1 ? 1 : 0.35
                    width: 28
                    height: 28
                    sourceSize: Qt.size(56, 56)
                    source: "qrc:/icons/r1.svg"
                }
            }

            Repeater {
                model: [qsTr("General"), qsTr("Video"), qsTr("Stream"), qsTr("Audio/Wifi"), qsTr("Consoles"), qsTr("Keys"), qsTr("Controllers"), qsTr("Remote"), qsTr("Config"), qsTr("About")]
                TabButton {
                    required property string modelData
                    text: modelData
                    focusPolicy: Qt.NoFocus
                    font.pixelSize: Theme.fontCallout
                    leftPadding: 4
                    rightPadding: 4
                }
            }
        }

        StackLayout {
            id: pages
            anchors {
                top: bar.bottom
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                topMargin: 10
            }
            currentIndex: bar.currentIndex
            onCurrentIndexChanged: dialog.enterTab()

            S.GeneralTab { }
            S.VideoTab { }
            S.StreamTab { }
            S.AudioTab { }
            S.ConsolesTab { }
            S.KeysTab { }
            S.ControllersTab { }
            S.RemoteTab { }
            S.ConfigTab { }
            S.AboutTab { }
        }
    }
}
