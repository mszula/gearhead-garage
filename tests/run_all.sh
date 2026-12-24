#!/bin/sh
# Runs every automation script of tests/scripts (the campaign only with --campaign) and lists
# each run's directory, exit status and the warnings/errors in its log; the list is also written
# to runs/batch-<timestamp>.txt for tests/compare_batches.py. Fails when a script does (any exit
# status but 0). GHG_DEVICE=pad or touch plays the mouse and key commands on that device (the
# setting script_device); GHG_SET="key=value ..." adds settings to every run (tools/run_script.sh).
# The scripts of tests/scripts/sp1 play on a game with the official updates, GHG_DATA_LATEST
# (default work/game/Latest, made by tools/latest_game.sh), and are skipped without one.
#   tests/run_all.sh [--campaign] [script names...]      (sp1/random_jobs for one of sp1)
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LATEST="${GHG_DATA_LATEST:-$ROOT/work/game/Latest}"
CAMPAIGN=0
[ "$1" = --campaign ] && CAMPAIGN=1 && shift
args_for() {
	case "$1" in
	carlot_walk) echo "gearhead_carid=4 gearhead_seed=3" ;;
	graphics) echo "gearhead_carid=4 gearhead_seed=5" ;;
	junkyard_hover) echo "gearhead_carid=4 gearhead_seed=7" ;;
	render_glass | render_views) echo "gearhead_carid=4 gearhead_seed=1" ;;
	auction | auction_buy | auction_sell | bench | camera | carlot | catalog | graphics_menu | junkyard | junkyard_buy | keys | mek_cars | mek_decals | paint | spray_other_car | wasd)
		echo "gearhead_carid=4 gearhead_seed=1" ;;
	campaign) echo "gearhead_seed=1" ;;
	pad_dpad) echo "gearhead_seed=1 pad_pointer=dpad" ;;
	sign_out) echo "gearhead_seed=1 fix_original_bugs=true" ;;
	support_note) echo "gearhead_seed=1 support_note=true play_minutes=30" ;;
	*) echo "gearhead_seed=1" ;;
	esac
}
if [ $# -gt 0 ]; then
	NAMES="$*"
else
	NAMES=$(cd "$ROOT/tests/scripts" && ls *.txt sp1/*.txt | sed '/README/d; s/\.txt$//')
fi
# The random jobs come from a file of Service Pack 1: without it their scripts would pass and show nothing
# (the real path: Node does not follow links, tools/web_tests.sh)
updated=
if [ -n "$(find -L "$LATEST" -maxdepth 3 -iname random.dat 2> /dev/null)" ]; then
	updated="$(cd "$LATEST" && pwd -P)"
fi
failed=
skipped=
mkdir -p "$ROOT/runs"
BATCH="$ROOT/runs/batch-$(date +%Y%m%d-%H%M%S).txt"
for n in $NAMES; do
	[ "$n" = campaign ] && [ $CAMPAIGN = 0 ] && continue
	data="${GHG_DATA:-$ROOT/data}"
	case "$n" in
	sp1/*)
		[ -n "$updated" ] || { skipped="$skipped $n"; continue; }
		data="$updated" ;;
	esac
	timeout=300
	[ "$n" = campaign ] && timeout=1800
	# shellcheck disable=SC2046
	device=
	[ -n "${GHG_DEVICE:-}" ] && device="script_device=$GHG_DEVICE"
	# With a finger down, F10's tap on the black bar is a second finger, not the pause menu: touch_held does that
	[ "$n" = pause_held ] && [ "${GHG_DEVICE:-}" = touch ] && device=
	out=$(GHG_DATA="$data" GHG_TIMEOUT=$timeout "$ROOT/tools/run_script.sh" "$ROOT/tests/scripts/$n.txt" $(args_for "$n") $device | head -1)
	dir=${out##*-> }
	status=${out%% ->*}
	[ "$status" = "exit 0" ] || failed="$failed $n"
	warnings=$(grep -c "WARNING\|ERROR" "$dir/log.txt")
	fallbacks=$(grep -c "AutoScript: fallback:" "$dir/log.txt")
	printf '%-16s %-8s warnings %-3s fallbacks %-3s %s\n' "$n" "$status" "$warnings" "$fallbacks" "$dir" | tee -a "$BATCH"
done
# (to stderr: tools/web_tests.sh reads the output)
[ -z "$skipped" ] || echo "skipped, no game with Service Pack 1 in $LATEST (GHG_DATA_LATEST):$skipped" >&2
[ -z "$failed" ] || echo "failed:$failed" >&2
echo "-> $BATCH"
[ -z "$failed" ]
