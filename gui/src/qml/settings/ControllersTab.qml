import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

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
        const one = Chiaki.settings.playerOneController;
        if (one && !list.some((c) => c.vidpid === one))
            list.push({vidpid: one, model: "", connected: false, title: qsTr("Controller %1").arg(one)});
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
        root.showConfirmDialog(qsTr("Reset Controller Mapping"), qsTr("Do you want every button of this controller to do what it did at first?\n%1").arg(name), () => {
            if (Chiaki.controllerMappingInProgress) {
                Chiaki.controllerMappingReset();
                reset.result = qsTr("%1 has the buttons it came with again").arg(name);
            } else {
                reset.result = qsTr("The controller went away before it could be reset");
            }
        }, () => Chiaki.controllerMappingQuit(), () => Chiaki.controllerMappingQuit());
    }

    SettingsSection {
        title: qsTr("Buttons")

        SettingButton {
            id: change
            title: qsTr("What each button does")
            detail: qsTr("Shows your controller and lets you give its buttons another job")
            text: qsTr("Change Controller Mapping")
            onClicked: chooser.show(false)
        }
        SettingButton {
            id: reset
            property string result
            title: qsTr("Start over")
            detail: result || qsTr("Gives a controller the buttons it came with")
            text: qsTr("Reset Controller Mapping")
            onClicked: chooser.show(true)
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
            detail: qsTr("While held, the right stick moves a finger on the touchpad. Only on controllers without one")
            defaultText: qsTr("Not Used")
            buttonCount: 1
            setting: "stickTouchButton"
        }
        SettingCheck {
            title: qsTr("D-pad as touchpad")
            detail: qsTr("The buttons below switch the D-pad between its own job and swiping")
            defaultText: qsTr("On")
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
        // Whether a controller answered, so that closing doesn't end its mapping
        property bool answered: false
        title: resetting ? qsTr("Reset Controller Mapping") : qsTr("Controller Capture")
        seconds: 15
        message: resetting ? qsTr("Press any button on the controller that should get its first buttons back. You are asked before anything changes.")
            : qsTr("Choose the controller by pressing any button on the controller")

        function show(reset) {
            resetting = reset;
            tab.forgetResult();
            answered = false;
            open();
        }
        onOpened: Chiaki.beginControllerMapping(resetting)
        onClosed: {
            if (!answered) {
                Chiaki.controllerMappingQuit();
                (resetting ? reset : change).button.forceActiveFocus(Qt.TabFocusReason);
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
            if (chooser.resetting) {
                reset.button.forceActiveFocus(Qt.TabFocusReason);
                tab.askToReset(Chiaki.currentControllerType);
            } else {
                change.button.forceActiveFocus(Qt.TabFocusReason);
                root.showControllerMappingDialog();
            }
        }
    }

    Dialog {
        id: steam
        Material.background: "#18222f"
        parent: Overlay.overlay
        x: Math.round((root.width - width) / 2)
        y: Math.round((root.height - height) / 2)
        width: 620
        title: qsTr("Controller Managed by Steam")
        modal: true
        standardButtons: Dialog.Close
        closePolicy: Popup.NoAutoClose
        Overlay.modal: Rectangle { color: Theme.dimHeavy }
        onOpened: steamLabel.forceActiveFocus(Qt.TabFocusReason)
        onClosed: {
            steamLabel.focus = false;
            (chooser.resetting ? reset : change).button.forceActiveFocus(Qt.TabFocusReason);
        }

        Label {
            id: steamLabel
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("This controller is managed by Steam.\nPlease use Steam to map controller or disable Steam Input for the controller before mapping here.")
            Keys.onReturnPressed: steam.close()
            Keys.onEscapePressed: steam.close()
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
            steam.open();
        }
    }
}
