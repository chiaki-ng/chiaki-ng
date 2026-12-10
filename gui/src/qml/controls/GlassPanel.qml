import QtQuick

import org.streetpea.chiaking

// A rounded, slightly see-through card with a faint light edge.
Rectangle {
    property bool raised: false
    property bool highlighted: false
    radius: Theme.radiusLarge
    color: raised ? Theme.panelRaised : Theme.panel
    border.width: highlighted ? 1.5 : 1
    border.color: highlighted ? Theme.focusRing : Theme.edge
}
