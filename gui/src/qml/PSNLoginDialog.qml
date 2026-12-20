import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Finds the account ID that goes with an online ID, for registering without signing in
PageScaffold {
    id: page
    property var callback: null
    property bool looking: false
    title: qsTr("Find Your Account ID")
    subtitle: qsTr("Works only while your privacy settings let anyone find you in a search.")
    firstFocus: username

    Keys.onMenuPressed: lookUp()

    function lookUp() {
        const name = username.text.trim();
        if (!name || looking)
            return;
        looking = true;
        row.problem = "";
        const request = new XMLHttpRequest();
        request.onreadystatechange = () => {
            if (request.readyState !== XMLHttpRequest.DONE || !page)
                return;
            looking = false;
            let answer = {};
            try {
                answer = JSON.parse(request.response);
            } catch (error) {
                // No answer, or a page in its place
            }
            if (answer["encoded_id"]) {
                callback(answer["encoded_id"]);
                root.closePage(page);
            } else {
                row.problem = answer["error"] ? qsTr("That didn't work: %1").arg(answer["error"]) : qsTr("The search didn't answer. Try again later.");
            }
        };
        request.open("GET", "https://psn.flipscreen.games/search.php?username=%1".arg(encodeURIComponent(name)));
        request.send();
    }

    SettingRow {
        id: row
        anchors.left: parent.left
        anchors.right: parent.right
        title: qsTr("Online ID")
        note: qsTr("The name others see. It is sent to psn.flipscreen.games, which isn't part of chiaki-ng.")
        C.TextField {
            id: username
            Layout.fillWidth: true
            echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
            navigate: page.mover.move
            onAccepted: page.lookUp()
        }
    }

    footer: C.GlassButton {
        prominent: true
        implicitHeight: 48
        iconName: "search"
        text: page.looking ? qsTr("Looking…") : qsTr("Look Up")
        enabled: username.text.trim().length > 0
        onClicked: page.lookUp()
    }
}
