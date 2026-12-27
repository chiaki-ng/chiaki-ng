# Controller Configuration

## Configuring Steam Deck Controller Profile

!!! Tip
    If you created the Steam Shortcut through the menu, it automatically adds the correct chiaki4deck+ mic controller profile for you on Steam Deck.

Get all of the shortcuts mapped to Steam Deck controls. Start by going to the `chiaki-ng` game menu and selecting the controller layout to configure controller options.

=== "Game Mode"

    ![Chiaki Game Mode Controller](images/ChiakiHomepageFinished.png)

=== "Desktop Mode"

    ![Chiaki Desktop Mode Controller](images/ChooseControllerLayout.png)

### Retrieving chiaki-ng Controller Layouts when Using An Alternate Game Name [Most Users Can Skip This]

???- Tip "Only If You Didn't Use `chiaki-ng` As the Name of the Game in Steam [Click to Open Me]"

    1. Change the name of your game (i.e., `Playstation Launcher Thingamajig`) temporarily to `chiaki-ng`

        1. Open the properties menu of `Playstation Launcher Thingamajig` (whatever you called it) by hitting the options button when selecting the game or the gear icon on the game page and selecting `Properties...` from the menu that pops up.

            ![Open Properties](images/OpenProperties.png)

        2. Change the game name to `chiaki-ng`

            ![Game Name Change](images/GameNameChange.jpg)

    2. Get the controller layout from the `COMMUNITY LAYOUTS` via the normal process.

        1. Click the current layout box (it says: *Browse Community Layouts for games without official controller support* underneath it).

        2. Move to the `COMMUNITY LAYOUTS` tab and select `chiaki4deck+ mic` by `gmoney23`

            ![Default controller](images/StreetpeaChiaki4deckLayout.png)

    3. Export the layout as a `Personal Save`

        1. Click the gear icon and select `Export Layout` as the option

            ![Export Layout](images/ExportLayout.jpg)

        2. Save the layout as a `New Personal Save`

            ![New Personal Save](images/NewPersonalSave.jpg)

    4. Change your game name to whatever you would like

        1. Go back into the properties menu for the game

        2. Change your game name back to what you wanted

            ![Game Name Change](images/PlayStationLauncherThingamajig.png)

    5. Choose the desired layout which is now available for your differently named game

        1. Click on your current layout

        2. Select the saved community layout from the `YOUR LAYOUTS` tab

            ![Personal Layout Select](images/PersonalLayoutSelect.jpg)

    6. Play with the layout

    !!! Info "Getting Steam Controls for Non-Steam Games"

        An interesting aside is that you can exploit this same process to get the official controller layout for a game that has a Steam version but you added as a non-Steam game. In that instance, you would be changing the game name to the Steam App ID for that game which you can find by searching [SteamDB here](https://steamdb.info/apps/){target="_blank" rel="noopener"} among other ways (i.e., looking at the # in the URL of the game on the Steam Store).

### Default Controller Profile

The easiest way to configure all of the necessary shortcuts for `chiaki-ng` is to copy the profile I have created in the `COMMUNITY LAYOUTS` tab.

1. Click the current layout box (it says: *Browse Community Layouts for games without official controller support* underneath it).

2. Move to the `COMMUNITY LAYOUTS` tab and select `chiaki4deck+ mic` by `gmoney23` (the `chiaki4deck+` layout was from before the toggle mic mute button mapping to the L4 back button was added and the original `chiaki4deck` layout was from before touchpad mapping to the trackpad and touchscreen was added)

    ![Default controller](images/StreetpeaChiaki4deckLayout.png)

#### Default `chiaki-ng` Layout Mapping Full View

![Steam Deck Full Control View](images/ControlsFullView.png)

#### Default `chiaki-ng` Layout Touchscreen Mapping

![TouchScreen Native Global Option](images/TouchScreenNative.jpg)

Use native gestures and swiping the touchscreen to perform touchpad actions. Please keep in mind that the touchscreen is mapping to the PlayStation touchpad (that is what the PlayStation console / games expect) so it behaves like a touchpad (i.e., cursor position moves based on your gesture relative to the current cursor position instead of snapping to your finger location). This is important to note for games with a cursor such as *Chicory: A Colorful Tale* as it can seem weird when using a touchscreen but is actually correct / desired in this case.

With `Tap to click` in Settings->Controllers, a quick tap on the touchscreen clicks the touchpad where you tapped, and a long press holds the click until you lift your finger. A finger that moves only touches, and so do two fingers. `Automatic` clicks only while your controller can't click the touchpad itself, so a resting finger doesn't click by mistake. The Steam Deck's controls can, so choose `Always` there to click with the touchscreen.

!!! Note "Games with Region-Based Touchpad Click"

    For games that separate the PlayStation touchpad into regions, tap the part of the touchscreen that matches the part of the touchpad you want to click, such as the left side for a left touchpad click.

#### Default `chiaki-ng` Layout Trackpad Mapping

![Steam Deck TrackPad Mapping](images/TrackpadControls.jpg)

I have mapped the left trackpad as the PlayStation button and the right trackpad as the PlayStation controller touchpad (press for touchpad click and swipe for touchpad gestures). This essentially works the exact same way as when you're playing with the DualSense of DualShock4 touchpad. You touch/swipe for gestures and click for touchpad click.

The touchpad gestures are mapped using a mouse region with left mouse click on touch (i.e., simulates holding down the ++left-button++ while moving a mouse) and the touchpad click is mapped to ++t++.

!!! Note "Right Click Works too"

    Clicking the mouse ++right-button++ instead of the ++t++ key would have the same effect.

#### Default `chiaki-ng` Layout Back Button Mapping

![Steam Deck Back Button Mapping](images/BackButtons.png)

I have mapped `L4` to toggle mic mute, `L5` to end session (++ctrl+q++), `R4` to zoom (++ctrl+z++), and `R5` to stretch (++ctrl+s++).

#### Default `chiaki-ng` Layout Gyro Mapping

I have also mapped gyro controls `As joystick`. Whenever you touch the right joystick, you can move the Steam Deck to aim / control the right stick (usually mapped to camera control) with motion (gyro) controls. You can use this on its own or for small adjustments to larger camera movements made by directly moving the right joystick. You can always change this by choosing to edit the layout and going into the gyro settings. 

!!! Info "Native Gyro for Steam Deck"

    Gyro is also directly mapped under the hood for the Steam Deck controller. Thus, when you play a game that has native gyro controls, those will work without needing to do anything in your control mapping via Steam Input. When you are playing a game with native gyro support, you may want to change the gyro mapping from `As joystick` to `None` so that gyro only maps to gyro in the game (i.e., you don't move the camera while trying to move a paintbrush using native gyro).

    Of course, you could leave the right stick mapping on (so that it maps to both gyro and right joystick), if that is truly what you want.

## Standard Controller Mappings

You can create your own controller profile by mapping the relevant buttons in Steam or using the [controller mapper](#change-controller-mapping) to map your controller's button to the PlayStation controller buttons. The [special button mappings](#special-button-mappings-you-need-to-assign-these-yourself) (functions not assigned to the controller by default) [set these] and the [standard button mappings](#standard-button-mappings-these-directly-map-and-dont-need-to-be-specifically-set) (controls that directly map and are thus assigned by default) [no need to set these unless you prefer different mappings] are listed in tables below for your convenience.

### Special Button Mappings (You need to assign these yourself)

!!! Warning "MacOS Commands not Controls"

    For Macos shortcuts replace ++ctrl++ with ++cmd++ for all sequences below.

| Function | Button | Description                                                                 |
| ---------|--------|-----------------------------------------------------------------------------|
| `Quit`   |  ++ctrl+q++ | Close `chiaki-ng` cleanly, putting console in rest mode if desired  |
| `Zoom`   |  ++ctrl+z++ | Toggle between zoom (zoomed in to eliminate borders, cutting off edge of screen) and non-zoom (black borders) |
| `Stretch`| ++ctrl+s++  | Toggle between stretch (stretched to eliminate borders, distorting aspect ratio of image), and non-stretch (black borders with default aspect ratio) |
| `Full Screen` | ++f11++ / `Double Click` | Toggle between full screen and regular mode (Note: Double click for fullscreen toggle needs to be enabled in video settings.)|
| `PlayStation Button`| ++esc++ | The PlayStation / home button as it normally functions on a PlayStation controller |
| `Share Button` | ++f++ | The Share button on the PS5 controller used for taking screenshots, videos, etc. stored on your PS5 and uploaded to the PlayStation app on your phone if you so choose. |
| `Touchpad Click` | ++t++, mouse ++right-button++, tapping the touchscreen (with `Tap to click`) | These actions will all result in a touchpad click. For games that separate the touchpad into multiple regions, they work in conjunction with either the current mouse location (location of finger on Steam Deck trackpad) or where you tapped the touchscreen to delineate which region you are using (most games just have one region for touchpad click though). |
| `Touchpad Motion` | `Touchscreen touch`, mouse ++left-button++ ++plus++ Mouse Movement (i.e., `drag action` / mouse region touch). | Maps to the PlayStation touchpad (since that's what PlayStation games / the remote streaming console expect). This means that the "cursor" (if one is defined for the game like in *Chicory: A Colorful Tale*) moves according to your gestures but does not snap/follow your fingers' locations (i.e., it behaves like a touchpad as it should).|
| `Toggle Mic Mute` | ++ctrl+m++ | The toggle microphone mute on and off button on the PlayStation controller. |
| `Stream Menu` | ++ctrl+o++, `L1+R1+L3+R3` on the controller, or the `Stream Menu` button that shows when you move the mouse to the top edge | This brings up the [stream menu](#stream-menu). |

!!! Tip "Two Button Shortcuts"

    If you want to create a shortcut that includes 2 buttons like ++ctrl+q++, add the first key (i.e., ++ctrl++) and then click the gear icon to the right of the added command (i.e., ++ctrl++) and select `Add sub command`. Finally, fill in the new blank rectangle that appears with the desired second key (i.e., ++q++)

    ![Sub command](images/SubCommandMenu.jpg) 

### Using Steam Deck Controller Touchscreen in Your Custom Controller Profile

In order to use the Steam Deck touchscreen as a touchscreen instead of a mouse in Game Mode, you need to enable `Touchscreen Native Support` for it in controller options (this is done for you in the default `chiaki-ng` layout `chiaki4deck+ mic`). For your custom controller profile, do the following:

1. Edit your controller layout and scroll down to the `Action Sets` tab (on the left menu). 
    
2.  Click the gear icon to the right of the given action set (i.e., `Default`). 

    ![TouchScreen Native Global Option](images/TouchScreenNative.jpg)
        
3. Select `Add Always-On command`. 

    ![Always On Option](images/AddAlwaysOnOption.jpg)

4. Move to the `SYSTEM` tab (use `R1` to switch tabs) and select `Touchscreen Native Support` from the commands.

5. Your `Action Sets` tab should now look like the following:

    ![TouchScreen Native Global Option](images/TouchScreenNative.jpg)

### Gyro Controls

Gryo directly maps for games that support it (i.e., Concrete genie, Astro's Playroom, The Last of Us, Ghost of Tsushima, etc.) for the Steam Deck controller (using native interface since SDL doesn't support motion or trackpad controls for Steam virtual controllers) as well as attached controllers that SDL supports with an accelerometer and gyro (i.e., DualSense, DualShock 4, etc.). For this to work, do the following based on your controller:

- Steam Deck (works out of the box, nothing needed)
- DualSense, DualShock4 or other controller with gyro + accelerometer supported by SDL
    - disable Steam Input for the controller following [Using a DualSense and/or DualShock4 Controller with `chiaki-ng`](#using-a-dualsense-andor-dualshock4-controller-with-chiaki-ng) below

Additionally, you can use gyro controls for camera options with any game by mapping gyro `As joystick` and adding a condition for when it's used (i.e., `On` with a condition of `right joystick touch`) in the gyro settings for `chiaki-ng`. I have done this in the [default `chiaki-ng` control setting](#default-chiaki-ng-layout-mapping-full-view) and you can do it in your custom control scheme. However, when playing games that have native gyro support (such as Concrete Genie or The Last of Us) you will most likely want to change the gyro mapping from `As joystick` to `None` so that gyro only maps to gyro in the game (i.e., you don't make your camera move when you're trying to shake your flashlight, etc.).

### Haptics and Adaptive Triggers

PlayStation 5 haptics are mapped for both the DualSense controller and the Steam Deck controller and adaptive triggers are mapped for the DualSense controller (usb or bluetooth). A DualSense plays haptics over usb, and also over bluetooth in builds that have it, such as the Flatpak and the AppImage.

Other controllers rumble when the game uses haptics. Choose how strongly with `Rumble haptics` in Settings->Controllers. `True haptics strength` is for controllers with haptics.

If you are using a DualSense controller in Game mode on the Steam Deck or via Steam, you will also need to disable Steam Input for the controller when it's first plugged in following the "Turning off Steam Input" tab [here](#enabling-chiaki-ng-to-work-with-dualsense-dualshock-4){target="_blank" rel="noopener"}.
Haptics and adaptive triggers (DualSense only) will work in games that support them when streaming from a PlayStation 5. If the DualSense is plugged in via USB (either initially or plugged in during a gaming session), haptics will be directed to it. If you are using the Steam Deck and don't have a DualSense plugged in, haptics will be directed to it and played via the trackpads.

### Microphone

Unmute microphone with either ++ctrl+m++ or the mic button on the PlayStation controller. (This is set to `L4` in the default chiaki4deck+ mic controller layout.) Then, use the microphone as normal. You can choose your microphone in the Steam Deck settings as well as choosing between audio inputs in the `Audio, Wi-Fi` tab of the chiaki-ng settings.

!!! Note "Bluetooth headset microphones don't work on Steam Deck by default"

    The Steam Deck does not currently support microphones over bluetooth by default so you will need to either use a hardwired headset or the Steam Deck microphone unless you change your Steam Deck settings to enable bluetooth headset support (it is currently experimental and turned off by default due to a noticeable drop in audio quality). Thus, it's advised to use either a hardwired headset or the internal microphone. If you really want to use a bluetooth headset and can live with the drop in audio quality see [How to enable bluetooth headset modes on Steam Deck](https://steamdecki.org/Steam_Deck/Wireless/Bluetooth#Enabling_More_Codecs_and_Enabling_Headsets){target="_blank" rel="noopener"}.

### Standard Button Mappings (These directly map and don't need to be specifically set)

| Function         | Button                  |
|------------------| ------------------------|
| `right joystick` | `right joystick`        |
| `left joystick`  | `left joystick`         |
| `dpad up`        | `dpad up`               |
| `dpad left`      | `dpad left`             |
| `dpad down`      | `dpad down`             |
| `dpad right`     | `dpad right`            |
| `start button`   | `option button`         |
| `triangle`       | `Y button`              |
| `square`         | `X button`              |
| `cross`          | `A button`              |
| `circle`         | `B button`              |
| `R1`             | `R1`                    |
| `R2`             | `R2`                    |
| `R3`             | `R3` (right-stick click)|
| `L1`             | `L1`                    |
| `L2`             | `L2`                    |
| `L3`             | `L3` (left-stick click) |
| `switch between dpad modes` | `L1+R1+dpad up`      |
| `stream menu`    | `L1+R1+L3+R3`           |
| `gyro with the right stick` (controllers without motion sensors) | hold `R3` |

## Stream Menu

The stream menu lets you change the picture, colors, sound and stream settings while you play, [invite friends](configuration.md#messages-friends-and-alerts) to your game, shows how good the connection is (such as your current Mbps) and lets you disconnect. Open it in one of these ways:

- Controller: press `L1+R1+L3+R3` together. Choose other buttons or turn this off under `During a Stream` in Settings->General.
- Keyboard: ++ctrl+o++ (++cmd+o++ on a Mac)
- Mouse: move it to the top edge of the picture and click on the `Stream Menu` button that shows up there

## Playing Together

Up to three others can join you in a game that supports local multiplayer, each with a controller connected to this computer. Until someone joins, every connected controller plays as you.

1. Open the [stream menu](#stream-menu) and go to the `Players` tab
2. Choose `Add player` and then the controller (or the keyboard) that the new player uses. While that list is open, pressing ++"Options"++ on the new player's controller chooses it as well.
3. Say who is playing:
    - On a PS5, choose the player's account. It has to be a user on that console too. If the user has a login passcode, enter it with the new player's controller.
    - On a PS4, the new player picks their user on the TV with their own controller

Everyone then has their own buttons, sticks, motion, touchpad, rumble, trigger effects and light bar color, and [the settings for their controller](#settings-for-each-controller), which you can also open with `Controls` in the `Players` tab. The microphone and the shortcuts stay yours, and while you have a controller only yours can use the menus. The console sends haptics in full only for your controller; the others play them as rumble. If you and another player both have the same model of DualSense on a cable, yours plays them as rumble too, since `chiaki-ng` can't tell the two apart.

- `Change controller` gives a player another controller. If someone else has it, the two trade.
- `Remove` ends their turn, and their controller is free for the next player
- When a controller disconnects, its player leaves the game. Once it is back, `chiaki-ng` asks who uses it. If it is connected a second way too, such as by cable and Bluetooth, and its player has pressed a few buttons, they go on when one of the two disconnects.
- While others play, `chiaki-ng` asks about each controller that you connect, and pressing ++"Options"++ on a free one joins as the next player. Those that were connected before the first player joined play as you until you add a player with them.
- To keep a controller for one player, choose it under `More Players` in Settings->Controllers

If the connection drops for a moment, the players join again by themselves. After you disconnect, or restart the stream with other settings, add them again.

### Each Player's Buttons

In Settings->Controllers, `Each Player's Buttons` has a `Change Buttons` row for each player. Choose one, press a button on that player's controller, then choose a control and press the button you want for it. This changes what the buttons do only for that player, and only in the stream.

Two controls are only here: `Touchpad Left Half` and `Touchpad Right Half`. A button given one of them clicks that half of the touchpad, and two buttons can hold both halves at once. Use them for games that do something different for each half, such as a map on one side and an inventory on the other.

## Party Voice Chat

You can talk with friends in a PlayStation party on the device you stream with, also without a stream. Sign in to PlayStation Network by QR code, then open `Notifications` in the library:

- `Join Voice Chat Here` beside a friend's invitation to a party joins its voice chat.
- `Start a Party` starts one of your own, and `Invite Friends` invites friends to it.
- Each member has a `Mute` button of their own. It only changes what you hear.

The voice chat goes on when a stream starts or ends, until you leave, sign out, choose another profile or quit. While it runs, the stream menu has a `Voice Chat` tab with the same controls, from where you can also move the voice chat to the PS5 you are streaming from.

Only one of the two hears your microphone. With `Party chat` the party hears you and the stream's microphone stays off. With `Game chat` the game hears you, the party doesn't, and you still hear the party. When you leave, the stream's microphone is again as you left it.

The mute button of a DualSense, ++ctrl+m++ and `Microphone` in the stream menu's `Sound` tab belong to whoever hears you: with `Party chat` they mute and unmute you in the party, and the controller's lamp shows that, with `Game chat` they mute the stream. With players on the couch only player one's button counts.

When you move the voice chat to the PS5, the party hears you through the stream's microphone. If you were muted in the party, that microphone is muted as well until you turn it on. A message over the picture says whether it is on.

If the voice chat ends without you leaving it, for example because the connection was lost or PlayStation signed the account out, a message over the picture says so. The stream's microphone then stays muted if the party had it, so that the game doesn't hear what you say to the party. It also stays muted when the stream reconnects, until you turn it on or join a voice chat again. The next stream you start yourself is muted as well if you haven't seen the reason yet, in the message, in the `Voice Chat` tab or in `Notifications`. The `Voice Chat` tab keeps the reason, and `Rejoin Your Party` if you started the party, until you go to another tab or close the menu.

On a direct connection the others in the party can learn your IP address. `Hide my IP address` in Settings->Audio, Wi-Fi goes through PlayStation's voice server only.

!!! Note "No party voice chat in the app"

    It needs a library that some builds don't have. If you build `chiaki-ng` yourself, see [here](../diy/buildit.md){target="_blank" rel="noopener"}.

## Using a Keyboard and Mouse

Your keyboard works as a controller during a stream. See and change the key for each button in Settings->Keys. You can also choose there:

- `Type on the PS5 instead`: your keys go to the PS5 as a keyboard and don't press the controller's buttons. The shortcuts of `chiaki-ng` such as ++ctrl+o++ keep working. (PS5 only)
- `Answer the console's text boxes here`: when the console asks for text, you type it in `chiaki-ng` even while a controller is connected. Without a controller connected this is always the case.
- `Mouse as touchpad`: clicking and dragging on the picture touches the touchpad

### On-Screen Keyboard

With a controller, press ++"Cross"++ on a text field of `chiaki-ng` to open an on-screen keyboard for it. ++"Square"++ deletes, ++"Triangle"++ types a space, ++"L3"++ is shift, ++"R3"++ switches to numbers and symbols, and ++"Options"++ is done.

## Using a DualSense and/or DualShock4 Controller with `chiaki-ng`

While most users will want to just use `chiaki-ng` with the Steam Deck controller, you can also attach a DualShock 4 or DualSense controller via bluetooth or usbc. The controls will map automatically and there is even native touchpad (including gestures), gyro, haptics (DualSense only), and adaptive triggers (DualSense only) support. This can be especially useful if you're playing `chiaki-ng` when connected to a dock using an external monitor or TV or if you just really like the feel of the traditional PlayStation controllers.

!!! Tip "Pairing your DualShock 4 / DualSense with Steam Deck via Bluetooth"

    While holding the `Share` button, hold the `PlayStation Button` to put your controller into pairing mode. On the Steam Deck, hit the `STEAM` button and then select the `Settings` tab and then the `Bluetooth` tab (i.e., `STEAM button->Settings->Bluetooth`). Then, select your device from the list of devices. Once paired, it will automatically connect in the future when you press the `PlayStation` button on the controller.

### Enabling `chiaki-ng` to Work with DualSense / DualShock 4

!!! Info "Make Sure your Controller is Connected for Configuration"

    Your PlayStation controller needs to be connected via bluetooth or usb cable for its tab to show up when you visit the `chiaki-ng` game page on your Steam Deck and edit the saved controller configuration. This configuration is specifically for your PlayStation controller and separate from the `Steam Deck` controller configuration for `chiaki-ng`. It will be activated automatically when you use the PlayStation controller with `chiaki-ng` (it will show up as a 2nd controller configuration since you will now have at least 2 active controllers [Steam Deck + PlayStation controller])

=== "Turning off Steam Input (Recommended)"

    Turning off Steam Input gets you as close to a native experience with your controller as possible (including the `Home button` serving as both the `Steam` and `PlayStation button` simultaneously).

    This is necessary for the following capabilities:

    1. Haptics (DualSense only, USB, or bluetooth in builds that have it)
    2. Adaptive triggers (DualSense only, USB or bluetooth)
    3. Gyro controls for games like Concrete Genie and Astro's Playroom (any controller SDL supports for gyro + accelerometer)

    !!! Warning "Won't Have Access to All `chiaki-ng` controls"

        With this option you won't have access to all of the shortcuts for `chiaki-ng` (toggling `stretch` ++ctrl+s++ and `zoom` ++ctrl+z++ screen options and quitting gracefully ++ctrl+q++) on your DualSense. However, if you have a keyboard connected to your Steam Deck, you can always use that for those shortcuts.

    Turn off Steam Input for your PlayStation controller by doing the following:
    
    1. Go to the `chiaki-ng` game page

    2. Select the gamepad icon on the right hand side of the page to go the controller configuration menu

        ![Chiaki Game Mode Controller](images/ChiakiHomepageFinished.png)

    3. Move to the controller configuration tab for your PlayStation controller (if not already there)

    4. Click the gear icon to the right of `Edit Layout`

    5. Choose `Disable Steam Input` from the menu.

        ![Disable Steam Input](images/DisableSteamInput.jpg)

=== "Mapping All `chiaki-ng` Controls (Alternative Option)"

    This tab shows you how to use Steam Input to map all of the controls for `chiaki-ng` to your PlayStation controller. This is great if you are using `chiaki-ng` with a TV. Since the PS Button maps to the `STEAM` button automatically and there are several commands in the default `chiaki-ng` configuration bound to back buttons (that don't exist on the PlayStation controllers), I have added these controls to a touch menu. It will show up when touching the left pad of the `chiaki-ng` controller. You have to click to select one of the extra commands (so you don't accidentally choose one during gameplay) from the radial menu. See the picture below for an example of what this looks like in-game:

    ![DualSense GoT Steam Input](images/GhostOfTsushimaSteamDualsense.jpg)

    !!! Warning "No Haptics, Adaptive Triggers, or Gyro"

        Using Steam Input with your DualSense controller means you won't have access to haptics, adaptive triggers, or gyro controls via your DualSense. If these are important to you, please disable steam input according to the other tab.

    The easiest way to configure all of the necessary shortcuts for `chiaki-ng` on DualSense is to copy the profile I have created in the `COMMUNITY LAYOUTS` tab with the aforementioned touch menu for extra commands. DualShock 4 can also use a similar layout mapping.

    ???+ example "Add Default PlayStation Controller Mapping"

        1. Go to the `chiaki-ng` game page

        2. Select the gamepad icon on the right hand side of the page to go the controller configuration menu

            ![Chiaki Game Mode Controller](images/ChiakiHomepageFinished.png)

        3. Move to the controller configuration tab for your PlayStation controller (if not already there)

        4. Click the current layout box (it says: *Browse Community Layouts for games without official controller support* underneath it).

        5. Move to the `COMMUNITY LAYOUTS` tab and select `DualSense` by `gmoney23`

            ![DualSense Steam Config](images/DualSenseSteamConfig.jpg)

    This is what the full mapping looks like for reference:

    ![DualSense Layout Steam Input](images/DualSenseLayout.jpg)

    !!! Note "Map it How you Want"

        Using Steam Input there are a variety of ways to map controls. Do whatever you like best. Additionally, you can use gyro controls for camera options with games that don't support native gyro by mapping the gyro `As joystick`. Make sure to set an appropriate condition for when it's used (i.e., `when holding R1` or `Always On`) in the gyro settings for the PlayStation controller configuration option of `chiaki-ng`. For example, I have done this in the [Steam Deck controller `chiaki-ng` control setting](#default-chiaki-ng-layout-mapping-full-view) and you can do it for your DualSense control scheme as well. However, when playing games that have native gyro support (such as Concrete Genie or The Last of Us) you will most likely want to either temporarily this option or make sure to set something to enable it that you won't hit accidentally. Otherwise, both the native gyro and the action you map will be done in-game which can make your camera move when you're trying to shake your flashlight, etc.

### Enabling DualSense Haptics on MacOS

In order to enable DualSense haptics over USB on MacOS please do the following:

1. Plug in your DualSense controller via usbc to your Mac
2. Use ++command+space++ to bring up the spotlight search and begin to type `Audio MIDI Setup` and hit enter to bring up the Audio Midi Setup utility. 
    ![Audio Midi Setup Spotlight Search](images/spotlight_search_audio_midi_setup.png)

3. Select your DualSense Wireless Controller Output device in the Audio Midi Setup utility
4. Click `Configure Speakers`

    ![Configure DualSense Haptic speakers](images/configure_haptics_speaker_mac.png)

5. Select `Quadrophonic` from the configuration dropdown
6. Select Apply

    ![Select Quadrophonic audio](images/configure_quadrophonic.png)

7. Play your favorite PS5 game with haptic feedback on Mac via `chiaki-ng`!

## Using a non-PlayStation controller with chiaki-ng

### Controller Mapping

#### Change Controller Mapping

You can re-map all necessary PlayStation buttons to your controller using the controller mapper built-in to `chiaki-ng`.

1. Go to Settings->Controllers and select `Change Controller Mapping`

    ![Change Controller Mapping](images/ChangeControllerMapping.png)

2. Press any button on the controller you want to change the mapping for

    !!! Note "Steam Has This Controller"

        If Steam Input is on for the controller, its buttons can only be changed in Steam. Either change them there or turn Steam Input off for it and try again.

3. Choose a control on the picture of your controller and then press the button you want for it (i.e., make a back paddle the touchpad). On a small window you get a list instead of the picture.

    ![Controller Mapping Changes](images/ControllerMappingMenu.png)

    - ++"Cross"++ changes the chosen control, ++"Square"++ gives it a second button and ++"Triangle"++ clears it

    - While `chiaki-ng` waits for a button, hold any button to cancel

    - To map the analog sticks too, check `Sticks can be mapped`

4. Go back when you are done. Each change is saved right away. `Undo` takes back your last change and `Defaults` gives every control its first button back.

#### Reset Controller Mapping

You can reset a controller mapping for a controller back to default at any time

1. Go to Settings->Controllers and select `Reset Controller Mapping`

2. Press any button on the controller you want to reset the mapping for

3. Choose `Reset`

### Settings for Each Controller

Every controller you have connected is listed in Settings->Controllers under `Each Controller`. Choose `Controller Settings` to give it a nickname and settings of its own for its sticks, vibration and light bar. They are used instead of the settings for all controllers. Controllers of the same model share them. `Test Rumble` lets you feel how strong the rumble is and `Clear These Settings` goes back to the settings for all controllers.

#### Dead Zones

If a stick drifts (the camera moves when you don't touch it), raise its `Dead zone`. Small movements near the middle are then ignored. You can set it for all controllers in Settings->Controllers or for one controller in its own settings. You can also invert the right stick and swap the sticks there.

#### Buttons by Position

`Buttons by position` in Settings->Controllers uses the face buttons of your controller by position (i.e., NSEW) as opposed to by their label (i.e., ABXY). This enables you to use a Nintendo-style controller and still be able to use the buttons in the same positions as on a PlayStation controller instead of the swapped Nintendo controller positions.

### Gyro with the Right Stick

Controllers such as Xbox controllers don't have motion sensors. With them, hold `R3` (press in the right stick) and move the stick to tilt the controller in games that use motion. This is on by default. Change the button with `Hold for gyro` or turn it off with `Right stick as gyro` in Settings->Controllers. `While held` and `Always` work with controllers that do have motion sensors, too.

### Touchpad with the Right Stick

Controllers such as Xbox and Nintendo controllers don't have a touchpad, so `chiaki-ng` gives them one:

- **The touchpad button:** `Back` (`View` on an Xbox controller, `-` on a Nintendo one) is the touchpad button, and the `Share` button of an Xbox Series controller (`Capture` on a Nintendo one) is `Create`. This is only while nothing else is mapped to the touchpad in [the controller's mapping](#controller-mapping). A controller with no `Share` button, such as an Xbox One controller, has no `Create` then: give it a button with `Create` in its mapping if you need it. For the microphone use ++ctrl+m++ or `Microphone` in the stream menu.
- **A quick press** of the touchpad button clicks the touchpad.
- **Hold it and move the right stick** to move a finger on the touchpad: the stick's position is where the finger is, and letting go of the button lifts it. Use it to swipe.
- **Press the right stick in** while holding the button to click the touchpad where the finger is, as pressing down on a touchpad does. Games that tell clicks apart by where they are, such as the two halves or more parts of the touchpad, get the one under the finger. Without moving the stick, it clicks the middle.
- **Held still for longer,** it holds the touchpad click down.

Change the button with `Hold for touchpad` in Settings->Controllers, or choose `Not Used` there to turn the stick's finger off. To click either half of the touchpad with a button of its own, see [each player's buttons](#each-players-buttons).

### Dpad Touch Emulation

!!! Tip "Try the right stick first"

    [The right stick with the touchpad button held](#touchpad-with-the-right-stick) works without any setup and places the finger directly, which is better in most games. Use the D-pad instead only if you prefer it.

For controllers without a touchpad, the D-pad can also swipe on the touchpad. It is off by default: turn on `D-pad as touchpad` in Settings->Controllers. The `Swipe length` controls how far away the next touch on the dpad will be when holding down a direction on the dpad. Changing this will make you "move across the touchpad" (in the currently pressed dpad direction) farther or nearer to your current position.

#### Switching Dpad Mode

Use the dpad touch switch button combo (default is `L1+R1+Dpad Up` but it's user configurable with `Switch the D-pad with` in Settings->Controllers) to switch between regular dpad and dpad touch emulation while in game.

#### Examples

![Dpad Touch Emulation](images/DpadTouchEmulation.png)

!!! Question "How does Dpad Touch Emulation work"

    When the dpad touch mode is enabled (toggled via the dpad touch switch button combo mentioned above), pushing one of the dpad buttons will register a touch in the quadrant of that button:

    - Dpad Left: All the way to the left and halfway up the touchpad

    - Dpad Right: All the way to the right and halfway up the touchpad

    - Dpad Up: In the middle of the touchpad horizontally and at the top of the touchpad

    - Dpad Down: In the middle of the touchpad horizontally and at the bottom of the touchpad

    How to perform some common touchpad functions with the dpad:

    - For a touchpad left click:

        You want to press the touchpad click button you have mapped for your controller (such as the Share key) and dpad left

    - For a touchpad right click:

        You want to press the touchpad click button you have mapped for your controller (such as the Share key) and dpad right

    - For a swipe from left to right:

        First touch dpad left and then hold dpad right for a second or so. This will start you at the left side of the touchpad and move you across the touchpad in the right direction.

    - For a swipe from right to left:

        First touch dpad right and then hold dpad left for a second or so. This will start you at the right side of the touchpad and move you across the touchpad in the left direction.

    - For a swipe from up to down:

        First touch dpad up and then hold dpad down for a second or so. This will start you at the top of the touchpad and move you across the touchpad in the down direction.

    - For a swipe from down to up:

        First touch dpad down and then hold dpad up for a second or so. This will start you at the bottom of the touchpad and move you across the touchpad in the up direction.