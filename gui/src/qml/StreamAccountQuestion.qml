import QtQuick
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C
import "settings" as S

// Asks which account a new player joins a PS5 with, and says why some can't be chosen.
FocusScope {
    id: question
    property int seat: 1
    property var accounts: []
    property int maximumWidth: 640
    property int maximumHeight: 700
    signal answered(string id)
    signal rejected()

    implicitWidth: Math.min(640, maximumWidth)
    implicitHeight: Math.min(maximumHeight, page.height + 48)

    // The seat after it can ask next, in the same place
    onSeatChanged: if (activeFocus) Qt.callLater(focusInitialItem)

    function focusInitialItem() {
        for (let i = 0; i < tiles.count; ++i) {
            if (tiles.itemAt(i)?.enabled) {
                tiles.itemAt(i).forceActiveFocus(Qt.TabFocusReason);
                return;
            }
        }
        cancelButton.forceActiveFocus(Qt.TabFocusReason);
    }

    function note(account) {
        switch (account.state) {
        case "host": return qsTr("Player 1");
        case "seated": return qsTr("Player %1").arg(account.seat + 1);
        case "unrecognised": return qsTr("Not on this PS5");
        }
        return "";
    }

    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Escape)
            rejected();
        else if ([Qt.Key_Up, Qt.Key_Down, Qt.Key_Left, Qt.Key_Right].includes(event.key))
            mover.move(event.key);
        // Nothing behind a question may react
        event.accepted = true;
    }

    C.FocusMover {
        id: mover
        area: page
        scope: question
        preferred: cancelButton
    }

    C.GlassPanel {
        anchors.fill: parent
        raised: true
        radius: Theme.radiusModal
    }

    Flickable {
        anchors {
            fill: parent
            margins: 24
        }
        contentHeight: page.height
        clip: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: page
            width: parent.width
            spacing: 8

            Text {
                width: parent.width
                text: qsTr("Who's playing as Player %1?").arg(question.seat + 1)
                font.pixelSize: Theme.fontHeadline
                font.weight: Font.DemiBold
                color: Theme.text
                wrapMode: Text.WordWrap
            }
            Text {
                width: parent.width
                text: question.accounts.some(account => account.state !== "host") ? qsTr("The account must also be a user on this PS5")
                    : qsTr("No other account is known yet. They come from your PlayStation sign-in and from the consoles you registered.")
                font.pixelSize: Theme.fontCallout
                color: Theme.secondaryText
                wrapMode: Text.WordWrap
            }

            Grid {
                id: grid
                width: parent.width
                topPadding: 10
                bottomPadding: 6
                columns: Math.max(1, Math.floor((width + spacing) / (150 + spacing)))
                spacing: 12
                S.KeptRows {
                    id: tiles
                    key: "id"
                    list: question.accounts
                    delegate: AbstractButton {
                        id: tile
                        required property string rowKey
                        required property int index
                        readonly property var account: tiles.entries[rowKey] ?? {id: "", name: "", state: "available", seat: -1}
                        readonly property string remark: question.note(account)
                        // So that they can be told apart without their names
                        text: Chiaki.settings.streamerMode ? qsTr("Account %1").arg(index + 1) : account.name
                        width: (grid.width - (grid.columns - 1) * grid.spacing) / grid.columns
                        height: 136
                        enabled: account.state === "available"
                        opacity: enabled ? 1 : 0.5
                        focusPolicy: Qt.StrongFocus
                        hoverEnabled: true
                        onClicked: question.answered(account.id)
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        background: Rectangle {
                            radius: Theme.radiusMedium
                            color: tile.visualFocus ? Theme.controlFocus : tile.hovered ? Theme.controlHover : Theme.control
                            border.width: tile.visualFocus ? 2.5 : 1
                            border.color: tile.visualFocus ? Theme.accent : Theme.edge
                        }
                        contentItem: Item {
                            Column {
                                anchors.centerIn: parent
                                width: parent.width - 8
                                spacing: 6
                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: 50
                                    height: 50
                                    radius: 25
                                    color: Theme.controlHover
                                    Text {
                                        anchors.centerIn: parent
                                        visible: !Chiaki.settings.streamerMode
                                        text: tile.account.name.charAt(0).toUpperCase()
                                        textFormat: Text.PlainText
                                        font.pixelSize: 22
                                        font.weight: Font.DemiBold
                                        color: Theme.text
                                    }
                                    C.Icon {
                                        anchors.centerIn: parent
                                        visible: Chiaki.settings.streamerMode
                                        name: "person"
                                        size: 24
                                    }
                                }
                                Text {
                                    width: parent.width
                                    horizontalAlignment: Text.AlignHCenter
                                    text: tile.text
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.pixelSize: Theme.fontCallout
                                    font.weight: Font.DemiBold
                                    color: Theme.text
                                }
                                Text {
                                    width: parent.width
                                    visible: text.length > 0
                                    horizontalAlignment: Text.AlignHCenter
                                    text: tile.remark
                                    elide: Text.ElideRight
                                    font.pixelSize: Theme.fontCaption
                                    color: tile.account.state === "unrecognised" ? Theme.danger : Theme.secondaryText
                                }
                            }
                        }
                    }
                }
            }

            C.GlassButton {
                id: cancelButton
                width: parent.width
                text: qsTr("Cancel")
                onClicked: question.rejected()
            }
        }
    }
}
