import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Adds an account by its ID alone, which is enough to play at home on a console registered with a PIN.
PageScaffold {
    id: page
    // Called once it is added
    property var added: null
    // The base64 form, or the account's number
    readonly property bool canAdd: /^[A-Za-z0-9+\/]{11}=?$/.test(idField.text.trim()) || /^[0-9]{12,20}$/.test(idField.text.trim())
    title: qsTr("Add an Account by Its ID")
    subtitle: qsTr("It plays at home on consoles you register for it with a PIN. Playing away from home, games and trophies need a sign-in.")
    firstFocus: idField

    Keys.onMenuPressed: add()

    function add() {
        if (!canAdd || !Chiaki.addAccountById(idField.text.trim(), nameField.text.trim()))
            return;
        if (added)
            added();
        root.closePage(page);
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: rows.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: C.ScrollBar {}

        ColumnLayout {
            id: rows
            width: scroller.width
            spacing: 14

            SettingRow {
                title: qsTr("Account ID")
                note: qsTr("12 letters and digits that end in =, or the account's number. It isn't the name others see.")
                C.TextField {
                    id: idField
                    Layout.fillWidth: true
                    echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
                    navigate: page.mover.move
                }
                C.GlassButton {
                    text: qsTr("Look Up")
                    onClicked: page.StackView.view.push(lookupComponent, {callback: (id) => idField.text = id})
                }
            }
            SettingRow {
                title: qsTr("Name")
                note: qsTr("To tell it from your other accounts here.")
                C.TextField {
                    id: nameField
                    Layout.fillWidth: true
                    echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
                    navigate: page.mover.move
                }
            }
        }
    }

    Component {
        id: lookupComponent
        PSNLoginDialog { }
    }

    footer: C.GlassButton {
        prominent: true
        implicitHeight: 48
        iconName: "plus"
        text: qsTr("Add Account")
        enabled: page.canAdd
        onClicked: page.add()
    }
}
