import QtQuick

import org.streetpea.chiaking

SettingsTab {
    id: tab
    readonly property bool signedIn: !!(Chiaki.settings.psnRefreshToken && Chiaki.settings.psnAuthToken && Chiaki.settings.psnAuthTokenExpiry && Chiaki.settings.psnAccountId)

    SettingsSection {
        title: qsTr("PlayStation Account")

        SettingButton {
            visible: !tab.signedIn
            title: qsTr("Not signed in")
            detail: qsTr("Signing in finds your consoles over the internet and shows your games, friends and trophies")
            text: qsTr("Login to PSN")
            onClicked: root.showSignIn(false)
        }
        SettingButton {
            visible: tab.signedIn
            title: qsTr("Signed in")
            detail: qsTr("Takes the sign-in off this device")
            text: qsTr("Clear PSN Token")
            button.destructive: true
            onClicked: root.showConfirmDialog(qsTr("Sign Out"), qsTr("Are you sure you want to take the sign-in off this device?"), () => Chiaki.signOut())
        }
    }

    SettingsSection {
        title: qsTr("Connecting Over the Internet")

        SettingButton {
            id: nat
            property bool checking: false
            property string result
            title: qsTr("NAT type")
            detail: checking ? qsTr("Checking...") : result.length ? result : qsTr("Says how likely your network lets a connection through")
            text: qsTr("Check")
            onClicked: {
                // Stays enabled, as a disabled button would lose the focus
                if (checking)
                    return;
                checking = true;
                result = "";
                Chiaki.checkNatType();
            }
            Connections {
                target: Chiaki
                function onNatTypeChecked(result) {
                    nat.checking = false;
                    nat.result = result;
                }
            }
        }
        SettingCheck {
            title: qsTr("Guess ports")
            detail: qsTr("For networks that give every connection another port. Try it when connecting fails")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.portGuessingEnabled
            onToggled: (checked) => Chiaki.settings.portGuessingEnabled = checked
        }
        SettingSlider {
            enabled: Chiaki.settings.portGuessingEnabled
            title: qsTr("Ports to guess")
            defaultText: "75"
            from: 0
            to: 75
            stepSize: 1
            value: Chiaki.settings.portGuessCount
            onMoved: (value) => Chiaki.settings.portGuessCount = value
        }
        SettingSlider {
            enabled: Chiaki.settings.portGuessingEnabled
            title: qsTr("Sockets to guess with")
            detail: qsTr("More finds a way sooner, but some routers can't take many")
            defaultText: "250"
            from: 0
            to: 500
            stepSize: 10
            value: Chiaki.settings.portGuessSocketCount
            onMoved: (value) => Chiaki.settings.portGuessSocketCount = value
        }
    }
}
