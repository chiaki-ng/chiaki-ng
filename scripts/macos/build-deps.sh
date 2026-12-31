#!/bin/bash
# Builds every library of the universal macOS app for arm64 and x86_64, each for the oldest macOS the
# app supports. Homebrew only supplies the tools: cmake, ninja, meson, nasm and pkg-config.
#
# usage: macos/build-deps.sh <folder>
#   MACOS_TARGET  the oldest macOS (default 12.0)
#   JOBS          parallel jobs (default: the processors, at most 8)
#   DEPS_MIRROR   where copies of the downloads are when the originals are gone (default the
#                 macos-libraries release of chiaki-ng)
#   DEPS_STOP_AT  a time in seconds since 1970 after which no library is started, so that a CI job ends
#                 before its limit with what it has built kept
#   WEBENGINE=1   adds Qt WebEngine, which is 500 MB. On a Mac the app signs in with a QR code or the
#                 user's own browser and never opens it
#
# The folder then holds arm64/ and x86_64/ (headers and libraries of one processor), universal/ (the
# shared libraries joined, for the bundle), libcxx/ and qt/ (both processors at once). A library that is
# there already is only built again when its recipe, its version or the target changes.
set -euo pipefail

[ $# -eq 1 ] || { echo "usage: $0 <folder>" >&2; exit 1; }
mkdir -p "$1"
DEPS="$(cd "$1" && pwd)"
SCRIPTS="$(cd "$(dirname "$0")/.." && pwd)"
TARGET="${MACOS_TARGET:-12.0}"
DEPS_MIRROR="${DEPS_MIRROR:-https://github.com/chiaki-ng/chiaki-ng/releases/download/macos-libraries}"
WEBENGINE="${WEBENGINE:-0}"
cpus="$(sysctl -n hw.ncpu)"
JOBS="${JOBS:-$((cpus < 8 ? cpus : 8))}"

# Versions. A new one needs the checksum of its archive in the fetch line of its recipe
LLVM=21.1.8
QT=6.9.3
OPENSSL=3.5.10
OPUS=1.5.2
SPEEXDSP=1.2.1
MINIUPNPC=2.3.5
FFMPEG=9.0.2
VULKAN=1.4.370.0
GLSLANG=16.7.0
LIBPLACEBO=7.387.0
MOLTENVK=1.4.2
# The version that the other systems build, with the same patches
SDL3="$(sed -n 's/^SDL_VER=//p' "$SCRIPTS/build-sdl3.sh")"
LIBDATACHANNEL="$(sed -n 's/^DATACHANNEL_VER=//p' "$SCRIPTS/build-libdatachannel.sh")"

# Nothing installed on this Mac may be found by accident
unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH OBJC_INCLUDE_PATH LIBRARY_PATH CFLAGS CXXFLAGS LDFLAGS PKG_CONFIG_PATH
unset CMAKE_PREFIX_PATH CMAKE_TOOLCHAIN_FILE
export MACOSX_DEPLOYMENT_TARGET="$TARGET"
export PYTHONDONTWRITEBYTECODE=1
FOREIGN="/opt/homebrew;/usr/local;/opt/local;/sw"

for tool in cmake ninja meson nasm pkg-config; do
	command -v "$tool" > /dev/null || { echo "$tool is missing" >&2; exit 1; }
done
mkdir -p "$DEPS/dl" "$DEPS/src" "$DEPS/log" "$DEPS/stamps"
if [ "$(cat "$DEPS/target" 2> /dev/null || echo "$TARGET")" != "$TARGET" ]; then
	echo "$DEPS was built for macOS $(cat "$DEPS/target"); use another folder for $TARGET" >&2
	exit 1
fi
echo "$TARGET" > "$DEPS/target"

# fetch <file> <sha256> <url>
# Qt and others take old versions down, so a copy of each is kept with the published libraries, see
# publish-deps.sh: it is fetched from there when the original is gone, and must have the same checksum
fetch() {
	local file="$DEPS/dl/$1"
	if [ ! -f "$file" ] || ! echo "$2  $file" | shasum -a 256 -c --status; then
		curl -fsSL --retry 5 --retry-all-errors -o "$file.part" "$3" ||
			curl -fsSL --retry 5 --retry-all-errors -o "$file.part" "$DEPS_MIRROR/$1"
		if ! echo "$2  $file.part" | shasum -a 256 -c --status; then
			echo "$1 does not have the checksum this script names: $(shasum -a 256 "$file.part")" >&2
			exit 1
		fi
		mv "$file.part" "$file"
	fi
}

# unpack <file> <folder>: a fresh copy without the archive's own top folder
unpack() {
	rm -rf "$2"
	mkdir -p "$2"
	tar -xf "$DEPS/dl/$1" -C "$2" --strip-components 1
}

# Set for each processor before a recipe runs
for_arch() {
	ARCH="$1"
	PREFIX="$DEPS/$ARCH"
	# An API that the oldest macOS lacks is an error, so nothing needs it without a check at run time
	FLAGS="-arch $ARCH -mmacosx-version-min=$TARGET -O2 -Werror=unguarded-availability"
	export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig"
	mkdir -p "$PREFIX/lib/pkgconfig"
}

# The processor as configure scripts call it
gnu_host() {
	case "$ARCH" in (arm64) echo aarch64-apple-darwin ;; (*) echo "$ARCH-apple-darwin" ;; esac
}

# cmake_build <source> <build> <options...>
cmake_build() {
	local source="$1" build="$2"
	shift 2
	rm -rf "$build"
	# Named as a cross build, so that projects which look at the processor see the right one
	cmake -S "$source" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_SYSTEM_NAME=Darwin -DCMAKE_SYSTEM_PROCESSOR="$ARCH" \
		-DCMAKE_OSX_ARCHITECTURES="$ARCH" -DCMAKE_OSX_DEPLOYMENT_TARGET="$TARGET" \
		-DCMAKE_C_FLAGS="-Werror=unguarded-availability" -DCMAKE_CXX_FLAGS="-Werror=unguarded-availability" \
		-DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_PREFIX_PATH="$PREFIX" \
		-DCMAKE_IGNORE_PREFIX_PATH="$FOREIGN" -DCMAKE_INSTALL_NAME_DIR=@rpath -DCMAKE_POSITION_INDEPENDENT_CODE=ON "$@"
	cmake --build "$build" -j "$JOBS"
	cmake --install "$build"
}

# The libraries find each other beside the app's own, wherever the app is
relative_names() {
	local library reference
	find "$PREFIX/lib" -maxdepth 1 -type f -name '*.dylib' | while IFS= read -r library; do
		reference="$(otool -D "$library" | tail -n 1)"
		case "$reference" in (@rpath/*) ;; (*) install_name_tool -id "@rpath/${reference##*/}" "$library" ;; esac
		otool -L "$library" | awk 'NR > 1 { print $1 }' | { grep "^$PREFIX/lib/" || true; } | while IFS= read -r reference; do
			install_name_tool -change "$reference" "@rpath/${reference##*/}" "$library"
		done
	done
}

# --- Recipes for one processor ---

recipe_openssl() {
	fetch "openssl-$OPENSSL.tar.gz" 809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03 \
		"https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL/openssl-$OPENSSL.tar.gz"
	unpack "openssl-$OPENSSL.tar.gz" "$WORK"
	cd "$WORK"
	# macOS keeps its certificates in /etc/ssl, which only an administrator can change
	./Configure "darwin64-$ARCH-cc" shared no-tests no-apps no-docs no-legacy --prefix="$PREFIX" --libdir=lib \
		--openssldir=/private/etc/ssl -mmacosx-version-min="$TARGET" -Werror=unguarded-availability
	make -j "$JOBS"
	make install_sw
}

recipe_opus() {
	fetch "opus-$OPUS.tar.gz" 65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1 \
		"https://downloads.xiph.org/releases/opus/opus-$OPUS.tar.gz"
	unpack "opus-$OPUS.tar.gz" "$WORK"
	cd "$WORK"
	# Its CMake files leave half of the NEON code unused
	./configure --host="$(gnu_host)" --prefix="$PREFIX" --disable-shared --enable-static --disable-doc --disable-extra-programs \
		CC=clang CFLAGS="$FLAGS" LDFLAGS="-arch $ARCH"
	make -j "$JOBS"
	make install
}

recipe_speexdsp() {
	fetch "speexdsp-$SPEEXDSP.tar.gz" 8c777343e4a6399569c72abc38a95b24db56882c83dbdb6c6424a5f4aeb54d3d \
		"https://downloads.xiph.org/releases/speex/speexdsp-$SPEEXDSP.tar.gz"
	unpack "speexdsp-$SPEEXDSP.tar.gz" "$WORK"
	cd "$WORK"
	./configure --host="$(gnu_host)" --prefix="$PREFIX" --disable-shared --enable-static --disable-examples \
		CC=clang CFLAGS="$FLAGS" LDFLAGS="-arch $ARCH"
	make -j "$JOBS"
	make install
}

recipe_miniupnpc() {
	fetch "miniupnpc-$MINIUPNPC.tar.gz" b9a1e57233216c5f62572de6d628e73e910f50cdb71e9c0eb89b169ce154d256 \
		"https://github.com/miniupnp/miniupnp/releases/download/miniupnpc_${MINIUPNPC//./_}/miniupnpc-$MINIUPNPC.tar.gz"
	unpack "miniupnpc-$MINIUPNPC.tar.gz" "$WORK"
	cmake_build "$WORK" "$WORK/build" -DUPNPC_BUILD_SHARED=OFF -DUPNPC_BUILD_TESTS=OFF -DUPNPC_BUILD_SAMPLE=OFF
}

recipe_sdl3() {
	fetch "SDL3-$SDL3.tar.gz" 9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3 \
		"https://github.com/libsdl-org/SDL/releases/download/release-$SDL3/SDL3-$SDL3.tar.gz"
	unpack "SDL3-$SDL3.tar.gz" "$WORK"
	# The same patches as scripts/build-sdl3.sh
	patch -d "$WORK" -p1 < "$SCRIPTS/flatpak/sdl3-dualsense-waveform.patch"
	patch -d "$WORK" -p1 < "$SCRIPTS/flatpak/sdl3-dualsense-trigger-state.patch"
	cmake_build "$WORK" "$WORK/build" -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_STATIC=OFF -DSDL_X11=OFF -DSDL_HIDAPI_LIBUSB=OFF
	# Tells chiaki-ng's CMake that the waveform patch is in
	mkdir -p "$PREFIX/share/chiaki-ng"
	touch "$PREFIX/share/chiaki-ng/sdl3-dualsense-waveform"
}

# For party voice chat: five static libraries from the script that the other systems use. Its C++ goes with the
# app's C++ library, see recipe_libcxx
recipe_libdatachannel() {
	rm -rf "$WORK"
	mkdir -p "$WORK"
	cat > "$WORK/toolchain.cmake" <<-END
		set(CMAKE_SYSTEM_NAME Darwin)
		set(CMAKE_SYSTEM_PROCESSOR $ARCH)
		set(CMAKE_OSX_ARCHITECTURES $ARCH CACHE STRING "")
		set(CMAKE_OSX_DEPLOYMENT_TARGET $TARGET CACHE STRING "")
		set(CMAKE_IGNORE_PREFIX_PATH "$FOREIGN")
		set(CMAKE_C_FLAGS_INIT "-Werror=unguarded-availability")
		set(CMAKE_CXX_FLAGS_INIT "-Werror=unguarded-availability -nostdinc++ -isystem \\"$DEPS/libcxx/include/c++/v1\\"")
		set(CMAKE_CXX_STANDARD_LIBRARIES "-nostdlib++ \\"$DEPS/libcxx/lib/libc++.a\\" -lc++abi")
	END
	CMAKE_TOOLCHAIN_FILE="$WORK/toolchain.cmake" CMAKE_BUILD_PARALLEL_LEVEL="$JOBS" DOWNLOADS="$DEPS/dl" \
		OPENSSL_ROOT_DIR="$PREFIX" INSTALL_PREFIX="$PREFIX" "$SCRIPTS/build-libdatachannel.sh" "$WORK"
}

recipe_ffmpeg() {
	fetch "ffmpeg-$FFMPEG.tar.xz" 8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e \
		"https://ffmpeg.org/releases/ffmpeg-$FFMPEG.tar.xz"
	unpack "ffmpeg-$FFMPEG.tar.xz" "$WORK"
	cd "$WORK"
	# Only what the stream needs, as in scripts/build-ffmpeg.sh, with Apple's decoder
	./configure --prefix="$PREFIX" --install-name-dir=@rpath --cc=clang --arch="$ARCH" --target-os=darwin --enable-cross-compile \
		--x86asmexe=nasm --extra-cflags="$FLAGS" --extra-ldflags="-arch $ARCH -mmacosx-version-min=$TARGET" \
		--disable-all --disable-autodetect --enable-shared --disable-static --enable-avcodec --enable-avformat \
		--enable-decoder=h264 --enable-decoder=hevc --enable-videotoolbox \
		--enable-hwaccel=h264_videotoolbox --enable-hwaccel=hevc_videotoolbox
	# Without nasm or NEON it would build too, and decode slowly
	if [ "$ARCH" = arm64 ]; then
		grep -q '^#define HAVE_NEON 1' config.h
	else
		grep -q '^#define HAVE_X86ASM 1' config.h
	fi
	make -j "$JOBS"
	make install
}

recipe_vulkan() {
	fetch "vulkan-headers-$VULKAN.tar.gz" e5c30210ffe513138552c12f5e3cc98224c9982df6ed93a4b7c76e7a8524ac1e \
		"https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/vulkan-sdk-$VULKAN.tar.gz"
	fetch "vulkan-loader-$VULKAN.tar.gz" 9cee8f35624609197e5d9893867bd49b6be2c527099925bf782c916883abaff3 \
		"https://github.com/KhronosGroup/Vulkan-Loader/archive/refs/tags/vulkan-sdk-$VULKAN.tar.gz"
	unpack "vulkan-headers-$VULKAN.tar.gz" "$WORK/headers"
	unpack "vulkan-loader-$VULKAN.tar.gz" "$WORK/loader"
	cmake_build "$WORK/headers" "$WORK/headers/build" -DVULKAN_HEADERS_ENABLE_MODULE=OFF
	cmake_build "$WORK/loader" "$WORK/loader/build" -DBUILD_TESTS=OFF
}

recipe_glslang() {
	fetch "glslang-$GLSLANG.tar.gz" 68b6beb0d4575fdac61b0530a46a427993543124f751fd08954048b4bf6ec04e \
		"https://github.com/KhronosGroup/glslang/archive/refs/tags/$GLSLANG.tar.gz"
	unpack "glslang-$GLSLANG.tar.gz" "$WORK"
	cmake_build "$WORK" "$WORK/build" -DBUILD_SHARED_LIBS=OFF -DENABLE_OPT=OFF -DENABLE_HLSL=OFF -DENABLE_GLSLANG_BINARIES=OFF -DGLSLANG_TESTS=OFF
}

recipe_libplacebo() {
	fetch "libplacebo-$LIBPLACEBO.tar.gz" f9e62d3774a9c4cfd198ec3abaa88294aaade2e31c04d5ab02bcf4abc98b1df5 \
		"https://github.com/haasn/libplacebo/archive/refs/tags/v$LIBPLACEBO.tar.gz"
	unpack "libplacebo-$LIBPLACEBO.tar.gz" "$WORK"
	# Its submodules, at the commits the release names; only the first ends up in the library
	local name commit sum
	while read -r name commit sum; do
		fetch "${name#*/}-$commit.tar.gz" "$sum" "https://github.com/$name/archive/$commit.tar.gz"
		unpack "${name#*/}-$commit.tar.gz" "$WORK/3rdparty/${name#*/}"
	done <<-END
		fastfloat/fast_float 97b54ca9e75f5303507699d27c6b4f4efe4641a1 2b132274539286e41f37857cac22aa8441d21bd86d55de825a3342b149f66801
		Dav1dde/glad 73db193f853e2ee079bf3ca8a64aa2eaf6459043 33dbeae44d8315ece57e14eba4b1b4a02ac5406d1c4f49cd20048c91522a6b9a
		pallets/jinja 15206881c006c79667fe5154fe80c01c65410679 b88a20dcc2e34072fcf4159325bc6c34cd4b29a81a8b83d15d2f28ba561da296
		pallets/markupsafe 297fc8e356e6836a62087949245d09a28e9f1b13 da7c010c9c81a66ac73036558c1fcb6212b50482f43211cd1254035b94f82414
	END
	# An empty one would hide the headers built above
	rmdir "$WORK/3rdparty/Vulkan-Headers" 2> /dev/null || true
	# It looks for two of glslang's libraries only where the system keeps its own
	sed -i '' -e "s|\('glslang-default-resource-limits', required: false\)|\1, dirs: get_option('vulkan-sdk') / 'lib'|" \
		-e "s|\('glslang', required: required, static: static\)|\1, dirs: get_option('vulkan-sdk') / 'lib'|" "$WORK/src/glsl/meson.build"
	[ "$(grep -c "get_option('vulkan-sdk') / 'lib'" "$WORK/src/glsl/meson.build")" = 2 ]
	local family=aarch64 args
	[ "$ARCH" = x86_64 ] && family=x86_64
	args="$(printf "'%s', " $FLAGS "-I$PREFIX/include")"
	cat > "$WORK/cross.ini" <<-END
		[binaries]
		c = 'clang'
		cpp = 'clang++'
		ar = 'ar'
		strip = 'strip'
		pkg-config = 'pkg-config'
		[built-in options]
		c_args = [${args%, }]
		cpp_args = [${args%, }]
		c_link_args = ['-arch', '$ARCH', '-mmacosx-version-min=$TARGET', '-L$PREFIX/lib']
		cpp_link_args = ['-arch', '$ARCH', '-mmacosx-version-min=$TARGET', '-L$PREFIX/lib']
		[properties]
		pkg_config_libdir = '$PREFIX/lib/pkgconfig'
		needs_exe_wrapper = true
		[host_machine]
		system = 'darwin'
		cpu_family = '$family'
		cpu = '$family'
		endian = 'little'
	END
	# The app sets no colour profiles, and a stream has no Dolby Vision, so lcms2 and libdovi stay out
	meson setup "$WORK/build" "$WORK" --cross-file "$WORK/cross.ini" --prefix "$PREFIX" --libdir lib --buildtype release \
		-Ddefault_library=shared -Dprefer_static=true -Dvulkan=enabled -Dvk-proc-addr=enabled -Dopengl=enabled -Dgl-proc-addr=enabled \
		-Dvulkan-registry="$PREFIX/share/vulkan/registry/vk.xml" -Dvulkan-sdk="$PREFIX" -Dglslang=enabled -Dshaderc=disabled -Dlcms=disabled \
		-Dlibdovi=disabled -Dunwind=disabled -Dxxhash=disabled -Dd3d11=disabled -Ddemos=false -Dtests=false
	ninja -C "$WORK/build" -j "$JOBS"
	meson install -C "$WORK/build"
}

# --- Recipes for both processors at once ---

# LLVM's C++ library, linked into the app. The one in macOS has the C++23 parts the app uses only from
# 13.3 on. It has the same layout and the same __1 names, and shares macOS's libc++abi, so exceptions and
# memory are those of the copy that Qt uses; libcxx-abi-test.sh checks that the two go together.
recipe_libcxx() {
	fetch "llvm-project-$LLVM.src.tar.xz" 4633a23617fa31a3ea51242586ea7fb1da7140e426bd62fc164261fe036aa142 \
		"https://github.com/llvm/llvm-project/releases/download/llvmorg-$LLVM/llvm-project-$LLVM.src.tar.xz"
	rm -rf "$WORK" "$DEPS/libcxx"
	mkdir -p "$WORK"
	tar -xf "$DEPS/dl/llvm-project-$LLVM.src.tar.xz" -C "$WORK" --strip-components 1 \
		"*/runtimes" "*/cmake" "*/libcxx" "*/libcxxabi" "*/llvm/cmake" "*/llvm/utils/llvm-lit" "*/libc"
	# It sits on the system's libc++abi, which got this function only after macOS 12; there is another way without it
	sed -i '' 's/^#define _LIBCPP_AVAILABILITY_HAS_INIT_PRIMARY_EXCEPTION .*/#define _LIBCPP_AVAILABILITY_HAS_INIT_PRIMARY_EXCEPTION 0/' \
		"$WORK/libcxx/include/__configuration/availability.h"
	grep -q 'HAS_INIT_PRIMARY_EXCEPTION 0$' "$WORK/libcxx/include/__configuration/availability.h"
	# Hermetic: its symbols stay hidden in the program that links it, so Qt never picks them up
	cmake -S "$WORK/runtimes" -B "$WORK/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DLLVM_ENABLE_RUNTIMES=libcxx \
		-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET="$TARGET" -DCMAKE_INSTALL_PREFIX="$DEPS/libcxx" \
		-DCMAKE_IGNORE_PREFIX_PATH="$FOREIGN" -DLIBCXX_CXX_ABI=system-libcxxabi -DLIBCXX_CXX_ABI_INCLUDE_PATHS="$WORK/libcxxabi/include" -DLIBCXX_ABI_VERSION=1 \
		-DLIBCXX_ENABLE_SHARED=OFF -DLIBCXX_ENABLE_STATIC=ON -DLIBCXX_HERMETIC_STATIC_LIBRARY=ON \
		-DLIBCXX_INCLUDE_TESTS=OFF -DLIBCXX_INCLUDE_BENCHMARKS=OFF -DLIBCXX_INCLUDE_DOCS=OFF -DLLVM_INCLUDE_TESTS=OFF \
		-DLIBCXX_INSTALL_MODULES=OFF
	cmake --build "$WORK/build" -j "$JOBS" --target install-cxx install-cxx-headers
}

# Qt itself is built here, because the official binaries for macOS leave Vulkan out, which the app draws
# with. The other modules are the official ones of the same version, which are universal; Qt WebEngine
# alone would take hours to build. Vulkan only adds to the ends of Qt's private classes, and none of
# these modules uses what it adds, so they go together. 6.9 is the last version for macOS 12.
recipe_qt() {
	local source=https://download.qt.io/archive/qt/6.9/6.9.3/submodules
	local repository=https://download.qt.io/online/qtsdkrepository/mac_x64
	local suffix=MacOS-MacOS_15-Clang-MacOS-MacOS_15-X86_64-ARM64.7z
	local name sum folder options bundled=()
	rm -rf "$DEPS/qt" "$WORK"
	mkdir -p "$DEPS/qt"
	for name in doubleconversion freetype harfbuzz jpeg libb2 md4c pcre2 png; do
		bundled+=("-DFEATURE_system_$name=OFF")
	done
	while read -r name sum; do
		fetch "$name-everywhere-src-$QT.tar.xz" "$sum" "$source/$name-everywhere-src-$QT.tar.xz"
		unpack "$name-everywhere-src-$QT.tar.xz" "$WORK/$name"
		options=()
		if [ "$name" = qtbase ]; then
			# Clang 21 wants the header of an ARM instruction it uses
			sed -i '' 's|^#include <QtCore/qtconfigmacros.h>|&\
#if defined(__aarch64__) \&\& __has_include(<arm_acle.h>)\
#  include <arm_acle.h>\
#endif|' "$WORK/qtbase/src/corelib/thread/qyieldcpu.h"
			# OpenSSL is opened at run time, as by the official binaries; only its headers are needed here
			options=("${bundled[@]}" -DFEATURE_vulkan=ON -DFEATURE_framework=ON
				-DINPUT_openssl=runtime -DOPENSSL_INCLUDE_DIR="$DEPS/arm64/include" -DFEATURE_pkg_config=OFF
				-DFEATURE_sql_odbc=OFF -DFEATURE_sql_psql=OFF -DFEATURE_sql_mysql=OFF -DFEATURE_system_sqlite=OFF
				-DFEATURE_glib=OFF -DFEATURE_icu=OFF -DFEATURE_zstd=OFF -DBUILD_WITH_PCH=OFF)
		fi
		cmake -S "$WORK/$name" -B "$WORK/$name/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
			-DCMAKE_INSTALL_PREFIX="$DEPS/qt" -DCMAKE_PREFIX_PATH="$DEPS/qt" -DCMAKE_IGNORE_PREFIX_PATH="$FOREIGN" \
			-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET="$TARGET" \
			-DVulkan_INCLUDE_DIR="$DEPS/arm64/include" \
			-DQT_BUILD_TESTS=OFF -DQT_BUILD_EXAMPLES=OFF -DQT_GENERATE_SBOM=OFF ${options[@]+"${options[@]}"}
		cmake --build "$WORK/$name/build" -j "$JOBS"
		cmake --install "$WORK/$name/build"
		rm -rf "${WORK:?}/$name"
	done <<-END
		qtbase c5a1a2f660356ec081febfa782998ae5ddbc5925117e64f50e4be9cd45b8dc6e
		qtshadertools 629804ee86a35503e4b616f9ab5175caef3da07bd771cf88a24da3b5d4284567
		qtsvg db76aa3358cbbe6fce7da576ff4669cb9801920188c750d3b12783bbe97026e2
		qtdeclarative 5a071b227229afbf5c976b7b59a0d850818d06ae861fcdf6d690351ca3f8a260
	END
	grep -q '^#define QT_FEATURE_vulkan 1' "$DEPS/qt/lib/QtGui.framework/Headers/qtgui-config.h"

	while read -r name sum folder; do
		case "$name" in (qtwebengine|qtwebchannel|qtpositioning) [ "$WEBENGINE" != 0 ] || continue ;; esac
		fetch "$name-$QT.7z" "$sum" "$repository/$folder$name-$suffix"
		tar -xf "$DEPS/dl/$name-$QT.7z" -C "$DEPS/qt"
	done <<-END
		qttools e5fdf08f13e2056cb99c8e57be046bb24e2bf4e1c678ad4ac85a29ebfdf06d20 desktop/qt6_693/qt6_693/qt.qt6.693.clang_64/6.9.3-0-202509261207
		qttranslations 17e09c770a0fbccd9256361793ccf790b69874cc77e881860f6ebcb91f42464b desktop/qt6_693/qt6_693/qt.qt6.693.clang_64/6.9.3-0-202509261207
		qtpositioning 29648d4c248da878dc3ff7c1ff7c96aea804c192e3e4d17f27dba4519f4dacfc desktop/qt6_693/qt6_693/qt.qt6.693.addons.qtpositioning.clang_64/6.9.3-0-202509261207
		qtwebchannel 76d7fe5806c7e594c4f35aa97ab99228f016ce6b2bae644bf4e30ff56514a72e desktop/qt6_693/qt6_693/qt.qt6.693.addons.qtwebchannel.clang_64/6.9.3-0-202509261207
		qtwebengine 95a1fc974e50936dfe15f74007748c11de030397f419ad5b4f09766374d1648d extensions/qtwebengine/693/clang_64/extensions.qtwebengine.693.clang_64/6.9.3-0-202509261208
	END
	# The Qt Company's signature only lets its programs load libraries with the same one
	find "$DEPS/qt/bin" "$DEPS/qt/libexec" -type f -perm +111 | while IFS= read -r name; do
		if lipo -archs "$name" > /dev/null 2>&1; then
			codesign --force --sign - "$name"
		fi
	done
	"$DEPS/qt/bin/lrelease" -version
}

recipe_moltenvk() {
	fetch "MoltenVK-macos-$MOLTENVK.tar" f95765a6229cb7b915990a2890ce12ebe36a730b021545d3d52ae69ce4c4024e \
		"https://github.com/KhronosGroup/MoltenVK/releases/download/v$MOLTENVK/MoltenVK-macos.tar"
	unpack "MoltenVK-macos-$MOLTENVK.tar" "$WORK"
	rm -rf "$DEPS/moltenvk"
	mkdir -p "$DEPS/moltenvk"
	cp "$WORK"/MoltenVK/dynamic/dylib/macOS/* "$DEPS/moltenvk/"
	# For Qt, which brings a Vulkan surface to the window itself
	for arch in arm64 x86_64; do
		mkdir -p "$DEPS/$arch/include"
		cp -R "$WORK/MoltenVK/include/MoltenVK" "$DEPS/$arch/include/"
	done
}

# run <name> <processor or both> <version>: skips what is built already
run() {
	local name="$1" arch="$2" version="$3" stamp="$DEPS/stamps/$1-$2" key started=$SECONDS
	if [ "$arch" != both ]; then
		for_arch "$arch"
	fi
	[ "$name" != qt ] || version="$version $WEBENGINE"
	key="$( (echo "$version $TARGET"; declare -f "recipe_$name" cmake_build for_arch gnu_host
		[ "$name" != sdl3 ] || cat "$SCRIPTS"/flatpak/sdl3-dualsense-*.patch
		[ "$name" != libdatachannel ] || cat "$SCRIPTS/build-libdatachannel.sh" "$SCRIPTS"/flatpak/lib{juice,datachannel}-*.patch) | shasum -a 256)"
	if [ "$(cat "$stamp" 2> /dev/null)" = "$key" ]; then
		return
	fi
	if [ -n "${DEPS_STOP_AT:-}" ] && [ "$(date +%s)" -ge "$DEPS_STOP_AT" ]; then
		echo "Out of time before $name ($arch): what is built is kept, and running this again goes on from here" >&2
		exit 3
	fi
	rm -f "$stamp"
	REBUILT=1
	WORK="$DEPS/src/$name-$arch"
	echo "Building $name $3 ($arch)"
	# Not in an if or ||, which would switch off the shell's stop on an error inside the recipe
	set +e
	(set -euo pipefail; "recipe_$name") > "$DEPS/log/$name-$arch.log" 2>&1
	local result=$?
	set -e
	if [ $result -ne 0 ]; then
		tail -n 60 "$DEPS/log/$name-$arch.log" >&2
		echo "$name ($arch) failed; the whole log is $DEPS/log/$name-$arch.log" >&2
		exit 1
	fi
	rm -rf "$WORK"
	echo "$key" > "$stamp"
	echo "  $((SECONDS - started)) s"
}

REBUILT=0
run moltenvk both "$MOLTENVK"
run libcxx both "$LLVM"
for arch in arm64 x86_64; do
	run openssl $arch "$OPENSSL"
	run opus $arch "$OPUS"
	run speexdsp $arch "$SPEEXDSP"
	run miniupnpc $arch "$MINIUPNPC"
	run sdl3 $arch "$SDL3"
	run libdatachannel $arch "$LIBDATACHANNEL, OpenSSL $OPENSSL, libc++ $LLVM"
	run ffmpeg $arch "$FFMPEG"
	run vulkan $arch "$VULKAN"
	run glslang $arch "$GLSLANG"
	run libplacebo $arch "$LIBPLACEBO"
	for_arch $arch
	relative_names
done
run qt both "$QT"

if [ $REBUILT = 1 ] || [ ! -d "$DEPS/universal/lib" ]; then
	echo "Joining the shared libraries"
	rm -rf "$DEPS/universal"
	"$SCRIPTS/macos/libcxx-abi-test.sh" "$DEPS"
	mkdir -p "$DEPS/universal/lib"
	find "$DEPS/arm64/lib" -maxdepth 1 -name '*.dylib' | while IFS= read -r library; do
		name="${library##*/}"
		if [ -L "$library" ]; then
			cp -R "$library" "$DEPS/universal/lib/$name"
		else
			lipo -create "$library" "$DEPS/x86_64/lib/$name" -output "$DEPS/universal/lib/$name"
			codesign --force --sign - "$DEPS/universal/lib/$name"
		fi
	done
fi
echo "The libraries are in $DEPS"
