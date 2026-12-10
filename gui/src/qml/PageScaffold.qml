import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// A full-window page in the app's style: the ambient backdrop, a back button, a large title and the content.
FocusScope {
    id: page
    property alias title: titleLabel.text
    property alias subtitle: subtitleLabel.text
    // Items placed at the right of the title row
    property alias actions: actionRow.data
    property int contentWidth: 1120
    default property alias content: body.data

    // Leaves the page; a page with its own levels, such as a list and its details, replaces this
    function goBack() {
        root.closeDialog();
    }

    Keys.onEscapePressed: goBack()

    AmbientBackground {
        anchors.fill: parent
        quiet: true
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 28
        anchors.bottomMargin: 24
        anchors.leftMargin: Math.max(24, (parent.width - page.contentWidth) / 2)
        anchors.rightMargin: Math.max(24, (parent.width - page.contentWidth) / 2)
        spacing: 22

        RowLayout {
            Layout.fillWidth: true
            spacing: 18
            C.GlassButton {
                id: backButton
                glyph: "‹"
                fontSize: 20
                implicitWidth: 44
                Accessible.name: qsTr("Back")
                onClicked: page.goBack()
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    id: titleLabel
                    Layout.fillWidth: true
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    color: Theme.text
                    elide: Text.ElideRight
                }
                Label {
                    id: subtitleLabel
                    Layout.fillWidth: true
                    visible: text.length > 0
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontBody
                    color: Theme.secondaryText
                }
            }
            Row {
                id: actionRow
                spacing: 10
            }
        }

        Item {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
