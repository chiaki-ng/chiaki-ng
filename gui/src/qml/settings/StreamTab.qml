import QtQuick

import org.streetpea.chiaking

import "../controls" as C

SettingsTab {
    SettingsSection {
        SettingRow {
            id: consoleRow
            title: qsTr("Console")
            detail: qsTr("Each kind of console has its own quality")

            C.SegmentedControl {
                id: consoles
                model: [qsTr("PS5"), qsTr("PS4")]
                Keys.onUpPressed: (event) => consoleRow.handleKey(consoles, event)
                Keys.onDownPressed: (event) => consoleRow.handleKey(consoles, event)
            }
        }
    }
    StreamSection {
        title: qsTr("At Home")
        detail: qsTr("When the console is on the same network")
        ps5: consoles.currentIndex === 0
        local: true
    }
    StreamSection {
        title: qsTr("Away From Home")
        detail: qsTr("When you connect over the internet")
        ps5: consoles.currentIndex === 0
        local: false
    }
}
