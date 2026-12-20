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

    function firstPlay() {
        return cards.count > 0 && cards.itemAt(0) ? cards.itemAt(0).focusEntry : firstAdd;
    }

    // The rail's entry that opened the page now over the library
    property Item railStop
    StackView.onDeactivating: railStop = railScope.activeFocus ? Window.activeFocusItem : null

    // Also used by dialogs when what opened them is gone
    function restoreFocus() {
        const entry = railStop;
        railStop = null;
        if (entry && entry.visible) {
            entry.forceActiveFocus(Qt.TabFocusReason);
            return;
        }
        railScope.focus = false;
        if (!mover.restore())
            forceActiveFocus(Qt.TabFocusReason);
    }

    function askToQuit() {
        root.showConfirmDialog(qsTr("Quit"), qsTr("Are you sure you want to quit?"), () => Qt.quit());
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
        preferred: cards.count > 0 && cards.itemAt(0) ? cards.itemAt(0).focusEntry : firstAdd
    }

    Component.onCompleted: syncCards()
    Connections {
        target: Chiaki
        function onHostsChanged() {
            const before = cardModel.count;
            library.syncCards();
            if (before === 0 && cardModel.count > 0 && !library.touched && library.activeFocus && !railScope.activeFocus)
                Qt.callLater(() => mover.take(library.firstPlay()));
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
                root.showRemindDialog(qsTr("Official Steam artwork + controller layout"), qsTr("Would you like to either create a new non-Steam game for chiaki-ng\nor update an existing non-Steam game with the official artwork and controller layout?") + "\n\n" + qsTr("(Note: If you select no now and want to do this later, click the button or press L3 from the main menu.)"), false, () => root.showSteamShortcutDialog(true));
            else if (Chiaki.settings.remotePlayAsk) {
                if (!Chiaki.settings.psnRefreshToken || !Chiaki.settings.psnAuthToken || !Chiaki.settings.psnAuthTokenExpiry || !Chiaki.settings.psnAccountId)
                    root.showRemindDialog(qsTr("Remote Play via PSN"), qsTr("Would you like to connect to PSN?\nThis enables:\n- Automatic registration\n- Playing outside of your home network without port forwarding?") + "\n\n" + qsTr("(Note: If you select no now and want to do this later, go to the Config section of the settings.)"), true, () => root.showSignIn(false));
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
        if (event.modifiers & ~Qt.KeypadModifier)
            return;
        switch (event.key) {
        case Qt.Key_Up:
        case Qt.Key_Down:
        case Qt.Key_Left:
        case Qt.Key_Right:
            // At the right edge, Right enters the rail
            if (!mover.move(event.key) && event.key === Qt.Key_Right)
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

    AmbientBackground {
        anchors.fill: parent
        quiet: true
    }

    // The consoles
    // Not a ScrollView, which takes the arrow keys for scrolling
    Flickable {
        id: scroller
        anchors.fill: parent
        anchors.rightMargin: rail.collapsedWidth + 40
        contentWidth: width
        contentHeight: column.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar {}

        ColumnLayout {
            id: column
            width: Math.min(scroller.width - 56, 1440)
            x: Math.max(28, (scroller.width - width) / 2)
            height: Math.max(implicitHeight, scroller.height)
            spacing: 24

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 28
                spacing: 18
                Label {
                    text: qsTr("Consoles")
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
                C.GlassButton {
                    visible: cardModel.count > 0
                    iconName: "plus"
                    text: qsTr("Add console")
                    onClicked: root.showAddConsole()
                }
                Item { Layout.fillWidth: true }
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
                        text: qsTr("Sign in")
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
                    skipFirst: grid.width / library.columns - 18 >= 660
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
                    Layout.maximumWidth: 560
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
                    text: qsTr("Add console")
                    onClicked: root.showAddConsole()
                }
            }

            Item { Layout.fillHeight: true }

            // The app's mark and version, under everything else so it never covers a card
            RowLayout {
                Layout.fillWidth: true
                Layout.bottomMargin: 18
                spacing: 22
                ControllerHint {
                    visible: Chiaki.controllers.length > 0 && !!library.focusedCard && !!library.focusedCard.host.registered && !!library.focusedCard.host.mac
                    button: "L1"
                    text: qsTr("Login PIN")
                }
                ControllerHint {
                    visible: Chiaki.controllers.length > 0 && !!Chiaki.settings.psnAuthToken
                    button: "R1"
                    text: qsTr("Refresh PSN consoles")
                }
                ControllerHint {
                    visible: Chiaki.controllers.length > 0 && typeof Chiaki.createSteamShortcut === "function"
                    button: "L3"
                    text: qsTr("Steam shortcut")
                }
                ControllerHint {
                    button: "R3"
                    text: qsTr("Add console")
                }
                Item { Layout.fillWidth: true }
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

    // The rail, along the right edge; it opens on hover to show its labels
    C.GlassPanel {
        id: rail
        readonly property int collapsedWidth: 64
        readonly property bool expanded: (railHover.hovered && railOpenTimer.done) || railScope.activeFocus
        anchors.right: parent.right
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
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                selected: true
                iconName: "consoles"
                text: qsTr("Consoles")
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                visible: library.signedIn
                iconName: "bell"
                text: qsTr("Notifications")
                badge: Chiaki.unreadInvitations > 9 ? "9+" : Chiaki.unreadInvitations > 0 ? String(Chiaki.unreadInvitations) : ""
                onClicked: root.showNotifications()
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                visible: library.signedIn
                iconName: "trophy"
                text: qsTr("Trophies")
                onClicked: root.showTrophies()
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                iconName: "plus"
                text: qsTr("Add console")
                onClicked: root.showAddConsole()
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                isSwitch: true
                on: Chiaki.discoveryEnabled
                Accessible.role: Accessible.CheckBox
                Accessible.checked: on
                iconName: on ? "radar" : "radar-off"
                text: qsTr("Find consoles")
                onClicked: Chiaki.discoveryEnabled = !Chiaki.discoveryEnabled
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                visible: !!Chiaki.settings.psnAuthToken
                iconName: "refresh"
                text: qsTr("Refresh PSN consoles")
                onClicked: Chiaki.refreshPsnToken()
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                visible: typeof Chiaki.createSteamShortcut === "function"
                iconName: "shortcut"
                text: qsTr("Steam shortcut")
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
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                iconName: "settings"
                text: qsTr("Settings")
                onClicked: root.showSettingsDialog()
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.restoreFocus()
                iconName: "person"
                text: library.signedIn ? (Chiaki.settings.streamerMode ? qsTr("PlayStation account") : Chiaki.settings.psnOnlineId || qsTr("PlayStation account")) : qsTr("Sign in")
                onClicked: library.signedIn ? root.showAccount() : root.showSignIn(false)
            }
            C.RailButton {
                Layout.fillWidth: true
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
