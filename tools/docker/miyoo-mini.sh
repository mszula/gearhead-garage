#!/bin/sh
# Runs inside aemiii91/miyoomini-toolchain: builds the toolchain check, the unit tests and the game
# for the Miyoo Mini. The image has CMake 3.13 (no presets) and only SDL 1.2, so the game is built
# with the null platform (no window: automated runs and measurements).
#   miyoo-mini.sh [SOURCE_DIR]   (default /src)
set -e
SRC="${1:-/src}"
cmake -S "$SRC" -B "$SRC/build/miyoo-mini" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
	-DCMAKE_TOOLCHAIN_FILE="$SRC/cmake/toolchains/miyoo-mini.cmake" -DGHG_WITH_SDL=OFF -DGHG_PLATFORM=null
cmake --build "$SRC/build/miyoo-mini" -- -j"$(nproc)"
file "$SRC/build/miyoo-mini/cxx-check" 2>/dev/null || true
