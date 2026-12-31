#!/bin/bash
# Builds libdatachannel and what it needs, for party voice chat: static libraries, so nothing has to be bundled.
#
# usage: build-libdatachannel.sh <folder to build in, from this repository or absolute>
#   INSTALL_PREFIX       where it goes (default /usr)
#   DOWNLOADS            where the archives are kept (default the folder to build in)
#   OPENSSL_ROOT_DIR     the OpenSSL the app uses, if it isn't the system's
#   CMAKE_GENERATOR      default Ninja
#   CMAKE_TOOLCHAIN_FILE and the rest that CMake reads from the environment work too
#
# The first two patches are needed: PlayStation's voice server only answers connection checks that carry a network
# info attribute, and it signs with SHA-1. chiaki-ng's CMake leaves voice chat out when it finds a libdatachannel
# without them, see doc/party-voice.md. The third includes <algorithm> where libc++ 23 no longer brings it in.
# scripts/flatpak/libdatachannel.yaml builds the same for the Flatpak: change both together.

set -xe

cd "$(dirname "${BASH_SOURCE[0]}")/.."
PATCHES="$(pwd)/scripts/flatpak"
mkdir -p "$1"
cd "$1"
DOWNLOADS="${DOWNLOADS:-.}"

JUICE_VER=1.7.4
SRTP_VER=2.8.1
USRSCTP_COMMIT=fec583d54493f879d2ae44a743423bf8a04371ab
PLOG_VER=1.1.11
DATACHANNEL_VER=0.24.6

INSTALL_PREFIX="${INSTALL_PREFIX:=/usr}"
export CMAKE_GENERATOR="${CMAKE_GENERATOR:-Ninja}"

# source_of <folder> <sha256> <url>
source_of() {
	local archive="$DOWNLOADS/$1-${2:0:12}.tar.gz"
	if [ ! -f "$archive" ] || [ "$(sha256_of "$archive")" != "$2" ]; then
		curl -fL --retry 5 "$3" -o "$archive"
	fi
	if [ "$(sha256_of "$archive")" != "$2" ]; then
		echo "$archive does not have the checksum this script names" >&2
		exit 1
	fi
	rm -rf "$1"
	mkdir "$1"
	tar -xf "$archive" -C "$1" --strip-components 1
}

# apply <folder> <patch> <a file it changes> <text it adds>
apply() {
	(cd "$1" && git apply --ignore-whitespace -p1 "$PATCHES/$2")
	# Git leaves out what it takes for files of another folder without a word
	grep -q "$4" "$1/$3"
}

sha256_of() {
	if command -v sha256sum > /dev/null; then
		sha256sum "$1" | cut -d ' ' -f 1
	else
		shasum -a 256 "$1" | cut -d ' ' -f 1
	fi
}

# build <folder> <options...>
build() {
	local name="$1"
	shift
	cmake -S "$name" -B "$name/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$INSTALL_PREFIX" \
		-DCMAKE_PREFIX_PATH="$INSTALL_PREFIX" -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF \
		-DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_TESTING=OFF "$@"
	cmake --build "$name/build" --config Release
	cmake --install "$name/build" --config Release
	mkdir -p "$INSTALL_PREFIX/share/licenses/$name"
	cp "$name"/LICENSE* "$INSTALL_PREFIX/share/licenses/$name/"
}

source_of libjuice 95c088862aa1b88b73d62aa99577135010eb768fcafb252d13aa85a8515ef798 \
	https://github.com/paullouisageneau/libjuice/archive/refs/tags/v$JUICE_VER.tar.gz
source_of libsrtp ef5569220749529d778013aae1178391d972570a2b4f7288dda22effa875b07c \
	https://github.com/cisco/libsrtp/archive/refs/tags/v$SRTP_VER.tar.gz
source_of usrsctp e5c114afe73c9a0ec419fab5f5b3f63f3ce57b09b90d06ea85e63dca8aed3e7c \
	https://github.com/paullouisageneau/usrsctp/archive/$USRSCTP_COMMIT.tar.gz
source_of plog d60b8b35f56c7c852b7f00f58cbe9c1c2e9e59566c5b200512d0cdbb6309a7c2 \
	https://github.com/SergiusTheBest/plog/archive/refs/tags/$PLOG_VER.tar.gz
source_of libdatachannel 22a66aebebd8dae561d8e5181da96f2fcc203e067c5b2186c07b39af913464c0 \
	https://github.com/paullouisageneau/libdatachannel/archive/refs/tags/v$DATACHANNEL_VER.tar.gz
apply libjuice libjuice-goog-network-info.patch src/stun.c 0xC057
apply libdatachannel libdatachannel-sha1-dtls-signatures.patch include/rtc/configuration.hpp allowSha1DtlsSignatures
apply libdatachannel libdatachannel-include-algorithm.patch src/configuration.cpp '<algorithm>'

build libjuice -DNO_TESTS=ON -DNO_SERVER=ON -DUSE_NETTLE=OFF
build libsrtp -DENABLE_OPENSSL=ON -DLIBSRTP_TEST_APPS=OFF -DENABLE_WARNINGS_AS_ERRORS=OFF
build usrsctp -Dsctp_build_programs=OFF -Dsctp_build_shared_lib=OFF -Dsctp_inet=OFF -Dsctp_inet6=OFF \
	-Dsctp_werror=OFF -Dsctp_debug=OFF
build plog -DPLOG_BUILD_SAMPLES=OFF -DPLOG_INSTALL=ON
# libdatachannel finds libjuice with a module of its own, which leaves out that it is static; on Windows its
# header then asks for it from a DLL
case "$(uname -s)" in (MINGW*|MSYS*|CYGWIN*) export CFLAGS="${CFLAGS:-} -DJUICE_STATIC" CXXFLAGS="${CXXFLAGS:-} -DJUICE_STATIC" ;; esac
build libdatachannel -DUSE_SYSTEM_SRTP=ON -DUSE_SYSTEM_JUICE=ON -DUSE_SYSTEM_USRSCTP=ON -DUSE_SYSTEM_PLOG=ON \
	-DNO_WEBSOCKET=ON -DNO_EXAMPLES=ON -DNO_TESTS=ON
