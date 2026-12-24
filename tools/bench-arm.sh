#!/bin/sh
# The benchmark on 32-bit ARM: builds the game for the Miyoo Mini (null platform) in Docker and runs
# tests/scripts/bench.txt in the arm32v7/debian image under emulation. Emulated times are only
# comparable with each other, not with a real device.
#   GHG_DATA=/path/to/game tools/bench-arm.sh
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DATA="${GHG_DATA:-$ROOT/data}"
DATA="$(cd "$DATA" && pwd -P)"
docker run --rm --platform linux/amd64 -v "$ROOT:/src" \
	aemiii91/miyoomini-toolchain@sha256:e5123590ad75d27f0f4c91196e3119a255cad45f3ae15243e29a8e0a2ec50132 sh /src/tools/docker/miyoo-mini.sh > /dev/null
RUN="$ROOT/runs/arm-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$RUN/saves"
sed "s|@RUN@|/out|g" "$ROOT/tests/scripts/bench.txt" > "$RUN/script.txt"
docker run --rm --platform linux/arm/v7 -v "$ROOT/build/miyoo-mini-null:/b:ro" -v "$DATA:/data:ro" -v "$RUN:/out" -w /tmp \
	arm32v7/debian:bullseye-slim /b/gearhead-garage --data /data --saves /out/saves --config /out/gearhead.cfg \
	--script /out/script.txt --set gearhead_carid=4 --set gearhead_seed=1 --virtual-time --mute -d 1 \
	--debugflags game,script > "$RUN/log.txt" 2>&1
grep "perf " "$RUN/log.txt" | sed -E 's/.*perf ([a-z_]+): frame ([0-9.]+) ms avg.*3D view ([0-9.]+) ms avg.*/\1 \3 \2/' |
	awk '{ printf "%-18s view %7.2f ms  frame %7.2f ms\n", $1, $2, $3 }'
echo "-> $RUN"
