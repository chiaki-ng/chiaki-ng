import QtQuick

import org.streetpea.chiaking

// Moves focus between a page's controls by where they are on the screen, keeps the focused one in view, and
// finds the nearest one left when it goes away. A control inside an item with "focusGroup: true", such as a
// card, moves within it first; coming from outside lands on its "focusEntry" when it has one.
Item {
    id: mover
    // Where the controls are, and the focus scope around them
    required property Item area
    required property Item scope
    // Where focus goes when there is no last control
    property Item preferred
    property Item lastStop
    readonly property Item focused: Window.activeFocusItem

    // Where the last control was inside the item it scrolls with, to find the nearest one when it's gone
    property Item lastContainer
    property rect lastRect

    function isStop(item) {
        return !!item && item.visible && item.enabled && item.activeFocusOnTab && item.width > 0 && item.height > 0;
    }

    function contains(item) {
        for (let p = item; p; p = p.parent) {
            if (p === area)
                return true;
        }
        return false;
    }

    function stops(from = area, found = []) {
        for (const child of from.children) {
            if (!child.visible || !child.enabled)
                continue;
            if (isStop(child))
                found.push(child);
            else
                stops(child, found);
        }
        return found;
    }

    function groupOf(item) {
        for (let p = item.parent; p && p !== area; p = p.parent) {
            if (p.focusGroup === true)
                return p;
        }
        return null;
    }

    // The view that scrolls a control up and down
    function scrollerOf(item) {
        for (let p = item.parent; p && p !== scope; p = p.parent) {
            if (p.flick && p.contentY !== undefined && p.contentHeight > p.height)
                return p;
        }
        return null;
    }

    function rectOf(item, container = area) {
        return item.mapToItem(container, 0, 0, item.width, item.height);
    }

    function gap(a, aSize, b, bSize) {
        return Math.max(0, b - (a + aSize), a - (b + bSize));
    }

    // The best of boxes ({ rect }) in a direction from a rectangle; near says which of a row to take
    function pick(from, boxes, key, near) {
        const vertical = key === Qt.Key_Up || key === Qt.Key_Down;
        const forward = key === Qt.Key_Down || key === Qt.Key_Right;
        const start = r => vertical ? r.y : r.x;
        const length = r => vertical ? r.height : r.width;
        // How far a box begins beyond the edge being left; overlapping by up to half still counts as beyond
        const distance = r => forward ? start(r) - (start(from) + length(from)) : start(from) - (start(r) + length(r));
        let beyond = boxes.filter(box => distance(box.rect) >= -Math.min(length(from), length(box.rect)) / 2);
        if (!vertical)
            beyond = beyond.filter(box => gap(from.y, from.height, box.rect.y, box.rect.height) < 12);
        if (beyond.length === 0)
            return null;
        if (!vertical)
            return beyond.reduce((best, box) => {
                const d = distance(box.rect) - distance(best.rect);
                return d < -4 || (Math.abs(d) <= 4 && Math.abs(middleY(box.rect) - middleY(near)) < Math.abs(middleY(best.rect) - middleY(near))) ? box : best;
            });
        // Up and Down go to the nearest row, then to what is under or over the control, the one starting closest to it
        const nearest = beyond.reduce((best, box) => distance(box.rect) < distance(best.rect) ? box : best);
        const row = beyond.filter(box => distance(box.rect) < distance(nearest.rect) + nearest.rect.height / 2);
        const aside = r => gap(near.x, near.width, r.x, r.width) * 10000 + Math.abs(r.x - near.x);
        return row.reduce((best, box) => aside(box.rect) < aside(best.rect) ? box : best);
    }

    function middleY(rect) {
        return rect.y + rect.height / 2;
    }

    // Moves focus from the focused control; false when there is nothing that way
    function move(key) {
        const from = focused;
        if (!from || !contains(from) || !isStop(from))
            return restore();
        const group = groupOf(from);
        const here = rectOf(from);
        const others = stops().filter(stop => stop !== from);
        if (group) {
            const inside = pick(here, others.filter(stop => groupOf(stop) === group).map(stop => ({ item: stop, rect: rectOf(stop) })), key, here);
            if (inside)
                return take(inside.item);
        }
        const boxes = [];
        for (const stop of others) {
            const around = groupOf(stop);
            if (!around)
                boxes.push({ item: stop, rect: rectOf(stop) });
            else if (around !== group && !boxes.some(box => box.group === around))
                boxes.push({ group: around, rect: rectOf(around) });
        }
        const start = group ? rectOf(group) : here;
        // What scrolls with the control comes first: while it moves, a button beside the scrolling part can be
        // nearer for a moment
        const view = key === Qt.Key_Up || key === Qt.Key_Down ? scrollerOf(from) : null;
        const next = (view && pick(start, boxes.filter(box => scrollerOf(box.item ?? box.group) === view), key, here))
            || pick(start, boxes, key, here);
        if (!next)
            return false;
        return take(next.item ?? enter(next.group, others, here));
    }

    function enter(group, all, from) {
        if (isStop(group.focusEntry))
            return group.focusEntry;
        return closest(all.filter(stop => groupOf(stop) === group), from, area);
    }

    function closest(items, rect, container) {
        const distance = item => {
            const r = rectOf(item, container);
            return Math.hypot(gap(r.x, r.width, rect.x, rect.width), gap(r.y, r.height, rect.y, rect.height) * 3)
                + Math.hypot(r.x + r.width / 2 - rect.x - rect.width / 2, middleY(r) - middleY(rect)) / 100;
        };
        return items.length === 0 ? null : items.reduce((best, item) => distance(item) < distance(best) ? item : best);
    }

    function take(item) {
        if (!item)
            return false;
        item.forceActiveFocus(Qt.TabFocusReason);
        return true;
    }

    // Back to the control that had focus last, or the nearest one left, or else the one given
    function restore(preferred = mover.preferred) {
        if (isStop(lastStop) && contains(lastStop))
            return take(lastStop);
        const all = stops();
        if (lastContainer && lastRect.width > 0 && all.length > 0)
            return take(closest(all, lastRect, lastContainer));
        // A group, such as a row of choices, has its own place to start
        const first = preferred && preferred.focusGroup === true ? preferred.focusEntry : preferred;
        return take(isStop(first) ? first : all[0]);
    }

    // Forgets the last control, for a page that replaces what it shows
    function forget() {
        lastStop = null;
        lastContainer = null;
    }

    onFocusedChanged: {
        if (!focused)
            return;
        if (lost()) {
            recovery.restart();
        } else if (contains(focused) && isStop(focused)) {
            lastStop = focused;
            let container = focused.parent;
            while (container !== area && !(container.parent && container.parent.contentItem === container && container.parent.flick))
                container = container.parent;
            lastContainer = container;
            lastRect = rectOf(focused, container);
            // Once what is new on the page has been laid out
            Qt.callLater(revealFocused);
        }
    }

    // Whether focus is somewhere on the page where it does nothing: on an item that was hidden, or on a list
    function lost() {
        if (focused === scope)
            return true;
        if (!focused || !contains(focused))
            return false;
        for (let p = focused; p && p !== area; p = p.parent) {
            if (isStop(p))
                return false;
        }
        return true;
    }

    // Hiding an item leaves it the focus
    Connections {
        target: mover.focused
        ignoreUnknownSignals: true
        function onVisibleChanged() { recovery.restart(); }
        function onEnabledChanged() { recovery.restart(); }
    }

    // Waits for what replaces the lost control to be placed
    Timer {
        id: recovery
        interval: 30
        onTriggered: {
            if (mover.lost())
                mover.restore();
        }
    }

    // Scrolls every view around a control, showing all of its group where that fits
    function reveal(item) {
        for (let view = item.parent; view && view !== scope; view = view.parent) {
            if (!view.flick || view.contentY === undefined)
                continue;
            const group = groupOf(item);
            const box = group && group.height + 48 <= view.height && contains(group) && groupInside(group, view) ? group : item;
            const rect = rectOf(box, view.contentItem);
            scroll(scrollY, view, "contentY", rect.y, rect.height, view.height, view.contentHeight, view.originY);
            scroll(scrollX, view, "contentX", rect.x, rect.width, view.width, view.contentWidth, view.originX);
        }
    }

    function revealFocused() {
        if (focused && contains(focused) && isStop(focused))
            reveal(focused);
    }

    function groupInside(group, view) {
        for (let p = group.parent; p; p = p.parent) {
            if (p === view)
                return true;
        }
        return false;
    }

    function scroll(animation, view, property, start, size, shown, total, origin) {
        const margin = Math.min(24, Math.max(0, (shown - size) / 2));
        const at = animation.running && animation.target === view ? animation.to : view[property];
        let to = at;
        // What fits needs no scrolling, but may still be scrolled from when it was longer
        if (total <= shown)
            to = origin;
        else if (start - margin < at)
            // Back to the very top, with the page's title, where that still shows the control
            to = start + size + margin <= origin + shown ? origin : start - margin;
        else if (start + size + margin > at + shown)
            to = start + size + margin - shown;
        to = Math.max(origin, Math.min(to, origin + total - shown));
        if (Math.abs(to - at) < 1)
            return;
        animation.stop();
        animation.target = view;
        animation.property = property;
        animation.to = to;
        animation.start();
    }

    readonly property bool scrolling: scrollY.running || scrollX.running
    // For a view that is about to be moved itself
    function still() {
        scrollY.stop();
        scrollX.stop();
    }

    NumberAnimation { id: scrollY; duration: 180; easing.type: Easing.OutCubic }
    NumberAnimation { id: scrollX; duration: 180; easing.type: Easing.OutCubic }
}
