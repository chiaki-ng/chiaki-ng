# Building the Flatpak Yourself

!!! Warning "For Advanced Users Only"

    This is for advanced users who are comfortable going through the build process themselves, such as those who want to build on top of the changes I have made. For regular users, please install using the [Installation Section](../setup/installation.md){target="_blank" rel="noopener"}.

## Prerequisites

1. A linux operating system (can of course use a VM via VMWare, virtual box, WSL2, etc.)

2. The following packages (install instructions separated by Linux distribution below):

    1. gpg

    2. curl

    3. flatpak

    4. flatpak-builder

    === "Ubuntu/Debian"

        ``` bash
        sudo apt update && sudo apt install -y gnupg curl flatpak flatpak-builder
        ```

    === "RHEL/CentOS"

        ``` bash
        sudo yum update && sudo yum install -y gnupg curl flatpak flatpak-builder
        ```

    === "Arch Linux"

        ``` bash
        sudo pacman -Syy && sudo pacman -S gnupg curl flatpak flatpak-builder
        ```

    === "Steam OS"

        !!! Note

            Steam OS is a read-only filesystem so you will need to temporarily disable this to install flatpak-builder. Additionally, keep in mind that your installed packages may get wiped during a system update and need to be reinstalled following this process again in the future. 

        1. Disable read-only mode

            ``` bash
            sudo steamos-readonly disable
            ```

        2. Init keyring

            ``` bash
            sudo pacman-key --init
            ```

        3. Populate keyring with Arch Linux keys

            ``` bash
            sudo pacman-key --populate archlinux
            ```

        4. Populate keyring with Holo keys

            ``` bash
            sudo pacman-key --populate holo
            ```

        5. Install dependencies

            ``` bash
            sudo pacman -Syy && sudo pacman -S flatpak-builder
            ```

        6. Re-enable read-only mode

            ``` bash
            sudo steamos-readonly enable
            ```

3. [Flathub](https://flathub.org/home){target="_blank" rel="noopener"}, the default flatpak repository

    ``` bash
    flatpak remote-add --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo
    ```

## Building the Flatpak

### Get Flatpak Dependencies

1. Install the necessary [flatpak runtime](https://docs.flatpak.org/en/latest/basic-concepts.html#runtimes){target="_blank" rel="noopener"}, associated [sdk](https://docs.flatpak.org/en/latest/building-introduction.html#software-development-kits-sdks){target="_blank" rel="noopener"}, and base app.

    ```bash
    flatpak install -y flathub org.kde.Platform//6.11 flathub org.kde.Sdk//6.11 flathub io.qt.qtwebengine.BaseApp//6.11
    ```

2. Create a directory for your build files and switch into it

    ```bash
    mkdir -p ~/build-chiaki-ng-flatpak && cd ~/build-chiaki-ng-flatpak
    ```

3. Get the [flatpak manifest file](https://docs.flatpak.org/en/latest/manifests.html){target="_blank" rel="noopener"} for `chiaki-ng`

    ```
    curl -Lo chiaki-ng.yaml https://raw.githubusercontent.com/chiaki-ng/chiaki-ng/main/scripts/flatpak/chiaki4deck.yaml
    ```

4. Get the patch files

    1. 0001-vulkan-ignore-frames-without-hw-context.patch

        ```
        curl -LO https://raw.githubusercontent.com/chiaki-ng/chiaki-ng/main/scripts/flatpak/0001-vulkan-ignore-frames-without-hw-context.patch
        ```

    2. The patches for SDL3 and for the libraries of party voice chat

        ```
        for patch in sdl3-dualsense-waveform sdl3-dualsense-trigger-state libjuice-goog-network-info libdatachannel-sha1-dtls-signatures; do
            curl -LO "https://raw.githubusercontent.com/chiaki-ng/chiaki-ng/main/scripts/flatpak/$patch.patch"
        done
        ```

5. Get the files with the Python modules and the libraries of party voice chat

    ```
    curl -LO https://raw.githubusercontent.com/chiaki-ng/chiaki-ng/main/scripts/flatpak/python3-modules.yaml
    curl -LO https://raw.githubusercontent.com/chiaki-ng/chiaki-ng/main/scripts/flatpak/libdatachannel.yaml
    ```

### Create `gpg` Key for Signing your Builds and Repositories

1. Create the [gpg](https://gnupg.org/gph/en/manual/c14.html){target="_blank" rel="noopener"} key pair

    ``` bash
    gpg --quick-gen-key chiaki-ng-diy
    ```

2. Export public key (private key stays on your machine in your gpg directory) [~/.gnupg by default].

    ``` bash
    gpg --export chiaki-ng-diy > chiaki-ng-diy.gpg
    ```

### Create Flatpak

4. Build the flatpak for `chiaki-ng`

    ``` bash
    flatpak-builder --repo=chiaki-ng-diy --force-clean build chiaki-ng.yaml --gpg-sign chiaki-ng-diy
    ```

    !!! Question "How long :clock: will this take?"

        This build process is compiling first the dependencies and then Chiaki itself with the updates included in `chiaki-ng`. This will take a long while (read: 15+ minutes depending on the resources of the build system itself) the first time it runs. However, since flatpak caches builds, if you make changes to just the `chiaki-ng` repo code and then run a new build, it will import the dependencies from cache and only start building from scratch when it detects the first change in the stack. This results in subsequent builds going much faster than the first build you make.

5. Update static deltas (makes upgrading require less downloaded data for end-users)

    ``` bash
    flatpak build-update-repo chiaki-ng-diy --generate-static-deltas --gpg-sign=chiaki-ng-diy
    ```


## Adding your Own Remote and Installing from It

1. Add the repository you built as a local remote repository

    ``` bash
    flatpak --user remote-add --gpg-import chiaki-ng-diy.gpg chiaki-ng-diy ~/build-chiaki-ng-flatpak/chiaki-ng-diy
    ```

2. Install your self-built `chiaki-ng` flatpak from your new remote

    ``` bash
    flatpak --user install chiaki-ng-diy io.github.streetpea.Chiaki4deck
    ```

## Building the macOS App for Intel and Apple Silicon

The macOS download is one app for Intel and Apple Silicon Macs with macOS 12 (Monterey) or later. It is built on an Apple Silicon Mac with Xcode. Homebrew's libraries only run on the macOS they were built for, so it uses none of them, only these tools:

``` bash
brew install cmake ninja meson nasm pkgconf
```

1. Build the libraries. This downloads about 500 MB and takes half an hour or more; they are kept in the folder, and only what changed is built again

    ``` bash
    scripts/macos/build-deps.sh ~/chiaki-ng-macos-deps
    ```

2. Build the app, which ends up in `build-macos/chiaki-ng.app`

    ``` bash
    scripts/macos/build-universal.sh ~/chiaki-ng-macos-deps build-macos
    ```

    With `TESTS=1` in front, the tests are built and run too, for Intel as well if Rosetta is installed.

3. Sign it for this Mac

    ``` bash
    codesign --force --entitlements gui/entitlements.xml --deep --sign - build-macos/chiaki-ng.app
    ```

For an app that only has to run on your own Mac, Homebrew's libraries are quicker: install them and run `cmake` without these scripts.

## Party Voice Chat in Your Own Build

Outside of the builds above, voice chat is left out unless its library is built first; CMake says which it is with `Party voice chat enabled` or `Party voice chat disabled`. This needs `cmake`, `ninja`, `git`, `curl` and OpenSSL's headers, and puts the library in a folder of its own, where nothing else on your system is touched:

=== "Linux"

    ``` bash
    INSTALL_PREFIX=~/chiaki-ng-voice scripts/build-libdatachannel.sh build_libdatachannel
    cmake -B build -DCMAKE_PREFIX_PATH=~/chiaki-ng-voice
    ```

=== "macOS with Homebrew"

    ``` bash
    OPENSSL_ROOT_DIR="$(brew --prefix openssl@3)" INSTALL_PREFIX=~/chiaki-ng-voice scripts/build-libdatachannel.sh build_libdatachannel
    cmake -B build -DCMAKE_PREFIX_PATH="$HOME/chiaki-ng-voice;$(brew --prefix openssl@3);$(brew --prefix qt)"
    ```
