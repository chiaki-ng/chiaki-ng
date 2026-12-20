#!/bin/bash

set -xe

if [ "$(uname -m)" = "aarch64" ]
then
    export GCC_STRING="gcc_arm64"
else
    export GCC_STRING="gcc_64"
fi

export QT_DIR="$(find ${QT_PATH} -maxdepth 1 -type d -name "${QT_VERSION}")"
export PATH="${QT_DIR}/${GCC_STRING}/bin:$PATH"
if [ -f "${HOME}/chiaki-venv/bin/activate" ]
then
   source "${HOME}/chiaki-venv/bin/activate"
fi

# sometimes there are errors in linuxdeploy in docker/podman when the appdir is on a mount
appdir=${1:-`pwd`/appimage/appdir}

rm -rf appimage && mkdir -p appimage

scripts/build-ffmpeg.sh appimage
scripts/build-sdl3.sh appimage
scripts/build-libplacebo.sh appimage
scripts/build-hidapi.sh appimage

rm -rf build_appimage && mkdir -p build_appimage
cd build_appimage 
qt-cmake \
	-GNinja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCHIAKI_ENABLE_TESTS=ON \
	-DCHIAKI_ENABLE_GUI=ON \
	-DCHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER=ON \
	-DCMAKE_INSTALL_PREFIX=/usr \
	..
cd ..

ninja -C build_appimage
ctest --test-dir build_appimage --output-on-failure

DESTDIR="${appdir}" ninja -C build_appimage install

cd appimage

export ARCH="$(uname -m)"
curl -L -O https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-${ARCH}.AppImage
chmod +x linuxdeploy-${ARCH}.AppImage

export LD_LIBRARY_PATH="${QT_DIR}/${GCC_STRING}/lib:$(pwd)/../build_appimage/third-party/cpp-steam-tools:$LD_LIBRARY_PATH"
export QML_SOURCES_PATHS="$(pwd)/../gui/src/qml"
export EXTRA_QT_MODULES="waylandclient;waylandcompositor"
export EXTRA_PLATFORM_PLUGINS="libqwayland-egl.so;libqwayland-generic.so;libqeglfs.so;libqminimal.so;libqminimalegl.so;libqvkkhrdisplay.so;libqvnc.so;libqoffscreen.so;libqlinuxfb.so"
curl -L -O https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-${ARCH}.AppImage
chmod +x linuxdeploy-plugin-qt-${ARCH}.AppImage

# Qt WebEngine's bundled NSS loads its crypto modules at runtime. Without them the
# host's modules are loaded instead, NSS fails to initialize and the PSN login crashes.
NSS_LIB_DIR="/usr/lib/$(gcc -print-multiarch)"
NSS_MODULE_ARGS=()
for nss_module in libsoftokn3.so libfreebl3.so libfreeblpriv3.so libnssckbi.so; do
    # Ubuntu 20.04 keeps the modules in an nss subdirectory
    if [ -f "${NSS_LIB_DIR}/nss/${nss_module}" ]; then
        NSS_MODULE_ARGS+=(--library="${NSS_LIB_DIR}/nss/${nss_module}")
    else
        NSS_MODULE_ARGS+=(--library="${NSS_LIB_DIR}/${nss_module}")
    fi
done

./linuxdeploy-${ARCH}.AppImage \
    --appdir="${appdir}" \
    -e "${appdir}/usr/bin/chiaki" \
    -d "${appdir}/usr/share/applications/chiaking.desktop" \
    "${NSS_MODULE_ARGS[@]}" \
    --plugin qt \
    --exclude-library='libva*' \
    --exclude-library='libvulkan*' \
    --output appimage

# The host may have no SDL3, or one without the DualSense patch
if [ ! -f "${appdir}/usr/lib/libSDL3.so.0" ]; then
    echo "libSDL3 isn't bundled" >&2
    exit 1
fi

# NSS must load its modules from the AppImage, not from the host
for nss_module in libsoftokn3.so libfreebl3.so libfreeblpriv3.so libnssckbi.so; do
    if [ ! -f "${appdir}/usr/lib/${nss_module}" ]; then
        echo "${nss_module} isn't bundled next to libnss3.so" >&2
        exit 1
    fi
done
mv chiaki-ng-${ARCH}.AppImage chiaki-ng.AppImage
