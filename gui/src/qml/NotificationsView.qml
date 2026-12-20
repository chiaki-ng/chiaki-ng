import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// Game and party invitations from friends, which a registered PS5 can join.
PageScaffold {
    id: page
    title: qsTr("Notifications")
    subtitle: qsTr("Invitations from friends. Joining has your PS5 join through PlayStation, even from rest mode.")

    // The registered PS5s an invitation can be joined on, at home or away: joining goes through PlayStation
    readonly property var consoles: {
        let list = [];
        for (const host of Chiaki.settings.registeredHosts) {
            if (host.ps5 && host.mac && !list.some(c => c.mac === host.mac))
                list.push({ mac: host.mac, name: host.name || qsTr("PlayStation 5") });
        }
        return list;
    }
    // The invitation being joined, and the one whose join failed, by session
    property string joining
    property string joinError
    property string failedKey

    StackView.onActivated: {
        Chiaki.loadInvitations();
        Chiaki.markInvitationsSeen();
        list.forceActiveFocus(Qt.TabFocusReason);
    }

    Connections {
        target: Chiaki
        function onInvitationJoinProgress(key, step, error) {
            page.joining = step === "joining" ? key : "";
            page.failedKey = step === "failed" ? key : "";
            page.joinError = error;
        }
        function onInvitationsChanged() {
            if (page.StackView.status === StackView.Active)
                Chiaki.markInvitationsSeen();
        }
    }

    function sentText(ms) {
        if (!ms)
            return "";
        const minutes = Math.floor((Date.now() - ms) / 60000);
        if (minutes < 1)
            return qsTr("Just now");
        if (minutes < 60)
            return qsTr("%1 min ago").arg(minutes);
        if (minutes < 1440)
            return qsTr("%1 h ago").arg(Math.floor(minutes / 60));
        return new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat);
    }

    Label {
        anchors.centerIn: parent
        visible: Chiaki.invitations.length === 0
        text: Chiaki.psnPagesAvailable ? qsTr("No invitations right now.") : qsTr("Sign in with a QR code to see invitations.")
        font.pixelSize: Theme.fontBody
        color: Theme.secondaryText
    }

    ListView {
        id: list
        anchors.fill: parent
        visible: Chiaki.invitations.length > 0
        clip: true
        spacing: 12
        model: Chiaki.invitations
        keyNavigationEnabled: true
        // Return joins on the chosen console and the controller's square (No) dismisses
        Keys.onReturnPressed: if (currentItem) currentItem.join()
        Keys.onNoPressed: if (currentItem) Chiaki.dismissInvitation(currentIndex)
        Keys.onDeletePressed: if (currentItem) Chiaki.dismissInvitation(currentIndex)
        delegate: C.GlassPanel {
            id: row
            required property var modelData
            required property int index
            width: ListView.view.width
            height: 112
            radius: Theme.radiusLarge - 4
            highlighted: ListView.isCurrentItem && list.activeFocus
            border.color: modelData.unread ? Theme.focusRing : Theme.edge
            readonly property bool busy: page.joining === modelData.key
            function join() {
                if (modelData.joinable && page.consoles.length > 0 && page.joining.length === 0)
                    Chiaki.joinInvitation(index, page.consoles[Math.max(0, target.currentIndex)].mac);
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 22
                anchors.rightMargin: 18
                spacing: 16
                Rectangle {
                    Layout.preferredWidth: 48
                    Layout.preferredHeight: 48
                    radius: 24
                    color: row.modelData.party ? Theme.slate : Qt.rgba(0.8, 0.86, 0.16, 0.25)
                    Text {
                        anchors.centerIn: parent
                        text: row.modelData.party ? "♪" : "▶"
                        font.pixelSize: 20
                        color: Theme.text
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Label {
                        Layout.fillWidth: true
                        text: Chiaki.settings.streamerMode ? qsTr("A friend") : row.modelData.inviter
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                        color: Theme.text
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: row.modelData.party ? qsTr("Invited you to a party") : qsTr("Invited you to play %1").arg(row.modelData.session || qsTr("a game"))
                        font.pixelSize: Theme.fontCallout
                        color: Theme.secondaryText
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: page.failedKey === row.modelData.key ? page.joinError
                            : [page.sentText(row.modelData.sent), row.modelData.maxPlayers > 0 ? qsTr("%1 of %2 players").arg(row.modelData.players).arg(row.modelData.maxPlayers) : ""].filter(t => t).join(" · ")
                            + (row.modelData.state === "full" ? " · " + qsTr("full") : row.modelData.state === "joined" ? " · " + qsTr("you're in it") : "")
                        font.pixelSize: Theme.fontCaption
                        color: page.failedKey === row.modelData.key ? Theme.danger : Theme.tertiaryText
                        elide: Text.ElideRight
                    }
                }
                C.ComboBox {
                    id: target
                    visible: row.modelData.joinable && page.consoles.length > 1
                    Layout.preferredWidth: 240
                    model: page.consoles.map(c => Chiaki.settings.streamerMode ? qsTr("PlayStation 5") : c.name)
                }
                BusyIndicator {
                    visible: row.busy
                    running: visible
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 36
                    Material.accent: Theme.accent
                }
                C.GlassButton {
                    visible: row.modelData.joinable && page.consoles.length > 0 && !row.busy
                    enabled: page.joining.length === 0
                    prominent: true
                    text: page.consoles.length === 1 ? qsTr("Join on %1").arg(Chiaki.settings.streamerMode ? qsTr("PS5") : page.consoles[0].name) : qsTr("Join")
                    onClicked: row.join()
                }
                C.GlassButton {
                    implicitWidth: 40; implicitHeight: 40
                    glyph: "✕"
                    enabled: page.joining.length === 0
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Dismiss")
                    onClicked: Chiaki.dismissInvitation(row.index)
                }
            }
        }
    }
}
