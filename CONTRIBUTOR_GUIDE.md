# Contributor Guide

This file is a quick orientation for new contributors working on `chiaki-ng`.

## What This Repository Is

`chiaki-ng` is a cross-platform PlayStation Remote Play client. The codebase is split into:

- the protocol, in the [chiaki-ng-core](https://github.com/chiaki-ng/chiaki-ng-core) submodule at [`lib/chiaki-ng-core/`](./lib/chiaki-ng-core), which other frontends share
- desktop GUI code in [`gui/`](./gui)
- command-line tooling in [`cli/`](./cli)
- build, packaging, and release scripts in [`scripts/`](./scripts) and [`.github/workflows/`](./.github/workflows)

Most feature work goes in `gui/`. Protocol changes go to chiaki-ng-core and reach this repository by updating the submodule.

## Mental Model

At a high level:

1. the core talks to the console.
2. the core receives encrypted control, video, audio, and input-related packets.
3. `gui/` decodes the media the core hands it and applies the feedback for the controllers
4. `gui/` presents video/audio and turns local user input back into network packets

If you are trying to understand a user-visible bug, start by deciding whether it lives in:

- protocol/session logic
- decode/receive timing
- renderer/audio device handling
- QML/UI behavior

## Important Directories

### Core

- [`lib/chiaki-ng-core/include/libchiaking/`](./lib/chiaki-ng-core/include/libchiaking): the public API. Include the faces at its top level (`play.hpp`, `consoles.hpp`, `users.hpp`, ...), not the `detail/` headers behind them
- the rest of [`lib/chiaki-ng-core/`](./lib/chiaki-ng-core) is the core's own repository, with its own tests and build documentation

The app reaches the core through a few files:

- [`gui/src/corelibrary.cpp`](./gui/src/corelibrary.cpp): the open core for a profile
- [`gui/src/corestores.cpp`](./gui/src/corestores.cpp): where the core saves consoles and users, which is `Settings`
- [`gui/src/streamsession.cpp`](./gui/src/streamsession.cpp): a session, as the core's media sink and event listener
- [`gui/src/discoverymanager.cpp`](./gui/src/discoverymanager.cpp): finding and waking consoles

### Desktop GUI

- [`gui/include/`](./gui/include): C++ GUI headers
- [`gui/src/`](./gui/src): Qt/QML integration, renderer, session bridge
- [`gui/src/qml/`](./gui/src/qml): QML views, dialogs, stream UI
- [`gui/res/`](./gui/res): icons, shaders, bundled assets

Key desktop files:

- [`gui/src/qmlmainwindow.cpp`](./gui/src/qmlmainwindow.cpp): main renderer/window integration, libplacebo, swapchain handling
- [`gui/src/qmlbackend.cpp`](./gui/src/qmlbackend.cpp): bridge between QML and the session/runtime backend
- [`gui/src/streamsession.cpp`](./gui/src/streamsession.cpp): live stream session logic, controller/audio/video hooks
- [`gui/src/videodecoder.cpp`](./gui/src/videodecoder.cpp): FFmpeg decoding, on its own thread
- [`gui/src/settings.cpp`](./gui/src/settings.cpp): persistent settings

### Tests

- [`test/`](./test): unit tests for the app. The built app reads and writes your real settings; `Settings` follows `QSettings::setDefaultFormat`, so a test can keep to a temporary folder with that and `QSettings::setPath`
- current unit coverage is relatively small, so a lot of media/rendering changes still need manual validation

### Packaging and CI

- [`scripts/flatpak/`](./scripts/flatpak): Flatpak manifests and patches
- [`scripts/build-*.sh`](./scripts): dependency and packaging helper scripts
- [`.github/workflows/`](./.github/workflows): CI and release automation

If a dependency version changes, check all three places:

- `CMakeLists.txt`
- `scripts/`
- GitHub workflow files

## How The Main Runtime Fits Together

### Video Path

For desktop streaming, the rough path is:

1. the core receives, reassembles and hands a frame to `StreamSession::on_video`, which must never block
2. the frame is queued for [`gui/src/videodecoder.cpp`](./gui/src/videodecoder.cpp), which decodes through FFmpeg on its own thread
3. a decoded frame is pulled on the frame thread in [`gui/src/qmlbackend.cpp`](./gui/src/qmlbackend.cpp)
4. GUI queues and renders it through libplacebo in [`gui/src/qmlmainwindow.cpp`](./gui/src/qmlmainwindow.cpp)
5. Qt Quick overlays/menu content are composited on top

When debugging video issues, separate:

- packet loss / decode errors
- timestamp / pacing problems
- GPU interop problems
- QML overlay/swapchain issues

### Audio Path

The core hands Opus packets to `StreamSession::on_audio`, which decodes them with the core's `AudioDecoder` and queues them for SDL output.

Microphone capture and send-back is the reverse path:

- SDL/Qt audio input on desktop
- optional processing / echo cancellation
- Opus encode
- `Microphone::push` on the core's session

### Input Path

Controller input is gathered in the GUI/session layer and sent through `Controllers::send` on the core's session. If a problem only reproduces on one frontend, start in that platform’s session/UI layer before touching shared protocol code.

## Where To Start For Common Tasks

### UI or Menu Bug

Start in:

- [`gui/src/qml/`](./gui/src/qml)
- then trace into [`gui/src/qmlbackend.cpp`](./gui/src/qmlbackend.cpp) or [`gui/src/qmlmainwindow.cpp`](./gui/src/qmlmainwindow.cpp) if it crosses into C++

### Renderer Bug

Start in:

- [`gui/src/qmlmainwindow.cpp`](./gui/src/qmlmainwindow.cpp)
- libplacebo version/pinning in `CMakeLists.txt`, `scripts/flatpak`, and workflow files

### Audio/Mic Bug

Start in:

- [`gui/src/streamsession.cpp`](./gui/src/streamsession.cpp)
- the core's `src/core/media/`

### Session/Connection Bug

Start in:

- [`gui/src/streamsession.cpp`](./gui/src/streamsession.cpp), for how the session ended: its `play::Outcome` names the step and the cause
- the core's `src/core/play/` and `src/core/net/`

## Practical Workflow

For most changes:

1. inspect the relevant shared/runtime path first
2. make the smallest change that fixes the specific failure mode
3. rebuild in the Flatpak dev environment if you are touching GUI/media code
4. run `ctest --test-dir build --output-on-failure`
5. if the change affects streaming, renderer selection, audio devices, or session setup, do a live/manual test too

## Things That Commonly Need Extra Care

- renderer/backend changes: often require matching updates in QML, C++, CMake, Flatpak scripts, and CI pins
- dependency upgrades: must be kept consistent across system requirements and bundled build scripts
- audio/video timing changes: can look correct in unit tests but still regress live playback
- QML `Window` vs `Item` behavior: input/focus handlers often need to live on focusable `Item`s, not top-level windows
- git worktree hygiene: packaging and CI files are easy to miss when changing runtime dependencies

## Good First Reading Order

If you are brand new, this order gives a decent map quickly:

1. [`README.md`](./README.md)
2. [`CMakeLists.txt`](./CMakeLists.txt)
3. [`gui/src/qmlmainwindow.cpp`](./gui/src/qmlmainwindow.cpp)
4. [`gui/src/streamsession.cpp`](./gui/src/streamsession.cpp)
5. [`gui/src/corelibrary.cpp`](./gui/src/corelibrary.cpp)
6. [`lib/chiaki-ng-core/README.md`](./lib/chiaki-ng-core/README.md)

<!-- created by codex agent -->
