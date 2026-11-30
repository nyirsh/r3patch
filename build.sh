#!/bin/sh
# Build r3patch.sprx in the vitals-ps3-sdk image (PS3DK). Output: build/
#   ./build.sh            build
#   ./build.sh clean      remove build/
set -eu
IMAGE="${IMAGE:-nyirsh/vitals-ps3-sdk:latest}"
cd "$(dirname "$0")"

if [ "${1:-}" = "clean" ]; then rm -rf build; exit 0; fi

# The image's .bashrc returns early for non-interactive shells, so source the
# toolchain environment explicitly.
docker run --rm -v "$PWD":/src -w /src "$IMAGE" bash -c '
  set -e
  source /opt/ps3dk-src/scripts/env.sh >/dev/null
  cmake -S . -B build -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=/opt/ps3dk-src/cmake/ps3-ppu-toolchain.cmake >/dev/null
  cmake --build build
'
ls -l build/*.sprx
