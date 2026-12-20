#!/bin/bash
# Builds chiaki-ng.app for arm64 and x86_64 in one, with the libraries of build-deps.sh.
#
# usage: macos/build-universal.sh <folder of build-deps.sh> <build folder>
#   JOBS     parallel jobs (default: the processors, at most 8)
#   TESTS=1  builds the unit tests too, and runs them for both processors (x86_64 needs Rosetta)
#
# The app ends up unsigned in <build folder>/chiaki-ng.app.
set -euo pipefail

[ $# -eq 2 ] || { echo "usage: $0 <folder of build-deps.sh> <build folder>" >&2; exit 1; }
DEPS="$(cd "$1" && pwd)"
mkdir -p "$2"
BUILD="$(cd "$2" && pwd)"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TARGET="$(cat "$DEPS/target")"
TESTS="${TESTS:-0}"
cpus="$(sysctl -n hw.ncpu)"
JOBS="${JOBS:-$((cpus < 8 ? cpus : 8))}"
APP="$BUILD/chiaki-ng.app"

unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH OBJC_INCLUDE_PATH LIBRARY_PATH CFLAGS CXXFLAGS LDFLAGS
unset CMAKE_PREFIX_PATH CMAKE_TOOLCHAIN_FILE MACOSX_DEPLOYMENT_TARGET

wanted=chiaki
enable_tests=OFF
if [ "$TESTS" = 1 ]; then
	wanted=all
	enable_tests=ON
fi

# One processor at a time: the core library and others pick their NEON or SSE code for the one they see
for arch in arm64 x86_64; do
	echo "Building chiaki-ng ($arch)"
	cmake -S "$ROOT" -B "$BUILD/$arch" -G Ninja -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/macos-universal.toolchain.cmake" -DCHIAKI_MACOS_DEPS="$DEPS" \
		-DCMAKE_OSX_ARCHITECTURES="$arch" -DCHIAKI_ENABLE_STEAMDECK_NATIVE=OFF -DCHIAKI_ENABLE_TESTS="$enable_tests"
	# Python is a tool here, which only writes source files
	if grep -vi python "$BUILD/$arch/CMakeCache.txt" | grep -E '^[^#/][^=]*=.*(/opt/homebrew|/usr/local)/(lib|include|opt|Cellar)'; then
		echo "Something installed on this Mac got into the $arch build" >&2
		exit 1
	fi
	cmake --build "$BUILD/$arch" -j "$JOBS" --target "$wanted"
done

if [ "$TESTS" = 1 ]; then
	for arch in arm64 x86_64; do
		if arch -"$arch" /usr/bin/true 2> /dev/null; then
			echo "Testing chiaki-ng ($arch)"
			ctest --test-dir "$BUILD/$arch" -j 4 --timeout 1800 --output-on-failure
		else
			echo "This Mac can't run $arch programs: its tests are skipped"
		fi
	done
fi

echo "Joining the two"
rm -rf "$APP" "$BUILD/join"
mkdir -p "$BUILD/join"
cp -a "$BUILD/arm64/gui/chiaki.app" "$APP"
mkdir -p "$APP/Contents/Frameworks" "$APP/Contents/Resources/vulkan/icd.d"
for arch in arm64 x86_64; do
	cp "$BUILD/$arch/gui/chiaki.app/Contents/MacOS/chiaki" "$BUILD/join/chiaki-$arch"
	cp "$BUILD/$arch/third-party/cpp-steam-tools/libcpp-steam-tools.dylib" "$BUILD/join/steam-$arch"
	for file in "$BUILD/join/chiaki-$arch" "$BUILD/join/steam-$arch"; do
		# The folders of this Mac, where the two found their libraries until now
		otool -l "$file" | awk '/LC_RPATH/ { getline; getline; sub(/^ *path /, ""); sub(/ \(offset.*/, ""); print }' | while IFS= read -r rpath; do
			install_name_tool -delete_rpath "$rpath" "$file"
		done
	done
	install_name_tool -add_rpath "@executable_path/../Frameworks" "$BUILD/join/chiaki-$arch"
done
lipo -create "$BUILD/join/chiaki-arm64" "$BUILD/join/chiaki-x86_64" -output "$APP/Contents/MacOS/chiaki"
lipo -create "$BUILD/join/steam-arm64" "$BUILD/join/steam-x86_64" -output "$APP/Contents/Frameworks/libcpp-steam-tools.dylib"

# bundle <file>: adds the libraries of build-deps.sh that a file in the bundle needs, and what those need
bundle() {
	local name
	otool -L "$1" | awk '/^\t@rpath\// { sub(/^\t@rpath\//, ""); print $1 }' | sort -u | while IFS= read -r name; do
		if [ -e "$DEPS/universal/lib/$name" ] && [ ! -e "$APP/Contents/Frameworks/$name" ]; then
			cp -L "$DEPS/universal/lib/$name" "$APP/Contents/Frameworks/$name"
			bundle "$APP/Contents/Frameworks/$name"
		fi
	done
}
bundle "$APP/Contents/MacOS/chiaki"
# Qt opens these two by name: "vulkan", and OpenSSL for its TLS plugin
[ -e "$APP/Contents/Frameworks/libvulkan.1.dylib" ]
ln -s libvulkan.1.dylib "$APP/Contents/Frameworks/vulkan"
[ -e "$APP/Contents/Frameworks/libssl.3.dylib" ]
cp "$DEPS"/moltenvk/* "$APP/Contents/Resources/vulkan/icd.d/"

qml=(-qmldir="$ROOT/gui/src/qml")
if [ -d "$DEPS/qt/lib/QtWebEngineCore.framework" ]; then
	# With WEBENGINE=1. The sign-in page makes its web view from a string, where macdeployqt doesn't see the import
	mkdir -p "$BUILD/join/qml"
	cp "$ROOT/scripts/qtwebengine_import.qml" "$BUILD/join/qml/"
	qml+=(-qmldir="$BUILD/join/qml")
fi
# It signs what it has changed, as arm64 code has to be, so that the app runs before it is signed for good
install_name_tool -add_rpath "$DEPS/qt/lib" "$APP/Contents/MacOS/chiaki"
"$DEPS/qt/bin/macdeployqt" "$APP" "${qml[@]}" -libpath="$DEPS/qt/lib"
# Where this Mac is, which nothing in the app asks for; one of them wants a library that isn't there
rm -rf "$APP/Contents/PlugIns/position"
if otool -l "$APP/Contents/MacOS/chiaki" | grep -qF "path $DEPS/qt/lib "; then
	install_name_tool -delete_rpath "$DEPS/qt/lib" "$APP/Contents/MacOS/chiaki"
fi

python3 -I "$ROOT/scripts/macos/check-app.py" "$APP" --target "$TARGET"
rm -rf "$BUILD/join"
echo "The app is $APP"
