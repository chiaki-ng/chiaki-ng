import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// The PlayStation accounts of this profile: who is in use, changing to another, adding one, signing in again or out.
PageScaffold {
    id: page
    readonly property var accounts: Chiaki.accounts
    readonly property bool several: accounts.length > 1
    readonly property var account: accounts.find(one => one.inUse) || null
    // A sign-in can be there without an account, where its ID was never known
    readonly property bool signedIn: account ? account.state === "signedIn" : !!Chiaki.settings.psnRefreshToken
    readonly property string shownName: root.nameInUse()
    readonly property var details: Chiaki.accountDetails
    // Closed for the sign-in when that expires, unless there are others to change to
    readonly property bool needsSignIn: !several
    // Whether PlayStation is being asked for the consoles, and what came of it
    property bool refreshing: false
    property string refreshResult: ""
    title: qsTr("PlayStation Account")
    firstFocus: signedIn ? refreshButton : signInButton

    StackView.onActivated: Chiaki.loadAccountDetails()

    Connections {
        target: Chiaki
        function onAccountInUseChanged() {
            page.refreshing = false;
            page.refreshResult = "";
            Chiaki.loadAccountDetails();
        }
    }

    function askToSignOut() {
        const last = !several;
        const question = account && account.state === "idOnly" ? qsTr("Remove this account?") : last || !account ? qsTr("Sign out of PlayStation?")
            : qsTr("Sign out %1?").arg(root.accountName(account, accounts.findIndex(one => one.inUse)));
        const text = last ? qsTr("Your consoles stay registered. Playing away from home and registering without a PIN need you to sign in again.")
            : qsTr("It is taken off this device, and another of your accounts is used. Your consoles stay registered.");
        // Another account can come into use while it is asked
        const id = account ? account.id : "";
        root.showConfirmDialog(question, text, () => {
            Chiaki.signOut(id);
            if (last)
                root.closePage(page);
        }, null, null, {yes: signOutButton.text, destructive: true});
    }

    function plusText() {
        switch (details.tier) {
        case "premium": return qsTr("PlayStation Plus Premium");
        case "extra": return qsTr("PlayStation Plus Extra");
        case "essential": return qsTr("PlayStation Plus Essential");
        default: return details.plus === true ? qsTr("PlayStation Plus") : details.plus === false ? qsTr("No PlayStation Plus") : "";
        }
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: rows.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: C.ScrollBar {}

        ColumnLayout {
            id: rows
            width: scroller.width
            spacing: 18

            C.GlassPanel {
                Layout.fillWidth: true
                implicitHeight: identity.implicitHeight + 56
                radius: Theme.radiusLarge
                RowLayout {
                    id: identity
                    anchors.fill: parent
                    anchors.margins: 28
                    spacing: 24
                    AccountAvatar {
                        Layout.preferredWidth: 96
                        Layout.preferredHeight: 96
                        name: page.shownName
                        picture: page.details.avatar || (page.account ? page.account.picture : "")
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: Chiaki.settings.streamerMode ? qsTr("Name hidden in streamer mode") : page.shownName || (page.signedIn ? qsTr("Signed In") : page.account ? qsTr("PlayStation account") : qsTr("Not signed in"))
                            font.pixelSize: Theme.fontHeadline + 2
                            font.weight: Font.DemiBold
                            color: Theme.text
                            elide: Text.ElideRight
                        }
                        Rectangle {
                            visible: plusLabel.text.length > 0
                            implicitWidth: plusLabel.implicitWidth + 24
                            implicitHeight: 28
                            radius: 14
                            color: page.details.plus ? Qt.rgba(0.95, 0.76, 0.27, 0.16) : Theme.control
                            Text {
                                id: plusLabel
                                anchors.centerIn: parent
                                text: page.plusText()
                                font.pixelSize: Theme.fontCaption
                                font.weight: Font.DemiBold
                                color: page.details.plus ? "#f2c94c" : Theme.secondaryText
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: Chiaki.settings.psnAccountId.length > 0
                            text: qsTr("Account ID: %1").arg(Chiaki.settings.streamerMode ? qsTr("hidden in streamer mode") : Chiaki.settings.psnAccountId)
                            font.pixelSize: Theme.fontCaption
                            color: Theme.tertiaryText
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            Flow {
                Layout.fillWidth: true
                Layout.margins: 8
                visible: page.several
                spacing: 12
                Repeater {
                    model: page.several ? page.accounts : []
                    AccountTile {
                        required property var modelData
                        account: modelData
                        onClicked: if (!account.inUse) Chiaki.useAccount(account.id)
                    }
                }
            }

            // Trophies, games and invitations come only with a QR code sign-in
            Label {
                Layout.fillWidth: true
                visible: !Chiaki.psnPagesAvailable || !page.signedIn
                wrapMode: Text.WordWrap
                text: page.account && page.account.state === "expired" ? qsTr("PlayStation asks this account to sign in again.")
                    : page.account && page.account.state === "idOnly" ? qsTr("Only this account's ID is here, so it plays at home. Sign in to play away from home and to see its games and trophies.")
                    : !page.signedIn ? qsTr("Sign in to play away from home and to see your games and trophies.")
                    : qsTr("Sign in again with a QR code to see trophies, recently played games and invitations here.")
                font.pixelSize: Theme.fontCallout
                color: Theme.secondaryText
            }

            Flow {
                Layout.fillWidth: true
                // Room for what has the focus, which grows by up to 7 at each side
                Layout.margins: 8
                spacing: 12
                C.GlassButton {
                    id: refreshButton
                    visible: page.signedIn
                    iconName: "refresh"
                    text: page.refreshing ? qsTr("Refreshing…") : qsTr("Refresh Consoles")
                    onClicked: {
                        if (page.refreshing)
                            return;
                        page.refreshResult = "";
                        page.refreshing = true;
                        Chiaki.refreshPsnToken();
                        Chiaki.loadRecentlyPlayed(true);
                    }
                }
                C.GlassButton {
                    id: signInButton
                    iconName: "qr"
                    text: !page.signedIn && (!page.account || page.account.state === "idOnly") ? qsTr("Sign In") : qsTr("Sign In Again")
                    onClicked: root.showSignIn(false)
                }
                C.GlassButton {
                    iconName: "plus"
                    text: qsTr("Add Account")
                    onClicked: root.showAddAccount()
                }
                C.GlassButton {
                    visible: !!page.account && !page.account.hasOnlineId
                    iconName: "edit"
                    text: qsTr("Rename")
                    onClicked: root.showAccountName(page.account)
                }
                C.GlassButton {
                    id: signOutButton
                    visible: !!page.account || page.signedIn
                    destructive: true
                    iconName: "signout"
                    text: page.account && page.account.state === "idOnly" ? qsTr("Remove Account") : qsTr("Sign Out")
                    onClicked: page.askToSignOut()
                }
            }

            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.WordWrap
                text: page.refreshResult
                font.pixelSize: Theme.fontCallout
                color: Theme.secondaryText
            }
            // Both keep people apart, so it says which does what
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: page.several ? qsTr("These accounts share the settings of this profile, and each plays on the consoles registered for it. For separate settings too, use a profile of its own under Settings > Files & Logs.")
                    : qsTr("Another account you add shares the settings here, and the two change places with one press. For separate settings too, use a profile of its own under Settings > Files & Logs.")
                font.pixelSize: Theme.fontCaption
                color: Theme.tertiaryText
            }
            Connections {
                target: Chiaki
                function onPsnHostsRefreshed(answered, count) {
                    if (!page.refreshing)
                        return;
                    page.refreshing = false;
                    page.refreshResult = !answered ? qsTr("PlayStation didn't answer. Check the internet connection and try again.")
                        : count === 0 ? qsTr("PlayStation lists no PS5 on this account.")
                        : count === 1 ? qsTr("PlayStation lists 1 PS5 on this account.") : qsTr("PlayStation lists %1 PS5s on this account.").arg(count);
                }
            }
        }
    }
}
