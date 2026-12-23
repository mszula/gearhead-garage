#!/bin/sh
# Runs every automation script of tests/scripts (the campaign only with --campaign) and lists
# each run's directory, exit status and the warnings/errors in its log; the list is also written
# to runs/batch-<timestamp>.txt for tests/compare_batches.py. GHG_DEVICE=pad or touch plays the
# mouse and key commands on that device (the setting script_device); GHG_SET="key=value ..." adds
# settings to every run (tools/run_script.sh).
#   tests/run_all.sh [--campaign] [script names...]
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CAMPAIGN=0
[ "$1" = --campaign ] && CAMPAIGN=1 && shift
args_for() {
	case "$1" in
	carlot_walk) echo "gearhead_carid=4 gearhead_seed=3" ;;
	graphics) echo "gearhead_carid=4 gearhead_seed=5" ;;
	junkyard_hover) echo "gearhead_carid=4 gearhead_seed=7" ;;
	render_glass | render_views) echo "gearhead_carid=4 gearhead_seed=1" ;;
	auction | auction_buy | auction_sell | bench | camera | carlot | catalog | graphics_menu | junkyard | junkyard_buy | keys | mek_cars | mek_decals | paint | wasd)
		echo "gearhead_carid=4 gearhead_seed=1" ;;
	campaign) echo "gearhead_seed=1" ;;
	pad_dpad) echo "gearhead_seed=1 pad_pointer=dpad" ;;
	support_note) echo "gearhead_seed=1 support_note=true play_minutes=30" ;;
	*) echo "gearhead_seed=1" ;;
	esac
}
if [ $# -gt 0 ]; then
	NAMES="$*"
else
	NAMES=$(cd "$ROOT/tests/scripts" && ls *.txt | sed 's/\.txt$//')
fi
mkdir -p "$ROOT/runs"
BATCH="$ROOT/runs/batch-$(date +%Y%m%d-%H%M%S).txt"
for n in $NAMES; do
	[ "$n" = campaign ] && [ $CAMPAIGN = 0 ] && continue
	timeout=300
	[ "$n" = campaign ] && timeout=1800
	# shellcheck disable=SC2046
	device=
	[ -n "${GHG_DEVICE:-}" ] && device="script_device=$GHG_DEVICE"
	out=$(GHG_TIMEOUT=$timeout "$ROOT/tools/run_script.sh" "$ROOT/tests/scripts/$n.txt" $(args_for "$n") $device | head -1)
	dir=${out##*-> }
	status=${out%% ->*}
	warnings=$(grep -c "WARNING\|ERROR" "$dir/log.txt")
	fallbacks=$(grep -c "AutoScript: fallback:" "$dir/log.txt")
	printf '%-16s %-8s warnings %-3s fallbacks %-3s %s\n' "$n" "$status" "$warnings" "$fallbacks" "$dir" | tee -a "$BATCH"
done
echo "-> $BATCH"
