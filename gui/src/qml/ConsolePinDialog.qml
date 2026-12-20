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
    subtitle: qsTr("The 4 digits your user on the console signs in with.")
    firstFocus: pin

    Keys.onMenuPressed: save()

    function save() {
        if (!pin.acceptableInput)
            return;
        Chiaki.setConsolePin(consoleId, pin.text.trim());
        root.closePage(page);
    }

    SettingRow {
        anchors.left: parent.left
        anchors.right: parent.right
        title: qsTr("Login PIN (4 digits)")
        C.TextField {
            id: pin
            Layout.fillWidth: true
            validator: RegularExpressionValidator { regularExpression: /[0-9]{4}/ }
            inputMethodHints: Qt.ImhDigitsOnly
            echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
            navigate: page.mover.move
            onAccepted: page.save()
        }
    }

    footer: C.GlassButton {
        prominent: true
        implicitHeight: 48
        iconName: "check"
        text: qsTr("Save")
        enabled: pin.acceptableInput
        onClicked: page.save()
    }
}
