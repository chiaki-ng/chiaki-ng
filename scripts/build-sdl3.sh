#!/bin/bash

set -xe

cd $(dirname "${BASH_SOURCE[0]}")/..
# DualSense haptics over Bluetooth need this SDL3 patch; chiaki-ng's CMake turns them on when it finds the
# marker the install leaves behind. The other patch tells which effect each trigger is playing
WAVEFORM_PATCH="$(pwd)/scripts/flatpak/sdl3-dualsense-waveform.patch"
TRIGGER_STATE_PATCH="$(pwd)/scripts/flatpak/sdl3-dualsense-trigger-state.patch"
cd "./$1"
MSYSTEM_LOWER="$(printf '%s' "${MSYSTEM:-}" | tr '[:upper:]' '[:lower:]')"

SDL_VER=3.4.18
URL=https://github.com/libsdl-org/SDL/releases/download/release-${SDL_VER}/SDL3-${SDL_VER}.tar.gz
FILE=SDL3-${SDL_VER}.tar.gz
DIR=SDL3-${SDL_VER}

if [ ! -d "$DIR" ]; then
	curl -L "$URL" -O
	tar -xf "$FILE"
fi

cd "$DIR" || exit 1
if [ ! -f .chiaki-dualsense-waveform ]; then
	git apply -p1 "$WAVEFORM_PATCH"
	touch .chiaki-dualsense-waveform
fi
if [ ! -f .chiaki-dualsense-trigger-state ]; then
	git apply -p1 "$TRIGGER_STATE_PATCH"
	touch .chiaki-dualsense-trigger-state
fi
INSTALL_PREFIX="${INSTALL_PREFIX:=/usr}"
WINDOWS_ARM_CMAKE_ARGS=()
WINDOWS_ARM_SHARED_LINKER_FLAGS=()
if [[ "$MSYSTEM_LOWER" == "clangarm64" ]]; then
    WINDOWS_ARM_CMAKE_ARGS=(
        -DCMAKE_C_COMPILER=clang
        -DCMAKE_SYSTEM_NAME=Windows
        -DCMAKE_SYSTEM_PROCESSOR=ARM64
    )
    CLANG_RT_BUILTINS_DIR=""
    if command -v clang >/dev/null 2>&1; then
        CLANG_RT_BUILTINS_LIB=$(clang --print-file-name=libclang_rt.builtins-aarch64.a)
        if [[ -n "$CLANG_RT_BUILTINS_LIB" && -f "$CLANG_RT_BUILTINS_LIB" ]]; then
            CLANG_RT_BUILTINS_DIR=$(dirname "$CLANG_RT_BUILTINS_LIB")
        fi
    fi
    WINDOWS_ARM_SHARED_LINKER_FLAGS=(
        -DCMAKE_SHARED_LINKER_FLAGS="-L${CLANG_RT_BUILTINS_DIR:-/clangarm64/lib} -lclang_rt.builtins-aarch64"
    )
fi
cmake \
    -S . -B build -G "Ninja" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" \
    -DSDL_TESTS=OFF \
    -DSDL_EXAMPLES=OFF \
    "${WINDOWS_ARM_CMAKE_ARGS[@]}" \
    "${WINDOWS_ARM_SHARED_LINKER_FLAGS[@]}"

cmake --build build --config RelWithDebInfo --clean-first
cmake --install build --prefix "$INSTALL_PREFIX"
mkdir -p "$INSTALL_PREFIX/share/chiaki-ng"
touch "$INSTALL_PREFIX/share/chiaki-ng/sdl3-dualsense-waveform"
