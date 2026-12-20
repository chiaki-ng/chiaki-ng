import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// The stream menu: a panel of settings above a dock that chooses which. Drawn over the picture with
// Vulkan and in a window of its own with OpenGL, so it must not rely on being in either.
FocusScope {
    id: menu
    property int tab: 0
    readonly property var tabs: [
        {name: qsTr("Picture"), panel: picturePanel},
        {name: qsTr("Colour"), panel: colourPanel},
        {name: qsTr("Sound"), panel: soundPanel},
        {name: qsTr("Stream"), panel: streamPanel},
        {name: qsTr("Statistics"), panel: statisticsPanel}
    ]
    onTabChanged: panelView.contentY = 0

    signal closeRequested()
    signal displaySettingsRequested()
    signal placeboSettingsRequested()
    signal markerRequested()
    signal mainViewRequested()
    // With the settings to change first, as {setting, value}
    signal reconnectRequested(var changes)

    function focusInitialItem() {
        focusTab(tab);
    }

    // A control that can't be used any more leaves the focus on nothing
    readonly property Item focused: Window.activeFocusItem
    onFocusedChanged: Qt.callLater(keepFocus)
    function keepFocus() {
        if (enabled && activeFocus && !panelControls().concat(dockItems()).some(item => item.activeFocus))
            focusTab(tab);
    }

    function focusTab(index) {
        const item = tabRepeater.itemAt(Math.max(0, Math.min(index, tabs.length - 1)));
        if (item)
            item.forceActiveFocus(Qt.TabFocusReason);
    }

    function panelControls() {
        const loader = panelRepeater.itemAt(tab);
        if (!loader || !loader.item)
            return [];
        return loader.item.children
            .filter(row => row.visible && row.control && row.control.visible && row.control.enabled)
            .map(row => row.control);
    }

    function focusControl(control) {
        const top = control.mapToItem(panels, 0, 0).y - 12;
        const bottom = top + control.height + 24;
        if (top < panelView.contentY)
            panelView.contentY = Math.max(0, top);
        else if (bottom > panelView.contentY + panelView.height)
            panelView.contentY = Math.min(panelView.contentHeight - panelView.height, bottom - panelView.height);
        control.forceActiveFocus(Qt.TabFocusReason);
    }

    function dockItems() {
        const items = [disconnectButton, homeButton];
        for (let i = 0; i < tabRepeater.count; ++i)
            items.push(tabRepeater.itemAt(i));
        return items;
    }

    // The controls leave the keys they don't use to this
    Keys.onPressed: (event) => {
        const controls = panelControls();
        const at = controls.findIndex(control => control.activeFocus);
        const dock = dockItems();
        const dockAt = dock.findIndex(item => item.activeFocus);
        switch (event.key) {
        case Qt.Key_Up:
            if (at > 0)
                focusControl(controls[at - 1]);
            else if (at < 0 && controls.length)
                focusControl(controls[controls.length - 1]);
            break;
        case Qt.Key_Down:
            if (at >= 0 && at < controls.length - 1)
                focusControl(controls[at + 1]);
            else if (at >= 0)
                focusTab(tab);
            break;
        case Qt.Key_Left:
            if (dockAt > 0)
                dock[dockAt - 1].forceActiveFocus(Qt.TabFocusReason);
            break;
        case Qt.Key_Right:
            if (dockAt >= 0 && dockAt < dock.length - 1)
                dock[dockAt + 1].forceActiveFocus(Qt.TabFocusReason);
            break;
        case Qt.Key_PageUp:
            focusTab(tab - 1);
            break;
        case Qt.Key_PageDown:
            focusTab(tab + 1);
            break;
        case Qt.Key_Escape:
            // From a control to its tab, and from there back to the game
            if (at >= 0)
                focusTab(tab);
            else
                closeRequested();
            break;
        case Qt.Key_Menu:
            closeRequested();
            break;
        default:
            return;
        }
        event.accepted = true;
    }

    // Shows what the app uses, also when it turns out not to take a choice
    component Choice: C.SegmentedControl {
        id: choice
        property int value: 0
        signal picked(int index)
        onValueChanged: currentIndex = value
        Component.onCompleted: currentIndex = value
        opacity: enabled ? 1 : 0.45
        onActivated: (index) => {
            picked(index);
            Qt.callLater(() => { choice.currentIndex = choice.value; });
        }
    }

    component Toggle: Choice {
        property bool on: false
        signal toggled()
        model: [qsTr("Off"), qsTr("On")]
        value: on ? 1 : 0
        onPicked: toggled()
        Keys.onReturnPressed: toggled()
        Keys.onEnterPressed: toggled()
    }

    component ValueSlider: Item {
        id: scope
        property alias from: slider.from
        property alias to: slider.to
        property alias stepSize: slider.stepSize
        property real value: 0
        property string valueText
        readonly property alias position: slider.value
        readonly property alias stop: slider
        signal moved(real value)
        width: 360
        height: 40
        onValueChanged: slider.value = value
        Component.onCompleted: slider.value = value
        Text {
            id: valueLabel
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            width: 96
            horizontalAlignment: Text.AlignRight
            text: scope.valueText
            font.pixelSize: Theme.fontCallout
            color: Theme.text
        }
        C.Slider {
            id: slider
            anchors {
                left: parent.left
                right: valueLabel.left
                verticalCenter: parent.verticalCenter
            }
            Accessible.name: scope.valueText
            firstInFocusChain: true
            lastInFocusChain: true
            onMoved: scope.moved(value)
        }
    }

    component DockTab: AbstractButton {
        id: dockTab
        required property int index
        required property var modelData
        readonly property bool selected: menu.tab === index
        text: modelData.name
        implicitHeight: 44
        implicitWidth: tabLabel.implicitWidth + 36
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        onActiveFocusChanged: if (activeFocus) menu.tab = index
        onClicked: menu.tab = index
        // Into the panel above
        Keys.onPressed: (event) => {
            if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter)
                return;
            const controls = menu.panelControls();
            if (controls.length)
                menu.focusControl(controls[0]);
            event.accepted = true;
        }
        background: Rectangle {
            radius: height / 2
            color: dockTab.selected ? Theme.selection : dockTab.hovered ? Theme.control : "transparent"
            border.width: dockTab.activeFocus ? 2 : 0
            border.color: Theme.accent
        }
        contentItem: Item {
            Text {
                id: tabLabel
                anchors.centerIn: parent
                text: dockTab.text
                font.pixelSize: Theme.fontCallout
                font.weight: Font.DemiBold
                color: dockTab.selected ? Theme.accent : Theme.text
            }
        }
    }

    // A click beside the panel gives the game its input back
    MouseArea {
        anchors.fill: parent
        onClicked: menu.closeRequested()
    }

    C.GlassPanel {
        id: panel
        raised: true
        anchors {
            horizontalCenter: parent.horizontalCenter
            bottom: dock.top
            bottomMargin: 12
        }
        width: Math.min(900, parent.width - 48)
        height: Math.min(heading.height + panelView.contentHeight + 38, dock.y - 24)
        Behavior on height { NumberAnimation { duration: Theme.motionFast } }
        MouseArea { anchors.fill: parent }

        Item {
            id: heading
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
                topMargin: 14
                leftMargin: 26
                rightMargin: 26
            }
            height: 34
            Text {
                id: titleText
                anchors.verticalCenter: parent.verticalCenter
                text: menu.tabs[menu.tab].name
                font.pixelSize: 22
                font.weight: Font.DemiBold
                color: Theme.text
            }
            Text {
                anchors {
                    left: titleText.right
                    right: parent.right
                    leftMargin: 24
                    verticalCenter: parent.verticalCenter
                }
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideLeft
                textFormat: Text.PlainText
                font.pixelSize: Theme.fontCaption
                color: Theme.secondaryText
                text: {
                    if (!Chiaki.session)
                        return "";
                    const host = Chiaki.settings.streamerMode ? qsTr("hidden") : Chiaki.session.host;
                    if (!Chiaki.session.connected)
                        return qsTr("Connecting to %1").arg(host);
                    const loss = isFinite(Chiaki.session.averagePacketLoss) ? Chiaki.session.averagePacketLoss : 0;
                    const parts = [qsTr("Connected to %1").arg(host),
                        qsTr("%1 Mbps").arg(Chiaki.session.measuredBitrate.toFixed(1)),
                        qsTr("%1% packet loss").arg((loss * 100).toFixed(1))];
                    if (Chiaki.window.droppedFrames)
                        parts.push(qsTr("%1 dropped frames").arg(Chiaki.window.droppedFrames));
                    return parts.join("  ·  ");
                }
            }
        }

        Flickable {
            id: panelView
            anchors {
                top: heading.bottom
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                topMargin: 10
                leftMargin: 12
                rightMargin: 12
                bottomMargin: 14
            }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: panels.height
            Behavior on contentY { NumberAnimation { duration: Theme.motionFast } }
            // Not while the panel only grows to its new height
            ScrollBar.vertical: ScrollBar {
                parent: panel
                anchors {
                    right: panel.right
                    top: panelView.top
                    bottom: panelView.bottom
                    rightMargin: 3
                }
                policy: panelView.contentHeight > dock.y - 24 - 72 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                padding: 1
                contentItem: Rectangle {
                    implicitWidth: 4
                    radius: 2
                    color: Theme.secondaryText
                }
                background: Item { }
            }
            Item {
                id: panels
                width: panelView.width
                height: {
                    const loader = panelRepeater.count > menu.tab ? panelRepeater.itemAt(menu.tab) : null;
                    return loader && loader.item ? loader.item.implicitHeight : 0;
                }
                Repeater {
                    id: panelRepeater
                    model: menu.tabs
                    delegate: Loader {
                        required property int index
                        required property var modelData
                        width: panels.width
                        visible: menu.tab === index
                        sourceComponent: modelData.panel
                    }
                }
            }
        }
    }

    C.GlassPanel {
        id: dock
        raised: true
        radius: height / 2
        anchors {
            horizontalCenter: parent.horizontalCenter
            bottom: parent.bottom
            bottomMargin: 20
        }
        width: dockRow.implicitWidth + 20
        height: 60
        MouseArea { anchors.fill: parent }

        RowLayout {
            id: dockRow
            anchors.centerIn: parent
            spacing: 6

            C.GlassButton {
                id: disconnectButton
                glyph: "×"
                text: qsTr("Disconnect")
                destructive: true
                onClicked: {
                    if (Chiaki.session)
                        Chiaki.window.close();
                    else
                        menu.mainViewRequested();
                }
            }

            C.GlassButton {
                id: homeButton
                text: qsTr("Home Screen")
                onClicked: {
                    menu.closeRequested();
                    Chiaki.sessionGoHome();
                }
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.preferredHeight: 28
                Layout.leftMargin: 6
                Layout.rightMargin: 6
                color: Theme.edge
            }

            Image {
                visible: Chiaki.controllers.length > 0
                source: "qrc:/icons/l1.svg"
                sourceSize: Qt.size(26, 26)
                opacity: menu.tab > 0 ? 1 : 0.35
            }

            Repeater {
                id: tabRepeater
                model: menu.tabs
                delegate: DockTab { }
            }

            Image {
                visible: Chiaki.controllers.length > 0
                source: "qrc:/icons/r1.svg"
                sourceSize: Qt.size(26, 26)
                opacity: menu.tab < menu.tabs.length - 1 ? 1 : 0.35
                Layout.rightMargin: 6
            }
        }
    }

    Component {
        id: picturePanel
        Column {
            spacing: 4
            StreamMenuRow {
                width: parent.width
                label: qsTr("Size")
                Choice {
                    model: [qsTr("Fit"), qsTr("Stretch"), qsTr("Zoom")]
                    value: Chiaki.window.videoMode === ChiakiWindow.VideoMode.Stretch ? 1
                         : Chiaki.window.videoMode === ChiakiWindow.VideoMode.Zoom ? 2 : 0
                    onPicked: (index) => Chiaki.window.videoMode = [ChiakiWindow.VideoMode.Normal, ChiakiWindow.VideoMode.Stretch, ChiakiWindow.VideoMode.Zoom][index]
                }
            }
            StreamMenuRow {
                width: parent.width
                label: qsTr("Zoom")
                visible: Chiaki.window.videoMode === ChiakiWindow.VideoMode.Zoom
                ValueSlider {
                    from: -1
                    to: 4
                    stepSize: 0.05
                    value: Chiaki.window.ZoomFactor
                    valueText: position <= -0.995 ? qsTr("No black bars") : qsTr("%1 x").arg((position >= 0 ? position + 1 : position).toFixed(2))
                    onMoved: (value) => {
                        Chiaki.window.ZoomFactor = value;
                        Chiaki.settings.sZoomFactor = value;
                    }
                }
            }
            StreamMenuRow {
                width: parent.width
                label: qsTr("Quality")
                Choice {
                    model: [qsTr("Fast"), qsTr("Default"), qsTr("High"), qsTr("High + Spatial"), qsTr("High + Adv. Spatial"), qsTr("Custom")]
                    value: Chiaki.window.videoPreset
                    onPicked: (index) => {
                        Chiaki.window.videoPreset = index;
                        Chiaki.settings.videoPreset = index;
                    }
                }
            }
            StreamMenuRow {
                width: parent.width
                label: qsTr("Custom quality")
                detail: qsTr("Scaling, debanding, colour and tone mapping")
                visible: Chiaki.window.videoPreset === ChiakiWindow.VideoPreset.Custom
                C.GlassButton {
                    text: qsTr("Open…")
                    onClicked: menu.placeboSettingsRequested()
                }
            }
            StreamMenuRow {
                width: parent.width
                label: qsTr("Display")
                detail: qsTr("What your screen can show: colours, peak brightness and contrast")
                C.GlassButton {
                    text: qsTr("Open…")
                    onClicked: menu.displaySettingsRequested()
                }
            }
        }
    }

    Component {
        id: colourPanel
        Column {
            id: colours
            readonly property bool usable: Chiaki.window.videoPreset === ChiakiWindow.VideoPreset.Custom
            readonly property var settings: Chiaki.settings
            spacing: 4

            // Anything moved here has to be seen, whatever was chosen among the custom settings
            function change(setting, value) {
                settings.placeboColorAdjustmentEnabled = true;
                settings.placeboColorAdjustmentPreset = 0;
                settings[setting] = value;
            }

            component ColourSlider: ValueSlider {
                required property string setting
                property real neutral: 1
                property bool signed: false
                stepSize: 0.05
                value: colours.settings.placeboColorAdjustmentEnabled && colours.settings.placeboColorAdjustmentPreset === 0 ? colours.settings[setting] : neutral
                valueText: signed ? (position > 0.001 ? "+" : "") + Math.round(position * 100) : qsTr("%1%").arg(Math.round(position * 100))
                onMoved: (value) => colours.change(setting, value)
            }

            StreamMenuRow {
                width: parent.width
                visible: !colours.usable
                label: qsTr("Change the colours")
                detail: qsTr("Works with the Custom quality only. Your other custom picture settings apply too.")
                C.GlassButton {
                    text: qsTr("Use Custom Quality")
                    onClicked: {
                        Chiaki.window.videoPreset = ChiakiWindow.VideoPreset.Custom;
                        Chiaki.settings.videoPreset = ChiakiWindow.VideoPreset.Custom;
                        menu.focusTab(menu.tab);
                    }
                }
            }
            StreamMenuRow {
                width: parent.width
                visible: colours.usable
                label: qsTr("Brightness")
                ColourSlider { setting: "placeboColorAdjustmentBrightness"; from: -0.25; to: 0.25; stepSize: 0.01; neutral: 0; signed: true }
            }
            StreamMenuRow {
                width: parent.width
                visible: colours.usable
                label: qsTr("Contrast")
                ColourSlider { setting: "placeboColorAdjustmentContrast"; from: 0.5; to: 1.5 }
            }
            StreamMenuRow {
                width: parent.width
                visible: colours.usable
                label: qsTr("Saturation")
                ColourSlider { setting: "placeboColorAdjustmentSaturation"; from: 0; to: 2 }
            }
            StreamMenuRow {
                width: parent.width
                visible: colours.usable
                label: qsTr("Gamma")
                ColourSlider { setting: "placeboColorAdjustmentGamma"; from: 0.5; to: 2; valueText: position.toFixed(2) }
            }
            StreamMenuRow {
                width: parent.width
                visible: colours.usable
                label: qsTr("Reset colours")
                C.GlassButton {
                    text: qsTr("Reset")
                    onClicked: {
                        colours.change("placeboColorAdjustmentBrightness", 0);
                        for (const name of ["Contrast", "Saturation", "Gamma"])
                            colours.change("placeboColorAdjustment" + name, 1);
                        colours.change("placeboColorAdjustmentHue", 0);
                        colours.change("placeboColorAdjustmentTemperature", 0);
                    }
                }
            }
        }
    }

    // What a stream is asked for when it starts. Choices are kept here until the person reconnects.
    Component {
        id: streamPanel
        Column {
            id: launch
            readonly property bool ps5: Chiaki.streamProfile.ps5
            readonly property string kind: (Chiaki.streamProfile.remote ? "Remote" : "Local") + (ps5 ? "PS5" : "PS4")
            property var draft: ({})
            readonly property var changes: Object.keys(draft).filter(name => draft[name] !== saved(name)).map(name => ({setting: name + kind, value: draft[name]}))
            readonly property int resolution: chosen("resolution")
            readonly property int bitrate: chosen("bitrate")
            readonly property real automaticBitrate: [2, 6, 10, 15][resolution - 1]
            spacing: 4

            function saved(name) { return Chiaki.settings[name + kind]; }
            function chosen(name) { return draft[name] !== undefined ? draft[name] : saved(name); }
            function choose(name, value) {
                const next = Object.assign({}, draft);
                next[name] = value;
                draft = next;
            }

            Connections {
                target: Chiaki
                function onSessionChanged() { launch.draft = ({}) }
            }

            StreamMenuRow {
                width: parent.width
                label: qsTr("Resolution")
                Choice {
                    model: ["360p", "540p", "720p", "1080p"]
                    value: launch.resolution - 1
                    onPicked: (index) => launch.choose("resolution", index + 1)
                }
            }
            StreamMenuRow {
                width: parent.width
                label: qsTr("Frame rate")
                Choice {
                    model: [qsTr("30 fps"), qsTr("60 fps")]
                    value: launch.chosen("fps") / 30 - 1
                    onPicked: (index) => launch.choose("fps", (index + 1) * 30)
                }
            }
            StreamMenuRow {
                width: parent.width
                visible: launch.ps5
                label: qsTr("Codec")
                Choice {
                    model: [qsTr("H.264"), qsTr("HEVC")]
                    value: launch.ps5 ? launch.chosen("codec") : 0
                    onPicked: (index) => launch.choose("codec", index)
                }
            }
            StreamMenuRow {
                width: parent.width
                visible: launch.ps5 && launch.chosen("codec") === 1
                label: qsTr("HDR")
                detail: qsTr("When your screen can show it")
                Toggle {
                    on: launch.ps5 && launch.chosen("hdr")
                    onToggled: launch.choose("hdr", !launch.chosen("hdr"))
                }
            }
            StreamMenuRow {
                width: parent.width
                label: qsTr("Bitrate")
                detail: launch.bitrate ? "" : qsTr("Automatic asks for %1 Mbps").arg(launch.automaticBitrate)
                Choice {
                    model: [qsTr("Automatic"), qsTr("Set")]
                    value: launch.bitrate ? 1 : 0
                    onPicked: (index) => launch.choose("bitrate", index ? launch.bitrate || launch.automaticBitrate * 1000 : 0)
                }
            }
            StreamMenuRow {
                width: parent.width
                visible: launch.bitrate > 0
                label: qsTr("Highest bitrate")
                ValueSlider {
                    from: 2
                    to: 100
                    stepSize: 1
                    value: launch.bitrate / 1000
                    valueText: qsTr("%1 Mbps").arg(Math.round(position))
                    onMoved: (value) => launch.choose("bitrate", Math.round(value) * 1000)
                }
            }
            StreamMenuRow {
                width: parent.width
                visible: launch.changes.length > 0
                label: qsTr("Use the new settings")
                detail: qsTr("The stream has to reconnect, which takes a few seconds")
                C.GlassButton {
                    text: qsTr("Reconnect…")
                    prominent: true
                    onClicked: menu.reconnectRequested(launch.changes)
                }
            }
        }
    }

    Component {
        id: soundPanel
        Column {
            spacing: 4
            StreamMenuRow {
                width: parent.width
                label: qsTr("Volume")
                ValueSlider {
                    from: 0
                    to: 128
                    stepSize: 4
                    value: Chiaki.settings.audioVolume
                    valueText: qsTr("%1%").arg(Math.round(position / 1.28))
                    onMoved: (value) => Chiaki.settings.audioVolume = value
                }
            }
            StreamMenuRow {
                width: parent.width
                label: qsTr("Microphone")
                detail: Chiaki.session ? Chiaki.session.micProblem : ""
                Toggle {
                    enabled: !!Chiaki.session && Chiaki.session.connected
                    on: !!Chiaki.session && !Chiaki.session.muted
                    onToggled: if (Chiaki.session) Chiaki.session.muted = !Chiaki.session.muted
                }
            }
            StreamMenuRow {
                width: parent.width
                label: qsTr("3D audio")
                Toggle {
                    on: Chiaki.settings.audio3d
                    onToggled: {
                        Chiaki.settings.audio3d = !Chiaki.settings.audio3d;
                        if (Chiaki.session)
                            Chiaki.session.setAudio3d(Chiaki.settings.audio3d);
                    }
                }
            }
        }
    }

    Component {
        id: statisticsPanel
        Column {
            spacing: 4
            StreamMenuRow {
                width: parent.width
                label: qsTr("Show statistics")
                detail: qsTr("Bitrate, lost packets and frames at the side of the picture")
                Toggle {
                    on: Chiaki.settings.showStreamStats
                    onToggled: Chiaki.settings.showStreamStats = !Chiaki.settings.showStreamStats
                }
            }
            StreamMenuRow {
                width: parent.width
                label: qsTr("Details")
                detail: qsTr("Adds timings, the picture's format and its brightness")
                Toggle {
                    enabled: Chiaki.settings.showStreamStats
                    on: Chiaki.settings.detailedStreamStats
                    onToggled: Chiaki.settings.detailedStreamStats = !Chiaki.settings.detailedStreamStats
                }
            }
            StreamMenuRow {
                width: parent.width
                label: qsTr("Brightness view")
                detail: Chiaki.window.measuresBrightness ? qsTr("Shows the picture's brightness as colours")
                    : qsTr("Colours only; measuring nits needs Vulkan")
                Choice {
                    model: [qsTr("Off"), qsTr("Heatmap"), qsTr("Highlights")]
                    value: Chiaki.window.pictureAnalysis
                    onPicked: (index) => Chiaki.window.pictureAnalysis = index
                }
            }
            StreamMenuRow {
                width: parent.width
                visible: Chiaki.window.measuresBrightness && Chiaki.window.pictureAnalysis !== 0
                label: qsTr("Measure a spot")
                detail: qsTr("Moves the marker with the controller and says how bright the picture is there")
                C.GlassButton {
                    text: qsTr("Move…")
                    onClicked: menu.markerRequested()
                }
            }
        }
    }
}
