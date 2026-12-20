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
    // Dialogs that are open, and whether a new sign-in waits for them
    property int openQuestions: 0
    property bool signInWaits: false
    // What the message at the bottom of the window takes away from the pages
    readonly property int messageHeight: errorPopup.visible && !errorPopup.overStream ? errorPopup.height + 16 : 0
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

    // Leaves one page. Another may have come over it since, which stays
    function closePage(page) {
        if (stack.currentItem === page)
            closeDialog();
    }

    // What streamer mode lets others see: which kind of console it is, and no names in paths
    function shownName(name, ps5) {
        return name && !Chiaki.settings.streamerMode ? name : ps5 ? qsTr("PlayStation 5") : qsTr("PlayStation 4");
    }
    // index tells apart those without a name, or whose name streamer mode hides
    function accountName(account, index) {
        return account && account.name && !Chiaki.settings.streamerMode ? account.name : qsTr("Account %1").arg(index + 1);
    }
    function nameInUse() {
        const account = Chiaki.accounts.find(one => one.inUse);
        return Chiaki.settings.streamerMode ? "" : account ? account.name : Chiaki.settings.psnOnlineId;
    }

    // The accounts before a sign-in, for signedInText
    function accountsNow() {
        const now = Chiaki.accounts.find(one => one.inUse);
        return {ids: Array.from(Chiaki.accounts, one => one.id), inUse: now ? now.id : ""};
    }
    // What a sign-in did when that isn't what was asked for, and otherwise nothing
    function signedInText(before, adding, id) {
        const accounts = Chiaki.accounts;
        const name = one => accountName(accounts[one], one);
        const now = accounts.findIndex(one => one.id === id);
        if (now < 0)
            return "";
        const known = before.ids.includes(id);
        if (adding)
            return known ? qsTr("%1 was here already. It is signed in again, and no account was added.").arg(name(now)) : "";
        if (!before.inUse || before.inUse === id)
            return "";
        const first = accounts.findIndex(one => one.id === before.inUse);
        const text = known ? qsTr("You signed in as %1, another account that was here already.").arg(name(now)) : qsTr("You signed in as another account, so %1 was added.").arg(name(now));
        return first >= 0 && accounts[first].state !== "signedIn" ? text + " " + qsTr("%1 still has to sign in.").arg(name(first)) : text;
    }
    function forgetText() {
        return Chiaki.accounts.length > 1 ? qsTr("You'll need to register it again to play on it, for each of your accounts.") : qsTr("You'll need to register it again to play on it.");
    }
    function shownPath(path) {
        return Chiaki.settings.streamerMode ? path.replace(/^([A-Za-z]:)?[\/\\](Users|home)[\/\\][^\/\\]+/, "~") : path;
    }

    // Back to the library, on the console that was just added there
    function showNewConsole(isNew) {
        const library = stack.get(0);
        showMainView();
        if (library && library.lookFor)
            library.lookFor(isNew);
    }

    function showMainView() {
        if (stack.depth > 1)
            stack.pop(stack.get(0));
        else
            stack.replace(stack.get(0), mainViewComponent);
    }

    // A stream that starts closes every page. A sign-in that was needed is asked for again after it.
    function keepSignIn() {
        if (stack.find(page => page.signsIn === true && page.expired))
            signInWaits = true;
    }

    function showStreamView() {
        keepSignIn();
        stack.replace(stack.get(0), streamViewComponent);
    }

    function showPsnView() {
        keepSignIn();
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

    // Its buttons say what they do: { yes: "Delete", no: "Keep", destructive: true }, with a third between them
    // as { other: "Register", otherCallback: … }. One asked while another
    // is open comes after it.
    function showConfirmDialog(title, text, callback, rejectCallback = null, dismissCallback = null, buttons = {}) {
        confirmDialog.ask(() => {
            confirmDialog.yesText = buttons.yes || qsTr("Yes");
            confirmDialog.noText = buttons.no || qsTr("No");
            confirmDialog.destructive = !!buttons.destructive;
            confirmDialog.otherText = buttons.other || "";
            confirmDialog.otherCallback = buttons.otherCallback || null;
            confirmDialog.title = title;
            confirmDialog.text = text;
            confirmDialog.callback = callback;
            confirmDialog.rejectCallback = rejectCallback;
            confirmDialog.dismissCallback = dismissCallback;
        });
    }

    // A link from outside: nothing starts until the user says so
    function askAboutLink(name, mac, route) {
        if (linkDialog.visible)
            return;
        linkDialog.title = qsTr("Start streaming?");
        const host = Chiaki.hosts.find(other => other.mac === mac);
        linkDialog.text = qsTr("A link asks chiaki-ng to stream from %1. Only start it if you opened the link yourself.").arg(shownName(name, !host || host.ps5));
        linkDialog.callback = () => Chiaki.streamConsole(mac, route);
        linkDialog.restoreFocusItem = Window.window.activeFocusItem;
        linkDialog.open();
    }

    function showInfoDialog(title, text) {
        infoDialog.ask(() => {
            infoDialog.title = title;
            infoDialog.text = text;
        });
    }

    function showRendererFallbackDialog(reason) {
        showInfoDialog(qsTr("Renderer Fallback"),
                       qsTr("Vulkan renderer is unavailable and chiaki-ng switched to OpenGL.\n\nReason: %1").arg(reason));
    }

    function showRemindDialog(title, text, remotePlay, callback) {
        remindDialog.ask(() => {
            remindDialog.title = title;
            remindDialog.text = text;
            remindDialog.remotePlay = remotePlay;
            remindDialog.callback = callback;
        });
    }

    // Asks a new user to sign in
    function remindToSignIn() {
        showRemindDialog(qsTr("Sign In to PlayStation?"), qsTr("It lets you play away from home and register consoles without a PIN. You can also do it later in the settings."), true, () => showSignIn(false));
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
            remindToSignIn();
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

    // Says each step to report, which answers whether it still shows them; if not, the result is shown here
    function addToSteam(name, options, folder, report) {
        Chiaki.createSteamShortcut(name, options, (message, ok, done) => {
            let seen = false;
            try {
                seen = report(message, ok, done);
            } catch (error) {
                // The page was left
            }
            // "[I]" is only a step, though some say done
            if (done && !seen && (ok || !message.startsWith("[I]")))
                showInfoDialog(ok ? qsTr("Added to Steam") : qsTr("It wasn't added to Steam"),
                               ok ? qsTr("Restart Steam to see %1 in your library.").arg(name) : message.replace(/^\[\w\] /, ""));
        }, folder);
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

    // signedIn is called once a sign-in in the browser has worked
    function showPSNTokenDialog(expired, signedIn, adding = false) {
        stack.push(psnTokenDialogComponent, {expired: !!expired, signedIn: signedIn || null, adding: adding});
    }

    // Edits a registered console from the library
    function showConsoleEditor(host) {
        stack.push(consoleEditorComponent, {host: host});
    }

    // Invitations from friends
    function showNotifications() {
        stack.push(notificationsComponent);
    }

    // Friends to invite to the party of the voice chat
    function showPartyInvites() {
        stack.push(partyInviteComponent);
    }

    // The account's conversations
    function showMessages() {
        stack.push(messagesComponent);
    }

    function showAlertSettings() {
        stack.push(alertSettingsComponent);
    }

    // With title empty for one that has no name
    function showConversation(group, thread, title) {
        stack.push(conversationComponent, {group: group, thread: thread, name: title});
    }

    // The account's trophies
    function showTrophies() {
        stack.push(trophiesComponent);
    }

    // The signed-in PlayStation account
    function showAccount() {
        stack.push(accountComponent);
    }

    // Signs in another account beside those that are there
    function showAddAccount() {
        stack.push(signInComponent, {adding: true});
    }

    function showAccountId(added) {
        stack.push(accountIdComponent, {added: added});
    }

    function showAccountName(account) {
        stack.push(accountNameComponent, {account: account});
    }

    // Chooses how to add a console
    function showAddConsole() {
        stack.push(addConsoleComponent);
    }

    // Registers consoles on the PSN account, without a PIN
    function showAccountConsoles() {
        stack.push(accountConsolesComponent);
    }

    // The same, after signing in where that is still needed
    function registerThroughAccount() {
        if (Chiaki.settings.psnRefreshToken && Chiaki.settings.psnAccountId)
            showAccountConsoles();
        else
            showSignIn(false, showAccountConsoles);
    }

    // Signing in starts with a QR code; the web browser is offered from there. then is called once it worked.
    function showSignIn(expired, then = null) {
        const properties = {expired: !!expired, then: then};
        // The account's page has nothing to show without it
        if (expired && stack.currentItem && stack.currentItem.needsSignIn === true)
            stack.replace(stack.currentItem, signInComponent, properties);
        else
            stack.push(signInComponent, properties);
    }

    // Comes up by itself, so not behind a question, whose answer may close the page it came from, and not
    // over a stream or what is said about its end
    readonly property bool signInBlocked: openQuestions > 0 || !!Chiaki.session
        || (!!stack.currentItem && (stack.currentItem.keepsForNextSession !== undefined || stack.currentItem.waitsForConsole === true))
    function signInAgain() {
        const page = stack.find(page => page.signsIn === true);
        if (page && !page.adding)
            return;
        // One that adds another account goes on first
        if (page || signInBlocked)
            signInWaits = true;
        else
            showSignIn(true);
    }
    onSignInBlockedChanged: Qt.callLater(signInNow)
    // Also once the library has taken the stream's place, which would close a page opened before that
    Connections {
        target: stack
        function onBusyChanged() { Qt.callLater(root.signInNow); }
    }
    function signInNow() {
        if (!signInWaits || signInBlocked || stack.busy)
            return;
        signInWaits = false;
        // Somebody can have signed in or changed accounts since
        const account = Chiaki.accounts.find(one => one.inUse);
        if (account ? account.state === "expired" : !Chiaki.settings.psnRefreshToken)
            signInAgain();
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

    // Over every page and the stream, under whatever a stream says itself
    AlertToast {
        z: 10
        anchors.right: parent.right
        anchors.rightMargin: 24
        y: stack.currentItem?.alertTop ? stack.currentItem.alertTop(height) : 24
        // The page that lists them says it already
        listed: stack.currentItem?.listsAlerts ?? false
    }

    // Over every page and question, and never in the way of one: pages end above it
    Popup {
        id: errorPopup
        readonly property bool overStream: !!stack.currentItem && stack.currentItem.messageTop !== undefined
        // The library's rail stays free
        readonly property int kept: stack.currentItem && stack.currentItem.messageMargin ? stack.currentItem.messageMargin : 0
        parent: Overlay.overlay
        modal: false
        focus: false
        closePolicy: Popup.NoAutoClose
        z: 10
        x: Math.round((root.width - kept - width) / 2)
        // A stream has its menu at the bottom and says where there is room
        y: overStream ? stack.currentItem.messageTop : root.height - height - 16
        padding: 16
        leftPadding: 24
        rightPadding: 24
        visible: errorHideTimer.running
        background: Rectangle {
            color: Theme.sheet
            border.width: 1
            border.color: Theme.danger
            radius: Theme.radiusMedium
        }
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.motionFast } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.motion } }

        contentItem: ColumnLayout {
            id: errorLayout
            readonly property int widest: Math.min(root.width - 120 - errorPopup.kept, 640)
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
    }
    Timer {
        id: errorHideTimer
        // Time to notice it, and to read it
        interval: 4000 + 60 * (errorTitleLabel.text.length + errorTextLabel.text.length)
    }

    C.MessageDialog {
        id: infoDialog
        firstButton: infoButton

        C.GlassButton {
            id: infoButton
            prominent: true
            implicitHeight: 48
            implicitWidth: 120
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
            root.signInAgain();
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
                root.showConfirmDialog(qsTr("Register Without a PIN?"), ps5 ? qsTr("Your PlayStation account can register this console for you.")
                                                                          : qsTr("Your PlayStation account can register this console for you, if it is your primary PS4."),
                                       () => root.autoRegister(true, host, ps5), () => root.autoRegister(false, host, ps5), null, {yes: qsTr("Register"), no: qsTr("Use a PIN")});
            }
        }

        // Playing on a console that only another account is paired with
        function onOtherAccountRequested(accountId, accountName, mac, name, host, ps5, duid) {
            const accounts = Chiaki.accounts;
            const which = accounts.findIndex(one => one.id === accountId);
            const other = root.accountName({name: accountName}, which);
            const expired = which >= 0 && accounts[which].state === "expired" ? " " + qsTr("The PlayStation sign-in of %1 has expired, so you are asked to sign in again.").arg(other) : "";
            const at = accounts.findIndex(one => one.inUse);
            const now = at < 0 ? qsTr("the account in use") : root.accountName(accounts[at], at);
            root.showConfirmDialog(qsTr("Play as %1?").arg(other),
                                   qsTr("%1 is registered for %2, but not for %3. Change to %2, or register it for %3 too.").arg(root.shownName(name, ps5)).arg(other).arg(now) + expired,
                                   () => Chiaki.playWithAccount(accountId, mac), null, null,
                                   {yes: qsTr("Play as %1").arg(other), no: qsTr("Cancel"), other: qsTr("Register"), otherCallback: () => onRegistDialogRequested(host, ps5, duid)});
        }

        function onStreamLinkRequested(name, mac, route) {
            root.askAboutLink(name, mac, route);
        }

        function onWakeupStartInitiated() {
            root.keepSignIn();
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
        id: accountIdComponent
        AccountIdView { }
    }

    Component {
        id: accountNameComponent
        AccountNameView { }
    }

    Component {
        id: trophiesComponent
        TrophiesView { }
    }

    Component {
        id: messagesComponent
        MessagesView { }
    }

    Component {
        id: alertSettingsComponent
        AlertSettingsView { }
    }

    Component {
        id: conversationComponent
        ConversationView { }
    }

    Component {
        id: notificationsComponent
        NotificationsView { }
    }

    Component {
        id: partyInviteComponent
        PartyInviteView { }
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
