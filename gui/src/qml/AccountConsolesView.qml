import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// Registers consoles on the signed-in PlayStation account, with no PIN and no need to be on their network.
PageScaffold {
    id: page
    title: qsTr("Register through PlayStation")
    subtitle: qsTr("Consoles on your PlayStation account. Registering one this way needs no PIN and works from any network.")

    property bool ps5: true
    property bool loading: true
    property string failure
    property var consoles: []
    // The console being registered, by its PSN id, and what it last reported
    property string registering
    property string progress

    function load() {
        loading = true;
        failure = "";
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
                    page.progress = message.replace(/^\[[IE]\] /, "");
                return;
            }
            if (live.alive)
                page.registering = "";
            if (ok) {
                root.showInfoDialog(qsTr("Console registered"), qsTr("%1 is registered and ready to play.").arg(console.name));
                if (live.alive)
                    page.load();
            } else {
                root.showInfoDialog(qsTr("Registration failed"), message || qsTr("The console could not be registered."));
            }
        });
        if (!started)
            registering = "";
    }

    StackView.onActivated: {
        load();
        generation.forceActiveFocus(Qt.TabFocusReason);
    }

    Connections {
        target: Chiaki
        function onAccountConsolesListed(ps5, consoles, error) {
            if (ps5 !== page.ps5)
                return;
            page.loading = false;
            page.failure = error;
            page.consoles = consoles;
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 18

        C.SegmentedControl {
            id: generation
            model: ["PS5", "PS4"]
            currentIndex: page.ps5 ? 0 : 1
            onActivated: (index) => {
                page.ps5 = index === 0;
                page.load();
            }
            KeyNavigation.down: list.visible ? list : retryButton
        }

        Label {
            Layout.fillWidth: true
            visible: !page.ps5
            wrapMode: Text.WordWrap
            text: qsTr("PlayStation lists only your primary PS4. Set it on the PS4 under Settings > Account Management > Activate as Your Primary PS4.")
            font.pixelSize: Theme.fontCallout
            color: Theme.secondaryText
        }

        BusyIndicator {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 40
            visible: page.loading
            running: visible
            Material.accent: Theme.accent
        }

        ColumnLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 40
            visible: !page.loading && (page.failure.length > 0 || page.consoles.length === 0)
            spacing: 16
            Label {
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: 560
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: page.failure.length > 0 ? page.failure : qsTr("No consoles were found on your PlayStation account.")
                font.pixelSize: Theme.fontBody
                color: page.failure.length > 0 ? Theme.danger : Theme.secondaryText
            }
            C.GlassButton {
                id: retryButton
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Try again")
                KeyNavigation.up: generation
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
            keyNavigationEnabled: true
            KeyNavigation.up: generation
            delegate: C.GlassPanel {
                id: row
                required property var modelData
                required property int index
                readonly property bool busy: page.registering === modelData.duid
                readonly property bool available: modelData.remotePlayEnabled && !modelData.registered && page.registering.length === 0
                width: ListView.view.width
                height: 96
                radius: Theme.radiusLarge - 4
                highlighted: ListView.isCurrentItem && list.activeFocus

                Keys.onReturnPressed: if (available) page.register(modelData)

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    spacing: 18
                    Image {
                        Layout.preferredWidth: 64
                        Layout.preferredHeight: 64
                        source: "image://svg/console-ps" + (row.modelData.ps5 ? "5" : "4") + "#light_on"
                        sourceSize: Qt.size(128, 128)
                        fillMode: Image.PreserveAspectFit
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            text: Chiaki.settings.streamerMode ? (row.modelData.ps5 ? qsTr("PlayStation 5") : qsTr("PlayStation 4")) : row.modelData.name
                            font.pixelSize: 20
                            font.weight: Font.DemiBold
                            color: Theme.text
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: row.busy ? page.progress
                                : row.modelData.registered ? qsTr("Registered")
                                : row.modelData.remotePlayEnabled ? qsTr("Register through PlayStation")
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
                        visible: !row.busy && !row.modelData.registered && row.modelData.remotePlayEnabled
                        enabled: row.available
                        prominent: true
                        text: qsTr("Register")
                        onClicked: page.register(row.modelData)
                    }
                    Label {
                        visible: row.modelData.registered
                        text: "✓"
                        font.pixelSize: 22
                        color: Theme.ready
                    }
                }
            }
        }
    }
}
