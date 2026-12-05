pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

ColumnLayout {
    id: root

    property bool captureDialogOpen: comboButtonDialog.opened || comboEmitDialog.opened

    Layout.columnSpan: 3
    Layout.fillWidth: true

    function buttonName(buttonValue, fallback) {
        if (buttonValue === 0)
            return fallback
        const mapping = Chiaki.settings.controllerMapping
        for (let i = 0; i < mapping.length; i++) {
            if (mapping[i].buttonValue === buttonValue)
                return mapping[i].buttonName
        }
        return qsTr("Unknown")
    }

    function refreshComboSettings() {
        comboModel.clear()
        const values = Chiaki.settings.buttonCombos
        for (let i = 0; i < values.length; i++)
            comboModel.append(values[i])
        console.log("ButtonCombos: refreshed combo settings")
    }

    Label {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 20
        text: qsTr("Button Combos:")
        font.bold: true
    }

    Label {
        Layout.alignment: Qt.AlignHCenter
        Layout.maximumWidth: 500
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("Select up to 2 buttons to hold simultaneously, then choose which PS button they trigger.")
    }

    Column {
        Layout.fillWidth: true
        spacing: 10

        ListModel {
            id: comboModel
        }

        Repeater {
            model: comboModel

            delegate: Item {
                id: comboDelegate
                required property int index
                required property int firstButton
                required property int secondButton
                required property int emitButton
                width: parent.width
                height: comboRow.implicitHeight

                RowLayout {
                    id: comboRow
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 10

                    Label {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("Combo %1:").arg(comboDelegate.index + 1)
                    }

                    C.Button {
                        Layout.preferredHeight: 52
                        Layout.preferredWidth: 180
                        text: root.buttonName(comboDelegate.firstButton, qsTr("Empty"))
                        onClicked: {
                            console.log("ButtonCombos: opening button capture", comboDelegate.index, 0)
                            comboButtonDialog.show({ combo: comboDelegate.index, slot: 0 })
                        }
                    }

                    C.Button {
                        Layout.preferredHeight: 52
                        Layout.preferredWidth: 180
                        text: root.buttonName(comboDelegate.secondButton, qsTr("Add 2nd"))
                        onClicked: {
                            console.log("ButtonCombos: opening button capture", comboDelegate.index, 1)
                            comboButtonDialog.show({ combo: comboDelegate.index, slot: 1 })
                        }
                    }

                    Label {
                        Layout.alignment: Qt.AlignRight
                        text: qsTr("emits")
                    }

                    C.Button {
                        Layout.preferredHeight: 52
                        Layout.preferredWidth: 110
                        text: root.buttonName(comboDelegate.emitButton, qsTr("Pick"))
                        onClicked: {
                            console.log("ButtonCombos: opening output button selector", comboDelegate.index)
                            comboEmitDialog.show({ combo: comboDelegate.index })
                        }
                    }

                    C.Button {
                        Layout.preferredHeight: 52
                        Layout.preferredWidth: 140
                        text: qsTr("Reset")
                        onClicked: {
                            console.log("ButtonCombos: resetting combo", comboDelegate.index)
                            Chiaki.settings.resetButtonCombo(comboDelegate.index)
                        }
                    }
                }
            }
        }
    }

    ButtonCaptureDialog {
        id: comboButtonDialog
        property int combo
        property int slot
        comboRecording: true
        captureText: qsTr("Press the controller button to assign to this slot, or click Close to cancel.")

        function show(opts) {
            combo = opts.combo
            slot = opts.slot
            resetFocus = true
            open()
        }

        onCaptured: (value, physicalButton) => {
            console.log("comboButtonDialog: captured button", physicalButton, "-> value", value)
            Chiaki.settings.setButtonComboButton(combo, slot, value)
        }
    }

    ButtonSelectDialog {
        id: comboEmitDialog
        property int combo

        function show(opts) {
            combo = opts.combo
            open()
        }

        onButtonSelected: value => {
            console.log("comboEmitDialog: selected output button", value)
            Chiaki.settings.setButtonComboEmit(combo, value)
        }
    }

    Connections {
        target: Chiaki.settings

        function onButtonCombosChanged() {
            root.refreshComboSettings()
        }
    }

    Component.onCompleted: refreshComboSettings()
}
