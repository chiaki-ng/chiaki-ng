import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "controls" as C

// Signs in to PlayStation with a web browser: with the one in the app where there is one, or else step by step
// with the user's own, whose last address holds the sign-in.
PageScaffold {
    id: page
    readonly property bool signsIn: true
    // The saved sign-in stopped working and has to be renewed
    property bool expired: false
    // For another account, so the app's browser must not go on with the last one's
    property bool adding: false
    // Called once it has worked
    property var signedIn: null
    property bool succeeded: false
    // Who was there before, and what came of the sign-in
    property var before
    property string result
    Component.onCompleted: before = root.accountsNow()
    property int attempts: 0
    // On these the page opens in the user's own browser
    readonly property bool ownBrowser: Qt.platform.os === "linux" || Qt.platform.os === "osx" || !webHost.web
    property bool outside: ownBrowser
    property string link
    title: expired ? qsTr("Sign In Again") : qsTr("Sign In With a Browser")
    subtitle: expired ? qsTr("Your PlayStation sign-in expired.")
        : adding && outside ? qsTr("Use a private window, or sign out of PlayStation there first. Otherwise the browser can go on with the account it knows.") : ""
    firstFocus: outside ? openButton : outsideButton

    Keys.onMenuPressed: if (outside) signIn(address.text.trim())

    // Nothing of the sign-in stays behind in the app's browser
    property bool closing: false
    function goBack() {
        if (!webHost.web) {
            root.closePage(page);
            return;
        }
        closing = true;
        if (!succeeded)
            Chiaki.clearCookies(webHost.web.profile);
        webHost.web.profile.clearHttpCache();
    }

    function openOutside() {
        link = Chiaki.openPsnLink();
        copyLink();
    }

    function copyLink() {
        copier.selectAll();
        copier.copy();
    }

    function signIn(url) {
        if (!url || progress.visible)
            return;
        progress.log = [];
        progress.done = false;
        progress.restoreFocusItem = outside ? address : outsideButton;
        progress.open();
        const attempt = ++attempts;
        Chiaki.initPsnAuth(url, (message, ok, done, accountId) => {
            if (ok)
                Chiaki.settings.remotePlayAsk = false;
            // It can end after the page was left
            if (!progress)
                return;
            // A cancelled one doesn't end the one after it, unless it worked
            if (attempt !== attempts && !ok)
                return;
            if (message)
                progress.log = progress.log.concat([message.replace(/^\[\w\] /, "")]);
            if (!done)
                return;
            page.succeeded = ok;
            if (ok)
                page.result = root.signedInText(page.before, page.adding, accountId);
            progress.done = true;
            // The question was closed, but it worked all the same
            if (ok && !progress.visible)
                page.finish();
        });
    }

    function finish() {
        if (signedIn)
            signedIn();
        goBack();
    }

    TextEdit {
        id: copier
        visible: false
        text: page.link
    }

    // The steps in the user's own browser
    Flickable {
        id: scroller
        anchors.fill: parent
        visible: page.outside
        contentHeight: rows.height
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: C.ScrollBar {}

        ColumnLayout {
            id: rows
            width: scroller.width
            spacing: 14

            SettingRow {
                title: qsTr("1. Open the sign-in page")
                note: qsTr("If no browser opens, copy the link and open it in any browser.")
                C.GlassButton {
                    id: openButton
                    prominent: address.text.length === 0
                    iconName: "globe"
                    text: qsTr("Open in Browser")
                    onClicked: page.openOutside()
                }
                C.GlassButton {
                    text: qsTr("Copy Link")
                    onClicked: {
                        if (!page.link)
                            page.link = Chiaki.psnLoginUrl().toString();
                        page.copyLink();
                    }
                }
            }

            SettingRow {
                title: qsTr("2. Sign in to PlayStation there")
                note: qsTr("At the end the page is empty but for the word \"redirect\". Copy its whole address from the top of the browser.")
            }

            SettingRow {
                title: qsTr("3. Paste the address here")
                note: qsTr("It is used only for this sign-in.")
                C.TextField {
                    id: address
                    objectName: "Address"
                    Layout.fillWidth: true
                    echoMode: Chiaki.settings.streamerMode ? TextInput.Password : TextInput.Normal
                    navigate: page.mover.move
                    onAccepted: page.signIn(text.trim())
                }
                C.GlassButton {
                    text: qsTr("Paste")
                    onClicked: {
                        address.readOnly = false;
                        address.clear();
                        address.paste();
                        address.readOnly = true;
                    }
                }
            }
        }
    }

    footer: [
        C.GlassButton {
            id: outsideButton
            visible: !page.outside
            text: qsTr("Use Another Browser")
            implicitHeight: 48
            onClicked: {
                page.outside = true;
                page.mover.take(openButton);
            }
        },
        C.GlassButton {
            visible: !page.outside
            text: qsTr("Start Over")
            implicitHeight: 48
            onClicked: {
                Chiaki.clearCookies(webHost.web.profile);
                webHost.web.profile.clearHttpCache();
            }
        },
        C.GlassButton {
            visible: page.outside
            prominent: true
            implicitHeight: 48
            iconName: "check"
            text: qsTr("Sign In")
            enabled: address.text.trim().length > 0
            onClicked: page.signIn(address.text.trim())
        }
    ]

    C.MessageDialog {
        id: progress
        property var log: []
        property bool done: false
        title: !done ? qsTr("Signing In") : page.succeeded ? qsTr("Signed In") : qsTr("The sign-in didn't work")
        text: !done ? qsTr("This can take a moment.") : page.succeeded ? page.result : log.slice(-3).join("\n")
        firstButton: closeButton
        // A failure goes back to the address, to correct it
        onClosed: {
            if (page.succeeded)
                page.finish();
            else if (done && !page.outside)
                webHost.web.url = Chiaki.psnLoginUrl();
        }
        C.GlassButton {
            id: closeButton
            prominent: progress.done
            implicitHeight: 48
            implicitWidth: 120
            text: !progress.done ? qsTr("Cancel") : page.succeeded ? qsTr("Done") : qsTr("Back")
            onClicked: progress.close()
        }
    }

    Item {
        id: webHost
        property Item web: null
        anchors.fill: parent
        visible: !page.outside
        Component.onCompleted: {
            if (Qt.platform.os === "linux" || Qt.platform.os === "osx")
                return;
            try {
                web = Qt.createQmlObject("
                import QtWebEngine
                import QtQuick.Controls
                import org.streetpea.chiaking
                WebEngineView {
                    profile {
                        offTheRecord: false
                        storageName: 'psn-token'
                        onClearHttpCacheCompleted: {
                            if (page.closing)
                                root.closePage(page);
                            else
                                webHost.web.url = Chiaki.psnLoginUrl();
                        }
                    }
                    settings {
                        // Load larger touch icons
                        touchIconsEnabled: true
                        localContentCanAccessRemoteUrls: true
                    }

                    onContextMenuRequested: (request) => request.accepted = true;
                    onNavigationRequested: (request) => {
                        if (Chiaki.checkPsnRedirectURL(request.url)) {
                            page.signIn(request.url);
                            request.reject();
                        }
                        else
                            request.accept();
                    }
                    onCertificateError: console.error(error.description);
                }", webHost, "webView");
                Chiaki.setWebEngineHints(web.profile);
                if (page.adding) {
                    Chiaki.clearCookies(web.profile);
                    web.profile.clearHttpCache();
                } else {
                    web.url = Chiaki.psnLoginUrl();
                }
                web.anchors.fill = webHost;
            } catch (error) {
                console.error("Create webengine view failed with error:" + error);
            }
        }
    }
}
