#!/bin/sh
# Inside a gearhead-build image: builds the game and the tests into build/linux-ARCH (static
# libstdc++ and libgcc: only glibc and SDL2 are needed on the device), runs the unit tests and,
# with GHG_DATA set, the test scripts.   linux-build.sh ARCH [SOURCE_DIR]
set -e
ARCH="$1"
SRC="${2:-/src}"
B="$SRC/build/linux-$ARCH"
cmake -S "$SRC" -B "$B" -DCMAKE_BUILD_TYPE=Release -DGHG_STATIC_RUNTIME=ON
cmake --build "$B" -- -j"$(nproc)"
file "$B/gearhead-garage"
"$B/gearhead-tests"
