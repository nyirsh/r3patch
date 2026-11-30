#!/bin/sh
# Build r3patch.sprx (PS3DK) and the kernel plugin r3patch_kernel.bin (the
# image's stock ppc64 gcc) in the vitals-ps3-sdk image. Output: build/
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
  # The kernel plugin: powerpc64-linux-gnu-gcc, not ppu-gcc, whose userland
  # ABI has 32-bit function descriptors (see kernel/Makefile)
  make -s -C kernel
'
ls -l build/*.sprx build/r3patch_kernel.bin
