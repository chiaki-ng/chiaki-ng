import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

Item {
    id: root
    property list<Item> restoreFocusItems
    property bool initialAsk: false
    // When a page or a question last closed: holding Circle repeats it, and must not run on into the next
    property double lastBack: 0
    Material.theme: Material.Dark
    Material.accent: Theme.accent
    Material.background: Theme.base
    Material.primary: "#162334"

    function controllerButton(name) {
        let type = "deck";
        for (let i = 0; i < Chiaki.controllers.length; ++i) {
            if (Chiaki.controllers[i].playStation) {
                type = "ps";
                break;
            }
        }
        return "image://svg/button-%1#%2".arg(type).arg(name);
    }
    function grabInput(item) {
        Chiaki.window.grabInput();
        restoreFocusItems.push(Window.window.activeFocusItem);
        if (item)
            item.forceActiveFocus(Qt.TabFocusReason);
    }

    function releaseInput() {
        Chiaki.window.releaseInput();
        let item = restoreFocusItems.pop();
        if (item && item.visible)
            item.forceActiveFocus(Qt.TabFocusReason);
    }

    function autoRegister(auto, host, ps5) {
        if(auto)
            Chiaki.autoRegister()
        else
            showRegistDialog(host, ps5);
    }

    function closeDialog() {
        stack.pop();
       lastBack = Date.now();
    }

    function showMainView() {
        if (stack.depth > 1)
            stack.pop(stack.get(0));
        else
            stack.replace(stack.get(0), mainViewComponent);
    }

    function showStreamView() {
        stack.replace(stack.get(0), streamViewComponent);
    }

    function showPsnView() {
        stack.replace(stack.get(0), psnViewComponent, {}, StackView.Immediate)
    }

    function showManualHostDialog() {
        stack.push(manualHostDialogComponent);
    }

    // Gives focus back to the page on top, when what had it is gone
    function focusScreen() {
        const page = stack.currentItem;
        if (!page)
            return;
        if (typeof page.restoreFocus === "function")
            page.restoreFocus();
        else
            page.forceActiveFocus(Qt.TabFocusReason);
    }

    function showConfirmDialog(title, text, callback, rejectCallback = null, dismissCallback = null) {
        confirmDialog.yesText = qsTr("Yes");
        confirmDialog.noText = qsTr("No");
        confirmDialog.title = title;
        confirmDialog.text = text;
        confirmDialog.callback = callback;
        confirmDialog.rejectCallback = rejectCallback;
        confirmDialog.dismissCallback = dismissCallback;
        confirmDialog.restoreFocusItem = Window.window.activeFocusItem;
        confirmDialog.open();
    }

    // A link from outside: nothing starts until the user says so
    function askAboutLink(name, mac, route) {
        if (linkDialog.visible)
            return;
        linkDialog.title = qsTr("Start streaming?");
        linkDialog.text = qsTr("A link asks chiaki-ng to stream from %1. Only start it if you opened the link yourself.").arg(name);
        linkDialog.callback = () => Chiaki.streamConsole(mac, route);
        linkDialog.restoreFocusItem = Window.window.activeFocusItem;
        linkDialog.open();
    }

    function showInfoDialog(title, text) {
        infoDialog.title = title;
        infoDialog.text = text;
        infoDialog.restoreFocusItem = Window.window.activeFocusItem;
        infoDialog.open();
    }

    function showRendererFallbackDialog(reason) {
        showInfoDialog(qsTr("Renderer Fallback"),
                       qsTr("Vulkan renderer is unavailable and chiaki-ng switched to OpenGL.\n\nReason: %1").arg(reason));
    }

    function showRemindDialog(title, text, remotePlay, callback) {
        remindDialog.title = title;
        remindDialog.text = text;
        remindDialog.remotePlay = remotePlay;
        remindDialog.callback = callback;
        remindDialog.restoreFocusItem = Window.window.activeFocusItem;
        remindDialog.open();
    }


    // Once the pages have stopped moving: the one that comes forward takes the focus from any dialog
    function askForPsn() {
        if (stack.busy) {
            psnQuestion.waiting = true;
            return;
        }
        if (!Chiaki.settings.remotePlayAsk)
            return;
        if (!Chiaki.settings.psnRefreshToken || !Chiaki.settings.psnAuthToken || !Chiaki.settings.psnAuthTokenExpiry || !Chiaki.settings.psnAccountId)
            showRemindDialog(qsTr("Remote Play via PSN"), qsTr("Would you like to connect to PSN?\nThis enables:\n- Automatic registration\n- Playing outside of your home network without port forwarding?") + "\n\n" + qsTr("(Note: If you select no now and want to do this later, go to Remote in the settings.)"), true, () => showSignIn(false));
        else
            Chiaki.settings.remotePlayAsk = false;
    }

    Connections {
        id: psnQuestion
        property bool waiting: false
        target: stack
        function onBusyChanged() {
            if (waiting && !stack.busy) {
                waiting = false;
                Qt.callLater(root.askForPsn);
            }
        }
    }

    function showRegistDialog(host, ps5) {
        stack.push(registDialogComponent, {host: host, ps5: ps5});
    }

    function showSettingsDialog() {
        stack.push(settingsDialogComponent);
    }

    function showDisplaySettingsDialog() {
        stack.push(displaySettingsDialogComponent);
    }

    function showPlaceboSettingsDialog() {
        stack.push(placeboSettingsDialogComponent);
    }

    function showPlaceboColorMappingDialog() {
        stack.push(placeboColorMappingDialogComponent);
    }

    function showLogView() {
        stack.push(logViewComponent);
    }

    function showProfileDialog() {
        stack.push(profileDialogComponent)
    }

    function showConsolePinDialog(consoleId) {
        stack.push(consolePinDialogComponent, {consoleId: consoleId});
    }

    function showSteamShortcutDialog(fromReminder) {
        stack.push(steamShortcutDialogComponent, {fromReminder: fromReminder});
    }

    function showPSNTokenDialog(psnurl, expired) {
        stack.push(psnTokenDialogComponent, {psnurl: psnurl, expired: expired});
    }

    // Edits a registered console from the library
    function showConsoleEditor(host) {
        stack.push(consoleEditorComponent, {host: host});
    }

    // Invitations from friends
    function showNotifications() {
        stack.push(notificationsComponent);
    }

    // The account's trophies
    function showTrophies() {
        stack.push(trophiesComponent);
    }

    // The signed-in PlayStation account
    function showAccount() {
        stack.push(accountComponent);
    }

    // Chooses how to add a console
    function showAddConsole() {
        stack.push(addConsoleComponent);
    }

    // Registers consoles on the PSN account, without a PIN
    function showAccountConsoles() {
        stack.push(accountConsolesComponent);
    }

    // Signing in starts with a QR code; the web browser is offered from there
    function showSignIn(expired) {
        stack.push(signInComponent, {expired: !!expired});
    }

    function showControllerSettingsDialog(vidpid, model) {
        stack.push(controllerSettingsDialogComponent, {vidpid: vidpid, model: model});
    }

    function showControllerMappingDialog() {
        stack.push(controllerMappingDialogComponent)
    }

    Component.onCompleted: {
        if (Chiaki.session)
            stack.replace(stack.get(0), streamViewComponent, {}, StackView.Immediate);
        else if (Chiaki.autoConnect)
            stack.replace(stack.get(0), autoConnectViewComponent, {}, StackView.Immediate);
    }

    Pane {
        anchors.fill: parent
        visible: !Chiaki.window.hasVideo && !Chiaki.window.keepVideo
    }

    StackView {
        id: stack
        anchors.fill: parent
        hoverEnabled: false
        initialItem: mainViewComponent
        font.pixelSize: 20

        replaceEnter: Transition {
            PropertyAnimation {
                property: "opacity"
                from: 0.01
                to: 1.0
                duration: 200
            }
        }

        replaceExit: Transition {
            PropertyAnimation {
                property: "opacity"
                from: 1.0
                to: 0.0
                duration: 200
            }
        }
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        // A stream has its menu at the bottom and says where there is room
        y: stack.currentItem && stack.currentItem.messageTop !== undefined ? stack.currentItem.messageTop : parent.height - height - 30
        z: 1
        color: Theme.sheet
        border.width: 1
        border.color: Theme.danger
        width: errorLayout.width + 48
        height: errorLayout.height + 32
        radius: Theme.radiusMedium
        visible: opacity > 0
        opacity: errorHideTimer.running ? 1 : 0

        Behavior on opacity { NumberAnimation { duration: 500 } }

        ColumnLayout {
            id: errorLayout
            readonly property int widest: Math.min(root.width - 120, 640)
            anchors.centerIn: parent
            spacing: 6

            Label {
                id: errorTitleLabel
                objectName: "ErrorTitle"
                Layout.alignment: Qt.AlignCenter
                Layout.maximumWidth: errorLayout.widest
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                font.weight: Font.DemiBold
                font.pixelSize: 20
                color: Theme.danger
            }

            Label {
                id: errorTextLabel
                Layout.alignment: Qt.AlignCenter
                Layout.maximumWidth: errorLayout.widest
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                maximumLineCount: 8
                elide: Text.ElideRight
                font.pixelSize: Theme.fontBody
                color: Theme.text
            }
        }

        Timer {
            id: errorHideTimer
            // Time to notice it, and to read it
            interval: 4000 + 60 * (errorTitleLabel.text.length + errorTextLabel.text.length)
        }
    }

    C.MessageDialog {
        id: infoDialog
        firstButton: infoButton

        C.GlassButton {
            id: infoButton
            prominent: true
            text: qsTr("OK")
            onClicked: infoDialog.close()
        }
    }

    ConfirmDialog {
        id: confirmDialog
    }

    // Asks about a link on its own, so one that arrives can't change a question that is already open
    ConfirmDialog {
        id: linkDialog
        yesText: qsTr("Start")
        noText: qsTr("Cancel")
    }

    RemindDialog {
        id: remindDialog
    }

    Connections {
        target: Chiaki

        function onSessionChanged() {
            // A stream that starts again keeps its screen
            if (Chiaki.session && !(stack.currentItem && stack.currentItem.keepsForNextSession && stack.currentItem.keepsForNextSession()))
                root.showStreamView();
        }

        function onShowPsnView() {
            root.showPsnView();
        }

        function onPsnCredsExpired() {
            Chiaki.signOut();
            root.showSignIn(true);
        }

        function onError(title, text) {
            errorTitleLabel.text = title;
            errorTextLabel.text = text;
            errorHideTimer.restart();
        }

        function onRegistDialogRequested(host, ps5, duid) {
            if(!duid)
                showRegistDialog(host, ps5);
            else
            {
                if(ps5)
                    root.showConfirmDialog(qsTr("Registration Type"), qsTr("Would you like to use automatic registration?"), () => root.autoRegister(true, host, ps5), () => root.autoRegister(false, host, ps5))
                else
                    root.showConfirmDialog(qsTr("Registration Type"), qsTr("Would you like to use automatic registration (must be main PS4 console registered to your PSN)?"), () => root.autoRegister(true, host, ps5), () => root.autoRegister(false, host, ps5))
            }
        }

        function onStreamLinkRequested(name, mac, route) {
            root.askAboutLink(name, mac, route);
        }

        function onWakeupStartInitiated() {
            stack.replace(stack.get(0), autoConnectViewComponent, {}, StackView.Immediate);
        }
    }

    Component {
        id: mainViewComponent
        MainView { }
    }

    Component {
        id: streamViewComponent
        StreamView { }
    }

    Component {
        id: autoConnectViewComponent
        AutoConnectView { }
    }

    Component {
        id: psnViewComponent
        PsnView {}
    }

    Component {
        id: manualHostDialogComponent
        ManualHostDialog { }
    }

    Component {
        id: settingsDialogComponent
        SettingsDialog { }
    }

    Component {
        id: displaySettingsDialogComponent
        DisplaySettingsDialog { }
    }

    Component {
        id: placeboSettingsDialogComponent
        PlaceboSettingsDialog { }
    }

    Component {
        id: placeboColorMappingDialogComponent
        PlaceboColorMappingDialog { }
    }

    Component {
        id: profileDialogComponent
        ProfileDialog { }
    }

    Component {
        id: logViewComponent
        LogView { }
    }

    Component {
        id: controllerSettingsDialogComponent
        ControllerSettingsDialog { }
    }

    Component {
        id: consolePinDialogComponent
        ConsolePinDialog { }
    }

    Component {
        id: steamShortcutDialogComponent
        SteamShortcutDialog { }
    }

    Component {
        id: psnTokenDialogComponent
        PSNTokenDialog { }
    }

    Component {
        id: signInComponent
        SignInView { }
    }

    Component {
        id: accountConsolesComponent
        AccountConsolesView { }
    }

    Component {
        id: addConsoleComponent
        AddConsoleView { }
    }

    Component {
        id: consoleEditorComponent
        ConsoleEditorView { }
    }

    Component {
        id: accountComponent
        AccountView { }
    }

    Component {
        id: trophiesComponent
        TrophiesView { }
    }

    Component {
        id: notificationsComponent
        NotificationsView { }
    }

    Component {
        id: registDialogComponent
        RegistDialog { }
    }

    Component {
        id: controllerMappingDialogComponent
        ControllerMappingDialog { }
    }
}
