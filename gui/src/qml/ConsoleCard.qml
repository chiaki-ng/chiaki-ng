import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// One console on the library: its artwork, what it's doing and how to play on it.
C.GlassPanel {
    id: card
    // An entry of Chiaki.hosts, and its index there, which the backend's calls take
    required property var host
    required property int hostIndex
    property bool current: false
    readonly property bool wide: width >= 900
    readonly property bool resting: host.discovered && host.state === "standby"
    readonly property bool overInternet: !!host.duid && !host.discovered
    readonly property bool canRemove: host.manual || (host.discovered && !host.registered)
    readonly property bool canWake: host.registered && !host.duid && !host.discovered
    // The game last played on this PS5, offered to continue on cards wide enough for it
    readonly property var recent: host.ps5 && host.registered && host.mac && Chiaki.settings.psnRefreshToken ? (Chiaki.recentlyPlayed[host.mac] || []) : []
    readonly property var lastPlayed: recent.length > 0 ? recent[0] : null
    property string titleStep
    property string titleError

    function relativeDay(ms) {
        if (!ms)
            return "";
        const days = Math.floor((Date.now() - ms) / 86400000);
        if (days <= 0)
            return qsTr("Today");
        if (days === 1)
            return qsTr("Yesterday");
        if (days < 30)
            return qsTr("%1 days ago").arg(days);
        return new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat);
    }

    Connections {
        target: Chiaki
        function onTitleStartProgress(mac, step, error) {
            if (mac !== card.host.mac)
                return;
            card.titleStep = step;
            card.titleError = error;
        }
    }

    radius: Theme.radiusModal
    raised: hover.hovered
    highlighted: current
    implicitHeight: content.implicitHeight + (wide ? 60 : 40)
    border.color: current ? Theme.focusRing : hover.hovered ? Theme.edgeHover : Theme.edge

    function play() {
        if (host.discovered)
            Chiaki.connectToHost(hostIndex, host.name);
        else
            Chiaki.connectToHost(hostIndex);
    }

    function wake() {
        if (canWake)
            Chiaki.wakeUpHost(hostIndex);
    }

    function remove() {
        if (host.manual)
            root.showConfirmDialog(qsTr("Delete Console"), qsTr("Are you sure you want to delete this console?"), () => Chiaki.deleteHost(hostIndex));
        else if (host.discovered && !host.registered)
            root.showConfirmDialog(qsTr("Hide Console"), qsTr("Are you sure you want to hide this console?") + "\n\n" + qsTr("You can show it again from Settings > Consoles > Hidden Consoles."), () => Chiaki.hideHost(host.mac, host.name));
    }

    function edit() {
        if (host.registered && host.mac)
            root.showConsoleEditor(host, hostIndex);
    }

    function setPin() {
        if (host.registered)
            root.showConsolePinDialog(hostIndex);
    }

    HoverHandler { id: hover }
    // Beneath the content, so the card's own buttons take their clicks first
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: card.play()
    }

    RowLayout {
        id: content
        anchors.fill: parent
        anchors.leftMargin: card.wide ? 36 : 28
        anchors.rightMargin: card.wide ? 36 : 28
        anchors.topMargin: card.wide ? 30 : 20
        anchors.bottomMargin: card.wide ? 30 : 20
        spacing: card.wide ? 32 : 24

        Image {
            Layout.preferredWidth: card.wide ? 132 : 90
            Layout.preferredHeight: card.wide ? 180 : 120
            Layout.alignment: Qt.AlignVCenter
            fillMode: Image.PreserveAspectFit
            source: "image://svg/console-ps" + (card.host.ps5 ? "5" : "4") + (card.resting ? "#light_standby" : "#light_on")
            sourceSize: card.wide ? Qt.size(264, 360) : Qt.size(180, 240)
            opacity: card.host.discovered || card.overInternet ? 1 : 0.6
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10

            Label {
                text: card.host.ps5 ? qsTr("PLAYSTATION 5") : qsTr("PLAYSTATION 4")
                font.pixelSize: Theme.fontCaption
                font.weight: Font.DemiBold
                font.letterSpacing: 2.2
                color: Theme.secondaryText
            }

            // What the console is doing
            Rectangle {
                implicitWidth: statusRow.implicitWidth + 20
                implicitHeight: 26
                radius: height / 2
                color: Qt.rgba(1, 1, 1, 0.06)
                Row {
                    id: statusRow
                    anchors.centerIn: parent
                    spacing: 7
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8; height: 8; radius: 4
                        color: card.overInternet ? Theme.slate.lighter(1.6)
                             : !card.host.discovered ? Theme.away
                             : card.resting ? Theme.resting : Theme.ready
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: Theme.text
                        text: card.overInternet ? qsTr("Over the internet")
                            : !card.host.discovered ? qsTr("Not nearby")
                            : card.resting ? qsTr("Rest mode")
                            : !card.host.registered ? qsTr("Not registered")
                            : qsTr("Ready")
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: card.host.name || (card.host.ps5 ? qsTr("PlayStation 5") : qsTr("PlayStation 4"))
                font.pixelSize: card.wide ? 34 : Theme.fontHeadline
                font.weight: Font.DemiBold
                color: Theme.text
                elide: Text.ElideRight
            }

            Label {
                Layout.fillWidth: true
                visible: !!card.host.app
                text: qsTr("Playing %1").arg(card.host.app || "")
                font.pixelSize: Theme.fontCallout
                color: Theme.secondaryText
                elide: Text.ElideRight
            }

            Label {
                Layout.fillWidth: true
                visible: !!card.host.address && !Chiaki.settings.streamerMode
                text: card.host.address || ""
                font.pixelSize: Theme.fontCaption
                color: Theme.tertiaryText
                elide: Text.ElideRight
            }

            // How it can be reached
            Row {
                spacing: 8
                Repeater {
                    model: {
                        let tags = [];
                        if (card.host.discovered || card.host.manual)
                            tags.push(qsTr("Home network"));
                        if (card.host.duid)
                            tags.push(qsTr("Internet"));
                        return tags;
                    }
                    delegate: Rectangle {
                        required property string modelData
                        implicitWidth: tagText.implicitWidth + 24
                        implicitHeight: 28
                        radius: 9
                        color: Qt.rgba(1, 1, 1, 0.08)
                        border.width: 1
                        border.color: Qt.rgba(1, 1, 1, 0.16)
                        Text {
                            id: tagText
                            anchors.centerIn: parent
                            text: parent.modelData
                            font.pixelSize: 13
                            color: Theme.text
                        }
                    }
                }
            }

            RowLayout {
                Layout.topMargin: 4
                spacing: 10
                C.GlassButton {
                    focusPolicy: Qt.NoFocus
                    prominent: true
                    implicitHeight: card.wide ? 48 : 44
                    fontSize: card.wide ? 19 : 17
                    glyph: card.host.discovered && !card.host.registered ? "＋" : "▶"
                    text: card.host.discovered && !card.host.registered ? qsTr("Register")
                        : card.resting ? qsTr("Wake and play")
                        : qsTr("Play")
                    onClicked: card.play()
                }
                C.GlassButton {
                    focusPolicy: Qt.NoFocus
                    visible: card.canWake
                    implicitWidth: 40; implicitHeight: 40
                    glyph: "☀"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Wake up")
                    onClicked: card.wake()
                }
                C.GlassButton {
                    focusPolicy: Qt.NoFocus
                    visible: card.host.registered && !!card.host.mac
                    implicitWidth: 40; implicitHeight: 40
                    glyph: "✎"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Edit console")
                    onClicked: card.edit()
                }
                C.GlassButton {
                    focusPolicy: Qt.NoFocus
                    visible: card.canRemove
                    implicitWidth: 40; implicitHeight: 40
                    destructive: true
                    glyph: card.host.manual ? "✕" : "⊘"
                    ToolTip.visible: hovered
                    ToolTip.text: card.host.manual ? qsTr("Delete") : qsTr("Hide")
                    onClicked: card.remove()
                }
            }
        }

        // Continue: start the last game on the console, then stream it
        C.GlassPanel {
            id: continuePanel
            visible: !!card.lastPlayed && card.width >= 660
            Layout.alignment: Qt.AlignVCenter
            Layout.preferredWidth: card.wide ? 300 : 230
            Layout.preferredHeight: card.wide ? 132 : 92
            radius: card.wide ? 18 : 14
            raised: continueHover.hovered
            HoverHandler { id: continueHover }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                // Always takes the click, so one made while starting doesn't reach the card and play it plain
                onClicked: {
                    if (card.titleStep !== "starting")
                        Chiaki.continueTitle(card.hostIndex, card.host.mac, card.lastPlayed.titleId);
                }
            }
            RowLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 12
                Image {
                    Layout.preferredWidth: card.wide ? 92 : 56
                    Layout.preferredHeight: card.wide ? 92 : 56
                    source: card.lastPlayed && !Chiaki.settings.streamerMode ? card.lastPlayed.cover : ""
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    sourceSize: Qt.size(184, 184)
                    layer.enabled: true
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: card.titleStep === "starting" ? qsTr("Starting…") : qsTr("CONTINUE")
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1.6
                        color: Theme.accent
                    }
                    Label {
                        Layout.fillWidth: true
                        text: card.lastPlayed ? card.lastPlayed.name : ""
                        font.pixelSize: Theme.fontCallout
                        font.weight: Font.DemiBold
                        color: Theme.text
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: card.titleStep === "failed" ? card.titleError : card.relativeDay(card.lastPlayed ? card.lastPlayed.lastPlayed : 0)
                        font.pixelSize: Theme.fontCaption
                        color: card.titleStep === "failed" ? Theme.danger : Theme.secondaryText
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }
}
