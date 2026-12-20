import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Registers a console with the PIN it shows.
PageScaffold {
    id: page
    property bool ps5: true
    property alias host: hostField.text
    title: qsTr("Register Console")
    subtitle: qsTr("On the console, open Settings > System > Remote Play > Link Device to see its PIN.")
    contentWidth: 980
    firstFocus: hostField.text.length > 0 ? pin : hostField

    readonly property var targets: [1000100, 1000, 900, 800]
    readonly property int target: targets[consoleChoice.currentIndex]
    // Consoles before 7.0 go by the name of the account, later ones by its number
    readonly property bool byName: target === 800
    readonly property string account: (byName ? onlineId : accountId).text.trim()
    readonly property bool canRegister: hostField.text.trim().length > 0 && pin.acceptableInput && cpin.acceptableInput && account.length > 0

    Component.onCompleted: if (!ps5) consoleChoice.currentIndex = 1
    StackView.onActivated: {
        if (accountId.text.length === 0)
            accountId.text = Chiaki.settings.psnAccountId;
        if (onlineId.text.length === 0)
            onlineId.text = Chiaki.settings.psnOnlineId;
    }
    Keys.onMenuPressed: register()

    function register() {
        if (!canRegister || progress.visible)
            return;
        progress.log = [];
        progress.done = false;
        progress.succeeded = false;
        progress.cancelling = false;
        const address = hostField.text.trim();
        const started = Chiaki.registerHost(address, account, pin.text.trim(), cpin.text.trim(), address === "255.255.255.255", target, (msg, ok, done) => {
            if (!done) {
                progress.log = progress.log.concat([msg]);
                return;
            }
            if (msg)
                progress.log = progress.log.concat([msg]);
            progress.succeeded = ok;
            progress.done = true;
            // Back to what was entered, as asked
            if (progress.cancelling && !ok)
                progress.close();
        });
        if (started) {
            progress.restoreFocusItem = registerButton;
            progress.open();
        }
    }

    component Field: C.TextField {
        Layout.fillWidth: true
        echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
        navigate: page.mover.move
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: rows.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar {}

        ColumnLayout {
            id: rows
            width: scroller.width
            spacing: 14

            SettingRow {
                title: qsTr("Console")
                note: qsTr("A PS4 shows its system software under Settings > System > System Information.")
                C.SegmentedControl {
                    id: consoleChoice
                    leavesAtEnds: true
                    model: [qsTr("PS5"), qsTr("PS4, 8.0 or later"), qsTr("PS4, 7.0 to 7.5"), qsTr("PS4, before 7.0")]
                }
            }

            RowLayout {
                spacing: 14
                SettingRow {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    title: qsTr("Address")
                    note: hostField.text.trim() === "255.255.255.255" ? qsTr("This address looks for the console on your network.")
                                                                      : qsTr("The console shows it under Settings > Network > View Connection Status.")
                    Field { id: hostField }
                }

                SettingRow {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    title: qsTr("Remote Play PIN (8 digits)")
                    note: qsTr("The one the console shows under Link Device.")
                    Field {
                        id: pin
                        validator: RegularExpressionValidator { regularExpression: /[0-9]{8}/ }
                        inputMethodHints: Qt.ImhDigitsOnly
                    }
                }
            }

            RowLayout {
                spacing: 14
                SettingRow {
                    Layout.preferredWidth: 3
                    Layout.fillHeight: true
                    title: page.byName ? qsTr("PSN online ID") : qsTr("PSN account ID")
                    note: page.byName ? qsTr("The name of your account, with capital letters as you chose them.")
                                      : qsTr("Filled in when you sign in to PlayStation. It isn't your online ID.")
                    Field {
                        id: onlineId
                        visible: page.byName
                    }
                    Field {
                        id: accountId
                        visible: !page.byName
                    }
                    C.GlassButton {
                        visible: !Chiaki.settings.psnAccountId
                        iconName: "person"
                        text: qsTr("Sign in")
                        onClicked: root.showSignIn(false)
                    }
                    C.GlassButton {
                        visible: !page.byName && !Chiaki.settings.psnAccountId
                        iconName: "search"
                        text: qsTr("Look up")
                        onClicked: page.StackView.view.push(lookupComponent, {login: false, callback: (id) => accountId.text = id})
                    }
                }

                SettingRow {
                    Layout.preferredWidth: 2
                    Layout.fillHeight: true
                    title: qsTr("Login PIN (optional)")
                    note: qsTr("The four digits your user on the console is locked with, if it is. They are then sent for you.")
                    Field {
                        id: cpin
                        validator: RegularExpressionValidator { regularExpression: /^$|[0-9]{4}/ }
                        inputMethodHints: Qt.ImhDigitsOnly
                    }
                }
            }

            C.GlassButton {
                id: registerButton
                Layout.alignment: Qt.AlignRight
                Layout.topMargin: 4
                Layout.bottomMargin: 8
                Layout.rightMargin: 4
                implicitHeight: 48
                prominent: true
                iconName: "check"
                text: qsTr("Register")
                enabled: page.canRegister
                onClicked: page.register()
            }
        }
    }

    // Running, cancelling, and then what came of it
    C.MessageDialog {
        id: progress
        property var log: []
        property bool done: false
        property bool succeeded: false
        property bool cancelling: false
        function cancel() {
            if (done || cancelling)
                return;
            cancelling = true;
            Chiaki.stopRegistration();
        }
        // While it runs, Circle asks it to end, and what came of it still shows
        closePolicy: done ? Popup.CloseOnEscape : Popup.NoAutoClose
        title: cancelling && !done ? qsTr("Cancelling") : !done ? qsTr("Registering") : succeeded ? qsTr("Console registered") : qsTr("The console wasn't registered")
        // Only the latest steps fit
        text: log.length > 0 ? log.slice(-8).join("\n") : qsTr("This can take a moment.")
        firstButton: closeButton
        // A failure goes back to what was entered, to correct it
        onClosed: if (succeeded) root.closeDialog()
        C.GlassButton {
            id: closeButton
            prominent: progress.done
            text: !progress.done ? qsTr("Cancel") : progress.succeeded ? qsTr("Done") : qsTr("Back")
            onClicked: progress.done ? progress.close() : progress.cancel()
            Keys.onEscapePressed: (event) => {
                event.accepted = !progress.done;
                progress.cancel();
            }
        }
    }

    Component {
        id: lookupComponent
        PSNLoginDialog { }
    }
}
