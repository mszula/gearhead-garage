#!/bin/sh
# Runs tests/scripts/bench.txt RUNS times (default 3) and prints, per scene, the fastest average
# time of a 3D view and of a frame (ms), with GHG_BIN (default: build/macos-null).
#   tools/bench.sh [RUNS]
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
RUNS="${1:-3}"
export GHG_BIN="${GHG_BIN:-$ROOT/build/macos-null/gearhead-garage}"
OUT=$(mktemp)
i=0
while [ $i -lt "$RUNS" ]; do
	dir=$("$ROOT/tools/run_script.sh" "$ROOT/tests/scripts/bench.txt" gearhead_carid=4 gearhead_seed=1 | head -1)
	dir=${dir##*-> }
	grep "perf " "$dir/log.txt" | sed -E 's/.*perf ([a-z_]+): frame ([0-9.]+) ms avg.*3D view ([0-9.]+) ms avg.*/\1 \3 \2/' >> "$OUT"
	i=$((i + 1))
done
sort -k1,1 -k2,2n "$OUT" | awk '$1 != last { printf "%-18s view %7.2f ms  frame %7.2f ms\n", $1, $2, $3; last = $1 }'
rm -f "$OUT"
