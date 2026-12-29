# chiaki-ng standalone

!!! Abstract "PlayStation Remote Play for everyone"

    chiaki-ng standalone is the chiaki-ng app for Linux (including the Steam Deck), Windows and macOS. It streams your own PS5 or PS4 at home or over the internet, and it's free and open source. This site gets you up and running with it.

## Getting Started

Start by visiting the [Setup section](setup/index.md) and following each of the subsections to learn how to set up chiaki-ng standalone.

## The chiaki-ng Apps

| App | For | Where to get it |
|---|---|---|
| **chiaki-ng standalone** (this site) | Linux, Steam Deck, Windows, and macOS 12 or later on Intel and Apple Silicon | [Installation](setup/installation.md) |
| [**chiaki-ng for Apple**](apple/index.md) | iPhone and iPad; the Mac version is coming soon | [App Store](https://apps.apple.com/app/chiaki-ng/id6829672217){target="_blank" rel="noopener"} |
| [**chiaki-ng-kt**](android/index.md) | Android | Coming soon |
| [**akira**](switch/index.md) | Nintendo Switch and Switch 2 | [GitHub](https://github.com/chiaki-ng/akira/releases){target="_blank" rel="noopener"} |

All of them are built on the [chiaki-ng core](https://github.com/chiaki-ng/chiaki-ng-core){target="_blank" rel="noopener"}, the Remote Play protocol as a library of its own. Android forks and other apps can use it too under the terms of its license, the AGPL v3. See [chiaki-ng-kt](android/index.md#building-on-the-chiaki-ng-core) for more.

## Supporting

[Buy me a coffee](https://buymeacoffee.com/streetpea){target="_blank" rel="noopener"}

## Code Signing Policy

The Windows releases are signed. Free code signing provided by [SignPath.io](https://about.signpath.io/){target="_blank" rel="noopener"}, certificate by [SignPath Foundation](https://signpath.org/){target="_blank" rel="noopener"}. See the [Code signing policy](code-signing-policy.md) and the [Privacy Policy](privacy.md).

## Getting Updates

Visit [chiaki-ng standalone releases](updates/releases.md) for instructions on updating to the newest release, with notes for each release.

## Additional Information

### About Chiaki

[Chiaki](https://git.sr.ht/~thestr4ng3r/chiaki){target="_blank" rel="noopener"} is a "Free and Open Source PlayStation Remote Play Client" licensed under the [GNU Affero General Public License version 3](https://www.gnu.org/licenses/agpl-3.0.html){target="_blank" rel="noopener"} (AGPL V3). This license enables anyone to share and modify the source code to add additional features on the condition that they make those publicly available (copy-left) and also license them under the same AGPL V3 license.

### About `chiaki-ng`

`chiaki-ng` aims to serve as a next generation of Chiaki bringing new features and changes to the existing project which is now in maintenance mode. chiaki-ng standalone is available on Linux, Windows, and macOS, and the [apps above](#the-chiaki-ng-apps) bring chiaki-ng to Apple devices, Android and the Nintendo Switch.

!!! Question "Where is chiaki-ng standalone available?"

    There is a flatpak on flathub for Linux (https://flathub.org/apps/io.github.streetpea.Chiaki4deck){target="_blank" rel="noopener"} as well as packages for Linux, Windows, and macOS 12 (Monterey) or later on Intel and Apple Silicon on the [releases page](https://github.com/chiaki-ng/chiaki-ng/releases){target="_blank" rel="noopener"}. On Apple Silicon with macOS 26 (Tahoe) or later you'll also be able to use [chiaki-ng for Apple](apple/index.md), whose Mac version is coming soon. See the [Installation section](setup/installation.md){target="_blank" rel="noopener"} to get started.
    
For users that want to build from source, I have also provided the updated source code on the accompanying GitHub repo (the link to the GitHub is on the top right [top left menu on mobile] of the site banner you see if you scroll to the top of any page). Instructions for this are in the [DIY section](diy/buildit.md){target="_blank" rel="noopener"}. As it stands, a lot of the documentation applies to the general Chiaki flatpak in addition to the `chiaki-ng` flatpak, but instructions are specifically tailored to `chiaki-ng` and the updates included therein. To use this documentation with the Chiaki flatpak replace `io.github.streetpea.Chiaki4deck` with `re.chiaki.Chiaki` where applicable and note that the features listed in the [Updates section](updates/done.md){target="_blank" rel="noopener"} will not work with that version (they only work with `chiaki-ng` until the main `Chiaki` flatpak gets an update.)

## Submitting Documentation Updates

If you want to update the documentation to add helpful information of your own, you can scroll to the top of the page you want to edit and click the paper with pencil icon on the top right (to the right of the current page's title). This will enable you to make edits and submit them for approval. If you have more detailed edits or a new contribution, you can build the documentation locally and see the changes rendered as you make and save them by following the [Building the Documentation Yourself section](diy/builddocs.md){target="_blank" rel="noopener"}.

## Making Suggestions for Improvements to the Documentation

Please submit general issues to the [chiaki-ng GitHub](https://github.com/chiaki-ng/chiaki-ng/issues){target="_blank" rel="noopener"} as well as specific issues related to a given page by clicking the :material-heart-broken: underneath "Was this page helpful?" and opening the feedback form for the page you think needs updating.

## Acknowledgements

* Thanks to the following individuals:
    - Chiaki Authors (including but not limited to Florian Märkl)
    - Reddit users and others who have helped me in my personal Chiaki journey such as u/mintcu7000 with his getting started guide on Reddit
    - Egoistically for the RGB update patch
    - Florian Grill for his gracious help with reverse engineering the PlayStation remote play protocols
    - Kirin Ghost for creating chiaki-ng artwork

* Thanks to the following open-source projects for inspiration around Steam Deck gyro and haptics:
    - [Steam Controller Singer](https://github.com/Roboron3042/SteamControllerSinger){target="_blank" rel="noopener"}
    - [Steam Deck Gyro DSU](https://github.com/kmicki/SteamDeckGyroDSU){target="_blank" rel="noopener"}

## Maintainer

* [Street Pea](https://www.reddit.com/message/compose/?to=Street_Pea_6693){target="_blank" rel="noopener"}

## Contributors

* [Johannes Baiter](https://github.com/jbaiter){target="_blank" rel="noopener"}
* [Jamie Bartlett](https://github.com/Nikorag?tab=repositories){target="_blank" rel="noopener"}
* [Joni Bimbashi](https://github.com/jonibim){target="_blank" rel="noopener"}
* [David Rosca](https://github.com/nowrep){target="_blank" rel="noopener"}
* [Street Pea](https://github.com/streetpea){target="_blank" rel="noopener"}
* [xlanor](https://github.com/xlanor){target="_blank" rel="noopener"}
* [kyogre404](https://github.com/kyogre404){target="_blank" rel="noopener"}
