import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

// One tab of the settings: sections under each other, scrolled so that the focused control is seen
Flickable {
    id: tab
    default property alias sections: column.data
    readonly property bool settingsTab: true

    clip: true
    contentWidth: width
    contentHeight: column.height + 48
    flickableDirection: Flickable.VerticalFlick
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {
        policy: tab.contentHeight > tab.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
    }

    Behavior on contentY {
        enabled: !tab.moving
        NumberAnimation { duration: Theme.motionFast; easing.type: Easing.OutCubic }
    }

    Column {
        id: column
        x: Math.round((parent.width - width) / 2)
        y: 8
        width: Math.min(tab.width - 56, 1080)
        spacing: 26
    }

    Connections {
        target: tab.visible ? tab.Window.window : null
        function onActiveFocusItemChanged() {
            const item = tab.Window.window.activeFocusItem;
            tab.show(item);
            if (tab.lost(item))
                Qt.callLater(tab.recover);
            else if (tab.holds(item))
                tab.focusedAt = item.mapToItem(column, item.width / 2, item.height / 2);
        }
    }

    // Where the focus was last, for when the control that has it goes away
    property point focusedAt: Qt.point(0, 0)

    function holds(item) {
        while (item && item !== column)
            item = item.parent;
        return !!item;
    }

    function lost(item) {
        if (!item || holds(item))
            return !item || !item.visible || !item.enabled;
        for (let outer = tab; outer; outer = outer.parent) {
            if (outer === item)
                return true;
        }
        return false;
    }

    // To the control that is now nearest to where the focus was
    function recover() {
        if (!visible || !lost(Window.window?.activeFocusItem))
            return;
        const layOut = (item) => {
            for (const child of item.children)
                layOut(child);
            item.forceLayout?.();
        };
        layOut(column);
        let best = null;
        let bestScore = Infinity;
        for (const item of stops()) {
            const at = item.mapToItem(column, item.width / 2, item.height / 2);
            const score = Math.abs(at.y - focusedAt.y) * 10 + Math.abs(at.x - focusedAt.x);
            if (score < bestScore) {
                bestScore = score;
                best = item;
            }
        }
        best?.forceActiveFocus(Qt.TabFocusReason);
    }

    function stops() {
        const found = [];
        const walk = (item) => {
            if (!item.visible || !item.enabled)
                return;
            if (item.activeFocusOnTab) {
                found.push(item);
                return;
            }
            for (const child of item.children)
                walk(child);
        };
        walk(column);
        return found;
    }

    function enter() {
        contentY = 0;
        const list = stops();
        (list.length ? list[0] : tab).forceActiveFocus(Qt.TabFocusReason);
    }

    function limit(y) {
        return Math.max(0, Math.min(Math.max(0, contentHeight - height), y));
    }

    function show(item) {
        let owner = item;
        while (owner && owner !== column)
            owner = owner.parent;
        if (!item || !owner)
            return;
        // The whole row, and some of what is around it
        while (item.parent && !item.settingRow && item.parent !== column)
            item = item.parent;
        const list = stops();
        if (list.length && list[0].activeFocus) {
            contentY = 0;
            return;
        }
        const top = item.mapToItem(contentItem, 0, 0).y - 64;
        const bottom = top + item.height + 112;
        if (top < contentY)
            contentY = limit(top);
        else if (bottom > contentY + height)
            contentY = limit(bottom - height);
    }

    // To the nearest control that way; past the last one the text that is left scrolls into view
    function move(from, dx, dy) {
        const centre = (item) => item.mapToItem(column, item.width / 2, item.height / 2);
        const start = centre(from);
        let best = null;
        let bestScore = Infinity;
        for (const item of stops()) {
            if (item === from)
                continue;
            const at = centre(item);
            const along = dx ? (at.x - start.x) * dx : (at.y - start.y) * dy;
            const across = dx ? Math.abs(at.y - start.y) : Math.abs(at.x - start.x);
            if (along < 4 || (dx && across > 24) || (dy && along < 20))
                continue;
            const score = dx ? along : along * 10 + across;
            if (score < bestScore) {
                bestScore = score;
                best = item;
            }
        }
        if (best)
            best.forceActiveFocus(Qt.TabFocusReason);
        else if (dy)
            contentY = limit(dy > 0 ? contentHeight : 0);
    }
}
