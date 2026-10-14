#!/bin/sh
# Inside aemiii91/miyoomini-toolchain: the game for the Miyoo Mini (SDL 1.2 of the toolchain, the
# buttons of the device) in build/miyoo-mini, and with the null platform (for tools/bench-arm.sh)
# in build/miyoo-mini-null.   miyoo-mini.sh [SOURCE_DIR]
set -e
SRC="${1:-/src}"
cmake -S "$SRC" -B "$SRC/build/miyoo-mini" -DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_TOOLCHAIN_FILE="$SRC/cmake/toolchains/miyoo-mini.cmake" -DGHG_WITH_SDL=OFF -DGHG_PLATFORM=sdl12 -DGHG_SDL12_MIYOO=ON
cmake --build "$SRC/build/miyoo-mini" -- -j"$(nproc)"
cmake -S "$SRC" -B "$SRC/build/miyoo-mini-null" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
	-DCMAKE_TOOLCHAIN_FILE="$SRC/cmake/toolchains/miyoo-mini.cmake" -DGHG_WITH_SDL=OFF -DGHG_PLATFORM=null
cmake --build "$SRC/build/miyoo-mini-null" -- -j"$(nproc)"
file "$SRC/build/miyoo-mini/gearhead-garage" 2>/dev/null || true
