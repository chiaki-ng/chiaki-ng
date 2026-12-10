import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The library: the consoles to play on, with a rail for adding consoles, settings, the account and quitting.
FocusScope {
    id: library
    readonly property bool signedIn: !!(Chiaki.settings.psnRefreshToken && Chiaki.settings.psnAccountId)
    // The hosts the backend shows, with their index in Chiaki.hosts, which its calls take
    readonly property var shown: {
        let list = [];
        for (let i = 0; i < Chiaki.hosts.length; i++) {
            if (Chiaki.hosts[i].display)
                list.push({ host: Chiaki.hosts[i], index: i });
        }
        return list;
    }
    property int current: 0
    readonly property int columns: grid.width >= 1100 && shown.length > 1 ? 2 : 1
    // Looked up when used: the cards are made again whenever the backend updates the hosts
    function currentCard() {
        return current < cards.count ? cards.itemAt(current) : null;
    }

    onShownChanged: current = Math.max(0, Math.min(current, shown.length - 1))

    function move(by) {
        if (shown.length === 0)
            return;
        current = Math.max(0, Math.min(shown.length - 1, current + by));
        const card = currentCard();
        if (card) {
            const top = card.mapToItem(column, 0, 0).y;
            scroller.contentItem.contentY = Math.max(0, Math.min(top - 20, scroller.contentItem.contentHeight - scroller.height));
        }
    }

    StackView.onActivated: {
        forceActiveFocus(Qt.TabFocusReason);
        if (signedIn) {
            Chiaki.loadRecentlyPlayed();
            Chiaki.loadInvitations();
        }
        if (!Chiaki.autoConnect && !root.initialAsk && !Chiaki.window.directStream) {
            root.initialAsk = true;
            if (Chiaki.settings.addSteamShortcutAsk && (typeof Chiaki.createSteamShortcut === "function"))
                root.showRemindDialog(qsTr("Official Steam artwork + controller layout"), qsTr("Would you like to either create a new non-Steam game for chiaki-ng\nor update an existing non-Steam game with the official artwork and controller layout?") + "\n\n" + qsTr("(Note: If you select no now and want to do this later, click the button or press R3 from the main menu.)"), false, () => root.showSteamShortcutDialog(true));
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

    Keys.onUpPressed: move(-columns)
    Keys.onDownPressed: move(columns)
    Keys.onLeftPressed: move(-1)
    // At the right edge, Right enters the rail
    Keys.onRightPressed: {
        if (shown.length === 0 || current % columns === columns - 1 || current === shown.length - 1)
            railScope.enter();
        else
            move(1);
    }
    Keys.onMenuPressed: root.showSettingsDialog()
    Keys.onReturnPressed: { const card = currentCard(); if (card) card.play(); }
    Keys.onYesPressed: { const card = currentCard(); if (card) card.wake(); }
    Keys.onNoPressed: { const card = currentCard(); if (card) card.remove(); }
    Keys.onEscapePressed: root.showConfirmDialog(qsTr("Quit"), qsTr("Are you sure you want to quit?"), () => Qt.quit())
    Keys.onPressed: (event) => {
        if (event.modifiers)
            return;
        switch (event.key) {
        case Qt.Key_PageUp:
            if (currentCard()) currentCard().setPin();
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
    ScrollView {
        id: scroller
        anchors.fill: parent
        anchors.rightMargin: rail.collapsedWidth + 40
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            id: column
            width: Math.min(scroller.availableWidth - 56, 1440)
            x: Math.max(28, (scroller.availableWidth - width) / 2)
            spacing: 24

            Item { Layout.preferredHeight: 4 }

            RowLayout {
                Layout.fillWidth: true
                spacing: 18
                Label {
                    text: qsTr("Consoles")
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
                C.GlassButton {
                    glyph: "＋"
                    text: qsTr("Add console")
                    focusPolicy: Qt.NoFocus
                    onClicked: root.showAddConsole()
                }
                Item { Layout.fillWidth: true }
                Image {
                    source: root.controllerButton("pyramid")
                    sourceSize: Qt.size(22, 22)
                    visible: Chiaki.controllers.length > 0 && library.shown.length > 0
                }
                Label {
                    visible: Chiaki.controllers.length > 0 && library.shown.length > 0
                    text: qsTr("Wake")
                    font.pixelSize: Theme.fontCaption
                    color: Theme.secondaryText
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
                    spacing: 16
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
                        prominent: true
                        text: qsTr("Sign in")
                        focusPolicy: Qt.NoFocus
                        onClicked: root.showSignIn(false)
                    }
                }
            }

            GridLayout {
                id: grid
                Layout.fillWidth: true
                columns: library.columns
                rowSpacing: 18
                columnSpacing: 18
                visible: library.shown.length > 0
                Repeater {
                    id: cards
                    model: library.shown
                    delegate: ConsoleCard {
                        required property var modelData
                        required property int index
                        host: modelData.host
                        hostIndex: modelData.index
                        current: index === library.current && library.activeFocus
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredWidth: 1
                    }
                }
            }

            // Nothing to show yet
            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: 40
                visible: library.shown.length === 0
                spacing: 18
                Image {
                    Layout.alignment: Qt.AlignHCenter
                    source: "image://svg/console-ps5#light_standby"
                    sourceSize: Qt.size(220, 300)
                    opacity: 0.8
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: Chiaki.discoveryEnabled ? qsTr("Looking for consoles on this network…") : qsTr("No consoles yet")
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
                C.GlassButton {
                    Layout.alignment: Qt.AlignHCenter
                    prominent: true
                    glyph: "＋"
                    text: qsTr("Add console")
                    focusPolicy: Qt.NoFocus
                    onClicked: root.showAddConsole()
                }
            }

            Item { Layout.preferredHeight: 60 }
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
        width: expanded ? 220 : collapsedWidth
        Behavior on width { NumberAnimation { duration: Theme.motion; easing.type: Easing.OutCubic } }
        radius: Theme.radiusLarge
        raised: expanded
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
                onLeave: library.forceActiveFocus(Qt.TabFocusReason)
                selected: true
                glyph: "▦"
                text: qsTr("Consoles")
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.forceActiveFocus(Qt.TabFocusReason)
                visible: library.signedIn
                glyph: "✉"
                text: qsTr("Notifications")
                badge: Chiaki.unreadInvitations > 9 ? "9+" : Chiaki.unreadInvitations > 0 ? String(Chiaki.unreadInvitations) : ""
                onClicked: root.showNotifications()
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.forceActiveFocus(Qt.TabFocusReason)
                visible: library.signedIn
                glyph: "🏆︎"
                text: qsTr("Trophies")
                onClicked: root.showTrophies()
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.forceActiveFocus(Qt.TabFocusReason)
                iconSource: "qrc:/icons/add-24px.svg"
                text: qsTr("Add console")
                onClicked: root.showAddConsole()
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.forceActiveFocus(Qt.TabFocusReason)
                iconSource: Chiaki.discoveryEnabled ? "qrc:/icons/discover-24px.svg" : "qrc:/icons/discover-off-24px.svg"
                text: Chiaki.discoveryEnabled ? qsTr("Looking for consoles") : qsTr("Not looking for consoles")
                onClicked: Chiaki.discoveryEnabled = !Chiaki.discoveryEnabled
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.forceActiveFocus(Qt.TabFocusReason)
                visible: !!Chiaki.settings.psnAuthToken
                glyph: "↻"
                text: qsTr("Refresh PSN consoles")
                onClicked: Chiaki.refreshPsnToken()
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.forceActiveFocus(Qt.TabFocusReason)
                visible: typeof Chiaki.createSteamShortcut === "function"
                glyph: "⊞"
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
                onLeave: library.forceActiveFocus(Qt.TabFocusReason)
                iconSource: "qrc:/icons/settings-20px.svg"
                text: qsTr("Settings")
                onClicked: root.showSettingsDialog()
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.forceActiveFocus(Qt.TabFocusReason)
                glyph: library.signedIn ? (Chiaki.settings.psnOnlineId ? Chiaki.settings.psnOnlineId.charAt(0).toUpperCase() : "◉") : "○"
                text: library.signedIn ? (Chiaki.settings.psnOnlineId || qsTr("PlayStation account")) : qsTr("Sign in")
                onClicked: library.signedIn ? root.showAccount() : root.showSignIn(false)
            }
            C.RailButton {
                Layout.fillWidth: true
                expanded: rail.expanded
                onLeave: library.forceActiveFocus(Qt.TabFocusReason)
                glyph: "⏻"
                text: qsTr("Quit")
                onClicked: Qt.quit()
            }
        }
        }
    }

    // The app's mark and version, in the corner
    Row {
        anchors.right: rail.left
        anchors.bottom: parent.bottom
        anchors.margins: 18
        spacing: 10
        opacity: 0.75
        Image {
            anchors.verticalCenter: parent.verticalCenter
            source: "qrc:/icons/chiaking-logo.svg"
            sourceSize.height: 38
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: Qt.application.version
            font.pixelSize: 10
            font.family: "monospace"
            color: Theme.secondaryText
        }
    }
}
