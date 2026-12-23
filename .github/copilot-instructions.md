# Copilot Instructions for chiaki-ng

## Big picture
- `lib/chiaki-ng-core` is the Remote Play core (session, discovery, stream/control, crypto, FEC, PSN), a submodule shared with the macOS app; change it in its own repository.
- `gui/` is a Qt6/QML desktop app for Linux, Windows and macOS that wraps the core via C++ bridge objects.
  - `gui/src/qmlbackend.cpp` orchestrates app state, discovery, PSN token refresh, and session lifecycle.
  - `gui/src/streamsession.cpp` maps `Settings` + host credentials into `ChiakiConnectInfo`, initializes decoders/audio/haptics, and drives streaming callbacks.
  - `gui/src/discoverymanager.cpp` bridges `chiaki_discovery_service_*` callbacks to Qt signals.
- Command mode (`discover`, `wakeup`, `stream` and others) lives in the GUI app (`gui/src/main.cpp`, `gui/src/clicommands.cpp`).

## Build/test workflows used in this repo
- Always initialize submodules first: `git submodule update --init --recursive`.
- Typical desktop build (CMake):
  - `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release`
  - `cmake --build build --target chiaki`
- Tests live in `test/`, one program each, run with ctest:
  - `cmake -S . -B build -DCHIAKI_ENABLE_TESTS=ON`
  - `cmake --build build`
  - `SDL_AUDIODRIVER=dummy ctest --test-dir build`
  - `test/ui/navigation.txt` holds the controller paths that `chiaki-ui-harness` walks through the real screens.
- Packaging/build automation references:
  - AppImage path: `scripts/build-appimage.sh`; macOS: `scripts/macos/build-universal.sh`; Flatpak: `scripts/flatpak/`.
  - CI matrix examples: `.github/workflows/build-pr.yaml`, `.github/workflows/build-release.yaml`.

## Project-specific conventions
- Respect compile-time feature gates in CMake and source (`CHIAKI_ENABLE_*`, `CHIAKI_GUI_ENABLE_*`, `CHIAKI_LIB_ENABLE_*`).
  - Many options are tri-state (`AUTO|ON|OFF`), not booleans.
- GUI behavior is heavily settings-driven via `Settings` and `QmlSettings`; avoid hardcoding defaults in session code.
- Keep platform-specific logic behind existing guards (`Q_OS_*`, `WIN32`, `CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE`, `CHIAKI_GUI_ENABLE_SETSU`, etc.).

## Dependencies and integration points
- Core integrations: Qt6 (Core/Gui/Qml/Quick/Widgets/Svg), SDL3, FFmpeg, libplacebo, curl, Opus and the chiaki-ng core.
- Optional integrations controlled by flags: SpeexDSP, libdatachannel (party voice chat), HIDAPI + FFTW (Steam Deck native), Setsu (`udev` + `evdev`), Qt WebEngine (browser sign-in).
- PSN remote-connect path crosses GUI and core:
  - GUI token/connection flow in `gui/src/qmlbackend.cpp`.
  - Holepunch/RUDP primitives in the core.

## Editing boundaries
- Prefer editing first-party code under `gui/`, `test/`, `cmake/`, `scripts/`.
- Avoid broad edits in vendored trees unless explicitly required: `third-party/`, `lib/chiaki-ng-core`, `ffmpeg/`, `SDL3-*`.
- If you change build options or dependencies, update the relevant workflow/script/docs file in the same PR.