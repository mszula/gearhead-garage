#!/bin/sh
# Runs every automation script of tests/scripts (the campaign only with --campaign) and lists
# each run's directory, exit status and the warnings/errors in its log.
#   tests/run_all.sh [--campaign] [script names...]
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CAMPAIGN=0
[ "$1" = --campaign ] && CAMPAIGN=1 && shift
args_for() {
	case "$1" in
	carlot_walk) echo "gearhead_carid=4 gearhead_seed=3" ;;
	junkyard_hover) echo "gearhead_carid=4 gearhead_seed=7" ;;
	render_glass | render_views) echo "gearhead_carid=4 gearhead_seed=1" ;;
	auction | auction_buy | auction_sell | camera | carlot | catalog | junkyard | junkyard_buy | keys | mek_cars | mek_decals | paint)
		echo "gearhead_carid=4 gearhead_seed=1" ;;
	campaign) echo "gearhead_seed=1" ;;
	*) echo "gearhead_seed=1" ;;
	esac
}
if [ $# -gt 0 ]; then
	NAMES="$*"
else
	NAMES=$(cd "$ROOT/tests/scripts" && ls *.txt | sed 's/\.txt$//')
fi
for n in $NAMES; do
	[ "$n" = campaign ] && [ $CAMPAIGN = 0 ] && continue
	timeout=300
	[ "$n" = campaign ] && timeout=1800
	# shellcheck disable=SC2046
	out=$(GHG_TIMEOUT=$timeout "$ROOT/tools/run_script.sh" "$ROOT/tests/scripts/$n.txt" $(args_for "$n") | head -1)
	dir=${out##*-> }
	status=${out%% ->*}
	warnings=$(grep -c "WARNING\|ERROR" "$dir/log.txt")
	printf '%-16s %-8s warnings %-3s %s\n' "$n" "$status" "$warnings" "$dir"
done
