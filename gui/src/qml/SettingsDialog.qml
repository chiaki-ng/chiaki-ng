import QtQuick
import QtQuick.Layouts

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

    Keys.onPressed: (event) => bar.handleKey(event)

    Item {
        DialogTabs {
            id: bar
            dialog: dialog
            anchors.leftMargin: dialog.side
            anchors.rightMargin: dialog.side
            names: [qsTr("General"), qsTr("Video"), qsTr("Stream"), qsTr("Audio, Wi-Fi"), qsTr("Consoles"), qsTr("Keys"), qsTr("Controllers"), qsTr("Remote"), qsTr("Files & Logs"), qsTr("About")].map(name => name.replace("&", "&&"))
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
