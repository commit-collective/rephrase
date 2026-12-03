#!/bin/sh
# Builds the app for the unit (the i.MX6: 32-bit ARM "armel", glibc 2.13) and checks the result.
#   scripts/build-unit.sh          → out/<name>, ready to copy to the USB stick
#   scripts/build-unit.sh clean    start from an empty build folder
# It builds inside the toolchain container. The first run builds the image (toolchain/Dockerfile: GCC 13 + a Debian
# wheezy sysroot), about 30 minutes.
# With REPHRASE_TOOLCHAIN set to a CMake toolchain file, it builds on this machine instead, in build/unit-armel-local.
# REPHRASE_PKG_CONFIG can name the sysroot's pkg-config. The toolchain's binutils are found beside its compiler.
set -eu
cd "$(dirname "$0")/.."
name=$(sed -n 's/^set(APP_NAME "\(.*\)")\r*$/\1/p' CMakeLists.txt)
[ -n "$name" ] || { echo "no APP_NAME in CMakeLists.txt" >&2; exit 1; }
mkdir -p out

checks="
  sp16-check-glibc out/$name                                                  # nothing newer than glibc 2.13
  if arm-linux-gnueabi-readelf -d out/$name | grep -E 'NEEDED.*(EGL|GLES|GAL)'; then exit 1; fi # bound at run time
  arm-linux-gnueabi-readelf -n out/$name | grep -q APPINFO                    # name, version and icon for the menu
"

if [ -n "${REPHRASE_TOOLCHAIN:-}" ]; then
  build=build/unit-armel-local
  [ "${1:-}" = clean ] && rm -rf "$build"
  if [ ! -f "$build/CMakeCache.txt" ]; then
    set -- -DCMAKE_TOOLCHAIN_FILE="$REPHRASE_TOOLCHAIN"
    [ -n "${REPHRASE_PKG_CONFIG:-}" ] && set -- "$@" -DPKG_CONFIG_EXECUTABLE="$REPHRASE_PKG_CONFIG"
    cmake --preset unit-armel -B "$build" "$@"
  fi
  cmake --build "$build" -j"$(nproc)"                                         # → out/$name (stripped)
  compiler=$(sed -n 's/^CMAKE_C_COMPILER:[A-Z]*=//p' "$build/CMakeCache.txt")
  tools=$(mktemp -d)
  trap 'rm -rf "$tools"' EXIT
  ln -s "$PWD/toolchain/check-glibc.sh" "$tools/sp16-check-glibc"
  PATH="$tools:$(dirname "$compiler"):$PATH" sh -ec "$checks"
else
  image=${TOOLCHAIN_IMAGE:-sp16-toolchain:v2-gcc13}
  docker image inspect "$image" >/dev/null 2>&1 || docker build -t "$image" toolchain
  [ "${1:-}" = clean ] && rm -rf build/unit-armel
  docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD":/work -w /work "$image" sh -c "
    set -e
    [ -f build/unit-armel/CMakeCache.txt ] || cmake --preset unit-armel
    cmake --build --preset unit-armel -j\$(nproc)                             # → out/$name (stripped)
    $checks
  "
fi
ls -l "out/$name"
