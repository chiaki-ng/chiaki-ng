import QtQuick

import org.streetpea.chiaking

import "settings" as S

// One tab of a picture settings dialog, with rows as on the settings screen
S.SettingsTab {
    id: page
    default property alias rows: section.rows
    // Nothing in it applies to what is chosen elsewhere
    property bool empty: false

    S.SettingsSection {
        id: section
        visible: !page.empty
    }

    Text {
        visible: page.empty
        activeFocusOnTab: true
        width: parent?.width ?? 0
        topPadding: 60
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: qsTr("There is nothing to set here for the chosen function")
        font.pixelSize: Theme.fontBody
        color: Theme.secondaryText
    }
}
