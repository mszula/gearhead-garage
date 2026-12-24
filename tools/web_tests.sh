#!/bin/sh
# The WebAssembly build in Node against a native batch (docs/WEB.md): the unit tests and those of the
# page's data loader and saves, then the automation scripts on the null platform, compared with the native
# batch by tests/compare_batches.py. With GHG_WEB_DATA=<manifest> the scripts read the game data
# from the CD's cabinet next to it, as the browser version does (tools/web_manifest.py).
#   tools/web_tests.sh runs/batch-<native>.txt [script names...]
# Configures and builds build/web-node (the web-node preset: EMSCRIPTEN_ROOT, and with Homebrew's
# emscripten EMSDK_PYTHON = a Python 3.10 or newer). The game data: $GHG_DATA or ./data. The
# comparison needs Pillow ($PYTHON, default python3).
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BASE="$1"
[ -f "$BASE" ] || { echo "usage: $0 <native batch.txt> [script names...]"; exit 1; }
shift
BUILD="$ROOT/build/web-node"
[ -f "$BUILD/CMakeCache.txt" ] || (cd "$ROOT" && cmake --preset web-node) || exit 1
cmake --build "$BUILD" -j4 || exit 1
node "$BUILD/gearhead-tests.js" || exit 1
node "$ROOT/tests/web/data_test.js" || exit 1
node "$ROOT/tests/web/saves_test.js" || exit 1
WRAP="$BUILD/gearhead-garage-node"
if [ -n "${GHG_WEB_DATA:-}" ]; then
	MANIFEST="$(cd "$(dirname "$GHG_WEB_DATA")" && pwd -P)/$(basename "$GHG_WEB_DATA")"
	printf '#!/bin/sh\nexec node --stack-size=4000 "%s/gearhead-garage.js" --web-data "%s" "$@"\n' "$BUILD" "$MANIFEST" > "$WRAP"
	DATA=/data
else
	# Emscripten's NODERAWFS does not follow symbolic links (./data is one): the real path
	DATA="$(cd "${GHG_DATA:-$ROOT/data}" && pwd -P)" || exit 1
	printf '#!/bin/sh\nexec node --stack-size=4000 "%s/gearhead-garage.js" "$@"\n' "$BUILD" > "$WRAP"
fi
chmod +x "$WRAP"
OUT=$(GHG_DATA="$DATA" GHG_BIN="$WRAP" "$ROOT/tests/run_all.sh" "$@" | tail -1)
BATCH=${OUT#-> }
"${PYTHON:-python3}" "$ROOT/tests/compare_batches.py" "$BASE" "$BATCH"
