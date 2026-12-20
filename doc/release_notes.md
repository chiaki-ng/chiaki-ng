## System Pre-requisites

### All Systems
- GPU or integrated graphics supporting Vulkan 1.2 or higher

### MacOS
- macOS 12 (Monterey) or later, on an Intel or Apple Silicon Mac
- On Apple Silicon with macOS 26 (Tahoe) or later you can use the App Store app instead <!-- MAINTAINER: the App Store link is missing here -->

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

## Switch:

Please see akira releases here: https://github.com/xlanor/akira/releases

## Additional Notes
Note: Pipewire required for appimage. For Linux, pipewire is required for DualSense haptics.
For flatpak, you can run with `--env=SDL_AUDIODRIVER=pulse` to use pulse instead of pipewire if you really want that (doing this means DualSense haptics won't work)

## Updates

### v1.10.1

This release provides the following improvements:

- add several PlayStation accounts and change between them on the account page, each with its own consoles, games, trophies and invitations; profiles still keep separate settings
- fix controller buttons that could stop working or stay held mid-stream, and get adaptive trigger effects from more PS5 games
- improve stream stability: recover from a lost keyframe instead of freezing, keep PSN connections open through bad packets, resend more lost packets, and fix dropped frames after packet loss
- add direct frame mapping (on by default) along with frame pacing and renderer fixes, and fix crashes when a session ends or the video queue resets and a VRAM leak while the session is locked
- bring back Vulkan as the default renderer on macOS, which brings back HDR, with MoltenVK 1.4.2; the macOS app is now signed and notarized, so it opens without a security exception, and it no longer freezes when you quit during a stream
- keep DualSense rumble working after switching between Bluetooth and USB, start wired haptics as soon as the controller's audio device appears, and keep haptics in step after network stalls
- fix the microphone cutting out, mostly with quieter mics, and resend each mic frame in the next two packets
- fix the AppImage crashing at PSN login on distros with a different NSS version and make it use its own SDL3
- resend the wakeup while the console wakes, fix UPnP discovery, connecting by ports and renaming consoles, and recover incomplete certificate chains for PSN
- stop writing the login PIN to the session log
- play together on one console: up to three others can join a stream from its menu, each with their own controller (or the keyboard), account, rumble, motion and settings
- read and answer PlayStation messages, see friends and invite them to your game from the stream menu, and get alerts for new messages and invitations, also over a stream
- talk with friends in a PlayStation party on the device you stream with, from the notifications and the stream menu, also without a stream
- update libplacebo, SDL, curl and other libraries, move every package to FFmpeg 9.0.2, and move the Flatpak to KDE runtime 6.11 and the AppImages to Qt 6.9.3

