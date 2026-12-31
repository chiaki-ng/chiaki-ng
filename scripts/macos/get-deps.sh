#!/bin/bash
# Gets the macOS libraries that publish-deps.sh published for the files that build them now, into the
# folder, which must be the one they were built in. Fails when there are none.
#
# usage: macos/get-deps.sh <folder>
# Needs gh, with GH_TOKEN in CI, and zstd. GITHUB_REPOSITORY names the repository (default
# chiaki-ng/chiaki-ng).
set -euo pipefail

[ $# -eq 1 ] || { echo "usage: $0 <folder>" >&2; exit 1; }
REPO="${GITHUB_REPOSITORY:-chiaki-ng/chiaki-ng}"
KEY="$("$(dirname "$0")/deps-key.sh")"

if ! gh release view macos-libraries -R "$REPO" --json assets --jq '.assets[].name' 2> /dev/null |
	grep -q "^$KEY\.tar\.zst\.part-"; then
	echo "No macOS libraries are published as $KEY" >&2
	exit 1
fi
parts="$(mktemp -d)"
gh release download macos-libraries -R "$REPO" -p "$KEY.tar.zst.part-*" -D "$parts"
rm -rf "$1"
mkdir -p "$1"
cat "$parts"/* | zstd -d | tar -xf - -C "$1"
rm -rf "$parts"
echo "Got $KEY"
