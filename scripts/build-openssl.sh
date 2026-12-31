#!/bin/bash
# Builds OpenSSL 3 as static libraries, for systems that have an older one: the chiaki-ng core needs OpenSSL 3, and its
# secure datagrams 3.2 or newer. The AppImage is built on Ubuntu 20.04, which has 1.1.1.
#
# usage: build-openssl.sh <folder to build in, from this repository or absolute>
#   INSTALL_PREFIX       where it goes (default /opt/openssl); point OPENSSL_ROOT_DIR at it, with
#                        OPENSSL_USE_STATIC_LIBS=ON for CMake
#   DOWNLOADS            where the archive is kept (default the folder to build in)
#
# It reads its settings and certificates from /etc/ssl, as Debian and Ubuntu's own OpenSSL does.

set -xe

cd "$(dirname "${BASH_SOURCE[0]}")/.."
mkdir -p "$1"
cd "$1"

INSTALL_PREFIX="${INSTALL_PREFIX:-/opt/openssl}"
DOWNLOADS="${DOWNLOADS:-$(pwd)}"
# 3.5 is the long term support release, supported until April 2030
OPENSSL_VER=3.5.10
OPENSSL_SHA256=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03

archive="$DOWNLOADS/openssl-$OPENSSL_VER.tar.gz"
if [ ! -f "$archive" ]; then
	curl -fL --retry 5 "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VER/openssl-$OPENSSL_VER.tar.gz" \
		-o "$archive"
fi
if command -v sha256sum > /dev/null; then
	sum="$(sha256sum "$archive" | cut -d ' ' -f 1)"
else
	sum="$(shasum -a 256 "$archive" | cut -d ' ' -f 1)"
fi
if [ "$sum" != "$OPENSSL_SHA256" ]; then
	echo "$archive does not have the checksum this script names" >&2
	exit 1
fi
rm -rf openssl
mkdir openssl
tar -xf "$archive" -C openssl --strip-components 1

cd openssl
./Configure --prefix="$INSTALL_PREFIX" --libdir=lib --openssldir=/etc/ssl no-shared no-tests no-docs no-apps -fPIC
make -j"$(getconf _NPROCESSORS_ONLN)"
make install_sw
mkdir -p "$INSTALL_PREFIX/share/licenses/openssl"
cp LICENSE.txt "$INSTALL_PREFIX/share/licenses/openssl/"
