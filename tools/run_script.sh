#!/bin/sh
# Runs the game with an automation script (see src/game/autoscript.h), without a window or sound.
#   tools/run_script.sh <script.txt> [key=value ...] [extra game options...]
# key=value pairs are settings for the run (e.g. gearhead_carid=4 for the original's "-CarID 4"
# dev start, gearhead_seed=1 for a fixed random seed). Every run gets a directory
# runs/<timestamp> with its own saves and settings; paths in the script may use @RUN@ (= that
# directory) and @ROOT@ (= the repository). The game data comes from $GHG_DATA (default: ./data).
# The run is killed after GHG_TIMEOUT seconds (default 300); GHG_SAVES=DIR reuses a save
# directory; GHG_BIN=PATH picks the executable (default build/macos or build/linux).
# Runs use virtual time (repeatable, fast: the same script and seed give the same screenshots);
# GHG_REALTIME=1 runs on the real clock. GHG_SET="key=value ..." adds settings to every run (e.g.
# renderer=gles2 for tests/run_all.sh and tools/bench.sh; "auto" settings draw the original's look
# in these runs); GHG_ARGS="..." adds options (e.g. --read-log). Ends with the game's exit status.
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SCRIPT="$1"
[ -f "$SCRIPT" ] || { echo "usage: $0 <script.txt> [key=value ...] [options...]"; exit 1; }
shift
# shellcheck disable=SC2086
set -- ${GHG_SET:-} "$@"
BIN="${GHG_BIN:-}"
if [ -z "$BIN" ]; then
	for b in "$ROOT/build/macos/gearhead-garage" "$ROOT/build/linux/gearhead-garage"; do
		[ -x "$b" ] && BIN="$b" && break
	done
fi
[ -x "$BIN" ] || { echo "no gearhead-garage executable (set GHG_BIN)"; exit 1; }
RUN="$ROOT/runs/$(date +%Y%m%d-%H%M%S)"
n=1
while [ -e "$RUN" ]; do RUN="$ROOT/runs/$(date +%Y%m%d-%H%M%S)-$n"; n=$((n + 1)); done
SAVES="${GHG_SAVES:-$RUN/saves}"
mkdir -p "$RUN" "$SAVES"
sed "s|@RUN@|$RUN|g; s|@ROOT@|$ROOT|g" "$SCRIPT" > "$RUN/script.txt"
set -- "$@" --end
while [ "$1" != --end ]; do
	case "$1" in
	*=*) set -- "$@" --set "$1" ;;
	*) set -- "$@" "$1" ;;
	esac
	shift
done
shift
CLOCK=--virtual-time
[ "${GHG_REALTIME:-0}" = 1 ] && CLOCK=
SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-dummy}" SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-dummy}" \
	timeout "${GHG_TIMEOUT:-300}" "$BIN" --data "${GHG_DATA:-$ROOT/data}" --saves "$SAVES" --config "$RUN/gearhead.cfg" \
	--script "$RUN/script.txt" --novsync --mute $CLOCK --debugflags game,script -d 1 ${GHG_ARGS:-} "$@" > "$RUN/log.txt" 2>&1
status=$?
echo "exit $status -> $RUN"
grep -E "AutoScript:|Saving|Active|ERROR|WARNING: (Res|CLib|Auto|Cannot)" "$RUN/log.txt" | tail -20
exit $status
