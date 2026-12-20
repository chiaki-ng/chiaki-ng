# Party voice chat: the libraries behind it

Party voice chat needs WebRTC connections. The core library makes them with libdatachannel, which is linked into the app together with what it needs. `scripts/build-libdatachannel.sh` downloads, checks and builds all of them; the Flatpak builds the same from `scripts/flatpak/libdatachannel.yaml`.

| Library | Version | Licence |
| --- | --- | --- |
| [libdatachannel](https://github.com/paullouisageneau/libdatachannel) | 0.24.6, changed | Mozilla Public License 2.0 |
| [libjuice](https://github.com/paullouisageneau/libjuice) | 1.7.4, changed | Mozilla Public License 2.0 |
| [libsrtp](https://github.com/cisco/libsrtp) | 2.8.1 | BSD, 3 clauses |
| [usrsctp](https://github.com/paullouisageneau/usrsctp) | fec583d | BSD, 3 clauses |
| [plog](https://github.com/SergiusTheBest/plog) | 1.1.11 | MIT |

Their licences are in `LICENSES/party-voice-libraries.txt`, which has to change with the versions above. It comes with every download: in `share/licenses/chiaki-ng` of the AppImage and the Flatpak, beside `chiaki.exe` in the Windows zip and installer, and in `Contents/Resources` of the Mac app.

Two patches are applied, both in `scripts/flatpak`. Neither is an upstream feature, and the changed files stay under the Mozilla Public License 2.0:

* `libjuice-goog-network-info.patch` adds a GOOG-NETWORK-INFO attribute to every connection check. PlayStation's voice server doesn't answer checks without it.
* `libdatachannel-sha1-dtls-signatures.patch` adds the setting `allowSha1DtlsSignatures`, which is off by default. PlayStation's voice server signs with SHA-1, which OpenSSL 3 refuses otherwise. The core turns it on for the connection to that server only, never for the direct ones to other members.

The OpenSSL has to be the one the app and Qt use. On systems where it isn't found by itself, name it with `OPENSSL_ROOT_DIR`.

Without these libraries, or with a libdatachannel that lacks the patches, the app still builds. CMake then says `Party voice chat disabled`, and the app doesn't show voice chat.

## The echo of the voices

The voices play beside the game, and both microphones, the party's and the stream's, take them out again. An echo canceller finds an echo only within the time it looks back, so the voices may not wait longer than that:

* The audio device takes 10 ms at a time, or as much as the stream asked for if it opened the device first. That is `Buffer` in the settings, up to 100 ms.
* Voices wait for up to one such buffer and 80 ms more. What is older is dropped, so a larger `Buffer` doesn't break the voices up.
* The canceller looks back for 180 ms and twice the buffer (`EchoCanceller::TailMs`): the wait, the buffer that plays, and 100 ms for the hardware and the room. That is 200 ms with a buffer of 10 ms, 280 ms with 50 ms and 380 ms with 100 ms. The stream's canceller does so only during a voice chat, and looks back for 100 ms otherwise.

A headset or speaker that adds more than those 100 ms by itself, as some do over Bluetooth, can let an echo through when a microphone hears it.
