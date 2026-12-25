import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Window

import org.streetpea.chiaking

import "controls" as C

Item {
    id: view

    readonly property var hostWindow: view.Window.window
    property bool sessionError: false
    // Main.qml leaves this view up when a session follows the last one here
    function keepsForNextSession() { return sessionError || Chiaki.restartingSession; }
    property bool sessionLoading: true
    readonly property bool useSeparateMenuWindow: Chiaki.window.runtimeRendererBackend === 1
    readonly property int streamMenuHeight: Math.min(560, view.height)
    property bool menuOpen: false
    property real lastMenuToggle: 0
    // Closed with everything else, as when the stream ends, nobody has had the time to read what it showed
    property bool everythingCloses: false
    onMenuOpenChanged: if (!menuOpen && !everythingCloses) (useSeparateMenuWindow ? menuWindow.menuItem : inlineMenuContent.item)?.closed()
    readonly property bool streamStatsVisible: Chiaki.settings.showStreamStats && Chiaki.session && !layers.top && !menuSlides && !(Chiaki.settings.audioVideoDisabled & 0x02)
    readonly property bool menuSlides: menuWindow.visible || menuView.visible
    // Where a friend's alert of this height goes
    function alertTop(height) { return players.roomFor(Math.max(24, messageTop, clearTop(width - 24 - Math.min(360, width - 48))), height); }
    // How far down something at the right that begins here has to be, to cover none of the messages in the middle
    function clearTop(left) {
        const error = root.errorPlace;
        const widest = Array.from(notices.children).reduce((most, notice) => notice.visible ? Math.max(most, notice.width) : most, 0);
        return Math.max(widest > 0 && (width + widest) / 2 + 10 > left ? messageTop : 0,
            error.height > 0 && error.x + error.width + 10 > left ? error.y + error.height + 10 : 0);
    }
    // Where messages of the app go during a stream, clear of the menu
    readonly property real messageTop: notices.y + notices.height + (notices.height > 0 ? 10 : 0)
    property int separateMenuX: 0
    property int separateMenuY: 0
    property int separateMenuWidth: 0
    readonly property StreamLayers layers: StreamLayers {
        objectName: "streamLayers"
        view: view
    }

    StreamLayer {
        name: "loading"
        layers: view.layers
        open: sessionLoading && !sessionError
        rank: 0
        scope: loadingView
        focusInitial: () => loadingView.focusAction()
    }

    StreamLayer {
        name: "blocked"
        layers: view.layers
        open: cantDisplay.shown
        rank: 1
        scope: cantDisplay
        focusInitial: () => cantDisplay.focusInitialItem()
    }

    StreamLayer {
        id: menuLayer
        name: "menu"
        layers: view.layers
        open: view.menuOpen
        rank: 2
        window: useSeparateMenuWindow ? menuWindow : null
        scope: useSeparateMenuWindow ? menuWindow.menuItem : inlineMenuContent
        focusInitial: () => (useSeparateMenuWindow ? menuWindow : inlineMenuContent.item).focusInitialItem()
    }

    // A question of the app, which lies in its window and brings its own focus. The menu in a window of its own
    // makes way for it; in the picture it stays behind. Dialogs of the stream are answered first.
    StreamLayer {
        name: "asked"
        layers: view.layers
        open: root.openQuestions > 0 && (useSeparateMenuWindow || !view.menuOpen)
        rank: 2.5
    }

    // Covers everything, and everything else has closed by then
    StreamLayer {
        name: "failure"
        layers: view.layers
        open: sessionError
        rank: 5
        scope: loadingView
        focusInitial: () => loadingView.focusAction()
    }

    // The shortcut opens the menu, and from the menu or a dialog opened there it leads back to the
    // game. A question has to be answered first.
    function toggleMenu() {
        const now = Date.now();
        if (now - lastMenuToggle < 200 || sessionError || questionOpen())
            return;
        lastMenuToggle = now;
        if (menuOpen)
            closeMenu();
        else
            menuOpen = true;
    }

    function closeMenu() {
        closeSettings();
        menuOpen = false;
    }

    // After a question of the app, for which whatever is on top has to find its place again
    function restoreFocus() {
        layers.focusTop();
    }

    function questionOpen() {
        return sessionStopDialog.shown || reconnectDialog.shown || sessionPinDialog.shown || consoleKeyboardDialog.shown || players.asking;
    }

    function closeSettings() {
        markerCard.close();
        colorMappingDialog.close();
        qualityDialog.close();
        displayDialog.close();
        players.closeSettings();
    }

    function closeEverything() {
        sessionStopDialog.close();
        reconnectDialog.close();
        sessionPinDialog.close();
        consoleKeyboardDialog.asking = false;
        consoleKeyboardDialog.close();
        everythingCloses = true;
        closeMenu();
        everythingCloses = false;
    }

    function updateSeparateMenuGeometry() {
        if (!hostWindow || !useSeparateMenuWindow)
            return;
        // In the system's units, which on a large screen aren't those of this item
        const topLeft = view.mapToGlobal(0, 0);
        const bottomRight = view.mapToGlobal(view.width, view.height);
        separateMenuX = Math.round(topLeft.x);
        separateMenuY = Math.round(bottomRight.y - streamMenuHeight);
        separateMenuWidth = Math.round(bottomRight.x - topLeft.x);
    }

    readonly property bool overlayInteraction: menuSlides || (layers.top !== null && layers.top.rank >= 2 && !sessionError)
    onOverlayInteractionChanged: Chiaki.window.setOverlayInteractionActive(overlayInteraction)

    StackView.onActivating: {
        Chiaki.window.keepVideo = true;
        sessionError = false;
        loadingView.errorTitle = "";
        loadingView.errorText = "";
        sessionLoading = !(Chiaki.window.loadingTransitionComplete || (Chiaki.settings.audioVideoDisabled & 0x02));
        layers.active = true;
    }
    // Entering the stack gives the focus to the whole view
    StackView.onActivated: layers.focusTop()
    StackView.onDeactivating: {
        closeEverything();
        layers.active = false;
    }
    StackView.onDeactivated: Chiaki.window.keepVideo = false

    Component.onCompleted: {
        updateSeparateMenuGeometry();
        Chiaki.window.setOverlayInteractionActive(overlayInteraction);
        Chiaki.window.setStatsOverlayActive(streamStatsVisible);
    }
    onStreamStatsVisibleChanged: {
        if (Chiaki.window)
            Chiaki.window.setStatsOverlayActive(streamStatsVisible);
    }
    onWidthChanged: updateSeparateMenuGeometry()
    onHeightChanged: updateSeparateMenuGeometry()
    onUseSeparateMenuWindowChanged: updateSeparateMenuGeometry()

    Connections {
        target: Chiaki.window
        function onXChanged() { view.updateSeparateMenuGeometry() }
        function onYChanged() { view.updateSeparateMenuGeometry() }
        function onWidthChanged() { view.updateSeparateMenuGeometry() }
        function onHeightChanged() { view.updateSeparateMenuGeometry() }
        function onVisibilityChanged() { view.updateSeparateMenuGeometry() }
    }

    StreamLoading {
        id: loadingView
        anchors.fill: parent
        busy: sessionLoading
        opacity: sessionError || sessionLoading || (Chiaki.settings.audioVideoDisabled & 0x02) ? 1.0 : 0.0
        visible: opacity
        enabled: layers.top !== null && layers.top.scope === loadingView
        onCancelled: {
            const running = Chiaki.session;
            Chiaki.stopSession(false);
            if (!running)
                root.showMainView();
        }
        onDismissed: {
            Chiaki.dismissStreamMessage();
            root.showMainView();
        }
        onRetried: view.startAgain(() => Chiaki.restartSession())
        onRetriedWithSaved: view.startAgain(() => Chiaki.restartWithSavedSettings())

        Behavior on opacity { NumberAnimation { duration: 250 } }
    }

    StreamBlocked {
        id: cantDisplay
        property bool shown: Chiaki.window.hasVideo && !!Chiaki.session && Chiaki.session.cantDisplay && !sessionError && !sessionLoading
        anchors.fill: parent
        visible: shown
        enabled: layers.top !== null && layers.top.scope === cantDisplay
        onMenuRequested: view.toggleMenu()
    }

    // The measured brightness while the picture shows it as colours
    Label {
        anchors {
            left: parent.left
            top: parent.top
            margins: 20
        }
        visible: Chiaki.window.pictureAnalysis !== 0 && text.length > 0
        text: Chiaki.window.pictureLevels.map(row => row.name + ": " + row.value).join("\n")
        color: "white"
        font.pixelSize: 16
        padding: 12
        background: Rectangle {
            color: "#c0000000"
            radius: 10
        }
        onTextChanged: if (visible) Chiaki.window.requestOverlayUpdate()
    }

    // What is wrong right now, under each other at the top
    component Notice: Rectangle {
        property string text
        property bool shown: text.length > 0
        property color tint: Theme.text
        anchors.horizontalCenter: parent.horizontalCenter
        width: noticeLabel.width + 40
        height: noticeLabel.height + 22
        radius: Math.min(height / 2, Theme.radiusLarge)
        color: "#e0121a26"
        border.color: Theme.edge
        visible: shown && !sessionError && !sessionLoading
        onVisibleChanged: Chiaki.window.requestOverlayUpdate()
        onTextChanged: if (visible) Chiaki.window.requestOverlayUpdate()

        Text {
            id: noticeLabel
            anchors.centerIn: parent
            width: Math.min(implicitWidth, view.width - 160)
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: parent.text
            color: parent.tint
            font.pixelSize: Theme.fontBody
            font.weight: Font.Medium
        }
    }

    Column {
        id: notices
        anchors {
            horizontalCenter: parent.horizontalCenter
            top: parent.top
            topMargin: 32
        }
        width: parent.width
        spacing: 10

        // Why the picture stands still while the connection is down
        Notice {
            text: Chiaki.session ? Chiaki.session.connectionNotice : ""
        }

        Notice {
            text: Chiaki.session && Chiaki.session.packetLossWarning >= 0 ? qsTr("Packet loss %1%").arg(Chiaki.session.packetLossWarning.toFixed(1)) : ""
            tint: Theme.resting
        }

        Notice {
            id: micNotice
            text: Chiaki.session ? Chiaki.session.micProblem : ""
            shown: text.length > 0 && micNoticeTimer.running

            Connections {
                target: Chiaki.session
                function onMicProblemChanged() { if (Chiaki.session.micProblem.length > 0) micNoticeTimer.restart() }
            }

            Timer {
                id: micNoticeTimer
                interval: 8000
            }
        }

        // How a party voice chat ended that nobody here left, or that the PS5 has now
        Notice {
            id: voiceNotice
            text: !Chiaki.session || !Chiaki.partyVoice.streamNotice ? "" : Chiaki.partyVoice.streamNotice + " "
                + (Chiaki.session.muted ? qsTr("The stream's microphone is muted.") : qsTr("The stream's microphone is on."))
            // Starts by itself once it can be read
            onTextChanged: if (voiceNoticeTimer.running) voiceNoticeTimer.restart()

            // Counts only while nothing covers it and the window is there, and again from the start after a reconnect
            Timer {
                id: voiceNoticeTimer
                interval: 8000
                running: voiceNotice.visible && layers.top === null && Chiaki.window.visibility !== Window.Minimized
                onTriggered: Chiaki.partyVoice.streamNoticeRead()
            }
        }

        // Where the touchpad comes back, once the question below turned it off
        Notice {
            text: qsTr("Touchpad click only is on. Turn it off in the stream menu's Stream tab or in Settings > Controllers.")
            shown: clickOnlyNoticeTimer.running
            Timer {
                id: clickOnlyNoticeTimer
                interval: 10000
            }
        }
    }

    // The way to the menu for a mouse. The window sees the pointer before the game does, and says when it is
    // at the top edge and when this was clicked; everywhere else the pointer stays the game's.
    Rectangle {
        id: menuHandle
        readonly property bool shown: handleTimer.running && layers.active && layers.top === null && !sessionError
        anchors.horizontalCenter: parent.horizontalCenter
        y: 2
        width: handleLabel.implicitWidth + 36
        height: 28
        radius: height / 2
        color: "#e0121a26"
        border.color: Theme.edgeHover
        visible: shown
        onVisibleChanged: {
            Chiaki.window.menuHandle = visible ? mapToItem(null, 0, 0, width, height) : Qt.rect(0, 0, 0, 0);
            Chiaki.window.requestOverlayUpdate();
        }
        Component.onDestruction: Chiaki.window.menuHandle = Qt.rect(0, 0, 0, 0)
        Text {
            id: handleLabel
            anchors.centerIn: parent
            text: qsTr("Stream Menu")
            font.pixelSize: Theme.fontCaption
            font.weight: Font.DemiBold
            color: Theme.text
        }
        Timer {
            id: handleTimer
            interval: 2500
        }
    }

    Component {
        id: menuContentComponent

        StreamMenu {
            open: view.menuOpen
            onCloseRequested: view.closeMenu()
            onDisplaySettingsRequested: displayDialog.open()
            onPlaceboSettingsRequested: qualityDialog.open()
            onMarkerRequested: markerCard.open()
            onMainViewRequested: root.showMainView()
            onReconnectRequested: (changes) => view.askToReconnect(changes)
        }
    }

    Item {
        id: menuView
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
            bottomMargin: menuLayer.onTop ? 0 : -height
        }
        height: streamMenuHeight
        visible: !useSeparateMenuWindow && (menuLayer.onTop || inlineSlide.running)
        enabled: !useSeparateMenuWindow && menuLayer.onTop

        Behavior on anchors.bottomMargin {
            NumberAnimation {
                id: inlineSlide
                duration: 250
            }
        }

        Loader {
            id: inlineMenuContent
            anchors.fill: parent
            active: !useSeparateMenuWindow
            sourceComponent: menuContentComponent
        }
    }

    StreamMenuWindow {
        id: menuWindow
        transientParent: Chiaki.window
        x: separateMenuX
        shownY: separateMenuY
        width: separateMenuWidth > 0 ? separateMenuWidth : view.width
        height: streamMenuHeight
        shown: useSeparateMenuWindow && menuLayer.onTop
        menuOpen: view.menuOpen
        onCloseRequested: view.closeMenu()
        onToggleRequested: view.toggleMenu()
        onDisplaySettingsRequested: displayDialog.open()
        onPlaceboSettingsRequested: qualityDialog.open()
        onMarkerRequested: markerCard.open()
        onMainViewRequested: root.showMainView()
        onReconnectRequested: (changes) => view.askToReconnect(changes)
    }

    StreamPlayersOverlay {
        id: players
        streamView: view
    }

    StreamDialogHost {
        id: markerCard
        name: "marker"
        streamView: view
        separate: useSeparateMenuWindow
        settings: true
        content: Component {
            StreamMarkerCard {
                onDone: markerCard.close()
            }
        }
    }

    // The settings that show their effect on the picture behind them
    StreamDialogHost {
        id: displayDialog
        name: "display"
        streamView: view
        separate: useSeparateMenuWindow
        settings: true
        content: Component {
            DisplaySettingsDialog {
                overStream: true
                implicitWidth: Math.min(1060, view.width - 48)
                implicitHeight: Math.min(560, view.height - 48)
                closer: displayDialog.close
            }
        }
    }

    StreamDialogHost {
        id: qualityDialog
        name: "quality"
        streamView: view
        separate: useSeparateMenuWindow
        settings: true
        content: Component {
            PlaceboSettingsDialog {
                overStream: true
                implicitWidth: Math.min(1100, view.width - 48)
                implicitHeight: Math.min(600, view.height - 48)
                closer: qualityDialog.close
                colorMappingOpener: colorMappingDialog.open
            }
        }
    }

    StreamDialogHost {
        id: colorMappingDialog
        name: "colorMapping"
        streamView: view
        separate: useSeparateMenuWindow
        settings: true
        content: Component {
            PlaceboColorMappingDialog {
                overStream: true
                implicitWidth: Math.min(1100, view.width - 48)
                implicitHeight: Math.min(600, view.height - 48)
                closer: colorMappingDialog.close
            }
        }
    }

    StreamDialogHost {
        id: sessionStopDialog
        name: "leave"
        streamView: view
        separate: useSeparateMenuWindow
        content: Component {
            StreamQuestion {
                title: qsTr("Leave the stream?")
                text: qsTr("Your game keeps running on the console unless you put it in rest mode.")
                choices: [{text: qsTr("Keep playing"), icon: "play"},
                    {text: qsTr("Disconnect"), icon: "close", destructive: true},
                    {text: qsTr("Rest mode"), icon: "moon", destructive: true}]
                onAnswered: (index) => {
                    sessionStopDialog.close();
                    if (index > 0)
                        Chiaki.stopSession(index === 2);
                }
            }
        }
    }

    StreamDialogHost {
        id: sessionPinDialog
        name: "pin"
        property bool incorrect: false
        streamView: view
        separate: useSeparateMenuWindow
        content: Component {
            StreamTextQuestion {
                title: qsTr("Console login PIN")
                text: sessionPinDialog.incorrect ? qsTr("That PIN wasn't right. Try again.") : qsTr("Enter the 4 digits your user on the console signs in with.")
                digits: 4
                secret: Chiaki.settings.streamerMode
                onAnswered: (value) => {
                    sessionPinDialog.close();
                    Chiaki.enterPin(value);
                }
                onRejected: {
                    sessionPinDialog.close();
                    Chiaki.stopSession(false);
                }
            }
        }
    }

    // The text field the console's on-screen keyboard is open for
    StreamDialogHost {
        id: consoleKeyboardDialog
        name: "text"
        // Whether the console still waits for an answer
        property bool asking: false
        property string initialText
        streamView: view
        separate: useSeparateMenuWindow
        onOpened: item.value = initialText
        content: Component {
            StreamTextQuestion {
                title: qsTr("Console text")
                ownWindow: useSeparateMenuWindow
                onEdited: (value) => { if (Chiaki.session) Chiaki.session.setConsoleKeyboardText(value) }
                onAnswered: view.closeConsoleKeyboard(true)
                onRejected: view.closeConsoleKeyboard(false)
            }
        }
    }

    // The question before a stream ends and starts again with other video settings
    StreamDialogHost {
        id: reconnectDialog
        name: "reconnect"
        property var changes: []
        streamView: view
        separate: useSeparateMenuWindow
        content: Component {
            StreamQuestion {
                title: qsTr("Reconnect now?")
                text: qsTr("The stream stops for a few seconds and starts again with the new settings. Your game keeps running on the console, so pause it first if you need to.")
                choices: [{text: qsTr("Not now"), icon: "play"}, {text: qsTr("Reconnect"), icon: "refresh"}]
                onAnswered: (index) => {
                    reconnectDialog.close();
                    if (index === 1)
                        view.startAgain(() => Chiaki.restartSession(reconnectDialog.changes));
                }
            }
        }
    }

    // GTA VI takes any touch on the touchpad as a click. Found by name, in what the console ran when the stream
    // started or, failing that, in what was played on it last, so asked about only once and never switched on
    // without asking
    readonly property bool needsClickOnly: {
        const playing = (name) => /\b(grand theft auto|gta) vi\b/i.test(name || "");
        if (Chiaki.streamingApp)
            return playing(Chiaki.streamingApp);
        const recent = Chiaki.streamingMac ? Chiaki.recentlyPlayed[Chiaki.streamingMac] || [] : [];
        return recent.length > 0 && playing(recent[0].name);
    }
    readonly property bool offersClickOnly: needsClickOnly && !!Chiaki.session && !sessionLoading && !sessionError
        && !Chiaki.settings.touchpadClickOnlyOffered && !Chiaki.settings.dropTouchesUnlessClicked
    // Not while that is worked out, as opening it says it was offered
    onOffersClickOnlyChanged: if (offersClickOnly) Qt.callLater(() => { if (view.offersClickOnly) clickOnlyDialog.open() })

    StreamDialogHost {
        id: clickOnlyDialog
        name: "clickOnly"
        streamView: view
        separate: useSeparateMenuWindow
        onOpened: Chiaki.settings.touchpadClickOnlyOffered = true
        content: Component {
            StreamQuestion {
                title: qsTr("Turn on Touchpad click only?")
                text: qsTr("GTA VI takes any touch on the touchpad as a click, so touching it can open the map. Touchpad click only turns off the touchpad except for clicks. You can also find it in the stream menu's Stream tab.")
                choices: [{text: qsTr("Not now"), icon: "play"}, {text: qsTr("Turn On"), icon: "check"}]
                onAnswered: (index) => {
                    clickOnlyDialog.close();
                    if (index === 1) {
                        Chiaki.settings.dropTouchesUnlessClicked = true;
                        clickOnlyNoticeTimer.restart();
                    }
                }
            }
        }
    }

    function askToReconnect(changes) {
        reconnectDialog.changes = changes;
        reconnectDialog.open();
    }

    function startAgain(restart) {
        closeEverything();
        sessionError = false;
        sessionLoading = true;
        loadingView.errorTitle = "";
        loadingView.errorText = "";
        restart();
    }

    function closeConsoleKeyboard(accept) {
        if (consoleKeyboardDialog.asking && Chiaki.session && consoleKeyboardDialog.item)
            Chiaki.session.finishConsoleKeyboard(consoleKeyboardDialog.item.value, accept);
        consoleKeyboardDialog.asking = false;
        consoleKeyboardDialog.close();
    }

    Connections {
        target: Chiaki.session

        function onConsoleKeyboardOpened(text) {
            consoleKeyboardDialog.initialText = text;
            consoleKeyboardDialog.asking = true;
            // The console can go on to its next field without closing the keyboard in between
            if (consoleKeyboardDialog.shown)
                consoleKeyboardDialog.item.value = text;
            else
                consoleKeyboardDialog.open();
        }

        function onConsoleKeyboardTextChanged(text) {
            // An echo of older typing must not replace what is being typed
            if (consoleKeyboardDialog.shown && !consoleKeyboardDialog.item.editing)
                consoleKeyboardDialog.item.value = text;
        }

        function onConsoleKeyboardClosed() {
            consoleKeyboardDialog.asking = false;
            consoleKeyboardDialog.close();
        }
    }

    Connections {
        target: Chiaki

        function onSessionChanged() {
            if (!Chiaki.session) {
                view.closeEverything();
                // A failure stays until it has been read
                if (Chiaki.restartingSession)
                    sessionLoading = true;
                else if (!sessionError)
                    root.showMainView();
            } else {
                sessionError = false;
                loadingView.errorTitle = "";
                loadingView.errorText = "";
                sessionLoading = !(Chiaki.window.loadingTransitionComplete || (Chiaki.settings.audioVideoDisabled & 0x02));
            }
            layers.sessionChanged();
        }

        function onSessionError(title, text) {
            view.closeEverything();
            loadingView.errorTitle = title;
            loadingView.errorText = text;
            loadingView.newSettings = Chiaki.triesNewSettings;
            sessionError = true;
            sessionLoading = false;
        }

        function onSessionPinDialogRequested(incorrect) {
            sessionPinDialog.incorrect = incorrect;
            sessionPinDialog.open();
        }

        function onSessionStopDialogRequested() {
            sessionStopDialog.open();
        }
    }

    Connections {
        target: Chiaki.window

        function onLoadingTransitionCompleteChanged() {
            if (Chiaki.window.loadingTransitionComplete) {
                sessionLoading = false;
                Chiaki.window.noteLoadingTransitionComplete();
                Chiaki.window.requestOverlayUpdate();
            } else if (Chiaki.session) {
                sessionLoading = !(Chiaki.settings.audioVideoDisabled & 0x02);
            }
        }

        function onPointerAtTop() {
            if (layers.top === null)
                handleTimer.restart();
        }

        function onMenuRequested() {
            handleTimer.stop();
            view.toggleMenu();
            Chiaki.window.requestOverlayUpdate();
        }
    }
    Connections {
        target: Chiaki.session

        function onConnectedChanged() {
            if (Chiaki.settings.audioVideoDisabled & 0x02)
                sessionLoading = false;
        }
    }

    readonly property alias markerShown: markerRing.visible
    // The brightness marker, over the menu and the measuring card so they never hide it, and only while it is
    // being moved: by the card, or by the pointer over the picture
    Item {
        id: markerRing
        readonly property real radius: Math.max(view.height / 54, 8)
        readonly property real stroke: Math.max(radius / 10, 1)
        visible: Chiaki.window.pictureAnalysis !== 0 && !!Chiaki.session && !sessionLoading && !sessionError
            && (markerCard.shown || Chiaki.window.markerFollowsPointer)
        x: Chiaki.window.marker.x * view.width - width / 2
        y: Chiaki.window.marker.y * view.height - height / 2
        width: radius * 2 + stroke * 5
        height: width
        z: 1000
        onVisibleChanged: Chiaki.window.requestOverlayUpdate()
        onXChanged: if (visible) Chiaki.window.requestOverlayUpdate()
        onYChanged: if (visible) Chiaki.window.requestOverlayUpdate()

        // A white ring in a black one stands out on every colour
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.color: "black"
            border.width: markerRing.stroke * 5
        }
        Rectangle {
            anchors.centerIn: parent
            width: markerRing.radius * 2 + markerRing.stroke * 2
            height: width
            radius: width / 2
            color: "transparent"
            border.color: "white"
            border.width: markerRing.stroke * 2
        }
    }
}
