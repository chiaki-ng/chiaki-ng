pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

Dialog {
    id: root

    signal buttonSelected(int button)

    parent: Overlay.overlay
    modal: true
    title: qsTr("Select output button")
    standardButtons: Dialog.Cancel
    width: 460
    x: Math.round((Chiaki.window.width - width) / 2)
    y: Math.round((Chiaki.window.height - height) / 2)
    Material.roundedScale: Material.MediumScale

    ColumnLayout {
        spacing: 16

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Choose the PlayStation button this combo should emit.")
        }

        GridLayout {
            Layout.alignment: Qt.AlignHCenter
            columns: 2
            rowSpacing: 8
            columnSpacing: 8

            Repeater {
                model: Chiaki.settings.controllerMapping.filter(
                    button => button.buttonValue > 0 && button.buttonValue <= (1 << 15))

                delegate: C.Button {
                    required property var modelData
                    Layout.preferredWidth: 180
                    Layout.preferredHeight: 48
                    text: modelData.buttonName
                    onClicked: {
                        root.buttonSelected(modelData.buttonValue)
                        root.close()
                    }
                }
            }
        }
    }
}
