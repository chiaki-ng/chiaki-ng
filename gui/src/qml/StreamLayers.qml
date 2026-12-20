import QtQuick

import org.streetpea.chiaking

// The one owner of what is over the stream: the layer on top has the focus, and the game has the
// input only while none is open. Nothing else over a stream may hold the input or move the focus.
QtObject {
    id: layers
    required property Item view
    // Whether the stream's screen is up at all
    property bool active: false
    // A StreamLayer, which names this type itself: Qt 6.9 doesn't load two types that name each other
    property QtObject top: null
    property var all: []
    property int opened: 0
    property bool held: false

    onActiveChanged: update()

    function add(layer) {
        all.push(layer);
        if (layer.open)
            change(layer);
    }

    function change(layer) {
        if (layer.open)
            layer.order = ++opened;
        else
            layer.remembered = null;
        // Several can change together, and their items have to follow first
        Qt.callLater(update);
    }

    // The window forgets who holds the input with every session
    function sessionChanged() {
        held = false;
        hold();
    }

    function hold() {
        const wanted = active && top !== null;
        if (wanted === held)
            return;
        held = wanted;
        if (wanted)
            Chiaki.window.grabInput();
        else
            Chiaki.window.releaseInput();
    }

    function update() {
        let next = null;
        for (const layer of all)
            if (layer.open && (!next || layer.rank > next.rank || (layer.rank === next.rank && layer.order > next.order)))
                next = layer;
        if (next !== top) {
            if (top && top.open)
                top.remembered = focusIn(top);
            // Takes the focus from the old one, as only the one on top is enabled
            top = next;
            hold();
            focusTop();
        } else {
            hold();
        }
        Chiaki.window.requestOverlayUpdate();
    }

    function focusIn(layer) {
        const window = layer.window || view.hostWindow;
        const focused = window ? window.activeFocusItem : null;
        for (let item = focused; item; item = item.parent)
            if (item === layer.scope)
                return focused === layer.scope ? null : focused;
        return null;
    }

    function focusTop() {
        if (!active)
            return;
        // The window this is drawn in is never shown; the app's shows its picture
        if (view.useSeparateMenuWindow)
            (top && top.window ? top.window : Chiaki.window).requestActivate();
        if (!top) {
            view.forceActiveFocus();
            return;
        }
        const item = top.remembered;
        top.remembered = null;
        if (item && item.visible && item.enabled)
            item.forceActiveFocus(Qt.TabFocusReason);
        else
            top.focusInitial();
    }
}
