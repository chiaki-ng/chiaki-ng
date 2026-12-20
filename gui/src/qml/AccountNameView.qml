import QtQuick
import QtQuick.Layouts

import org.streetpea.chiaking

import "controls" as C

// Gives an account a name of its own, for one whose online ID isn't known here.
PageScaffold {
    id: page
    required property var account
    title: qsTr("Rename Account")
    subtitle: qsTr("The name is only used here. The online ID takes its place once it is known.")
    firstFocus: nameField

    Keys.onMenuPressed: save()

    function save() {
        Chiaki.nameAccount(account.id, nameField.text);
        root.closePage(page);
    }

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        SettingRow {
            title: qsTr("Name")
            note: qsTr("Leave it empty for none.")
            C.TextField {
                id: nameField
                Layout.fillWidth: true
                text: page.account.name
                echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
                navigate: page.mover.move
            }
        }
    }

    footer: C.GlassButton {
        prominent: true
        implicitHeight: 48
        iconName: "check"
        text: qsTr("Save")
        onClicked: page.save()
    }
}
