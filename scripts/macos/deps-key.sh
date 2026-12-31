#!/bin/bash
# Prints the name of the macOS libraries that the files building them make: a new one whenever any of
# them changes. The CI cache and the published archives of the libraries (see publish-deps.sh) go by it.
#
# usage: macos/deps-key.sh
set -euo pipefail

cd "$(dirname "$0")/../.."
# The libraries are built with its compilers and SDK
XCODE="$(xcodebuild -version | sed -n 's/^Xcode //p')"
files=(scripts/macos/build-deps.sh scripts/macos/libcxx-abi-test.sh scripts/macos/libcxx-abi-test/*
	scripts/build-sdl3.sh scripts/flatpak/sdl3-*.patch scripts/build-libdatachannel.sh
	scripts/flatpak/libjuice-*.patch scripts/flatpak/libdatachannel-*.patch)
sum="$(for file in "${files[@]}"; do echo "$file"; shasum -a 256 < "$file"; done | shasum -a 256 | cut -c 1-16)"
echo "macos-universal-deps-xcode$XCODE-$sum"
