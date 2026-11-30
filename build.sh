#!/bin/sh
# Build r3patch.sprx (PS3DK), the kernel plugin r3patch_kernel.bin (the
# image's stock ppc64 gcc) and r3patch-installer.pkg (PS3DK, carrying the
# plugin) in the vitals-ps3-sdk image. Output: build/
#   ./build.sh            build (the kernel plugin as a release: no log)
#   DEBUG=1 ./build.sh    kernel plugin logging launches and redirects
#   DEBUG=2 ./build.sh    kernel plugin logging every path lv2 opens
#   ./build.sh clean      remove build/
#   DOCKER='bash -c' ./build.sh   already in the image (CI): build right here
set -eu
IMAGE="${IMAGE:-nyirsh/vitals-ps3-sdk:latest}"
DEBUG="${DEBUG:-0}"
export DEBUG
cd "$(dirname "$0")"

if [ "${1:-}" = "clean" ]; then rm -rf build; exit 0; fi

# In the image (docker run), or right here when DOCKER says how (CI's jobs
# already run in it)
run() {
  if [ -n "${DOCKER:-}" ]; then $DOCKER "$1"
  else docker run --rm -e DEBUG -v "$PWD":/src -w /src "$IMAGE" bash -c "$1"; fi
}

# The image's .bashrc returns early for non-interactive shells, so source the
# toolchain environment explicitly.
run '
  set -e
  source /opt/ps3dk-src/scripts/env.sh >/dev/null
  # The kernel plugin first (the installer PKG carries it): powerpc64-linux-gnu-gcc,
  # not ppu-gcc, whose userland ABI has 32-bit function descriptors (see kernel/Makefile)
  make -s -C kernel DEBUG="$DEBUG"
  cmake -S . -B build -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=/opt/ps3dk-src/cmake/ps3-ppu-toolchain.cmake >/dev/null
  cmake --build build
'
ls -l build/*.sprx build/r3patch_kernel.bin build/r3patch-installer.pkg
