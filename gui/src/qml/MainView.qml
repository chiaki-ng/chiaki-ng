import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The library: the consoles to play on, with a rail for adding consoles, settings, the account and quitting.
FocusScope {
    id: library
    readonly property bool signedIn: !!(Chiaki.settings.psnRefreshToken && Chiaki.settings.psnAccountId)
    // The consoles shown, by their id, which stays the same while Chiaki.hosts is made again: { host }
    property var byKey: ({})
    // Home or internet, where the user chose one for a console: true is the internet
    property var routes: ({})
    // The game being started, and what went wrong with the last one
    property var starting: ({})
    property string titleError
    // Whether anything was pressed yet; until then focus goes to the first console as soon as one is found
    property bool touched: false

    // What the rail covers, for messages at the bottom of the window
    readonly property int messageMargin: rail.collapsedWidth + 32
    readonly property bool messageMarginLeft: rail.onLeft
    // Both the cards and the rows of games go by it: the last game is in the one or the other
    readonly property real cardWidth: (grid.width - (columns - 1) * grid.columnSpacing) / columns
    readonly property bool cardsContinue: cardWidth >= 660
    readonly property int columns: grid.width >= 1100 && cardModel.count > 1 ? 2 : 1
    readonly property Item focusedCard: {
        for (let p = mover.focused; p; p = p.parent) {
            if (p.focusGroup === true && p.key !== undefined)
                return p;
        }
        return null;
    }

    // Only adds, moves and removes cards, so the others and the focus stay as they are
    function syncCards() {
        const found = {};
        const keys = [];
        for (let i = 0; i < Chiaki.hosts.length; i++) {
            const host = Chiaki.hosts[i];
            if (!host.display)
                continue;
            found[host.id] = { host: host };
            keys.push(host.id);
        }
        byKey = found;
        for (let i = cardModel.count - 1; i >= 0; i--) {
            if (!found[cardModel.get(i).key])
                cardModel.remove(i);
        }
        for (let i = 0; i < keys.length; i++) {
            let at = i;
            while (at < cardModel.count && cardModel.get(at).key !== keys[i])
                at++;
            if (at === cardModel.count)
                cardModel.insert(i, { key: keys[i] });
            else if (at !== i)
                cardModel.move(at, i, 1);
        }
    }

    // The first console's Play, or the first thing its card shows when it has no Play to show
    function firstPlay() {
        const card = cards.count > 0 ? cards.itemAt(0) : null;
        if (!card)
            return firstAdd;
        if (mover.isStop(card.focusEntry))
            return card.focusEntry;
        const shown = mover.stops().filter(stop => mover.groupInside(stop, card));
        return shown.length > 0 ? shown[0] : card.focusEntry;
    }

    // The rail's entry that opened the page now over the library
    property Item railStop
    StackView.onDeactivating: railStop = railScope.activeFocus ? Window.activeFocusItem : null

    // Also used by dialogs when what opened them is gone
    function restoreFocus() {
        const entry = railStop;
        railStop = null;
        if (seek())
            return;
        if (entry && entry.visible) {
            entry.forceActiveFocus(Qt.TabFocusReason);
            return;
        }
        railScope.focus = false;
        if (!mover.restore())
            forceActiveFocus(Qt.TabFocusReason);
    }

    // Goes to the first console this is true for, once it is here and unless something else is pressed first
    property var wanted: null
    function lookFor(isNew) {
        railStop = null;
        wanted = isNew;
        seek();
    }
    function seek() {
        if (!wanted || StackView.status !== StackView.Active)
            return false;
        for (let i = 0; i < cards.count; i++) {
            const card = cards.itemAt(i);
            if (!card || !card.host.id || !wanted(card.host) || !mover.isStop(card.focusEntry))
                continue;
            wanted = null;
            railScope.focus = false;
            return mover.take(card.focusEntry);
        }
        return false;
    }

    function askToQuit() {
        root.showConfirmDialog(qsTr("Quit chiaki-ng?"), "", () => Qt.quit(), null, null, {yes: qsTr("Quit")});
    }

    function chooseRoute(key, internet) {
        const chosen = Object.assign({}, routes);
        chosen[key] = internet;
        routes = chosen;
    }

    function recentOn(host) {
        return host.ps5 && host.registered && host.mac && signedIn ? (Chiaki.recentlyPlayed[host.mac] || []) : [];
    }

    function titleStep(mac, titleId) {
        return starting.mac === mac && starting.titleId === titleId ? starting.step : "";
    }

    function startTitle(key, titleId) {
        const entry = byKey[key];
        if (!entry || starting.step === "starting")
            return;
        const card = cardFor(key);
        starting = { mac: entry.host.mac, titleId: titleId, step: "" };
        Chiaki.continueTitle(entry.host.mac, titleId, !!card && card.canChoose && card.overInternet);
    }

    function cardFor(key) {
        for (let i = 0; i < cards.count; i++) {
            if (cards.itemAt(i) && cards.itemAt(i).key === key)
                return cards.itemAt(i);
        }
        return null;
    }

    function relativeDay(ms) {
        if (!ms)
            return "";
        const days = Math.floor((new Date().setHours(0, 0, 0, 0) - new Date(ms).setHours(0, 0, 0, 0)) / 86400000 + 0.5);
        if (days <= 0)
            return qsTr("Today");
        if (days === 1)
            return qsTr("Yesterday");
        if (days < 30)
            return qsTr("%1 days ago").arg(days);
        return new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat);
    }

    ListModel {
        id: cardModel
    }

    C.FocusMover {
        id: mover
        area: scroller
        scope: library
        preferred: library.firstPlay()
    }

    Component.onCompleted: syncCards()
    // Once moved cards are in their new places, back to the first console at the top
    Timer {
        id: toTop
        interval: 50
        onTriggered: {
            if (library.touched || scroller.scrolled || library.wanted || railScope.activeFocus || !library.activeFocus)
                return;
            mover.take(library.firstPlay());
            scroller.contentY = 0;
        }
    }
    Connections {
        target: Chiaki
        function onHostsChanged() {
            const before = cardModel.count;
            library.syncCards();
            if (library.wanted)
                Qt.callLater(library.seek);
            // Also when consoles found later go before the first one, so the library doesn't scroll after it
            if (cardModel.count > 0 && !library.touched && !scroller.scrolled && !library.wanted && library.activeFocus && !railScope.activeFocus
                    && (before === 0 || mover.focused !== library.firstPlay()))
                toTop.restart();
        }
        function onTitleStartProgress(mac, step, error) {
            library.titleError = error;
            library.starting = { mac: mac, titleId: library.starting.titleId, step: step === "playing" ? "" : step };
        }
    }

    StackView.onActivated: {
        restoreFocus();
        if (signedIn) {
            Chiaki.loadRecentlyPlayed();
            Chiaki.loadInvitations();
        }
        if (!Chiaki.autoConnect && !root.initialAsk && !Chiaki.window.directStream) {
            root.initialAsk = true;
            if (Chiaki.settings.addSteamShortcutAsk && (typeof Chiaki.createSteamShortcut === "function"))
                root.showRemindDialog(qsTr("Add chiaki-ng to Steam?"), qsTr("It gets its artwork and a controller layout there. You can also do it later with Steam Shortcut in the library."), false, () => root.showSteamShortcutDialog(true));
            else if (Chiaki.settings.remotePlayAsk) {
                if (!Chiaki.settings.psnRefreshToken || !Chiaki.settings.psnAuthToken || !Chiaki.settings.psnAuthTokenExpiry || !Chiaki.settings.psnAccountId)
                    root.remindToSignIn();
                else
                    Chiaki.settings.remotePlayAsk = false;
            }
        }
    }

    // A sign-in brings the account's games
    Connections {
        target: Chiaki
        function onPsnTokenChanged() {
            if (library.signedIn)
                Chiaki.loadRecentlyPlayed(true);
        }
    }

    Keys.onMenuPressed: root.showSettingsDialog()
    Keys.onYesPressed: if (focusedCard) focusedCard.wake()
    Keys.onNoPressed: if (focusedCard) focusedCard.remove()
    Keys.onEscapePressed: {
        // Held down, it has just closed something and goes on repeating
        if (Date.now() - root.lastBack < 400)
            root.lastBack = Date.now();
        else
            askToQuit();
    }
    Keys.onPressed: (event) => {
        touched = true;
        wanted = null;
        if (event.modifiers & ~Qt.KeypadModifier)
            return;
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
        case Qt.Key_Left:
        case Qt.Key_Right:
            // At the edge the rail is on, the arrow towards it enters the rail
            if (!mover.move(event.key) && event.key === (rail.onLeft ? Qt.Key_Left : Qt.Key_Right))
                railScope.enter();
            event.accepted = true;
            break;
        case Qt.Key_PageUp:
            if (focusedCard) focusedCard.setPin();
            event.accepted = true;
            break;
        case Qt.Key_PageDown:
            if (Chiaki.settings.psnAuthToken) Chiaki.refreshPsnToken();
            event.accepted = true;
            break;
        case Qt.Key_F1:
            if (typeof Chiaki.createSteamShortcut === "function") root.showSteamShortcutDialog(false);
            event.accepted = true;
            break;
        case Qt.Key_F2:
            root.showAddConsole();
            event.accepted = true;
            break;
        }
    }

    // What the controller's buttons do with the card that has the focus
    component CardHints: Row {
        spacing: 18
        ControllerHint {
            visible: Chiaki.controllers.length > 0 && !!library.focusedCard && library.focusedCard.canWake
            button: "pyramid"
            text: qsTr("Wake")
        }
        ControllerHint {
            visible: Chiaki.controllers.length > 0 && !!library.focusedCard && library.focusedCard.canRemove
            button: "box"
            text: library.focusedCard && library.focusedCard.host.manual ? qsTr("Delete") : qsTr("Hide")
        }
        ControllerHint {
            button: "options"
            text: qsTr("Settings")
        }
    }

    AmbientBackground {
        anchors.fill: parent
        quiet: true
    }

    // The consoles
    // Not a ScrollView, which takes the arrow keys for scrolling
    Flickable {
        id: scroller
        anchors.fill: parent
        anchors.leftMargin: rail.onLeft ? rail.collapsedWidth + 40 : 0
        anchors.rightMargin: rail.onLeft ? 0 : rail.collapsedWidth + 40
        anchors.bottomMargin: root.messageHeight
        contentWidth: width
        contentHeight: column.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: C.ScrollBar {}
        // What has the focus at the start can move out of sight while the page is still laid out. Whoever scrolls
        // with the mouse or a finger looks somewhere else
        property bool scrolled: false
        readonly property bool dragged: ScrollBar.vertical.pressed
        onMovementStarted: scrolled = true
        onDraggedChanged: scrolled = true
        onContentHeightChanged: {
            if (!library.touched && !scrolled)
                Qt.callLater(mover.revealFocused);
            Qt.callLater(keepInside);
        }
        onHeightChanged: {
            if (!library.touched && !scrolled)
                Qt.callLater(mover.revealFocused);
            Qt.callLater(keepInside);
        }
        onContentYChanged: Qt.callLater(keepInside)
        onMovementEnded: keepInside()
        Connections {
            target: mover
            function onScrollingChanged() { if (!mover.scrolling) scroller.keepInside(); }
        }
        // Past the end of the page, nothing but empty space would show: back to where the page ends
        function keepInside() {
            if (moving || dragging || mover.scrolling)
                return;
            const end = originY + Math.max(0, contentHeight - height);
            if (contentY <= end + 0.5 && contentY >= originY - 0.5)
                return;
            console.warn("Library scrolled to", contentY, "outside 0 to", end - originY, "of", contentHeight, "for", height);
            contentY = Math.max(originY, Math.min(contentY, end));
        }

        ColumnLayout {
            id: column
            width: Math.min(scroller.width - 56, 1840)
            x: Math.max(28, (scroller.width - width) / 2)
            height: Math.max(implicitHeight, scroller.height)
            spacing: 24

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 28
                spacing: 18
                Label {
                    id: pageTitle
                    Layout.fillWidth: true
                    Layout.maximumWidth: implicitWidth + 1
                    text: qsTr("Consoles")
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    color: Theme.text
                    elide: Text.ElideRight
                }
                C.GlassButton {
                    id: addButton
                    visible: cardModel.count > 0
                    iconName: "plus"
                    text: qsTr("Add Console")
                    onClicked: root.showAddConsole()
                }
                Item { Layout.fillWidth: true }
                // At the bottom with the others where there is no room for them here
                CardHints {
                    id: topHints
                    visible: fits
                    readonly property bool fits: pageTitle.implicitWidth + addButton.implicitWidth + implicitWidth + 80 < column.width
                }
            }

            // Asks to sign in, which brings playing away from home and registering without a PIN
            C.GlassPanel {
                Layout.fillWidth: true
                Layout.preferredHeight: 76
                visible: !library.signedIn
                radius: Theme.radiusMedium
                color: Qt.rgba(0.16, 0.35, 0.48, 0.35)
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 22
                    anchors.rightMargin: 16
                    spacing: 18
                    C.Icon { name: "globe"; size: 30; color: Theme.secondaryText }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: qsTr("Sign in to PlayStation")
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                            color: Theme.text
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Play away from home and register consoles without a PIN.")
                            font.pixelSize: Theme.fontCallout
                            color: Theme.secondaryText
                            elide: Text.ElideRight
                        }
                    }
                    C.GlassButton {
                        prominent: cardModel.count > 0
                        text: qsTr("Sign In")
                        onClicked: root.showSignIn(false)
                    }
                }
            }

            GridLayout {
                id: grid
                Layout.fillWidth: true
                // As tall as the cards need, not as the window allows
                Layout.fillHeight: false
                columns: library.columns
                rowSpacing: 18
                columnSpacing: 18
                visible: cardModel.count > 0
                Repeater {
                    id: cards
                    model: cardModel
                    delegate: ConsoleCard {
                        page: library
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredWidth: 1
                    }
                }
            }

            // What was played recently, one row for each PS5
            Repeater {
                model: cardModel
                delegate: RecentShelf {
                    page: library
                    skipFirst: library.cardsContinue
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                }
            }

            // Nothing to show yet
            ColumnLayout {
                Layout.fillWidth: true
                Layout.maximumWidth: Number.POSITIVE_INFINITY
                Layout.topMargin: 24
                visible: cardModel.count === 0
                spacing: 16
                Image {
                    Layout.alignment: Qt.AlignHCenter
                    source: "qrc:/icons/consoles/console-ps5.png"
                    sourceSize.height: 460
                    Layout.preferredHeight: 230
                    Layout.preferredWidth: 160
                    fillMode: Image.PreserveAspectFit
                    mipmap: true
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Pair your first console")
                    font.pixelSize: Theme.fontHeadline
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: Math.min(560, column.width)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: qsTr("Turn on your PlayStation, or add it by its address or through your PlayStation account.")
                    font.pixelSize: Theme.fontBody
                    color: Theme.secondaryText
                }
                Row {
                    Layout.alignment: Qt.AlignHCenter
                    visible: Chiaki.discoveryEnabled
                    spacing: 10
                    C.Icon {
                        name: "radar"
                        size: 18
                        color: Theme.tertiaryText
                        SequentialAnimation on opacity {
                            running: cardModel.count === 0 && Chiaki.discoveryEnabled
                            loops: Animation.Infinite
                            NumberAnimation { to: 0.3; duration: 900; easing.type: Easing.InOutSine }
                            NumberAnimation { to: 1; duration: 900; easing.type: Easing.InOutSine }
                        }
                    }
                    Label {
                        text: qsTr("Looking for consoles on this network…")
                        font.pixelSize: Theme.fontCallout
                        color: Theme.tertiaryText
                    }
                }
                C.GlassButton {
                    id: firstAdd
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 6
                    prominent: true
                    implicitHeight: 48
                    iconName: "plus"
                    text: qsTr("Add Console")
                    onClicked: root.showAddConsole()
                }
            }

            Item { Layout.fillHeight: true }

            // The app's mark and version, under everything else so it never covers a card
            Flow {
                Layout.fillWidth: true
                Layout.bottomMargin: 18
                spacing: 22
                CardHints { visible: !topHints.fits }
                ControllerHint {
                    visible: Chiaki.controllers.length > 0 && !!library.focusedCard && !!library.focusedCard.host.registered && !!library.focusedCard.host.mac
                    button: "L1"
                    text: qsTr("Login PIN")
                }
                ControllerHint {
                    visible: Chiaki.controllers.length > 0 && !!Chiaki.settings.psnAuthToken
                    button: "R1"
                    text: qsTr("Refresh Consoles")
                }
                ControllerHint {
                    visible: Chiaki.controllers.length > 0 && typeof Chiaki.createSteamShortcut === "function"
                    button: "L3"
                    text: qsTr("Steam Shortcut")
                }
                ControllerHint {
                    button: "R3"
                    text: qsTr("Add Console")
                }
                Row {
                    spacing: 10
                    opacity: 0.6
                    Image {
                        anchors.verticalCenter: parent.verticalCenter
                        source: "qrc:/icons/chiaking.svg"
                        sourceSize: Qt.size(26, 26)
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "chiaki-ng " + Qt.application.version
                        font.pixelSize: 11
                        color: Theme.secondaryText
                    }
                }
            }
        }
    }

    // Dims the library while the rail is open over it
    Rectangle {
        anchors.fill: parent
        color: Theme.dimMedium
        opacity: rail.expanded ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.motion } }
    }

    // The rail, along the left or right edge as chosen in the settings; it opens on hover to show its labels
    C.GlassPanel {
        id: rail
        readonly property int collapsedWidth: 64
        readonly property bool onLeft: Chiaki.settings.railEdge !== "right"
        readonly property bool expanded: (railHover.hovered && railOpenTimer.done) || railScope.activeFocus
        anchors.left: onLeft ? parent.left : undefined
        anchors.right: onLeft ? undefined : parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 16
        width: expanded ? 240 : collapsedWidth
        Behavior on width { NumberAnimation { duration: Theme.motion; easing.type: Easing.OutCubic } }
        radius: Theme.radiusLarge
        color: expanded ? Theme.sheet : Theme.panel
        Behavior on color { ColorAnimation { duration: Theme.motion } }
        clip: true

        HoverHandler { id: railHover }
        // Opens only after the pointer rests on it, so passing over doesn't flash it open
        Timer {
            id: railOpenTimer
            property bool done: false
            interval: 250
            running: railHover.hovered && !done
            onTriggered: done = true
        }
        Connections {
            target: railHover
            function onHoveredChanged() {
                if (!railHover.hovered)
                    railOpenTimer.done = false;
            }
        }

        FocusScope {
            id: railScope
            anchors.fill: parent
            function enter() {
                const first = railColumn.children.find(child => child.visible && child.iconSource !== undefined);
                if (first)
                    first.forceActiveFocus(Qt.TabFocusReason);
            }
        ColumnLayout {
            id: railColumn
            anchors.fill: parent
            anchors.margins: 10
            spacing: 6

            C.RailButton {
                Layout.fillWidth: true
                onLeft: rail.onLeft
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                selected: true
                iconName: "consoles"
                text: qsTr("Consoles")
                onClicked: {
                    railScope.focus = false;
                    mover.forget();
                    scroller.contentY = 0;
                    mover.take(library.firstPlay());
                }
            }
            C.RailButton {
                Layout.fillWidth: true
                onLeft: rail.onLeft
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                visible: library.signedIn
                iconName: "bell"
                text: qsTr("Notifications")
                readonly property int unseen: Chiaki.unreadInvitations + Chiaki.social.alerts.unseen
                badge: unseen > 9 ? "9+" : unseen > 0 ? String(unseen) : ""
                onClicked: root.showNotifications()
            }
            C.RailButton {
                Layout.fillWidth: true
                onLeft: rail.onLeft
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                visible: library.signedIn
                iconName: "trophy"
                text: qsTr("Trophies")
                onClicked: root.showTrophies()
            }
            C.RailButton {
                Layout.fillWidth: true
                onLeft: rail.onLeft
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                iconName: "plus"
                text: qsTr("Add Console")
                onClicked: root.showAddConsole()
            }
            C.RailButton {
                Layout.fillWidth: true
                onLeft: rail.onLeft
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                isSwitch: true
                on: Chiaki.discoveryEnabled
                Accessible.role: Accessible.CheckBox
                Accessible.checked: on
                iconName: on ? "radar" : "radar-off"
                text: qsTr("Find Consoles")
                onClicked: Chiaki.discoveryEnabled = !Chiaki.discoveryEnabled
            }
            C.RailButton {
                Layout.fillWidth: true
                onLeft: rail.onLeft
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                visible: !!Chiaki.settings.psnAuthToken
                iconName: "refresh"
                text: qsTr("Refresh Consoles")
                onClicked: Chiaki.refreshPsnToken()
            }
            C.RailButton {
                Layout.fillWidth: true
                onLeft: rail.onLeft
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                visible: typeof Chiaki.createSteamShortcut === "function"
                iconName: "shortcut"
                text: qsTr("Steam Shortcut")
                onClicked: root.showSteamShortcutDialog(false)
            }

            Item { Layout.fillHeight: true }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.edge
            }
            C.RailButton {
                Layout.fillWidth: true
                onLeft: rail.onLeft
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                iconName: "settings"
                text: qsTr("Settings")
                onClicked: root.showSettingsDialog()
            }
            C.RailButton {
                Layout.fillWidth: true
                onLeft: rail.onLeft
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                iconName: "person"
                // Without a sign-in there can still be accounts to change to
                readonly property bool held: library.signedIn || Chiaki.accounts.length > 0
                text: held ? root.nameInUse() || qsTr("PlayStation Account") : qsTr("Sign In")
                onClicked: held ? root.showAccount() : root.showSignIn(false)
            }
            C.RailButton {
                Layout.fillWidth: true
                onLeft: rail.onLeft
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                iconName: "quit"
                text: qsTr("Quit")
                onClicked: library.askToQuit()
            }
        }
        }
    }
}
