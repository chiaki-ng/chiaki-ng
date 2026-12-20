import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The games played recently on one PS5. Pressing one starts it on the console and streams it.
Column {
    id: shelf
    required property string key
    required property var page
    readonly property var host: (page.byKey[key] || ({ host: ({}) })).host
    // The first one is left out where the console's card offers to continue it
    property bool skipFirst: false
    readonly property var titles: page.recentOn(host).slice(skipFirst ? 1 : 0)
    // Kept apart from the hosts, which are made again all the time, so the tiles stay
    readonly property string signature: titles.map(title => title.titleId).join(" ")
    property var shown: []
    onSignatureChanged: shown = titles
    readonly property int side: 148
    visible: shown.length > 0
    spacing: 14

    Label {
        textFormat: Text.PlainText
        text: qsTr("Recently played on %1").arg(root.shownName(shelf.host.name, shelf.host.ps5))
        width: parent.width
        elide: Text.ElideRight
        font.pixelSize: 20
        font.weight: Font.DemiBold
        color: Theme.text
    }

    // Ends with the cards above, but for the ring around the first and the last tile
    Item {
        width: parent.width
        height: row.height + 20
        Flickable {
            x: -6
            width: parent.width + 12
            height: parent.height
            contentWidth: row.width + 12
            contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            Row {
                id: row
                x: 6
                // Room to rise
                y: 14
                spacing: 18
                Repeater {
                    model: shelf.shown
                    delegate: AbstractButton {
                        id: tile
                        required property var modelData
                        readonly property string step: shelf.page.titleStep(shelf.host.mac, modelData.titleId)
                        width: shelf.side
                        height: shelf.side + 38 + detail.height
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus
                        text: modelData.name
                        Keys.onReturnPressed: clicked()
                        onClicked: shelf.page.startTitle(shelf.key, modelData.titleId)

                        background: Item {}
                        contentItem: Item {
                            GameCover {
                                id: cover
                                width: shelf.side
                                height: shelf.side
                                radius: 14
                                source: tile.modelData.cover
                                scale: tile.visualFocus ? Theme.growth(width, height) : tile.hovered ? 1.035 : 1
                                y: lifted ? -6 : 0
                                readonly property bool lifted: tile.visualFocus || tile.hovered
                                Behavior on scale { SpringAnimation { spring: 5; damping: 0.4; epsilon: 0.001 } }
                                Behavior on y { SpringAnimation { spring: 5; damping: 0.4; epsilon: 0.1 } }
                                Rectangle {
                                    anchors.fill: parent
                                    anchors.margins: tile.visualFocus ? -1 : 0
                                    radius: 14
                                    color: tile.visualFocus ? Theme.focusFill : "transparent"
                                    border.width: tile.visualFocus ? 2 : 0
                                    border.color: Theme.accent
                                }
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 52; height: 52; radius: 26
                                    color: Theme.accent
                                    opacity: tile.visualFocus || tile.hovered || tile.step === "starting" ? 1 : 0
                                    visible: opacity > 0
                                    Behavior on opacity { NumberAnimation { duration: Theme.motionFast } }
                                    C.Icon {
                                        anchors.centerIn: parent
                                        name: tile.step === "starting" ? "clock" : "play"
                                        size: 26
                                        color: Theme.accentText
                                    }
                                }
                            }
                            Text {
                                id: titleText
                                y: shelf.side + 12
                                width: parent.width
                                text: tile.modelData.name
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.pixelSize: Theme.fontCallout
                                font.weight: Font.DemiBold
                                color: Theme.text
                            }
                            Text {
                                id: detail
                                anchors.top: titleText.bottom
                                anchors.topMargin: 2
                                width: parent.width
                                text: tile.step === "starting" ? qsTr("Starting…") : tile.step === "failed" ? shelf.page.titleError : shelf.page.relativeDay(tile.modelData.lastPlayed)
                                textFormat: Text.PlainText
                                wrapMode: tile.step === "failed" ? Text.WordWrap : Text.NoWrap
                                maximumLineCount: tile.step === "failed" ? 4 : 1
                                elide: Text.ElideRight
                                font.pixelSize: Theme.fontCaption
                                color: tile.step === "failed" ? Theme.danger : Theme.secondaryText
                            }
                        }
                    }
                }
            }
        }
    }
}
