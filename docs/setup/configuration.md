# Configuring `chiaki-ng`

## Registering your PlayStation

=== "New to Using Chiaki/chiaki-ng"

    1. Set up your PlayStation console for remote play

        1. Enable remote play

            === "PS5"

                Go to `Settings -> System -> Remote Play` and turn on:

                1. `Enable Remote Play`

            === "PS4"

                1. Go to `Settings -> Remote Play Connection Settings` and turn on:
                
                    1. `Enable Remote Play`

                2. Go to `Settings -> Account Management -> Activate as Your Primary PS4` and select:

                    1. `Activate`

        2. Enable waking your console from rest mode

            === "PS5"

                Go to `Settings -> System -> Power Saving -> Features Available in Rest Mode` and turn on:

                1. `Stay Connected to the Internet`
                2. `Enable Turning on PS5 from Network`

            === "PS4"

                Go to `Settings -> Power Save Settings -> Set Function Available in Rest Mode` and turn on:
                
                1. `Stay Connected to the Internet`

                2. `Enable turning on PS4 from Network`

    2. Open `chiaki-ng` (click the Steam icon in the bottom left and search for it in the `Games` section via GUI or `flatpak run io.github.streetpea.Chiaki4deck` via `konsole`) and your PlayStation system should be automatically discovered.

        ![Unregistered PS5](images/UnregisteredPS5.png)

        !!! Question "What if my PlayStation Console isn't Appearing?"
        
            Make sure your client device (i.e., Steam Deck) is on the same wireless network as your PlayStation system and that the PlayStation console is either on or in sleep/rest mode. If this doesn't work, you can always try restarting your client device (i.e., Steam Deck) and connecting to the network again. If it still doesn't work you can try `Register By IP` in step 4 below.

    3. (Optional) Sign in to PlayStation to register your console without a PIN and to play away from home. `chiaki-ng` asks you about it. You can also do it later with `Sign In` in the library or in `Settings` under the `Remote` tab.

        ![Remote Play PSN Popup](images/RemotePlayPSNPopup.png)

        1. Read the notice and choose `I Understand, Sign In`

        2. Scan the QR code with your phone, sign in to PlayStation there and approve this device. The page also shows the sign-in code in digits.

            ![Sign in with a QR code](images/PSNLogin.png)

            ???- Tip "No phone at hand? Sign in with a browser"

                1. Choose `Web Browser` under the QR code

                    On Windows, PlayStation's page can open inside `chiaki-ng`. Sign in there and you are done, or choose `Use Another Browser` to go on with the next step.

                2. Choose `Open in Browser`. If no browser opens, choose `Copy Link` and open the link in any browser.

                3. Sign in to PlayStation in the browser. At the end the page is empty but for the word "redirect". Copy its whole address from the top of the browser.

                    ![Redirect picture](images/CopyRedirectLinkPsn.png)

                4. Go back to `chiaki-ng`, choose `Paste` under `3. Paste the address here` and then `Sign In`

                    ![Sign in with a browser](images/PasteUrlPSN.png)

            ???- Tip "Tips for those having trouble logging into to PSN"

                If the code has run out or didn't work, choose `New Code` to get another one.

                If you are using a browser and get a `connection to the server timed out` message, keep on trying to login by hitting ++enter++ every few seconds until you get a different error message such as `Can't connect to the server` or you have tried for at least 20 seconds. If that doesn't work, please try refreshing the page and going through the process again. If you still can't find success, make an attempt using a different browser.

                Unfortunately, we have no control over Sony's site so we can only give tips on how best to handle the errors that may occur on the page. Fortunately, once you are signed in, chiaki-ng will automatically renew the sign-in as needed and only ask you to sign in again in the event that PSN requires it.

        3. See the `Signed In` message and choose `OK`

            ![Success Message](images/CloseTokenDialogBox.png)

            !!! Danger "Error Message"

                If signing in with a browser fails, it is likely the address you pasted has expired and you need a new one by logging in again and pasting the new address into chiaki-ng. It usually expires within a few minutes. Otherwise, the error message should hopefully be self explanatory.

    4. Register your PlayStation console

        === "Register Discovered Console (Recommended)"

            === "Automatic (pinless) Registration"

                1. Make sure you are signed in to PlayStation following the previous step.

                2. Choose `Register` on the card of the console you want to register. It is labelled *Not registered*.

                    ![Unregistered console](images/AutomaticRegistrationAvailable.png)

                3. Choose `Register` when asked whether to register without a PIN. If you aren't asked, `chiaki-ng` can't tell which console of your account this is; use a PIN or `Register Through PlayStation` (see the note below) instead.

                    ![Register Without a PIN](images/AutomaticRegistrationConfirm.png)

                4. Wait for the console to be successfully registered and then see your registered console in the library

                    ![Automatic Registration Succeeded](images/AutomaticallyRegisteredConsole.png)

                !!! Info "Registering from your account's list"

                    You can also choose `Add Console` and then `Through PlayStation`. It lists the consoles of your PlayStation account and registers them without a PIN from any network. Remote Play has to be enabled on the console. For PS4s, PlayStation lists only your primary PS4.

            === "Registration via Pin"

                1. Choose `Register` on the card of the console you want to register

                2. [Only if you are signed in] Choose `Use a PIN` if you are asked whether to register without a PIN

                    ![Use a PIN](images/AutomaticRegistrationConfirm.png)

                3. Choose your console type

                    ![Registration Window](images/AddPS5Regular.png)

                4. If you signed in to PlayStation your `PSN account ID` is filled in. Otherwise, either sign in with the `Sign In` button or use the `Look Up` button to find your `PSN account ID` by your online ID. Looking it up only works while your privacy settings let anyone find you in a search, and sends your online ID to a website that isn't part of chiaki-ng. (A PS4 before version 7.0 takes your `PSN online ID` instead.)

                5. Get a registration code for remote play

                    === "PS5"

                        Go to `Settings -> System -> Remote Play -> Pair Device`

                    === "PS4"

                        Go to `Settings -> Remote Play Connection Settings -> Add Device`

                6. Enter the code from your device in the `Remote Play PIN (8 digits)` field

                7. (Optional) If your user on the console has a login PIN, enter it in the `Login PIN (optional)` field to have `chiaki-ng` automatically enter your PIN instead of having to enter it manually each time.

                8. Choose `Register` (will become available when all necessary fields are filled)

        === "Register By IP (for undiscoverable consoles)"

            1. Choose `Add Console` and then `On This Network`. You get to the same page in `Settings` under the `Consoles` tab with `Register New`.

                ![Registration Window](images/AddPS5Manual.png)

            2. Enter your PlayStation's ip address in the `Address` section replacing `255.255.255.255`

                You can obtain your PlayStation's ip address by going in your PlayStation console's settings and going to:

                === "PS5"

                    `System->System Software->Console Information` and looking at the IPV4 Address

                === "PS4"

                    `Network->View Connection Status` and looking at the IP Address.

            3. Choose your console type

            4. Enter your `PSN account ID` with `Sign In` or `Look Up` (if it isn't filled in already).

            5. Get a registration code for remote play

                === "PS5"

                    Go to `Settings -> System -> Remote Play -> Pair Device`

                === "PS4"

                    Go to `Settings -> Remote Play Connection Settings -> Add Device`

            6. Enter the code from your device in the `Remote Play PIN (8 digits)` field

            7. Choose `Register` (will become available when all necessary fields are filled)

    5. You should see this upon successful registration

        ![Successful Registration](images/RegisteredConsole.png)

    6. Choose `Done` and see your console ready to play in the library

        ![Console Registered](images/PS5Connected.png)

=== "Upgrading from Using Chiaki Flatpak"

    !!! Tip "Make sure you're on the right tab!"
    
        If you haven't set up the Chiaki flatpak on your client device [i.e., Steam Deck], please switch to the **New to Using Chiaki/chiaki-ng Tab.** If you have set up the official Chiaki flatpak before (no, you don't have to uninstall `Chiaki` :wink:) and want to try `chiaki-ng`, you're in the right place! :tada:

    1. Create initial file templates for `chiaki-ng`

        1. Open `chiaki-ng` by clicking the Steam icon in the bottom left and searching for it in the `Games` section via the graphical user interface (GUI) or by entering `flatpak run io.github.streetpea.chiaki-ng` in the `konsole`.

            !!! Question "What if chiaki-ng doesn't appear in the `Games` section?"

                If `chiaki-ng` doesn't appear in the `Games` section, go to `All Applications` and search for `chiaki-ng` there. It should show up in the `Games` section, but I've noticed that sometimes it only shows up in its appropriate section after a restart. Going to `All Applications` works in all cases.

        2. Close `chiaki-ng`

    2. Copy your configuration file from the Chiaki flatpak with the following `konsole` command

        ``` bash
        cp ~/.var/app/re.chiaki.Chiaki/config/Chiaki/Chiaki.conf ~/.var/app/io.github.streetpea.Chiaki4deck/config/Chiaki/Chiaki.conf
        ```

    3. Open `chiaki-ng` again and you should see your registered console and settings from Chiaki now copied to `chiaki-ng`.

        !!! Question "What Did I Just Do?"

            You just replaced the config file (flatpak stores config files for each app in `~/.var/app/appid/config` where `appid` is your app's appid) for `chiaki-ng` (which doesn't have your details yet) with the one for Chiaki (which you already went through the registration process and configured settings for) so that you don't have to go back through the same process with `chiaki-ng` and can start using it as quickly as possible.

## Testing your Connection

1. Test waking your console from rest mode

    1. Put your console in rest mode

    2. Open `chiaki-ng`

    3. The card of your PlayStation console should say **Rest mode**.

    4. Choose `Wake Without Playing` (the sun next to `Wake and Play`, or ++"Triangle"++ on your controller) and see the card change to **Ready**.

2. Test PlayStation Remote Play

    1. Choose `Play` (or `Wake and Play` if it is in rest mode) on your registered console
    
    2. Test launching a game if you want
    
    3. Exit out of the window once you've tested the connection.

    === "It worked! :smile:"

        !!! success "Purrfect :cat:"

            You were able to launch your stream and connect. Maybe, you even got a game running.

            ![Stray Full Screen](images/Stray_Fullscreen.jpg)

    === "It didn't work :frowning:"

        !!! Failure "An error occurred"

            1. Please try closing and re-launching to make sure it wasn't some sort of temporary snafu (maybe your console was updating something and didn't want to let you connect right away).

            2. Make sure your PlayStation appears in the library and its card says either **Ready** or **Rest mode**, not **Not registered** or **Not nearby**.

## Choosing your Remote Play Settings

Here are different settings you can use for Chiaki/`chiaki-ng` depending on your network connection. The default configuration is for remote play on a home network only. This means that it is dependent only on the performance / strength of your wireless router (or ethernet connection) [recommended to connect the PlayStation console via ethernet and Steam Deck via wi-fi to optimize performance and portability] and not on your Internet (World Wide Web) connection.

!!! Question "What does that mean for me?"

    If you are in an area with bad Internet, as long as you have a good wireless router, you can get close to native performance.

1. Open `chiaki-ng` and choose `Settings` on the bar at the right edge or press the options button on your controller to open the settings menu

    ![Open Settings](images/OpenSettings.png)

2. Adjust the settings to your preferences moving between settings by either clicking or using L1/R1.

    1. **General Settings**

        ![General Settings](images/MainSettings.png)

        !!! Tip "PlayStation 5 Features (PS5 Users Only)"

            Haptics and adaptive triggers don't need to be enabled any more. For the DualSense controller to work with these features in game mode, please disable Steam Input for the DualSense controller following the "Turning off Steam Input" tab in [this section](controlling.md#enabling-chiaki-ng-to-work-with-dualsense-dualshock-4){target="_blank" rel="noopener"}. On Mac, please follow the instructions [here](controlling.md#enabling-dualsense-haptics-on-macos){target="_blank" rel="noopener"} to enable haptics over USB on MacOS. On the Steam Deck, `True haptics` in the `Steam Deck` section gives you haptics of a better quality that are noisier.

        !!! Info "Use Steam Deck in Vertical Orientation"

            For Steam Deck, `Held upright` enables the option to use the Steam Deck in vertical orientation in games that assume a horizontal controller for motion controls. Since most PlayStation games assume a horizontal facing controller, (even though data is sent for using the controller in any orientation) most games only work if the Steam Deck is horizontal (like you would hold a DualSense/DualShock 4 controller). This option enables you to play those games in vertical mode by allowing you to use roll instead of yaw and having a vertical orientation correspond to a horizontal facing controller. Some games, such as Astro's playroom use the orientation values and enable you to use the controller in various different positions (i.e. this option isn't needed for using the controller in vertical orientation for that small subset of games).

        !!! Tip "Putting your PlayStation Console to Sleep Automatically"

            For `When you disconnect`, choose `Ask` (the default) to be asked whether to keep playing, disconnect or put your PlayStation in rest mode when you close your session with ++ctrl+q++ (you will add this shortcut as part of you controller configuration in [controller section](controlling.md){target="_blank" rel="noopener"}) or with `Disconnect` in the stream menu.

            ![Leave the stream](images/AskSleep.png)

            If you prefer, you can also use `Put in Rest Mode` to automatically put your PlayStation console in rest mode as soon as you close your session. `When this device goes to sleep` does the same for when your client device [i.e., Steam Deck] goes to sleep during a stream.

    2. **Video Settings**

        ![Video Settings](images/VideoSettings.png)

        The stream opens in `Fullscreen` by default. Choose another `Window type` to change that. If the picture doesn't show or stutters, try the choices under `Decoding and Drawing`.

    3. **Stream Settings**

        PS5 and PS4 have their own settings, which you switch between with `Console` at the top. For each, `At Home` is used when the console is on the same network and `Away From Home` when you connect over the Internet.

        (choose the **PS5 HDR** tab below if you have a PS5 connected to a HDR TV/monitor ([see HDR section below for more details](#hdr-high-dynamic-range)), **PS5** if you have a PS5 not connected to an HDR TV/monitor, and **PS4** if you have a PS4). If you are having issues with your PS5 connection, please try switching to 720p with `Automatic bitrate` (10 Mbps) with your PS5 since that requires significantly less bandwidth from your wireless router.

        === "PS5 HDR"

            Stream output with [HDR](#hdr-high-dynamic-range). These are the recommended PS5 settings for a device that supports HDR such as the Steam Deck OLED.

            ![PS5 HDR Settings](images/PS5_SettingsHDR.png)

            ???+ Question "Why 1080p if the client device [i.e., Steam Deck] is only 800p?"

                Using 1080p results in a better picture for me than 720p. The biggest factor in this seems to be [chroma-sub sampling](https://www.phonearena.com/news/Did-you-know-4K-vs-1080p-chroma-sub-sampling-and-why-you-should-record-in-4K-even-if-your-TV-does-not-support-it-yet_id61878){target="_blank" rel="noopener"}. In simple terms, the colors for an image are compressed and so you get a much lower resolution of color data than your image resolution. This means a 1080p image (with a high bitrate) will have more color data than a 720p image even if the image resolution itself ends up being 720p (since the color resolution will be higher than the equivalent 720p picture's color resolution). This results in an image that has more pop to it. Thus, I recommend streaming at 1080p if you have the bandwidth (good enough wireless router).
                
                However, if you are having issues with your wireless connection (i.e choppy audio, flashes in your video, or lag) while playing, then please use 720p instead. The gains you get from 1080p are nice, but aren't worth having a bad connection.

        === "PS5"

            These are the recommended PS5 settings for a device that doesn't support HDR like the ROG Ally. `HDR` is turned off here.

            ![1080p Settings](images/PS5_SettingsSDR.png)

            ???+ Question "Why 1080p if the client device [i.e., Steam Deck] is only 800p?"

                Using 1080p results in a better picture for me than 720p. The biggest factor in this seems to be [chroma-sub sampling](https://www.phonearena.com/news/Did-you-know-4K-vs-1080p-chroma-sub-sampling-and-why-you-should-record-in-4K-even-if-your-TV-does-not-support-it-yet_id61878){target="_blank" rel="noopener"}. In simple terms, the colors for an image are compressed and so you get a much lower resolution of color data than your image resolution. This means a 1080p image (with a high bitrate) will have more color data than a 720p image even if the image resolution itself ends up being 720p (since the color resolution will be higher than the equivalent 720p picture's color resolution). This results in an image that has more pop to it. Thus, I recommend streaming at 1080p if you have the bandwidth (good enough wireless router).
                
                However, if you are having issues with your wireless connection (i.e choppy audio, flashes in your video, or lag) while playing, then please use 720p instead. The gains you get from 1080p are nice, but aren't worth having a bad connection.

        === "PS4"

            This is the recommended setting for a PS4. If you have a PS4 pro you can use 1080P instead.

            ![PS4 Settings](images/PS4_Settings.png)

    4. **Audio/WiFi Settings**

        (the `Audio, Wi-Fi` tab)

        ![Audio/Wifi Settings](images/AudioSettings.png)

    5. **Other Settings**

        - `Consoles`: the consoles you registered and those you hid. `Forget` removes a registration and `Show Again` brings a hidden console back.
        - `Keys`: what your keyboard and mouse do in a stream (see [Using a Keyboard and Mouse](controlling.md#using-a-keyboard-and-mouse){target="_blank" rel="noopener"})
        - `Controllers`: what your controllers do (see the [controller section](controlling.md){target="_blank" rel="noopener"})
        - `Remote`: your PlayStation sign-in and connecting over the Internet (see the [remote connection section](remoteconnection.md){target="_blank" rel="noopener"})
        - `Files & Logs`: [profiles](#profiles), exporting and importing your settings and [error reports](#error-reports)

### HDR (High Dynamic Range)

HDR is supported for PS5 consoles when `HDR` is turned on in the `Stream` tab of the settings. It needs the `HEVC` codec and the `Vulkan` renderer (`Renderer` in the `Video` tab). For HDR to work you need to:

1. Use an HDR device such as the Steam Deck OLED or an OLED monitor attached to your client device for streaming (non-HDR device will still work but use [tonemapping](https://mixinglight.com/color-grading-tutorials/whats-tone-mapping/){target="_blank" rel="noopener"} instead of outputting HDR)
    
    ???+ Question "How do I know when HDR is active on my Steam Deck?"
        You can see when HDR is active by hitting the quick access button (3 dots button on the bottom right of the Steam Deck) going to the gear icon and looking at `BRIGHTNESS`. When HDR is active there will be a purple/blue banner to the right of the `BRIGHTNESS` label.

2. Connect your PS5 to a device such as an HDR TV or monitor (depending on the connected HDR TV/monitor it may also need to be turned on for the PS5 to output HDR)

    ???+ Question "How do I know if the PS5 is outputting HDR?"
        You can test the PS5 is outputting HDR by going to a game that has HDR settings in the menu such as Cyberpunk 2077 or Ghost of Tsushima and seeing if the game will let you adjust those.

3. Enable HDR in your PS5 settings (need to be connected directly to your PS5 and not via remote play to access this menu) by going to `Settings -> Screen and Video -> Video Output -> HDR` and selecting either `Always On` or `On When Supported`.

4. Select `HEVC` as your `Codec` and turn on `HDR` in the `Stream` tab of the `chiaki-ng` settings

5. Launch `chiaki-ng` via gamescope (i.e., game mode on the Steam Deck)

???+ Question "HDR went away after turning on frame generation (LSFG-VK)"
    A frame generation layer such as LSFG-VK can leave out Gamescope's own Vulkan layer, which is what lets `chiaki-ng` draw in HDR. The screen then stays in HDR, but the stream comes out washed out or in 8-bit colour.

    1. Turn frame generation off and check that HDR comes back, so you know it's the cause.
    2. Check the frame generation plugin's settings for `chiaki-ng`, including any per-game overrides.
    3. For the AppImage or a version you built yourself, add `ENABLE_GAMESCOPE_WSI=1 %command%` to `chiaki-ng`'s launch options in Steam, which turns Gamescope's layer back on. This hasn't been tried with the Flatpak.

    If it makes things worse, remove it from the launch options again.

!!! Tip "HDR from a PS5 with no screen attached"

    A PS5 only outputs HDR while something on its HDMI port says it can show HDR. Users have had this work with an HDMI EDID emulator whose EDID includes HDR (a static HDR metadata block), placed between the PS5 and a TV or monitor, or an active adapter such as an HDMI to VGA one. A plain dummy plug usually doesn't work. With some emulators you also need to set the PS5's resolution to 1080p. See [this discussion](https://github.com/chiaki-ng/chiaki-ng/issues/686){target="_blank" rel="noopener"} for emulators that worked.

!!! Tip "Adjusting PS5 HDR for my client decice [i.e., Steam Deck]"

    You can adjust the PS5 HDR settings for optimal viewing on the client device [i.e., Steam Deck] via the system-wide PS5 settings (need to be connected directly to your PS5 and not via remote play to access this menu) by going to `Settings -> Screen and Video -> Video Output -> Adjust HDR`. You'll want to do this if your display brightness (i.e., nits) is different from the Steam Deck OLED's 1000 nits. According to the folks over at HDTVTest (via [arshiatn](https://github.com/arshiatn){target="_blank" rel="noopener"}) for an 1000 nits display you want to use 15-15-0 for the HDR settings. To set this in the `Adjust HDR set` move 15 steps (15 presses of the right key on the dpad of the PlayStation controller) for the first test screen, 15 steps from the beginning for the 2nd test screen and 0 steps from the beginning on the last test screen.
    
    Please note that this will also affect the settings for your connected display so if you are switching between remote play and TV play often keep that in mind. Certain games also have their own HDR settings you can adjust while remote playing in their respective game menus or when beginning the game.

### Auto Connect

If you have one console you want to connect to remotely or locally you can use the auto-connect feature to launch it automatically on launch. Check `Connect at launch` for the console in the `Consoles` tab of the settings. The same choice is on the console's own page, which you open with `Edit Console` (the pencil) on its card. If you have multiple consoles to launch into you can instead use the [automation section](automation.md).

![Auto-Connect Settings](images/AutoConnect.png)

### Several PlayStation Accounts

One chiaki-ng can hold several PlayStation accounts and change between them. They share your settings, and each has its own consoles, games, trophies and invitations.

Choose the account at the side of the library to open its page (with one account `Settings->Remote` shows whether you are signed in, with several it has `Show Accounts`).

- **Add one**: choose `Add Account` and sign in with the QR code or a web browser. The accounts you have stay signed in. In a web browser, use a private window or sign out of PlayStation there first, as it can go on with the account it knows; `chiaki-ng` tells you when the account was here already and nothing was added. Choose `Account ID` instead to add an account that only plays at home, on consoles you register for it with a PIN.
- **Change to another**: choose it in the row of accounts. This works while nothing is streaming and no console is being registered.
- **Sign one out**: change to it and choose `Sign Out`. The next account takes its place. Its consoles stay registered, and are then shown for whichever account is in use.
- **Name one**: PlayStation tells an account's online ID only when you sign in with the QR code. Choose `Rename` to give an account without one a name, which is only used in `chiaki-ng`. If it is your only account and its sign-in runs out, name it again after you sign in.
- **Sign in again**: an account whose sign-in expired says `Sign in again` in the row. You are asked to when you change to it.

A console has to be registered once for each account that plays on it. If you play on one that only another account is registered with, you are asked whether to change to that account or to register the console for yours. Shortcuts, links, the command line and the console that connects at launch use the account the console is registered for until you close chiaki-ng. The account you chose in the app is used again the next time.

!!! Info "Accounts or profiles?"

    Accounts share everything but what belongs to the account. [Profiles](#profiles) share nothing: each has its own settings, its own consoles and its own accounts. Use accounts to change players quickly, and a profile for someone who wants other settings.

!!! Warning "Going back to an older version"

    An older version knows only the account that was in use last. The others are there again when you return to this version, unless you import settings or delete the profile in the older one. Don't keep both versions open at the same time, as each can overwrite what the other one saves.

### Profiles

You can switch between profiles in chiaki-ng. If, for example, you have 2 users that both use the same device, you can create a profile for each user. Each profile has its own settings, consoles and PlayStation accounts. You can see your current profile at the top of the chiaki-ng window (unless it is the default one) and listed at Settings->Files & Logs->Current profile. You can create, switch, and delete profiles via Settings->Files & Logs->Manage Profiles.

![Profiles](images/ProfilesPic.png)

#### Creating a profile

1. Open Settings (on the bar at the right edge of the main screen)
2. Choose the `Files & Logs` tab
3. Click the `Manage Profiles` button
4. Choose `New profile…` from dropdown
5. Type in the name of the profile
6. Click `Create Profile` (this creates the new profile and switches to it)

    ![Create a profile](images/CreateNewProfile.png)

#### Deleting a Profile

1. Open Settings (on the bar at the right edge of the main screen)
2. Choose the `Files & Logs` tab
3. Click the `Manage Profiles` button
4. Choose profile to delete from dropdown
5. Check `Delete this profile`
6. Click `Delete Profile` (this deletes the profile)

!!! Question "Why can't I delete the profile?"

    You can't delete your currently selected profile or the default profile since the default profile needs to be able to be loaded and the current profile is in use.

#### Switching Profiles

1. Open Settings (on the bar at the right edge of the main screen)
2. Choose the `Files & Logs` tab
3. Click the `Manage Profiles` button
4. Choose profile to switch to from the dropdown
5. Click `Switch Profile`

#### Creating Shortcuts Using a Profile

To launch directly into a particular profile (instead of the last selected one) you can use the `--profile` option. This will automatically be filled in when creating a Steam shortcut using the given profile via `Steam Shortcut`. You can also manually include this in your options by adding `--profile=profile_name` to the appropriate place for your desktop shortcut (usually after the path to chiaki-ng) or in Steam's case to the end of the `Launch Options` section.

### Login PIN

If your user on the console has a login PIN, `chiaki-ng` can send it for you. Choose `Edit Console` (the pencil) on the console's card and then `Set PIN`. `Change PIN` replaces a saved PIN and `Forget PIN` removes it, so that you are asked for it each time again. ++"L1"++ on your controller opens the PIN of the chosen console directly.

### Messages, Friends and Alerts

These need a sign-in to PlayStation Network with the QR code. `Notifications` in the library lists the invitations and the messages that arrived while `chiaki-ng` runs.

- **Messages:** choose `Messages` on that page to see your conversations, read them and reply. A reply that couldn't be sent stays at the bottom of the conversation with a button to try again. PlayStation Network may already have one that got no answer, so `chiaki-ng` looks for it in the conversation before it sends it again, which can take ten seconds.
- **Alerts:** a new invitation or message shows up at the top right for a few seconds, also over a stream, where it takes neither a button press nor the pointer from the game. Choose `Alerts` on that page to turn them off for invitations or messages. `Mute` beside somebody's invitation or message stops alerts from that person only. What was sent stays listed either way, with one entry for each conversation.
- **Inviting friends:** while you stream, open the [stream menu](controlling.md#stream-menu){target="_blank" rel="noopener"} and choose `Friends` to see who is online and what they play, and to invite them to the online session of your game. If the session is open to anyone you can also share a link to it. Anyone who has that link can join, so be careful where you post it.

With streamer mode on, names, pictures, message text and the link are hidden.

### Error Reports

If something goes wrong and you want to open an issue on the chiaki-ng Github, choose `Save Report` in the `Files & Logs` tab of the settings. It makes one file with the logs to attach to your issue. Your sign-in, ids, addresses and console names are taken out of it. Please have a look at the file anyway before you share it.

!!! Warning "Don't share your exported settings"

    The file you get with `Export to File` holds your consoles' keys and your PlayStation sign-in.

## Performance of Chiaki/`chiaki-ng`

### My Experience

Ultimately, the performance will depend on the capability of your wireless router and which system ($PS5 > PS4 Pro > PS4$) you are using. Here are some notes from my experience using `chiaki-ng` on my Steam Deck with a PS5 console and a relatively good ($450 Mbps$ for $2.4GHz$ / $1,300 Mbps$ for $5GHz$) wireless router.

!!! Example "My Wireless Connection by the Numbers"

    I'm using the $5GHz$ band for `chiaki-ng` on my Steam Deck, meaning the total bandwidth for all devices on my local network is $1,300 Mbps$ (remember Internet connection itself doesn't matter since we're only using our wireless router for local streaming). Since I am using the settings in [Choosing Your Remote Play Settings](#choosing-your-remote-play-settings), I'm using $30,000 Kbps$ or $30 Mbps$ out of the total of $1,300 Mbps$. This means I'm using about $2\%$ of my $5GHz$ band. In other words, I still have plenty of bandwidth for watching Netflix :zany_face: while I play on my Steam Deck!

!!! Question "What Performance Can I Expect?"

    I am currently getting close to native performance using `chiaki-ng` on my Steam Deck with my PS5. This gives me better performance than I get playing performance heavy games directly on Steam Deck (like that one game where the kid gets bit by a :spider:)

    Benefits:

    - 5-6 hours of battery life (vs 1-2 hours playing the same games natively on Steam Deck)
    - access to PlayStation collection (games I have already purchased or have via PS Plus) including exclusives
    - no fan noise when playing
    - PlayStation Trophies

    Negatives:

    - occasional performance issues with certain games (specifically games with VSync enabled)

!!! example "Games I've Played Successfully Using `chiaki-ng` So Far..."

    - Stray
    - God of War (2018)
    - Genshin Impact (turned off VSync in settings to get rid of white flashes during gameplay)
    - Sekiro (occasional white flashes in areas with high crowds. Luckily, **these went away as I got further in the game** and never affected my ability to progress. Unfortunately, this seems to be due to VSync being enabled automatically with no option to turn it off. It only affected about 3 hours of the game in total [12 flashes with 1 or 2 every 15-30 minutes or so] before it went away completely).
    - Fall Guys
    - MultiVersus
    - Red Dead Redemption 2
    - Marvel's Spider Man
    - Ghost of Tsushima (changed from Resolution Mode to Performance Mode in game settings for native-like performance)
    - Chicory: A Colorful Tale
    - Concrete Genie
    - Astro's Playroom
    - Death's Door
    - Resident Evil 0
    - The Last of Us Remastered
    - Many More ...

### Troubleshooting Performance Issues

!!! Example "Examples of performance issues"

    - white flashes
    - green flashes
    - audio choppiness/crackling
    - excessive lag 

To fix these issues, try the following:

1. If you are not using the settings listed in [Choosing Your Remote Play Settings](#choosing-your-remote-play-settings), try with those settings and see if that fixes it for you. The biggest of these is using a `Hardware decoder` (`Video` tab) for your system which should help significantly. `Auto` picks one for you.

2. If you are on Steam Deck OLED and you are using the Steam Deck after waking up from sleep, please trying turning the wifi off and then back on in the Steam Deck settings and see if this improves your performance (this is likely due to a WiFi driver issue with the Steam Deck OLED on certain networks so can't be fixed by chiaki-ng)

3. Switch to **720p** from 1080p

    **720p** requires less bandwidth than 1080p. This will help if your wireless connection is the problem, especially since it's very easy to do. This can fix video artifacts (white / green flashes) and audio choppiness (both results of connection problems).

4. Try **short preamble**

    If you are still having trouble (I didn’t need this but it can help in general and helped significantly improve performance for other streaming services such as Game Pass on my Steam Deck), try using using [short preamble instead of long preamble](https://www.interline.pl/Information-and-Tips/Preamble-Type-Short-Or-Long){target="_blank" rel="noopener"} in your router settings. You need to change this directly in your router settings for the given network and can do it per network if you set up more than one. This is incompatible with old devices (using wifi b/g instead of n or ac). Devices from 2011 and newer are required by law to support it and so will definitely work. Older devices may or may not support it depending on if they have either n or ac wireless support. Short preamble helps the $5GHz$ connection for devices that support it (essentially anything that’s connecting on a $5GHz$ network should use it). For streaming, you can set up one network that uses short for your newer devices ($5GHz$ network for me) and one with long for older devices ($2.4 GHz$ network for me since older devices don’t support $5GHz$ anyway). My connection worked fine with long preamble on a $2.4 GHz$ network for Chiaki but short (and a $5GHz$ network for that matter) works better in general for devices that support it and has helped others using Chiaki as well as me to help reduce Game Pass streaming lag (which is still much worse than Chiaki and not close to native, but works well for games that don’t require fast or moderately fast reaction times).

5. For specific game issues, change game resolution settings

    For example, the game may be set to 4k / resolution mode even though it's only streaming at 1080p or even 720p. Additionally, it may be using HDR (which the Steam Deck screen doesn't support). Switching these settings off on a game level results in less processing power used on the game and thus more left over for streaming as well as hitting a higher framerate. For example, I switched `Ghost of Tsushima` from resolution mode to performance mode and noticed that the occasional performance problems I was experiencing evaporated and the visual quality became much more stable due to the lack of occasional stutters. It went from being playable but a noticeable downgrade to indistinguishable from native.

6. **Turn off VSync** or the equivalent in games that use it
    
    VSync should only be enabled on the client side while streaming and having it enabled in the game itself can cause issues since it requires some extra overhead and can't actually sync with your screen if you're streaming the game. This resulted in issues with white flashes for me while playing Genshin Impact and Sekiro. When I turned off VSync in the Genshin Impact settings, these flashes (which had happened multiple times a minute with VSync on) disappeared. This affects only a small number of games, but is something to watch out for if you randomly have an issue with one game while others run well with Chiaki/`chiaki-ng`.

7. Switch framerate to **30fps**

    **30fps** requires less bandwidth than **60fps**. This will help if your wireless connection is the problem, especially since it's very easy to do. This can fix video artifacts (white / green flashes) and audio choppiness (both results of connection problems). I put this last because it is the biggest performance downgrade and most of the time you don't need to do this. However, switching to 30fps / 720p at the default settings is the most surefire way to fix connection issues and a last resort if the methods with virtually no downsides don't do the trick.

## Chiaki/`chiaki-ng` via Internet (Outside of Home Connection)

!!! Info "Chiaki/`chiaki-ng` Outside of your Home Network"
    
    You can also use either the remote connection via PSN or open up ports to connect from the Internet, but the performance will not be as good, with increased input lag being the most noticeable downgrade. In this scenario, your connection will depend on both the Internet connection of your PlayStation console via the router and the Internet connection of your computer via your location (internet speeds themselves will apply). The farther away (more hops from your router) you get, the worse the performance will get. If you are still in the same state, it will likely still be relatively good. However, if you go cross-country or something like that, it can degrade significantly. Nevertheless, it can be very convenient to use while traveling, especially when playing less timing intensive games (i.e., games that would play well via cloud streaming). Setup is covered in the [remote connection section](remoteconnection.md){target="_blank" rel="noopener"}.
