import QtQuick

import org.streetpea.chiaking

import "../controls" as C

SettingsTab {
    id: tab

    // The connected controllers, then those that were given settings. One of each model: they share them
    readonly property var known: {
        const list = [];
        const saved = Chiaki.settings.savedControllers;
        const own = (vidpid) => saved.find((s) => s.vidpid === vidpid);
        for (const controller of Chiaki.controllers) {
            if (controller.vidpid && !list.some((c) => c.vidpid === controller.vidpid))
                list.push({vidpid: controller.vidpid, model: controller.name, connected: true,
                           title: own(controller.vidpid)?.nickname || controller.name || qsTr("Controller")});
        }
        for (const controller of saved) {
            if (!list.some((c) => c.vidpid === controller.vidpid))
                list.push({vidpid: controller.vidpid, model: controller.model, connected: false,
                           title: controller.nickname || controller.model || qsTr("Controller")});
        }
        for (const chosen of [Chiaki.settings.playerOneController].concat(Chiaki.settings.playerControllers)) {
            if (chosen && !list.some((c) => c.vidpid === chosen))
                list.push({vidpid: chosen, model: "", connected: false, title: qsTr("Controller %1").arg(chosen)});
        }
        return list;
    }

    function forgetResult() {
        reset.result = "";
    }

    function askToReset(name) {
        if (Chiaki.controllerMapper.isDefault) {
            Chiaki.controllerMappingQuit();
            reset.result = qsTr("%1 already has the buttons it came with").arg(name);
            return;
        }
        root.showConfirmDialog(qsTr("Reset %1?").arg(name), qsTr("Every button does what it did at first."), () => {
            if (Chiaki.controllerMappingInProgress) {
                Chiaki.controllerMappingReset();
                reset.result = qsTr("%1 has the buttons it came with again").arg(name);
            } else {
                reset.result = qsTr("The controller went away before it could be reset");
            }
        }, () => Chiaki.controllerMappingQuit(), () => Chiaki.controllerMappingQuit(), {yes: qsTr("Reset"), destructive: true});
    }

    SettingsSection {
        title: qsTr("Buttons")

        SettingButton {
            id: change
            title: qsTr("What each button does")
            detail: qsTr("Shows your controller and lets you give its buttons another job")
            text: qsTr("Change Controller Mapping")
            onClicked: chooser.show(false, -1, button)
        }
        SettingButton {
            id: reset
            property string result
            title: qsTr("Start over")
            detail: result || qsTr("Gives a controller the buttons it came with")
            text: qsTr("Reset Controller Mapping")
            onClicked: chooser.show(true, -1, button)
        }
        SettingCheck {
            title: qsTr("Buttons by position")
            detail: qsTr("Goes by where a button is instead of what is printed on it, for controllers with A and B the other way round")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.buttonsByPosition
            onToggled: (checked) => Chiaki.settings.buttonsByPosition = checked
        }
        SettingCheck {
            title: qsTr("Use controllers in the background")
            detail: qsTr("Buttons keep working while another window is in front")
            defaultText: qsTr("On")
            checked: Chiaki.settings.allowJoystickBackgroundEvents
            onToggled: (checked) => Chiaki.settings.allowJoystickBackgroundEvents = checked
        }
    }

    SettingsSection {
        title: qsTr("Each Controller")
        detail: qsTr("What you choose for one controller is used instead of the settings for all controllers below")

        SettingRow {
            visible: tab.known.length === 0
            title: qsTr("No controller connected")
            detail: qsTr("Connect one to give it settings of its own")
        }
        KeptRows {
            id: each
            key: "vidpid"
            list: tab.known
            SettingButton {
                required property string rowKey
                readonly property var modelData: each.entries[rowKey]
                title: modelData.title
                detail: modelData.connected ? qsTr("Connected") : qsTr("Not connected")
                text: qsTr("Controller Settings")
                button.Accessible.name: qsTr("Settings for %1").arg(modelData.title)
                onClicked: root.showControllerSettingsDialog(modelData.vidpid, modelData.model)
            }
        }
        SettingCombo {
            readonly property var choices: [{vidpid: "", title: qsTr("Every controller")}].concat(tab.known)
            title: qsTr("Player one")
            detail: qsTr("While the chosen controller is connected, the others don't play")
            defaultText: qsTr("Every controller")
            model: choices.map((c) => c.title)
            currentIndex: Math.max(0, choices.findIndex((c) => c.vidpid === Chiaki.settings.playerOneController))
            onActivated: (index) => Chiaki.settings.playerOneController = choices[index].vidpid
        }
    }

    SettingsSection {
        title: qsTr("More Players")
        detail: qsTr("Up to three others can join in the stream menu under Players. A controller chosen here is kept for its player. The console sends haptics only to player 1's controller")

        Repeater {
            model: 3
            SettingCombo {
                required property int index
                readonly property var choices: [{vidpid: "", title: qsTr("First available controller")}].concat(tab.known)
                title: qsTr("Player %1 plays with").arg(index + 2)
                defaultText: qsTr("First available controller")
                model: choices.map((c) => c.title)
                currentIndex: Math.max(0, choices.findIndex((c) => c.vidpid === Chiaki.settings.playerControllers[index]))
                onActivated: (choice) => Chiaki.settings.setPlayerController(index + 1, choices[choice].vidpid)
            }
        }
    }

    SettingsSection {
        title: qsTr("Each Player's Buttons")
        detail: qsTr("A player can have buttons of their own in the stream, on top of what the controller's mapping does. The app's menus keep the controller's buttons")

        Repeater {
            id: playerButtons
            model: 4
            SettingButton {
                required property int index
                readonly property bool own: Chiaki.settings.playerOwnButtons[index] ?? false
                title: index === 0 ? qsTr("Player one") : qsTr("Player %1").arg(index + 1)
                detail: own ? qsTr("Has buttons of their own") : qsTr("Uses the controller's buttons")
                text: qsTr("Change Buttons")
                onClicked: chooser.show(false, index, button)
            }
        }
    }

    SettingsSection {
        title: qsTr("Sticks of All Controllers")

        SettingCombo {
            readonly property var percents: [0, 5, 8, 12, 15, 20, 25, 30]
            title: qsTr("Dead zone")
            detail: qsTr("Ignores small movements near the middle, for sticks that drift")
            defaultText: qsTr("Off")
            model: percents.map((p) => p ? qsTr("%1%").arg(p) : qsTr("Off"))
            currentIndex: Math.max(0, percents.indexOf(Chiaki.settings.stickDeadZone))
            onActivated: (index) => Chiaki.settings.stickDeadZone = percents[index]
        }
        SettingCheck {
            title: qsTr("Invert the right stick")
            detail: qsTr("Up looks down and down looks up")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.invertRightStick
            onToggled: (checked) => Chiaki.settings.invertRightStick = checked
        }
        SettingCheck {
            title: qsTr("Swap the sticks")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.swapSticks
            onToggled: (checked) => Chiaki.settings.swapSticks = checked
        }
    }

    SettingsSection {
        title: qsTr("Touchpad of All Controllers")

        SettingCheck {
            title: qsTr("Touchpad click only")
            detail: qsTr("Turns off the touchpad except for clicks: no swipes or touches. A click still says where on the touchpad it was. For games that take any touch as a click, such as GTA VI")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.dropTouchesUnlessClicked
            onToggled: (checked) => Chiaki.settings.dropTouchesUnlessClicked = checked
        }
        SettingCombo {
            title: qsTr("Tap to click")
            detail: qsTr("On a touch screen, a quick tap clicks the touchpad there and a long press holds the click. Automatic: only while the controller can't click the touchpad itself, so a resting finger doesn't click by mistake")
            defaultText: qsTr("Automatic")
            model: [qsTr("Automatic"), qsTr("Always"), qsTr("Off")]
            currentIndex: Chiaki.settings.touchpadTapClicks
            onActivated: (index) => Chiaki.settings.touchpadTapClicks = index
        }
    }

    SettingsSection {
        title: qsTr("Vibration and Light of All Controllers")

        SettingCombo {
            title: qsTr("Rumble haptics")
            detail: qsTr("How strong a controller without haptics rumbles when the game uses them")
            defaultText: qsTr("Normal")
            model: [qsTr("Off"), qsTr("Very Weak"), qsTr("Weak"), qsTr("Normal"), qsTr("Strong"), qsTr("Very Strong")]
            currentIndex: Chiaki.settings.rumbleHapticsIntensity
            onActivated: (index) => Chiaki.settings.rumbleHapticsIntensity = index
        }
        SettingSlider {
            title: qsTr("True haptics strength")
            detail: qsTr("Compared with what is set on the console")
            defaultText: "100%"
            from: 0
            to: 2
            stepSize: 0.1
            value: Chiaki.settings.hapticOverride
            valueText: qsTr("%1%").arg((value * 100).toFixed(0))
            onMoved: (value) => Chiaki.settings.hapticOverride = value
        }
        SettingCombo {
            readonly property var colors: [-1, 0x0050ff, 0xff2020, 0x20d040, 0xff40a0, 0x8a40ff, 0xff8000, 0x00d0e0, 0xffffff, 0]
            title: qsTr("Light bar")
            defaultText: qsTr("Follow the game")
            model: [qsTr("Follow the game"), qsTr("Blue"), qsTr("Red"), qsTr("Green"), qsTr("Pink"), qsTr("Purple"), qsTr("Orange"), qsTr("Cyan"), qsTr("White"), qsTr("Off")]
            currentIndex: Math.max(0, colors.indexOf(Chiaki.settings.lightBarColor))
            onActivated: (index) => Chiaki.settings.lightBarColor = colors[index]
        }
    }

    SettingsSection {
        title: qsTr("Motion and Touch Without the Hardware")
        detail: qsTr("For controllers without motion sensors or a touchpad")

        SettingCombo {
            title: qsTr("Right stick as gyro")
            detail: qsTr("The right stick tilts the controller, to aim in games that use motion. Automatic: while the button below is held, if the controller has no motion sensors")
            defaultText: qsTr("Automatic")
            model: [qsTr("Automatic"), qsTr("Off"), qsTr("While held"), qsTr("Always")]
            currentIndex: Chiaki.settings.stickGyroMode
            onActivated: (index) => Chiaki.settings.stickGyroMode = index
        }
        ShortcutRow {
            visible: Chiaki.settings.stickGyroMode === 0 || Chiaki.settings.stickGyroMode === 2
            title: qsTr("Hold for gyro")
            defaultText: qsTr("R3")
            buttonCount: 1
            setting: "stickGyroButton"
        }
        ShortcutRow {
            title: qsTr("Hold for touchpad")
            detail: qsTr("While held, the right stick moves a finger on the touchpad and pressing the stick in clicks there; a quick press clicks the touchpad. Only on controllers without one, where Back (View) is the touchpad button")
            defaultText: qsTr("Touchpad")
            buttonCount: 1
            setting: "stickTouchButton"
        }
        SettingCheck {
            title: qsTr("D-pad as touchpad")
            detail: qsTr("The buttons below switch the D-pad between its own job and swiping. Hold for touchpad does the same with the right stick, more precisely")
            defaultText: qsTr("Off")
            checked: Chiaki.settings.dpadTouchEnabled
            onToggled: (checked) => Chiaki.settings.dpadTouchEnabled = checked
        }
        SettingSlider {
            visible: Chiaki.settings.dpadTouchEnabled
            title: qsTr("Swipe length")
            detail: qsTr("How far one press moves the finger")
            defaultText: qsTr("0.3 mm")
            from: 1
            to: 1079
            stepSize: 10
            value: Chiaki.settings.dpadTouchIncrement
            valueText: qsTr("%1 mm").arg(value / 100)
            onMoved: (value) => Chiaki.settings.dpadTouchIncrement = value
        }
        ShortcutRow {
            visible: Chiaki.settings.dpadTouchEnabled
            below: true
            title: qsTr("Switch the D-pad with")
            defaultText: qsTr("L1 + R1 + D-Pad Up")
            setting: "dpadTouchShortcut"
        }
    }

    CaptureDialog {
        id: chooser
        property bool resetting: false
        // Whose own buttons are changed, from 0 for player one, or -1 for the controller's
        property int seat: -1
        // The button that opened it, which gets the focus back
        property Item origin: null
        // answered: a controller was chosen, so that closing doesn't end its mapping
        title: resetting ? qsTr("Reset Controller Mapping") : qsTr("Choose a Controller")
        seconds: 15
        message: resetting ? qsTr("Press any button on the controller that should get its first buttons back. You are asked before anything changes.")
            : seat >= 0 ? qsTr("Press any button on the controller player %1 plays with. It shows their buttons.").arg(seat + 1)
            : qsTr("Press any button on the controller you want to change.")

        function show(reset, player, from) {
            resetting = reset;
            seat = player;
            origin = from;
            tab.forgetResult();
            open();
        }
        onOpened: {
            if (seat >= 0)
                Chiaki.beginPlayerMapping(seat);
            else
                Chiaki.beginControllerMapping(resetting);
        }
        onClosed: {
            if (!answered) {
                Chiaki.controllerMappingQuit();
                chooser.origin?.forceActiveFocus(Qt.TabFocusReason);
            }
        }
        // A controller's own press chooses it
        onKeyReleased: (event) => {
            if (event.key === Qt.Key_Escape && !fromController(event))
                close();
        }
    }

    Timer {
        // Lets the press that chose the controller end
        id: openTimer
        interval: 100
        onTriggered: {
            chooser.answered = true;
            chooser.close();
            chooser.origin?.forceActiveFocus(Qt.TabFocusReason);
            if (chooser.resetting)
                tab.askToReset(Chiaki.currentControllerType);
            else
                root.showControllerMappingDialog();
        }
    }

    C.MessageDialog {
        id: steam
        title: qsTr("Steam Has This Controller")
        text: qsTr("Change its buttons in Steam, or turn Steam Input off for it and try again.")
        firstButton: steamButton
        C.GlassButton {
            id: steamButton
            prominent: true
            implicitHeight: 48
            implicitWidth: 120
            text: qsTr("OK")
            onClicked: steam.close()
        }
    }

    Connections {
        target: Chiaki

        function onControllerMappingInProgressChanged() {
            if (Chiaki.controllerMappingInProgress && chooser.visible)
                openTimer.start();
        }
        function onControllerMappingSteamControllerSelected() {
            chooser.answered = true;
            chooser.close();
            steam.restoreFocusItem = chooser.origin;
            steam.open();
        }
    }
}
