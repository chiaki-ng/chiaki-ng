#!/bin/bash
# Publishes the macOS libraries that build-deps.sh made, as assets of the macos-libraries pre-release of
# the repository, so that a CI build gets them in a minute instead of building them for hours (see
# get-deps.sh). Its downloads go there too, as a copy for when the originals are taken down.
#
# usage: macos/publish-deps.sh <folder> [--downloads]
#   --downloads  only the downloads, which an unfinished build has as well
# Needs gh, signed in or with GH_TOKEN, and zstd. GITHUB_REPOSITORY names the repository (default
# chiaki-ng/chiaki-ng). The libraries keep the folder's path in places, so a build that gets them has to
# put them in the same one: the CI's checkout always has the same path.
set -euo pipefail

[ $# -ge 1 ] || { echo "usage: $0 <folder> [--downloads]" >&2; exit 1; }
DEPS="$(cd "$1" && pwd)"
REPO="${GITHUB_REPOSITORY:-chiaki-ng/chiaki-ng}"
RELEASE=macos-libraries
KEY="$("$(dirname "$0")/deps-key.sh")"

if ! gh release view "$RELEASE" -R "$REPO" > /dev/null 2>&1; then
	gh release create "$RELEASE" -R "$REPO" --prerelease --target "${GITHUB_SHA:-$(git rev-parse HEAD)}" \
		--title "macOS build libraries (not an app release)" \
		--notes "The libraries that the macOS app is built with, and copies of their sources, for the CI builds. This is not a release of chiaki-ng: see the other releases for the app."
fi
existing="$(gh release view "$RELEASE" -R "$REPO" --json assets --jq '.assets[].name')"

# Under the names the build script fetches them by, which have their versions in them
for file in "$DEPS"/dl/*; do
	[ -f "$file" ] || continue
	case "$file" in (*.part) continue ;; esac
	grep -qxF "${file##*/}" <<< "$existing" || gh release upload "$RELEASE" -R "$REPO" "$file"
done
[ "${2:-}" != --downloads ] || exit 0

if grep -q "^$KEY\.tar\.zst\.part-" <<< "$existing"; then
	echo "$KEY is published already"
	exit 0
fi
parts="$(mktemp -d)"
# A release asset can't be over 2 GiB
tar -C "$DEPS" --exclude ./dl --exclude ./src --exclude ./log -cf - . | zstd -T0 -12 |
	split -b 1900m - "$parts/$KEY.tar.zst.part-"
gh release upload "$RELEASE" -R "$REPO" "$parts"/*
rm -rf "$parts"
echo "Published $KEY"
