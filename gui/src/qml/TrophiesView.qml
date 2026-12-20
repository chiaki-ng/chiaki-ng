import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C
import "TrophyArrangement.js" as Arrangement

// The account's trophies: its level and counts, every game with trophies, and one game's trophies.
PageScaffold {
    id: page
    title: selected ? selected.name : qsTr("Trophies")
    subtitle: selected ? qsTr("%1% complete").arg(selected.progress) : ""

    property bool loading: true
    // What went wrong loading the games, and loading one game's trophies
    property string failure
    property string detailFailure
    property var summary: ({})
    property var titles: []
    // The game whose trophies show, with its index in titles, or null for the list of games
    property var selected: null
    property bool loadingTrophies: false
    property var trophies: []
    // Hidden trophies the user chose to see, by their place in the game
    property var revealed: ({})

    property string titleFilter: "all"
    property string titleSort: "recent"
    property bool titlesReversed: false
    property string trophyFilter: "all"
    property string trophySort: "game"
    property bool trophiesReversed: false
    // The part of the game shown, or empty for all of it
    property string group

    readonly property var shownTitles: Arrangement.titles(titles, titleFilter, titleSort, titlesReversed)
    readonly property var groups: Arrangement.groups(trophies)
    readonly property var shownTrophies: Arrangement.trophies(trophies, group, trophyFilter, trophySort, trophiesReversed)
    readonly property var gradeColours: ({ platinum: "#b8d1f2", gold: "#edc245", silver: "#c7ccd6", bronze: "#cc8045" })

    function load() {
        loading = true;
        failure = "";
        account = accountInUse();
        Chiaki.loadTrophies();
    }

    // Whose trophies these are
    property string account

    function accountInUse() {
        const inUse = Chiaki.accounts.find(one => one.inUse);
        return inUse ? inUse.id : "";
    }

    // Nothing of the account before stays, and what was loading for it never comes
    function followAccount() {
        if (accountInUse() === account && !loading) {
            if (loadingTrophies)
                openTitle();
            return;
        }
        selected = null;
        loadingTrophies = false;
        detailFailure = "";
        trophies = [];
        titles = [];
        summary = {};
        mover.forget();
        load();
    }

    function open(title) {
        selected = title;
        group = "";
        revealed = {};
        openTitle();
    }

    function openTitle() {
        detailFailure = "";
        loadingTrophies = true;
        trophies = [];
        mover.forget();
        Chiaki.loadTitleTrophies(selected.index);
    }

    function goBack() {
        if (!selected) {
            root.closeDialog();
            return;
        }
        const index = selected.index;
        selected = null;
        trophies = [];
        loadingTrophies = false;
        detailFailure = "";
        // Back on the game that was open
        const at = shownTitles.findIndex(title => title.index === index);
        if (at >= 0)
            titleList.positionViewAtIndex(at, ListView.Contain);
        Qt.callLater(() => mover.take(titleList.itemAtIndex(at)) || mover.restore());
    }

    // L1 and R1 go through the parts of a game, or the filter where there are none
    function step(by) {
        const next = (list, current) => list[(list.indexOf(current) + by + list.length) % list.length];
        if (!selected)
            titleFilter = next(Arrangement.titleFilters, titleFilter);
        else if (groups.length > 0)
            group = next([""].concat(groups.map(part => part.id)), group);
        else
            trophyFilter = next(Arrangement.trophyFilters, trophyFilter);
        (!selected ? titleFilterControl : groups.length > 0 ? groupControl : trophyFilterControl).forceActiveFocus(Qt.TabFocusReason);
    }

    actions: [
        ControllerHint {
            visible: Chiaki.controllers.length > 0 && !message.visible
            button: "box"
            text: qsTr("Filters")
        }
    ]

    StackView.onActivated: if (titles.length === 0) load()
    // Square goes to the filters from anywhere in a long list
    Keys.onNoPressed: {
        const filter = selected ? trophyFilterControl : titleFilterControl;
        if (filter.visible)
            filter.forceActiveFocus(Qt.TabFocusReason);
    }
    Keys.onPressed: (event) => {
        if ((event.key === Qt.Key_PageUp || event.key === Qt.Key_PageDown) && (selected ? trophies.length : titles.length) > 0) {
            step(event.key === Qt.Key_PageUp ? -1 : 1);
            event.accepted = true;
        }
    }

    Connections {
        target: Chiaki
        function onAccountInUseChanged() { Qt.callLater(page.followAccount); }
        function onTrophiesLoaded(summary, titles, error) {
            page.loading = false;
            page.failure = error;
            page.summary = summary;
            page.titles = titles;
            page.enterList(titleList, message);
        }
        function onTitleTrophiesLoaded(index, trophies, error) {
            if (!page.selected || index !== page.selected.index)
                return;
            page.loadingTrophies = false;
            page.detailFailure = error;
            page.trophies = trophies.map((trophy, place) => Object.assign({}, trophy, { place: place }));
            page.enterList(trophyList, message);
        }
    }

    function dateText(ms) {
        return new Date(ms).toLocaleDateString(Qt.locale(), Locale.ShortFormat);
    }

    component Grade: C.Icon {
        property string grade
        name: "trophy"
        size: 18
        color: page.gradeColours[grade] || Theme.text
    }

    component Counts: Row {
        id: countsRow
        property var counts: ({})
        property int iconSize: 18
        spacing: 16
        Repeater {
            model: ["platinum", "gold", "silver", "bronze"]
            delegate: Row {
                required property string modelData
                spacing: 6
                Grade { grade: parent.modelData; size: countsRow.iconSize; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    text: Number(countsRow.counts[parent.modelData] || 0).toLocaleString(Qt.locale(), "f", 0)
                    anchors.verticalCenter: parent.verticalCenter
                    font.pixelSize: Theme.fontCallout
                    font.weight: Font.DemiBold
                    color: Theme.text
                }
            }
        }
    }

    component Bar: Rectangle {
        property real value: 0
        implicitHeight: 6
        radius: 3
        color: Theme.control
        Rectangle {
            height: parent.height
            width: parent.value > 0 ? Math.max(height, parent.width * Math.min(100, parent.value) / 100) : 0
            radius: 3
            color: Theme.accent
        }
    }

    component Choice: C.SegmentedControl {
        property var values: []
        property string value
        signal chosen(string value)
        leavesAtEnds: true
        Layout.fillWidth: true
        Layout.maximumWidth: implicitWidth
        currentIndex: Math.max(0, values.indexOf(value))
        onValueChanged: currentIndex = Math.max(0, values.indexOf(value))
        onActivated: (index) => chosen(values[index])
    }

    component Reverse: C.IconButton {
        property bool reversed
        iconName: reversed ? "up" : "down"
        name: reversed ? qsTr("Reversed order") : qsTr("Reverse the order")
    }

    // A row that can be pressed, with the focus look
    component ListRow: AbstractButton {
        id: listRow
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        padding: 0
        Keys.onReturnPressed: clicked()
        background: C.GlassPanel {
            radius: Theme.radiusMedium
            raised: listRow.hovered || listRow.visualFocus
            color: listRow.visualFocus ? Theme.controlFocus : raised ? Theme.panelRaised : Theme.panel
            border.width: listRow.visualFocus ? 2 : 1
            border.color: listRow.visualFocus ? Theme.accent : Theme.edge
        }
    }

    PageMessage {
        id: message
        anchors.centerIn: parent
        readonly property string wrong: page.selected ? page.detailFailure : page.failure
        visible: busy || failed || (!page.selected && page.titles.length === 0) || (!!page.selected && page.trophies.length === 0)
        busy: page.selected ? page.loadingTrophies : page.loading
        failed: wrong.length > 0
        iconName: "trophy"
        text: busy ? qsTr("Loading trophies") : wrong || (page.selected ? qsTr("This game has no trophies.") : qsTr("No trophies yet. Trophies you earn in games show up here."))
        buttonText: !failed ? "" : Chiaki.psnPagesAvailable ? qsTr("Try Again") : qsTr("Sign In")
        onClicked: !Chiaki.psnPagesAvailable ? root.showSignIn(false) : page.selected ? page.openTitle() : page.load()
    }

    // The games
    ColumnLayout {
        anchors.fill: parent
        visible: !page.loading && !page.selected && page.failure.length === 0 && page.titles.length > 0
        spacing: 16

        C.GlassPanel {
            Layout.fillWidth: true
            implicitHeight: 100
            radius: Theme.radiusLarge
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 26
                anchors.rightMargin: 28
                spacing: 22
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        text: qsTr("Level %1").arg(page.summary.level || 0)
                        font.pixelSize: Theme.fontHeadline
                        font.weight: Font.DemiBold
                        color: Theme.text
                    }
                    RowLayout {
                        spacing: 12
                        Bar { Layout.preferredWidth: 220; value: page.summary.progress || 0 }
                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: qsTr("%1% to level %2").arg(page.summary.progress || 0).arg((page.summary.level || 0) + 1)
                            font.pixelSize: Theme.fontCaption
                            color: Theme.secondaryText
                        }
                    }
                }
                Counts { counts: page.summary.earned || ({}); iconSize: 24; spacing: 24 }
            }
        }

        // How they are sorted goes under the filter where both don't fit in one row
        GridLayout {
            Layout.fillWidth: true
            columns: titleFilterControl.implicitWidth + titleFilterControlSort.implicitWidth + 20 <= parent.width ? 2 : 1
            rowSpacing: 10
            columnSpacing: 10
            Choice {
                id: titleFilterControl
                objectName: "Games"
                values: Arrangement.titleFilters
                model: [qsTr("All"), qsTr("In progress"), qsTr("Completed"), qsTr("Not started")]
                value: page.titleFilter
                onChosen: (value) => page.titleFilter = value
            }
            RowLayout {
                id: titleFilterControlSort
                Layout.alignment: parent.columns === 2 ? Qt.AlignRight : Qt.AlignLeft
                spacing: 10
                Choice {
                    objectName: "SortGames"
                    values: Arrangement.titleSorts
                    model: [qsTr("Recent"), qsTr("Progress"), qsTr("Name")]
                    value: page.titleSort
                    onChosen: (value) => page.titleSort = value
                }
                Reverse {
                    reversed: page.titlesReversed
                    onClicked: page.titlesReversed = !page.titlesReversed
                }
            }
        }

        ListView {
            id: titleList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 10
            cacheBuffer: 1000
            keyNavigationEnabled: false
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: C.ScrollBar {}
            model: page.shownTitles

            Label {
                anchors.centerIn: parent
                visible: page.shownTitles.length === 0
                text: qsTr("No games match these choices.")
                font.pixelSize: Theme.fontBody
                color: Theme.secondaryText
            }

            delegate: ListRow {
                id: row
                required property var modelData
                width: ListView.view.width
                height: 92
                text: modelData.name
                onClicked: page.open(modelData)
                contentItem: RowLayout {
                    spacing: 18
                    GameCover {
                        Layout.leftMargin: 14
                        Layout.preferredWidth: 64
                        Layout.preferredHeight: 64
                        source: row.modelData.icon
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 7
                        Label {
                            Layout.fillWidth: true
                            text: row.modelData.name
                            textFormat: Text.PlainText
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                            color: Theme.text
                            elide: Text.ElideRight
                        }
                        Row {
                            spacing: 8
                            Repeater {
                                model: row.modelData.platforms || []
                                Rectangle {
                                    required property string modelData
                                    width: platformText.implicitWidth + 14
                                    height: 20
                                    radius: 6
                                    color: Theme.control
                                    Text {
                                        id: platformText
                                        anchors.centerIn: parent
                                        text: parent.modelData
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        color: Theme.secondaryText
                                    }
                                }
                            }
                            Text {
                                visible: row.modelData.lastUpdated !== undefined
                                text: row.modelData.lastUpdated !== undefined ? page.dateText(row.modelData.lastUpdated) : ""
                                anchors.verticalCenter: parent.verticalCenter
                                font.pixelSize: Theme.fontCaption
                                color: Theme.tertiaryText
                            }
                        }
                    }
                    Counts { counts: row.modelData.earned }
                    ColumnLayout {
                        Layout.preferredWidth: 110
                        Layout.maximumWidth: 110
                        Layout.leftMargin: 10
                        Layout.rightMargin: 22
                        spacing: 7
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignRight
                            elide: Text.ElideRight
                            text: qsTr("%1%").arg(row.modelData.progress)
                            font.pixelSize: Theme.fontCallout
                            font.weight: Font.DemiBold
                            color: row.modelData.progress >= 100 ? Theme.accent : Theme.text
                        }
                        Bar { Layout.fillWidth: true; value: row.modelData.progress }
                    }
                }
            }
        }
    }

    // One game's trophies
    ColumnLayout {
        anchors.fill: parent
        visible: !!page.selected && !page.loadingTrophies && page.detailFailure.length === 0 && page.trophies.length > 0
        spacing: 14

        Choice {
            id: groupControl
            objectName: "Groups"
            visible: page.groups.length > 0
            values: [""].concat(page.groups.map(part => part.id))
            model: [qsTr("All")].concat(page.groups.map(part => part.name))
            value: page.group
            onChosen: (value) => page.group = value
        }

        // How they are sorted goes under the filter where both don't fit in one row
        GridLayout {
            Layout.fillWidth: true
            columns: trophyFilterControl.implicitWidth + trophyFilterControlSort.implicitWidth + 20 <= parent.width ? 2 : 1
            rowSpacing: 10
            columnSpacing: 10
            Choice {
                id: trophyFilterControl
                objectName: "Trophies"
                values: Arrangement.trophyFilters
                model: [qsTr("All"), qsTr("Earned"), qsTr("Not earned")]
                value: page.trophyFilter
                onChosen: (value) => page.trophyFilter = value
            }
            RowLayout {
                id: trophyFilterControlSort
                Layout.alignment: parent.columns === 2 ? Qt.AlignRight : Qt.AlignLeft
                spacing: 10
                Choice {
                    objectName: "SortTrophies"
                    values: Arrangement.trophySorts
                    model: [qsTr("Default"), qsTr("Grade"), qsTr("Rarity"), qsTr("Recently earned"), qsTr("Name")]
                    value: page.trophySort
                    onChosen: (value) => page.trophySort = value
                }
                Reverse {
                    reversed: page.trophiesReversed
                    onClicked: page.trophiesReversed = !page.trophiesReversed
                }
            }
        }

        ListView {
            id: trophyList
            Layout.fillWidth: true
            Layout.fillHeight: true
            keyNavigationEnabled: false
            cacheBuffer: 1000
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: C.ScrollBar {}
            clip: true
            spacing: 8
            model: page.shownTrophies

            Label {
                anchors.centerIn: parent
                visible: page.shownTrophies.length === 0
                text: qsTr("No trophies match these choices.")
                font.pixelSize: Theme.fontBody
                color: Theme.secondaryText
            }

            delegate: ListRow {
                id: trophy
                required property var modelData
                readonly property bool secret: modelData.hidden && !modelData.earned && !page.revealed[modelData.place]
                width: ListView.view.width
                height: 88
                text: secret ? qsTr("Hidden trophy") : modelData.name
                onClicked: {
                    if (!secret)
                        return;
                    const seen = Object.assign({}, page.revealed);
                    seen[modelData.place] = true;
                    page.revealed = seen;
                }
                contentItem: RowLayout {
                    spacing: 16
                    Item {
                        Layout.leftMargin: 14
                        Layout.preferredWidth: 60
                        Layout.preferredHeight: 60
                        opacity: trophy.modelData.earned ? 1 : 0.55
                        Rectangle {
                            anchors.fill: parent
                            radius: 12
                            color: Theme.control
                            C.Icon {
                                anchors.centerIn: parent
                                name: trophy.secret ? "lock" : "trophy"
                                size: 28
                                color: trophy.secret ? Theme.secondaryText : page.gradeColours[trophy.modelData.grade]
                            }
                        }
                        GameCover {
                            anchors.fill: parent
                            placeholder: false
                            source: trophy.secret ? "" : trophy.modelData.icon
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Label {
                            Layout.fillWidth: true
                            text: trophy.text
                            textFormat: Text.PlainText
                            font.pixelSize: Theme.fontCallout + 1
                            font.weight: Font.DemiBold
                            color: trophy.modelData.earned ? Theme.text : Theme.secondaryText
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: trophy.secret ? qsTr("Press to reveal what this trophy is for.") : trophy.modelData.detail
                            font.pixelSize: Theme.fontCaption
                            color: Theme.secondaryText
                            elide: Text.ElideRight
                        }
                        RowLayout {
                            visible: !trophy.secret && !trophy.modelData.earned && trophy.modelData.target > 0
                            spacing: 10
                            Bar {
                                Layout.preferredWidth: 160
                                value: trophy.modelData.target > 0 ? 100 * trophy.modelData.progress / trophy.modelData.target : 0
                            }
                            Label {
                                text: qsTr("%1 of %2").arg(trophy.modelData.progress || 0).arg(trophy.modelData.target || 0)
                                font.pixelSize: 12
                                color: Theme.tertiaryText
                            }
                        }
                    }
                    ColumnLayout {
                        Layout.rightMargin: 4
                        spacing: 4
                        Label {
                            Layout.alignment: Qt.AlignRight
                            visible: trophy.modelData.earned
                            text: trophy.modelData.earnedAt !== undefined ? qsTr("Earned %1").arg(page.dateText(trophy.modelData.earnedAt)) : qsTr("Earned")
                            font.pixelSize: Theme.fontCaption
                            font.weight: Font.DemiBold
                            color: Theme.ready
                        }
                        Label {
                            Layout.alignment: Qt.AlignRight
                            visible: trophy.modelData.earnedRate !== undefined
                            text: qsTr("%1% of players").arg(Number(trophy.modelData.earnedRate || 0).toFixed(1))
                            font.pixelSize: Theme.fontCaption
                            color: Theme.tertiaryText
                        }
                    }
                    Grade {
                        Layout.rightMargin: 20
                        grade: trophy.modelData.grade
                        size: 28
                        opacity: trophy.modelData.earned ? 1 : 0.5
                    }
                }
            }
        }
    }
}
