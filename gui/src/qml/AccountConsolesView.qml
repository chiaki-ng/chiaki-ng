import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// Registers consoles on the signed-in PlayStation account, with no PIN and no need to be on their network.
PageScaffold {
    id: page
    title: qsTr("Register Through PlayStation")
    subtitle: qsTr("Consoles on your PlayStation account. Registering one this way needs no PIN and works from any network.")

    property bool ps5: true
    property bool loading: true
    property string failure
    property var consoles: []
    // The console being registered, by its PSN id, and what it last reported
    property string registering
    property string progress

    // Whose consoles these are
    property string account

    function accountInUse() {
        const inUse = Chiaki.accounts.find(one => one.inUse);
        return inUse ? inUse.id : "";
    }

    function followAccount() {
        if (accountInUse() !== account || loading)
            load();
    }

    function load() {
        loading = true;
        failure = "";
        account = accountInUse();
        consoles = [];
        Chiaki.listAccountConsoles(ps5);
    }

    // Told when the page goes away, so a registration that finishes later only shows its result
    property var liveness: ({ alive: true })
    Component.onDestruction: liveness.alive = false

    function register(console) {
        registering = console.duid;
        progress = qsTr("Registering…");
        const live = liveness;
        const started = Chiaki.registerAccountConsole(console.duid, console.name, console.ps5, function(message, ok, done) {
            if (!done) {
                if (message && live.alive)
                    page.progress = message;
                return;
            }
            if (live.alive)
                page.registering = "";
            if (ok) {
                if (live.alive)
                    page.consoles = page.consoles.map(other => other.duid === console.duid ? Object.assign({}, other, { registered: true }) : other);
                root.showInfoDialog(qsTr("Console Registered"), qsTr("%1 is registered and ready to play.").arg(root.shownName(console.name, console.ps5)));
            } else {
                root.showInfoDialog(qsTr("Registration Failed"), message || qsTr("The console could not be registered."));
            }
        });
        if (!started)
            registering = "";
    }

    firstFocus: generation
    StackView.onActivated: load()
    // L1 and R1 go between PS5 and PS4
    Keys.onPressed: (event) => {
        if ((event.key !== Qt.Key_PageUp && event.key !== Qt.Key_PageDown) || registering.length > 0)
            return;
        generation.forceActiveFocus(Qt.TabFocusReason);
        generation.choose(1 - generation.currentIndex);
        event.accepted = true;
    }

    Connections {
        target: Chiaki
        function onAccountInUseChanged() { Qt.callLater(page.followAccount); }
        function onAccountConsolesListed(ps5, consoles, error) {
            if (ps5 !== page.ps5)
                return;
            page.loading = false;
            page.failure = error;
            page.consoles = consoles;
            page.enterList(list, message);
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 18

        C.SegmentedControl {
            id: generation
            objectName: "Generation"
            enabled: page.registering.length === 0
            model: ["PS5", "PS4"]
            currentIndex: page.ps5 ? 0 : 1
            onActivated: (index) => {
                page.ps5 = index === 0;
                page.load();
            }
        }

        Label {
            Layout.fillWidth: true
            visible: !page.ps5
            wrapMode: Text.WordWrap
            text: qsTr("PlayStation lists only your primary PS4. Set it on the PS4 under Settings > Account Management > Activate as Your Primary PS4.")
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !list.visible
            PageMessage {
                id: message
                anchors.centerIn: parent
                busy: page.loading
                failed: page.failure.length > 0
                iconName: "consoles"
                text: page.loading ? qsTr("Looking for consoles on your account") : page.failure || qsTr("No consoles were found on your PlayStation account.")
                buttonText: qsTr("Try Again")
                button.iconName: "refresh"
                onClicked: page.load()
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !page.loading && page.consoles.length > 0
            model: page.consoles
            spacing: 12
            clip: true
            ScrollBar.vertical: C.ScrollBar {}
            keyNavigationEnabled: false
            cacheBuffer: 800
            delegate: C.GlassPanel {
                id: row
                required property var modelData
                required property int index
                readonly property bool busy: page.registering === modelData.duid
                width: ListView.view.width
                height: 96
                radius: Theme.radiusLarge - 4

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    spacing: 18
                    Image {
                        Layout.preferredWidth: 54
                        Layout.preferredHeight: 76
                        source: "qrc:/icons/consoles/console-ps" + (row.modelData.ps5 ? "5" : "4") + ".png"
                        sourceSize.height: 144
                        mipmap: true
                        opacity: row.modelData.remotePlayEnabled ? 1 : 0.5
                        fillMode: Image.PreserveAspectFit
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: root.shownName(row.modelData.name, row.modelData.ps5)
                            font.pixelSize: 20
                            font.weight: Font.DemiBold
                            color: Theme.text
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: row.busy ? page.progress
                                : row.modelData.registered ? qsTr("Registered")
                                : row.modelData.remotePlayEnabled ? qsTr("Ready to register")
                                : qsTr("Enable Remote Play on this console to register it")
                            font.pixelSize: Theme.fontCallout
                            color: row.modelData.remotePlayEnabled ? Theme.secondaryText : Theme.resting
                            elide: Text.ElideRight
                        }
                    }
                    BusyIndicator {
                        visible: row.busy
                        running: visible
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                        Material.accent: Theme.accent
                    }
                    C.GlassButton {
                        // The same button, so it keeps the focus
                        visible: !row.modelData.registered && row.modelData.remotePlayEnabled
                        // In one go: disabled for a moment, it would lose the focus
                        enabled: page.registering.length === 0 || page.registering === row.modelData.duid
                        prominent: !row.busy
                        text: row.busy ? qsTr("Cancel") : qsTr("Register")
                        onClicked: {
                            if (row.busy) {
                                page.progress = qsTr("Cancelling…");
                                Chiaki.stopRegistration();
                            } else {
                                page.register(row.modelData);
                            }
                        }
                    }
                    C.Icon {
                        visible: row.modelData.registered
                        name: "check"
                        size: 24
                        color: Theme.ready
                    }
                }
            }
        }
    }
}
