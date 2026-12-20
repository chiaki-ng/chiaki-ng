#!/bin/bash
# The app links LLVM's C++ library while Qt uses the one in macOS. This checks that standard types go
# from one to the other and back unharmed, for both processors (x86_64 only where Rosetta is installed).
# usage: macos/libcxx-abi-test.sh <folder of build-deps.sh>
set -euo pipefail

DEPS="$(cd "$1" && pwd)"
SOURCE="$(cd "$(dirname "$0")" && pwd)/libcxx-abi-test"
TARGET="$(cat "$DEPS/target")"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT

for arch in arm64 x86_64; do
	flags=(-std=c++20 -O1 -arch "$arch" -mmacosx-version-min="$TARGET")
	# Built as Qt is, then as the app is
	clang++ "${flags[@]}" -dynamiclib -install_name "@rpath/libsystemside.dylib" \
		"$SOURCE/library.cpp" -o "$out/libsystemside.dylib"
	clang++ "${flags[@]}" -nostdinc++ -isystem "$DEPS/libcxx/include/c++/v1" -nostdlib++ \
		"$SOURCE/program.cpp" "$DEPS/libcxx/lib/libc++.a" -lc++abi "$out/libsystemside.dylib" -Wl,-rpath,"$out" -o "$out/program"
	if otool -L "$out/program" | grep -q 'libc++\.1'; then
		echo "The $arch program still loads the system's libc++" >&2
		exit 1
	fi
	otool -L "$out/libsystemside.dylib" | grep -q 'libc++\.1'
	if ! arch -"$arch" /usr/bin/true 2> /dev/null; then
		echo "C++ library test: $arch can't run on this Mac, skipped"
		continue
	fi
	arch -"$arch" "$out/program"
	echo "C++ library test: $arch passed"
done
