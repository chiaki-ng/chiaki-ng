import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Shapes

import org.streetpea.chiaking

import "controls" as C

// One console on the library: its picture, what it's doing and how to play on it.
C.GlassPanel {
    id: card
    // Names the console for as long as the card exists; what is known of it is looked up in the library,
    // since Chiaki.hosts is made again with every search
    required property string key
    required property var page
    readonly property var entry: page.byKey[key] || ({ host: ({}) })
    readonly property var host: entry.host
    // A console added by address only has the address for a name
    readonly property string shownName: Chiaki.settings.streamerMode && host.manual && !host.registered ? qsTr("Console added by address")
                                      : root.shownName(host.name, host.ps5)
    readonly property bool current: page.focusedCard === card

    // The arrows move within the card first, and come in on Play
    readonly property bool focusGroup: true
    readonly property Item focusEntry: playButton

    readonly property bool wide: width >= 860
    readonly property bool nearby: !!host.discovered
    readonly property bool resting: nearby && host.state === "standby"
    readonly property bool atHome: nearby || !!host.manual || (!!host.away && !!host.address)
    readonly property bool online: !!host.duid || !!host.internet
    readonly property bool canChoose: !!host.registered && atHome && online
    // Where nothing was chosen, home unless the console doesn't answer there
    readonly property bool overInternet: canChoose ? (page.routes[key] !== undefined ? page.routes[key] : !nearby) : online && !!host.registered
    readonly property bool needsPairing: nearby && !host.registered
    readonly property bool canPlay: needsPairing || atHome || online
    readonly property bool canRemove: !!host.manual || needsPairing
    readonly property bool canWake: !!host.registered && !host.duid && (resting || (!nearby && !!host.address))
    // Told to wake from here, until it answers or a while has passed
    property bool waking: false

    // The game last played on this PS5, offered to continue on cards wide enough for it
    readonly property var recent: page.recentOn(host)
    readonly property bool showsContinue: recent.length > 0 && page.cardsContinue
    readonly property var lastPlayed: showsContinue ? recent[0] : null
    readonly property string titleStep: lastPlayed ? page.titleStep(host.mac, lastPlayed.titleId) : ""

    function play() {
        if (!canPlay)
            return;
        Chiaki.connectToHost(key, canChoose && overInternet);
    }

    function wake() {
        if (!canWake)
            return;
        Chiaki.wakeUpHost(key);
        waking = true;
        wakingTimer.restart();
    }

    function remove() {
        // The card may be gone by the time the question is answered
        const id = key;
        if (host.manual)
            root.showConfirmDialog(qsTr("Delete %1?").arg(shownName), qsTr("You can add it again by its address."), () => Chiaki.deleteHost(id), null, null, {yes: qsTr("Delete"), destructive: true});
        else if (needsPairing) {
            const mac = host.mac, name = host.name;
            root.showConfirmDialog(qsTr("Hide %1?").arg(shownName), qsTr("You can show it again from Settings > Consoles > Hidden Consoles."), () => Chiaki.hideHost(mac, name), null, null, {yes: qsTr("Hide")});
        }
    }

    function edit() {
        if (host.registered && host.mac)
            root.showConsoleEditor(host);
    }

    function setPin() {
        if (host.registered && host.mac)
            root.showConsolePinDialog(key);
    }

    onRestingChanged: if (!resting) waking = false
    Timer {
        id: wakingTimer
        interval: 30000
        onTriggered: card.waking = false
    }

    radius: Theme.radiusModal
    raised: hover.hovered || current
    border.color: current ? Theme.edgeHover : Theme.edge
    implicitHeight: content.implicitHeight + (wide ? 60 : 44)
    Behavior on color { ColorAnimation { duration: Theme.motionFast } }

    HoverHandler { id: hover }
    // Beneath the content, so the card's own buttons take their clicks first
    MouseArea {
        anchors.fill: parent
        enabled: card.canPlay
        cursorShape: Qt.PointingHandCursor
        onClicked: card.play()
    }

    // The last game's picture fills the right side and fades into the card
    readonly property bool showsArt: showsContinue && artPicture.status === Image.Ready
    Item {
        id: art
        anchors {
            right: parent.right
            top: parent.top
            bottom: parent.bottom
            margins: 1
        }
        width: Math.min(parent.width * 0.62, height * 2.6)
        opacity: card.showsArt ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 400; easing.type: Easing.InOutQuad } }

        Image {
            id: artPicture
            anchors.fill: parent
            source: card.lastPlayed && !Chiaki.settings.streamerMode ? card.lastPlayed.cover : ""
            sourceSize.width: 1024
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            visible: false
            layer.enabled: card.showsContinue
        }
        // Nothing at the left, and round at the right as the card
        Rectangle {
            id: artShape
            anchors.fill: parent
            visible: false
            layer.enabled: card.showsContinue
            radius: card.radius - 1
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.08; color: "transparent" }
                GradientStop { position: 0.45; color: Qt.rgba(1, 1, 1, 0.35) }
                GradientStop { position: 0.8; color: Qt.rgba(1, 1, 1, 0.9) }
            }
        }
        MultiEffect {
            anchors.fill: parent
            source: artPicture
            maskEnabled: true
            maskSource: artShape
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1
        }
    }

    component RouteTag: AbstractButton {
        id: tag
        property string iconName
        property bool selected: false
        // A label unless there is a choice
        property bool selectable: false
        implicitWidth: tagRow.implicitWidth + 22
        implicitHeight: 30
        hoverEnabled: selectable
        focusPolicy: selectable ? Qt.StrongFocus : Qt.NoFocus
        opacity: selected || !selectable ? 1 : 0.6
        z: visualFocus ? 1 : 0
        scale: visualFocus ? Theme.growth(width, height) : 1
        Behavior on scale { NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic } }
        Accessible.role: selectable ? Accessible.RadioButton : Accessible.StaticText
        Keys.onReturnPressed: clicked()
        background: Rectangle {
            radius: 9
            color: tag.visualFocus ? Theme.controlFocus : tag.selected && tag.selectable ? Qt.rgba(1, 1, 1, 0.16) : tag.hovered ? Theme.controlHover : Qt.rgba(1, 1, 1, 0.06)
            border.width: tag.visualFocus ? 2 : 1
            border.color: tag.visualFocus ? Theme.accent : tag.selected && tag.selectable ? Qt.rgba(1, 1, 1, 0.28) : Theme.edge
        }
        contentItem: Item {
            Row {
                id: tagRow
                anchors.centerIn: parent
                spacing: 7
                C.Icon { name: tag.iconName; size: 15; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    text: tag.text
                    font.pixelSize: Theme.fontCaption
                    font.weight: tag.selected && tag.selectable ? Font.DemiBold : Font.Normal
                    color: Theme.text
                }
            }
        }
    }

    RowLayout {
        id: content
        anchors.fill: parent
        anchors.leftMargin: card.wide ? 36 : 24
        anchors.rightMargin: card.wide ? 36 : 24
        anchors.topMargin: card.wide ? 30 : 22
        anchors.bottomMargin: card.wide ? 30 : 22
        spacing: card.wide ? 36 : 22

        Item {
            Layout.preferredWidth: card.wide ? 140 : 104
            Layout.preferredHeight: card.wide ? 190 : 146
            Layout.alignment: Qt.AlignVCenter
            // A glow in the colour of what the console is doing, which also lifts the black PS4 off the card
            Shape {
                id: glow
                anchors.centerIn: parent
                width: parent.height * 1.15
                height: width
                opacity: card.nearby ? 1 : 0.4
                preferredRendererType: Shape.CurveRenderer
                readonly property color tint: card.resting || card.waking ? Qt.rgba(0.95, 0.72, 0.29, 0.2) : Qt.rgba(0.25, 0.55, 0.8, 0.34)
                ShapePath {
                    strokeWidth: -1
                    fillGradient: RadialGradient {
                        centerX: glow.width / 2; centerY: glow.height / 2
                        focalX: centerX; focalY: centerY
                        centerRadius: glow.width / 2; focalRadius: 0
                        GradientStop { position: 0; color: glow.tint }
                        GradientStop { position: 1; color: "transparent" }
                    }
                    startX: 0; startY: 0
                    PathLine { x: glow.width; y: 0 }
                    PathLine { x: glow.width; y: glow.height }
                    PathLine { x: 0; y: glow.height }
                    PathLine { x: 0; y: 0 }
                }
            }
            Image {
                anchors.fill: parent
                fillMode: Image.PreserveAspectFit
                source: card.host.ps5 ? "qrc:/icons/consoles/console-ps5.png" : "qrc:/icons/consoles/console-ps4.png"
                sourceSize.height: card.wide ? 380 : 292
                asynchronous: true
                mipmap: true
                opacity: status !== Image.Ready ? 0 : card.canPlay && !card.host.away ? 1 : 0.5
                Behavior on opacity { NumberAnimation { duration: Theme.motion } }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Label {
                    Layout.fillWidth: true
                    Layout.maximumWidth: implicitWidth + 1
                    elide: Text.ElideRight
                    text: card.host.ps5 ? qsTr("PLAYSTATION 5") : qsTr("PLAYSTATION 4")
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    font.letterSpacing: 2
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
                            id: statusDot
                            readonly property bool pulsing: card.waking || !!card.host.waking
                            anchors.verticalCenter: parent.verticalCenter
                            width: 8; height: 8; radius: 4
                            color: pulsing ? Theme.resting
                                 : card.needsPairing ? Theme.away
                                 : card.nearby ? (card.resting ? Theme.resting : Theme.ready)
                                 : card.online ? "#4ea3d9" : Theme.away
                            SequentialAnimation on opacity {
                                running: statusDot.pulsing
                                loops: Animation.Infinite
                                alwaysRunToEnd: true
                                NumberAnimation { to: 0.25; duration: 600 }
                                NumberAnimation { to: 1; duration: 600 }
                            }
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: Theme.text
                            text: card.waking ? qsTr("Waking up")
                                : card.host.waking ? qsTr("Waiting for the console")
                                : card.needsPairing ? (card.host.otherAccount ? qsTr("Registered for another account") : qsTr("Not registered"))
                                : card.nearby ? (card.resting ? qsTr("Rest mode") : qsTr("Ready"))
                                : card.online ? qsTr("Over the internet")
                                : qsTr("Not nearby")
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: card.shownName
                font.pixelSize: card.wide ? 34 : Theme.fontHeadline
                font.weight: Font.DemiBold
                color: Theme.text
                elide: Text.ElideRight
            }

            Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: card.host.app ? qsTr("Playing %1").arg(card.host.app)
                    : card.host.away ? (card.host.address ? qsTr("Not found on your home network. Play tries the address it last had.")
                                                          : qsTr("Not found on your home network. Turn it on, or set its address in its settings."))
                    : card.host.address && !Chiaki.settings.streamerMode && card.host.address !== card.host.name ? card.host.address
                    : ""
                visible: text.length > 0
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                font.pixelSize: Theme.fontCaption + 1
                color: Theme.secondaryText
                elide: Text.ElideRight
            }

            // How it can be reached, and the choice where there is more than one way
            Flow {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8
                visible: showsHome || showsInternet
                readonly property bool showsHome: card.nearby || !!card.host.manual
                readonly property bool showsInternet: card.online && !!card.host.registered
                RouteTag {
                    id: homeTag
                    visible: parent.showsHome
                    iconName: "wifi"
                    text: qsTr("Home network")
                    selectable: card.canChoose
                    selected: !card.overInternet
                    onClicked: card.page.chooseRoute(card.key, false)
                }
                RouteTag {
                    id: internetTag
                    visible: parent.showsInternet
                    iconName: "globe"
                    text: qsTr("Internet")
                    selectable: card.canChoose
                    selected: card.overInternet
                    onClicked: card.page.chooseRoute(card.key, true)
                }
            }

            Flow {
                Layout.fillWidth: true
                Layout.topMargin: 8
                spacing: 10
                C.GlassButton {
                    id: playButton
                    prominent: true
                    implicitHeight: card.wide ? 48 : 44
                    fontSize: card.wide ? 19 : 17
                    enabled: card.canPlay
                    iconName: card.needsPairing && !card.host.otherAccount ? "plus" : "play"
                    text: card.needsPairing ? (card.host.otherAccount ? qsTr("Play") : qsTr("Register"))
                        : card.resting && !card.overInternet ? qsTr("Wake and Play")
                        : qsTr("Play")
                    onClicked: card.play()
                }
                C.IconButton {
                    visible: card.canWake
                    iconName: "wake"
                    name: qsTr("Wake Without Playing")
                    onClicked: card.wake()
                }
                C.IconButton {
                    visible: !!card.host.registered && !!card.host.mac
                    iconName: "edit"
                    name: qsTr("Edit Console")
                    onClicked: card.edit()
                }
                C.IconButton {
                    visible: card.canRemove
                    destructive: true
                    iconName: card.host.manual ? "delete" : "hide"
                    name: card.host.manual ? qsTr("Delete") : qsTr("Hide")
                    onClicked: card.remove()
                }
            }
        }

        // Continue: start the last game on the console, then stream it
        AbstractButton {
            id: continueButton
            visible: card.showsContinue
            Layout.alignment: Qt.AlignVCenter
            Layout.preferredWidth: card.showsArt ? (card.wide ? 280 : 210) : card.wide ? 320 : 240
            Layout.preferredHeight: card.wide && !card.showsArt ? 132 : 92
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus
            scale: visualFocus ? Theme.growth(width, height) : 1
            Behavior on scale { NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic } }
            text: qsTr("Continue %1").arg(card.lastPlayed ? card.lastPlayed.name : "")
            Keys.onReturnPressed: clicked()
            onClicked: card.page.startTitle(card.key, card.lastPlayed.titleId)
            background: C.GlassPanel {
                radius: card.wide ? 18 : 14
                raised: continueButton.hovered || continueButton.visualFocus
                // Readable over any picture
                color: card.showsArt ? (continueButton.visualFocus ? "#f0303a1c" : raised ? "#f01a2431" : "#d8101824")
                     : continueButton.visualFocus ? Theme.controlFocus : raised ? Theme.panelRaised : Theme.panel
                border.width: continueButton.visualFocus ? 2 : 1
                border.color: continueButton.visualFocus ? Theme.accent : Theme.edge
            }
            contentItem: RowLayout {
                spacing: 14
                GameCover {
                    visible: !card.showsArt
                    Layout.leftMargin: 14
                    Layout.preferredWidth: card.wide ? 96 : 60
                    Layout.preferredHeight: Layout.preferredWidth
                    source: card.lastPlayed ? card.lastPlayed.cover : ""
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: card.showsArt ? 18 : 0
                    Layout.rightMargin: 14
                    spacing: 3
                    Label {
                        text: card.titleStep === "starting" ? qsTr("STARTING…") : qsTr("CONTINUE")
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1.6
                        color: Theme.accent
                    }
                    Label {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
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
                        textFormat: Text.PlainText
                        text: card.titleStep === "failed" ? card.page.titleError : card.lastPlayed ? card.page.relativeDay(card.lastPlayed.lastPlayed) : ""
                        visible: text.length > 0
                        font.pixelSize: Theme.fontCaption
                        color: card.titleStep === "failed" ? Theme.danger : Theme.secondaryText
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }
}
