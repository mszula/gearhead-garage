#!/bin/sh
# Compiles every source file that does not need SDL headers (-fsyntax-only), to check a
# compiler without SDL2 installed:  syntax-check.sh SOURCE_DIR CXX [extra flags]
SRC="$1"; CXX="$2"; shift 2
fail=0
for f in $(cd "$SRC" && find src -name '*.cpp' | sort); do
	case "$f" in src/platform/sdl2_platform.cpp | src/main.cpp) continue ;; esac
	if ! "$CXX" -std=c++17 -fsyntax-only -Wall -Wextra -Wno-unused-parameter -Wno-reorder "$@" \
		-I"$SRC/src" -I"$SRC/src/compat" -DGHG_VERSION='"check"' "$SRC/$f" 2>"/tmp/err.txt"; then
		echo "FAILED $f"; head -20 /tmp/err.txt; fail=1
	elif [ -s /tmp/err.txt ]; then
		echo "warnings in $f"; head -20 /tmp/err.txt
	fi
done
[ $fail = 0 ] && echo "all sources OK with $("$CXX" --version | head -1)"
exit $fail
