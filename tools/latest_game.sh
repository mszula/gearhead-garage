#!/bin/sh
# The installed game with every official update applied, as a player's who
# took them all would be: Service Pack 1's files, Crash Fix 1's and then 2002's ghg.exe, and the
# Santa car. The browser version's data is made from it (tools/web_manifest.py --game), and its
# runs with --read-log give the order of the downloads.
#   tools/latest_game.sh [installed game] [out]
# Defaults: work/game/Everything (the CD's installation) and work/game/Latest; the updates come
# from work/updates, each unpacked into <name>/payload; Service Pack 1 is a binary patch, so
# Patch2/applied holds the files its own installer changed.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
GAME="${1:-$ROOT/work/game/Everything}"
OUT="${2:-$ROOT/work/game/Latest}"
U="$ROOT/work/updates"
for f in "$U/Patch2/applied/ghg.exe" "$U/Patch3/payload/files/ghg.exe" "$U/W2kDrv/payload/files/ghg.exe" \
	"$U/Santa/payload/files/santa.car"; do
	[ -f "$f" ] || { echo "missing $f (see the top of this script)"; exit 1; }
done
rm -rf "$OUT"
cp -R "$GAME" "$OUT"
# In the order they install (each one requires the ones before), file by file, keeping the
# installed game's spelling of a name that is already there
put() {
	src="$1" dest="$2"
	dir=$(dirname "$dest")
	name=$(basename "$dest")
	mkdir -p "$OUT/$dir"
	old=$(ls "$OUT/$dir" | grep -ix "$name" | head -1 || true)
	cp "$src" "$OUT/$dir/${old:-$name}"
}
(cd "$U/Patch2/applied" && find . -type f) | sed 's|^\./||' | while read -r f; do put "$U/Patch2/applied/$f" "$f"; done
put "$U/Patch3/payload/files/ghg.exe" ghg.exe
put "$U/Santa/payload/files/santa.car" Data/Cars/santa.car
(cd "$U/W2kDrv/payload/files" && find . -type f) | sed 's|^\./||' | while read -r f; do put "$U/W2kDrv/payload/files/$f" "$f"; done
echo "$OUT: $(du -sh "$OUT" | cut -f1)"
