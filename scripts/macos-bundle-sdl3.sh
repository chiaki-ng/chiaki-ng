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

# Lists "file<tab>library" for everything in the bundle that loads a library from outside it
outside() {
	find "$APP/Contents" -type f \( -name '*.dylib' -o -perm -100 \) | while IFS= read -r file; do
		# A library lists its own name too, which nothing loads
		own=$(otool -D "$file" 2>/dev/null | tail -n 1)
		otool -L "$file" 2>/dev/null | awk '/^\t/ { sub(/^\t/, ""); sub(/ \(compatibility.*/, ""); print }' | sort -u | while IFS= read -r reference; do
			case "$reference" in
				(@*|/usr/lib/*|/System/*|"$own") ;;
				(*) printf '%s\t%s\n' "$file" "$reference" ;;
			esac
		done
	done
}

# macdeployqt leaves QtWebEngineProcess looking for Homebrew's Qt, though its frameworks are in the bundle
outside | while IFS=$'\t' read -r file reference; do
	case "$file" in (*/QtWebEngineProcess) ;; (*) continue ;; esac
	framework=$(echo "$reference" | sed -n 's|.*/\([^/]*\.framework/.*\)|\1|p')
	if [ -n "$framework" ] && [ -e "$APP/Contents/Frameworks/$framework" ] && [ -e "$(dirname "$file")/../Frameworks/$framework" ]; then
		install_name_tool -change "$reference" "@executable_path/../Frameworks/$framework" "$file"
	fi
done

# One library still looking for Homebrew's copies works on the machine that built the app and nowhere else
left=$(outside)
if [ -n "$left" ]; then
	echo "The app loads libraries from outside its bundle:" >&2
	echo "$left" >&2
	exit 1
fi
