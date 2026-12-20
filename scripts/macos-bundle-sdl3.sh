#!/bin/bash

# Puts the SDL3 the app was built with into its bundle. Run it after macdeployqt, which may have
# taken Homebrew's SDL3 instead: that one lacks the DualSense patch. Sign the app afterwards.

set -e

if [ $# -ne 2 ]; then
	echo "usage: $0 <app> <libSDL3.0.dylib>" >&2
	exit 1
fi

APP="$1"
LIB="$2"
NAME=libSDL3.0.dylib
BUNDLED="@executable_path/../Frameworks/$NAME"
EXE="$APP/Contents/MacOS/chiaki"

mkdir -p "$APP/Contents/Frameworks"
rm -f "$APP"/Contents/Frameworks/libSDL3*.dylib "$APP"/Contents/MacOS/libSDL3*.dylib
# -L, as the name in a prefix can be a link to the versioned file
cp -L "$LIB" "$APP/Contents/Frameworks/$NAME"
chmod u+w "$APP/Contents/Frameworks/$NAME"
install_name_tool -id "$BUNDLED" "$APP/Contents/Frameworks/$NAME"

# Homebrew's FFmpeg libraries may link SDL too, so everything in the bundle is pointed at the one copy
while IFS= read -r file; do
	otool -L "$file" 2>/dev/null | awk 'NR > 1 { print $1 }' | grep '/libSDL3[^/]*\.dylib$' | while IFS= read -r reference; do
		if [ "$reference" != "$BUNDLED" ]; then
			install_name_tool -change "$reference" "$BUNDLED" "$file"
		fi
	done || true
done < <(echo "$EXE"; find "$APP/Contents/Frameworks" -maxdepth 1 -type f -name '*.dylib')

if ! otool -L "$EXE" | grep -qF "$BUNDLED"; then
	echo "$EXE does not load the bundled SDL3:" >&2
	otool -L "$EXE" >&2
	exit 1
fi
