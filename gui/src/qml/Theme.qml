pragma Singleton

import QtQuick

// The colours, shapes and motion shared by every screen.
QtObject {
    // Brand
    readonly property color accent: "#cddc28"
    readonly property color accentText: "#162d50"
    readonly property color slate: "#29597a"

    // Surfaces
    readonly property color base: "#0e1621"
    readonly property color text: "#f2f5f7"
    readonly property color secondaryText: Qt.rgba(0.95, 0.96, 0.97, 0.62)
    readonly property color tertiaryText: Qt.rgba(0.95, 0.96, 0.97, 0.4)
    // Glass panels: a dark, slightly see-through fill with a faint light edge
    readonly property color panel: Qt.rgba(0.07, 0.1, 0.15, 0.78)
    readonly property color panelRaised: Qt.rgba(0.1, 0.14, 0.2, 0.86)
    readonly property color control: Qt.rgba(1, 1, 1, 0.08)
    readonly property color controlHover: Qt.rgba(1, 1, 1, 0.14)
    readonly property color edge: Qt.rgba(1, 1, 1, 0.12)
    readonly property color edgeHover: Qt.rgba(1, 1, 1, 0.2)
    // The focused control, as everywhere: the accent over it, a ring and a little growth
    readonly property color focusFill: Qt.rgba(0.804, 0.863, 0.157, 0.16)
    readonly property color controlFocus: Qt.rgba(0.862, 0.903, 0.406, 0.23)
    function growth(width, height) {
        // Large controls grow by no more than this many pixels
        return Math.min(1.055, 1 + 14 / Math.max(1, width, height));
    }
    readonly property color selection: Qt.rgba(0.8, 0.86, 0.16, 0.22)
    readonly property color focusRing: Qt.rgba(0.8, 0.86, 0.16, 0.5)

    // Status
    readonly property color ready: "#73eb2e"
    readonly property color resting: "#f2b84a"
    readonly property color away: Qt.rgba(0.95, 0.96, 0.97, 0.4)
    readonly property color danger: "#ef6f6c"
    // Behind the text of a button that can't be taken back
    readonly property color dangerFill: "#c2403d"
    readonly property color warning: "#f39a3d"
    // Dialogs that float over a screen
    readonly property color sheet: "#18222f"

    // Dimming behind sheets
    readonly property color dimLight: Qt.rgba(0, 0, 0, 0.16)
    readonly property color dimMedium: Qt.rgba(0, 0, 0, 0.32)
    readonly property color dimHeavy: Qt.rgba(0, 0, 0, 0.55)

    // Corner radii
    readonly property int radiusSmall: 12
    readonly property int radiusMedium: 18
    readonly property int radiusLarge: 24
    readonly property int radiusModal: 28

    // Type sizes, in pixels
    readonly property int fontTitle: 40
    readonly property int fontHeadline: 26
    readonly property int fontBody: 17
    readonly property int fontCallout: 15
    readonly property int fontCaption: 13

    // Motion
    readonly property int motion: 280
    readonly property int motionFast: 120

    // The widest a page's column gets, and what is left beside it
    readonly property int pageWidth: 1120
    function pageMargin(width) {
        return Math.max(28, Math.round((width - pageWidth) / 2));
    }
}
