#!/bin/bash

set -xe
cd "`dirname $(readlink -f ${0})`"

podman build -t chiaki-bullseye . -f Dockerfile.bullseye
cd ..
podman run --rm -v "`pwd`:/build" chiaki-bullseye /bin/bash -c "
  cd /build &&
  scripts/build-sdl3.sh . &&
  scripts/build-libdatachannel.sh build_libdatachannel &&
  mkdir build_bullseye &&
  cmake -Bbuild_bullseye -GNinja &&
  ninja -C build_bullseye &&
  ninja -C build_bullseye test"

