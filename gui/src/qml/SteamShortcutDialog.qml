import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C
import "settings" as S

DialogView {
    id: dialog
    property bool fromReminder
    title: qsTr("Add to Steam")
    buttonText: qsTr("Add")
    buttonEnabled: name.text.trim() && !progress.visible
    function close() {
        root.closePage(dialog);
        if (dialog.fromReminder)
            root.askForPsn();
    }
    onAccepted: {
        if (progress.visible)
            return;
        progress.log = [];
        progress.done = false;
        progress.succeeded = false;
        progress.restoreFocusItem = Window.window.activeFocusItem;
        progress.open();
        root.addToSteam(name.text.trim(), options.text.trim(), folder.path, function(msg, ok, done) {
            // Every step before the last one says ok too
            if (ok && done) {
                progress.succeeded = true;
                Chiaki.settings.addSteamShortcutAsk = false;
            }
            if (msg)
                progress.log = progress.log.concat([msg]);
            progress.done = progress.done || done;
            return progress.visible;
        });
    }

    Item {
        S.SettingsTab {
            anchors.fill: parent

            S.SettingsSection {
                detail: qsTr("Adds chiaki-ng to your Steam library, to start it from there and use Steam's controller settings")

                S.SettingText {
                    id: name
                    title: qsTr("Name in Steam")
                    text: Chiaki.settings.currentProfile ? "chiaki-ng " + Chiaki.settings.currentProfile : "chiaki-ng"
                }
                S.SettingText {
                    id: options
                    title: qsTr("Launch options")
                    detail: qsTr("Optional")
                    text: Chiaki.settings.currentProfile ? "--profile=" + Chiaki.settings.currentProfile : ""
                }
                S.SettingButton {
                    id: folder
                    property string path: ""
                    title: qsTr("Steam folder")
                    detail: path || qsTr("Found by itself. Choose it if Steam is somewhere unusual")
                    text: qsTr("Choose Folder")
                    onClicked: path = Chiaki.settings.chooseSteamBasePath()
                }
            }
        }

        C.MessageDialog {
            id: progress
            property var log: []
            property bool done: false
            property bool succeeded: false
            title: !done ? qsTr("Adding to Steam") : succeeded ? qsTr("Added to Steam") : qsTr("It wasn't added to Steam")
            text: done && succeeded ? qsTr("Restart Steam to see %1 in your library.").arg(name.text.trim())
                : log.slice(-4).join("\n") || qsTr("This can take a moment.")
            firstButton: progressButton
            closePolicy: done ? Popup.CloseOnEscape : Popup.NoAutoClose
            // A failure goes back to what was entered
            onClosed: if (succeeded) dialog.close()
            C.GlassButton {
                id: progressButton
                prominent: progress.done
                implicitHeight: 48
                implicitWidth: 120
                text: progress.done ? qsTr("OK") : qsTr("Hide")
                onClicked: progress.close()
            }
        }
    }
}
