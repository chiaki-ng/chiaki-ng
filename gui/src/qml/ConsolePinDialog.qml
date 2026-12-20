import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Saves the login PIN of a registered console, which is then sent when the console asks for it.
PageScaffold {
    id: page
    // The console's id in Chiaki.hosts
    property string consoleId
    title: qsTr("Login PIN")
    subtitle: qsTr("The four digits the console asks for when you sign in to your user on it.")
    contentWidth: 720
    firstFocus: pin

    Keys.onMenuPressed: save()

    function save() {
        if (!pin.acceptableInput)
            return;
        Chiaki.setConsolePin(consoleId, pin.text.trim());
        root.closeDialog();
    }

    SettingRow {
        anchors.left: parent.left
        anchors.right: parent.right
        title: qsTr("Remote Play PIN (4 digits)")
        C.TextField {
            id: pin
            Layout.fillWidth: true
            validator: RegularExpressionValidator { regularExpression: /[0-9]{4}/ }
            inputMethodHints: Qt.ImhDigitsOnly
            echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
            navigate: page.mover.move
            onAccepted: page.save()
        }
        C.GlassButton {
            prominent: true
            iconName: "check"
            text: qsTr("Save")
            enabled: pin.acceptableInput
            onClicked: page.save()
        }
    }
}
