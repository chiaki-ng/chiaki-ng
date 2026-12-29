chiaki-ng standalone for Linux, Windows and macOS. For iPhone and iPad see [chiaki-ng for Apple](https://chiaki-ng.github.io/chiaki-ng/apple/), for the Nintendo Switch [akira](https://chiaki-ng.github.io/chiaki-ng/switch/), and for Android [chiaki-ng-kt](https://chiaki-ng.github.io/chiaki-ng/android/) (coming soon).


The Windows downloads are signed: free code signing provided by [SignPath.io](https://about.signpath.io/), certificate by [SignPath Foundation](https://signpath.org/). See the [Code signing policy](https://chiaki-ng.github.io/chiaki-ng/code-signing-policy/).

## System Pre-requisites

### All Systems
- GPU or integrated graphics supporting Vulkan 1.2 or higher

### MacOS
- macOS 12 (Monterey) or later, on an Intel or Apple Silicon Mac
- On Apple Silicon with macOS 26 (Tahoe) or later you'll also be able to use [chiaki-ng for Apple](https://chiaki-ng.github.io/chiaki-ng/apple/), whose Mac version is coming soon

### Linux Flatpak
- pipewire

### Linux Appimage
- libva
- pipewire

## Where to Download 

### Linux
- Flatpak Release on Flathub as io.github.streetpea.Chiaki4deck
- Appimage  release (arm64 and x86_64) attached

### MacOS
- Homebrew
  ```
  brew install --cask streetpea/streetpea/chiaki-ng
  ```
- One attached release (universal) for Intel and Apple Silicon Macs

### Windows:
- winget
  ```
  winget install --id=StreetPea.chiaki-ng -e
  ```
- chocolatey
  ```
  choco install chiaki-ng
  ```
 - Attached releases (installer and portable)

## Switch and Switch 2:

Please see akira releases here: https://github.com/chiaki-ng/akira/releases (Switch) and https://github.com/chiaki-ng/akira-ounce/releases (Switch 2)

## Additional Notes
Note: Pipewire required for appimage. For Linux, pipewire is required for DualSense haptics.
For flatpak, you can run with `--env=SDL_AUDIODRIVER=pulse` to use pulse instead of pipewire if you really want that (doing this means DualSense haptics won't work)

## Updates

### v2.0.0-beta

This is a beta of chiaki-ng 2.0. It provides the following improvements:

- add a new console library with your games, trophies and invitations, and continue your last game on a PS5 right from its card
- sign in to PlayStation with a QR code, which also registers your consoles for you
- add several PlayStation accounts and change between them on the account page, each with its own consoles, games, trophies and invitations; profiles still keep separate settings
- play together on one console: up to three others can join a stream from its menu, each with their own controller (or the keyboard), account, rumble, motion and settings
- read and answer PlayStation messages, see friends and invite them to your game from the stream menu, and get alerts for new messages and invitations, also over a stream
- talk with friends in a PlayStation party on the device you stream with, from the notifications and the stream menu, also without a stream
- play DualSense haptics over Bluetooth, and change controller buttons, gyro and touch on a picture of your controller
- show stream statistics with HDR measurements, and ask for HDR when the screen can show it
- use the whole app with a controller, with an on-screen keyboard for typing
- run on Intel and Apple Silicon Macs with macOS 12 or later from one universal app
- move to the new chiaki-ng core and SDL3, and use one icon style on every system

