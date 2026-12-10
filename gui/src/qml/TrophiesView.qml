import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// The account's trophies: its level and counts, every game with trophies, and one game's trophies.
PageScaffold {
    id: page
    title: selected < 0 ? qsTr("Trophies") : titles[selected].name
    subtitle: selected < 0 ? "" : qsTr("%1% complete").arg(titles[selected].progress)

    property bool loading: true
    // What went wrong loading the games, and loading one game's trophies
    property string failure
    property string detailFailure
    property var summary: ({})
    property var titles: []
    // The game whose trophies show, or -1 for the list of games
    property int selected: -1
    property bool loadingTrophies: false
    property var trophies: []

    readonly property var gradeColours: ({ platinum: "#b8c4d6", gold: "#e3b23c", silver: "#b7bcc4", bronze: "#c07a4c" })

    function goBack() {
        if (selected >= 0) {
            selected = -1;
            trophies = [];
            loadingTrophies = false;
            detailFailure = "";
            titleList.forceActiveFocus(Qt.TabFocusReason);
        } else {
            root.closeDialog();
        }
    }

    StackView.onActivated: {
        loading = true;
        Chiaki.loadTrophies();
        forceActiveFocus(Qt.TabFocusReason);
    }

    Connections {
        target: Chiaki
        function onTrophiesLoaded(summary, titles, error) {
            page.loading = false;
            page.failure = error;
            page.summary = summary;
            page.titles = titles;
        }
        function onTitleTrophiesLoaded(index, trophies, error) {
            if (index !== page.selected)
                return;
            page.loadingTrophies = false;
            page.detailFailure = error;
            page.trophies = trophies;
            trophyList.forceActiveFocus(Qt.TabFocusReason);
        }
    }

    component Counts: Row {
        property var counts: ({})
        spacing: 14
        Repeater {
            model: ["platinum", "gold", "silver", "bronze"]
            delegate: Row {
                required property string modelData
                spacing: 6
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 10; height: 10; radius: 5
                    color: page.gradeColours[parent.modelData]
                }
                Text {
                    text: String(parent.parent.counts[parent.modelData] || 0)
                    font.pixelSize: Theme.fontCallout
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
            }
        }
    }

    BusyIndicator {
        anchors.centerIn: parent
        visible: page.loading || page.loadingTrophies
        running: visible
        Material.accent: Theme.accent
    }

    Label {
        anchors.centerIn: parent
        readonly property string shown: page.selected < 0 ? page.failure : page.detailFailure
        visible: !page.loading && !page.loadingTrophies && shown.length > 0
        text: shown
        font.pixelSize: Theme.fontBody
        color: Theme.danger
    }

    // The games
    ColumnLayout {
        anchors.fill: parent
        visible: !page.loading && page.selected < 0 && page.failure.length === 0
        spacing: 16

        C.GlassPanel {
            Layout.fillWidth: true
            implicitHeight: 92
            radius: Theme.radiusMedium
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 22
                anchors.rightMargin: 22
                spacing: 22
                ColumnLayout {
                    spacing: 2
                    Label {
                        text: qsTr("Level %1").arg(page.summary.level || 0)
                        font.pixelSize: Theme.fontHeadline
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                    ProgressBar {
                        Layout.preferredWidth: 220
                        from: 0; to: 100
                        value: page.summary.progress || 0
                        Material.accent: Theme.accent
                    }
                }
                Item { Layout.fillWidth: true }
                Counts { counts: page.summary.earned || ({}) }
            }
        }

        ListView {
            id: titleList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 10
            model: page.titles
            focus: true
            keyNavigationEnabled: true
            Keys.onReturnPressed: currentItem && currentItem.open()
            delegate: C.GlassPanel {
                id: row
                required property var modelData
                required property int index
                width: ListView.view.width
                height: 84
                radius: Theme.radiusMedium
                highlighted: ListView.isCurrentItem && titleList.activeFocus
                function open() {
                    page.selected = index;
                    page.detailFailure = "";
                    page.loadingTrophies = true;
                    page.trophies = [];
                    Chiaki.loadTitleTrophies(index);
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: row.open()
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 20
                    spacing: 16
                    Image {
                        Layout.preferredWidth: 56
                        Layout.preferredHeight: 56
                        source: row.modelData.icon
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        sourceSize: Qt.size(112, 112)
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.name
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                            color: Theme.text
                            elide: Text.ElideRight
                        }
                        ProgressBar {
                            Layout.preferredWidth: 200
                            from: 0; to: 100
                            value: row.modelData.progress
                            Material.accent: Theme.accent
                        }
                    }
                    Counts { counts: row.modelData.earned }
                }
            }
        }
    }

    // One game's trophies
    ListView {
        id: trophyList
        anchors.fill: parent
        visible: page.selected >= 0 && !page.loadingTrophies && page.detailFailure.length === 0
        keyNavigationEnabled: true
        clip: true
        spacing: 8
        model: page.trophies
        delegate: C.GlassPanel {
            id: trophy
            required property var modelData
            readonly property bool secret: modelData.hidden && !modelData.earned
            width: ListView.view.width
            height: 76
            radius: Theme.radiusSmall
            opacity: modelData.earned ? 1 : 0.7
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 18
                spacing: 14
                Image {
                    Layout.preferredWidth: 52
                    Layout.preferredHeight: 52
                    source: trophy.secret ? "" : trophy.modelData.icon
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    sourceSize: Qt.size(104, 104)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: trophy.secret ? qsTr("Hidden trophy") : trophy.modelData.name
                        font.pixelSize: Theme.fontCallout
                        font.weight: Font.DemiBold
                        color: Theme.text
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: trophy.secret ? qsTr("Keep playing to find out.") : trophy.modelData.detail
                        font.pixelSize: Theme.fontCaption
                        color: Theme.secondaryText
                        elide: Text.ElideRight
                    }
                }
                Label {
                    visible: trophy.modelData.earnedRate !== undefined
                    text: qsTr("%1% of players").arg(Number(trophy.modelData.earnedRate || 0).toFixed(1))
                    font.pixelSize: Theme.fontCaption
                    color: Theme.tertiaryText
                }
                Rectangle {
                    Layout.preferredWidth: 14
                    Layout.preferredHeight: 14
                    radius: 7
                    color: page.gradeColours[trophy.modelData.grade]
                }
                Label {
                    text: trophy.modelData.earned ? "✓" : ""
                    font.pixelSize: 18
                    color: Theme.ready
                }
            }
        }
    }
}
