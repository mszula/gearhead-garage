#!/bin/sh
# Packages for the players, in dist/ (the names the project's download page links to):
#   tools/package.sh [windows] [macos] [linux] [portmaster] [miyoo] [web]      (default: all)
#   gearhead-garage-windows-x86_64.zip    build/windows-mingw (gearhead-garage.exe, SDL2.dll)
#   gearhead-garage-macos.zip             build/macos, with SDL2 in the program or in the app
#   gearhead-garage-linux-x86_64.tar.gz   build/linux-x86_64 (tools/build-linux.sh x86_64)
#   gearhead-garage-portmaster.zip        build/linux-arm64 and build/linux-armhf (tools/build-linux.sh)
#   gearhead-garage-miyoo-mini.zip        build/miyoo-mini (tools/build-miyoo-mini.sh): an OnionOS app
#   gearhead-garage-web.zip               build/web (the web preset, without GHG_WEB_DATA): the page and
#                                         the engine for a web server; GHG_WEB_DATA_URL says where the
#                                         page finds data1.manifest and data1.cab (default data/)
# Build them first; each package has the program, README.txt and LICENSE. All but two have an empty data
# folder for the game: the macOS app looks for one next to it, the browser's has its server's set-up.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
P="$ROOT/tools/package"
DIST="$ROOT/dist"
VERSION="$(git -C "$ROOT" describe --tags --always --dirty 2>/dev/null || echo dev)"
STRIP_ELF="$(command -v llvm-strip || ls /opt/homebrew/opt/llvm/bin/llvm-strip 2>/dev/null || true)"
mkdir -p "$DIST"
[ $# -gt 0 ] || set -- windows macos linux portmaster miyoo web

# readme TARGET OUT WHERE...: README.txt with the target's own "where the game looks" lines
readme() {
	target="$1"; out="$2"; shift 2
	where="$(printf '%s\n' "$@")"
	while IFS= read -r line; do
		case "$line" in
		@WHERE@) printf '%s\n' "$where" ;;
		*) printf '%s\n' "$line" | sed -e "s|@VERSION@|$VERSION|" -e "s|@TARGET@|$target|" ;;
		esac
	done < "$P/README.txt" > "$out"
}

# common DIR: LICENSE and the empty data folder
common() {
	cp "$ROOT/LICENSE" "$1/LICENSE"
	mkdir -p "$1/data"
	printf '%s\n' "Copy the files of the Gearhead Garage CD, or the installed game (the folder with" \
		"ghg.exe and Data), into this folder." > "$1/data/PUT-THE-GAME-HERE.txt"
}

need() {
	[ -f "$1" ] || { echo "missing $1 (build it first)"; exit 1; }
}

sha256() {
	{ sha256sum "$1" 2> /dev/null || shasum -a 256 "$1"; } | cut -d' ' -f1
}

for target in "$@"; do
	work="$(mktemp -d)"
	case "$target" in
	windows)
		B="$ROOT/build/windows-mingw"
		need "$B/gearhead-garage.exe"; need "$B/SDL2.dll"
		d="$work/gearhead-garage"; mkdir -p "$d"
		cp "$B/gearhead-garage.exe" "$B/SDL2.dll" "$d/"
		x86_64-w64-mingw32-strip "$d/gearhead-garage.exe"
		readme "Windows x86_64" "$d/README.txt" \
			"* the CD in a drive (found by itself);" \
			"* a folder called data next to gearhead-garage.exe, with the files of the CD or the installed" \
			"  game (the original's install folder under Program Files is found too);" \
			"* otherwise the game asks for the folder and remembers it." \
			"gearhead-garage.exe --data <folder> chooses one; --help lists the other options."
		common "$d"
		out="$DIST/gearhead-garage-windows-x86_64.zip"; rm -f "$out"
		(cd "$work" && zip -qr "$out" gearhead-garage)
		;;
	macos)
		B="$ROOT/build/macos"
		need "$B/gearhead-garage"
		app="$work/Gearhead Garage.app"
		mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
		cp "$B/gearhead-garage" "$app/Contents/MacOS/"
		# A dynamic SDL2 (Homebrew's) goes into the app; a static one (GHG_STATIC_SDL2) is in the program
		sdl="$(otool -L "$B/gearhead-garage" | awk '/libSDL2/ { print $1 }')"
		if [ -n "$sdl" ]; then
			need "$sdl"
			# Homebrew's sdl2-compat is an SDL2 that loads SDL3 at the start: the app would run only here
			! strings "$sdl" | grep -q 'libSDL3' || {
				echo "$sdl is sdl2-compat, which needs SDL3: build with a real SDL2 (docs/BUILDING.md, Packages)"; exit 1; }
			mkdir -p "$app/Contents/Frameworks"
			cp "$sdl" "$app/Contents/Frameworks/libSDL2-2.0.0.dylib"
			chmod u+w "$app/Contents/Frameworks/libSDL2-2.0.0.dylib"
			install_name_tool -id @rpath/libSDL2-2.0.0.dylib "$app/Contents/Frameworks/libSDL2-2.0.0.dylib" 2> /dev/null
			install_name_tool -change "$sdl" @rpath/libSDL2-2.0.0.dylib "$app/Contents/MacOS/gearhead-garage" 2> /dev/null
			install_name_tool -add_rpath @executable_path/../Frameworks "$app/Contents/MacOS/gearhead-garage" 2> /dev/null
			codesign --force --sign - "$app/Contents/Frameworks/libSDL2-2.0.0.dylib" 2> /dev/null
		fi
		# Nothing from this machine: the app must start where Homebrew is not installed
		own="$(otool -L "$app/Contents/MacOS/gearhead-garage" | awk 'NR > 1 { print $1 }' | grep -vE '^(/System/Library/|/usr/lib/|@rpath/libSDL2-)' || true)"
		[ -z "$own" ] || { echo "the app needs libraries of this machine: $own"; exit 1; }
		minos="$(otool -l "$B/gearhead-garage" | awk '/minos/ { print $2; exit }')"
		sed -e "s|@VERSION@|$VERSION|g" -e "s|@MINOS@|${minos:-11.0}|" "$P/macos/Info.plist" > "$app/Contents/Info.plist"
		# Not notarised: signed ad hoc (Apple silicon runs nothing unsigned)
		codesign --force --sign - "$app" 2> /dev/null
		readme "macOS ($(lipo -archs "$B/gearhead-garage"), macOS ${minos:-11.0} or later)" "$work/README.txt" \
			"* the CD or a mounted image of it (every volume in /Volumes is looked at);" \
			"* a folder called data next to Gearhead Garage.app, with the files of the CD or the installed game;" \
			"* otherwise the game asks for the folder at the first start and remembers it." \
			"" \
			"The app is not signed by a developer, so macOS blocks its first start: open System Settings," \
			"Privacy & Security, and choose Open Anyway, or run" \
			"  xattr -dr com.apple.quarantine \"/Applications/Gearhead Garage.app\""
		cp "$ROOT/LICENSE" "$work/LICENSE"
		out="$DIST/gearhead-garage-macos.zip"; rm -f "$out"
		(cd "$work" && zip -qry "$out" "Gearhead Garage.app" README.txt LICENSE)
		;;
	linux)
		B="$ROOT/build/linux-x86_64"
		need "$B/gearhead-garage"
		d="$work/gearhead-garage"; mkdir -p "$d"
		cp "$B/gearhead-garage" "$d/"
		chmod +x "$d/gearhead-garage" # (CI artifacts lose it)
		[ -n "$STRIP_ELF" ] && "$STRIP_ELF" "$d/gearhead-garage"
		readme "Linux x86_64, Steam Deck" "$d/README.txt" \
			"It needs the system's SDL2, 2.0.14 or newer, and glibc 2.27 or newer: Debian 11, Ubuntu 22.04 and" \
			"later (sudo apt install libsdl2-2.0-0); SteamOS has them." \
			"* the CD or a mounted image of it (/media, /run/media and /mnt are looked at);" \
			"* a folder called data next to gearhead-garage, with the files of the CD or the installed game;" \
			"* otherwise the game asks for the folder (with zenity or kdialog) and remembers it." \
			"Start it with ./gearhead-garage. Steam Deck: in the desktop mode add gearhead-garage to Steam" \
			"as a non-Steam game."
		common "$d"
		out="$DIST/gearhead-garage-linux-x86_64.tar.gz"; rm -f "$out"
		(cd "$work" && COPYFILE_DISABLE=1 tar -czf "$out" gearhead-garage)
		;;
	portmaster)
		need "$ROOT/build/linux-arm64/gearhead-garage"; need "$ROOT/build/linux-armhf/gearhead-garage"
		d="$work/gearheadgarage"; mkdir -p "$d"
		cp "$ROOT/build/linux-arm64/gearhead-garage" "$d/gearhead-garage.aarch64"
		cp "$ROOT/build/linux-armhf/gearhead-garage" "$d/gearhead-garage.armhf"
		[ -n "$STRIP_ELF" ] && "$STRIP_ELF" "$d/gearhead-garage.aarch64" "$d/gearhead-garage.armhf"
		cp "$P/portmaster/port.json" "$d/"
		cp "$P/portmaster/Gearhead Garage.sh" "$work/"
		chmod +x "$work/Gearhead Garage.sh" "$d/gearhead-garage.aarch64" "$d/gearhead-garage.armhf"
		readme "PortMaster (aarch64, armhf)" "$d/README.txt" \
			"Copy all the files of the CD (about 60 MB), or the installed game, into ports/gearheadgarage/data," \
			"then start Gearhead Garage from the Ports menu. The saves and the settings are kept in" \
			"ports/gearheadgarage. Select + Start quits." \
			"It uses the firmware's own SDL2, which has to be 2.0.14 or newer."
		common "$d"
		out="$DIST/gearhead-garage-portmaster.zip"; rm -f "$out"
		(cd "$work" && zip -qr "$out" "Gearhead Garage.sh" gearheadgarage)
		;;
	miyoo)
		need "$ROOT/build/miyoo-mini/gearhead-garage"
		d="$work/App/GearheadGarage"; mkdir -p "$d"
		cp "$ROOT/build/miyoo-mini/gearhead-garage" "$d/"
		[ -n "$STRIP_ELF" ] && "$STRIP_ELF" "$d/gearhead-garage"
		cp "$P/miyoo/launch.sh" "$P/miyoo/config.json" "$d/"
		chmod +x "$d/launch.sh" "$d/gearhead-garage"
		readme "Miyoo Mini, Mini Plus (OnionOS)" "$d/README.txt" \
			"Copy the App folder to the root of the SD card, then all the files of the CD (about 60 MB), or the" \
			"installed game, into App/GearheadGarage/data. Start Gearhead Garage from Apps. The d-pad moves the" \
			"pointer (hold it to speed up, L1/R1 slowly), A and B are the mouse buttons, X + d-pad the arrows," \
			"Start or Menu the pause menu. If the picture is upside down, set screen_rotate=180 in" \
			"App/GearheadGarage/gearhead.cfg."
		common "$d"
		out="$DIST/gearhead-garage-miyoo-mini.zip"; rm -f "$out"
		(cd "$work" && zip -qr "$out" App)
		;;
	web)
		B="$ROOT/build/web"
		need "$B/gearhead-garage.wasm"
		[ ! -f "$B/gearhead-garage.data" ] || { echo "build/web packs a game (GHG_WEB_DATA): build it without one"; exit 1; }
		data_url="${GHG_WEB_DATA_URL:-data/}"
		cars_url="${GHG_WEB_CARS_URL:-}" # (none: the page does not offer the fan-made cars)
		d="$work/gearhead-garage-web"; mkdir -p "$d"
		for f in gearhead-garage.js gearhead-garage.wasm data.js saves.js sw.js manifest.webmanifest \
			icon-192.png icon-512.png apple-touch-icon.png favicon.svg; do
			need "$B/$f"
			cp "$B/$f" "$d/"
		done
		# Where the data is, and the engine's size for the loading bar (a server may compress it)
		engine_size=$(wc -c < "$B/gearhead-garage.wasm" | tr -d ' ')
		# The page names its files with their contents' hash, so that it never runs with another version's
		files=""
		for f in gearhead-garage.wasm gearhead-garage.js data.js saves.js; do
			files="$files${files:+ }$f?v=$(sha256 "$d/$f")"
		done
		sed -e "s|<meta name=\"ghg-data\" content=\"data/\">|<meta name=\"ghg-data\" content=\"$data_url\">|" \
			-e "s|<meta name=\"ghg-cars\" content=\"\">|<meta name=\"ghg-cars\" content=\"$cars_url\">|" \
			-e "s|<meta name=\"ghg-engine\" content=\"\">|<meta name=\"ghg-engine\" content=\"$engine_size\">|" \
			-e "s|<meta name=\"ghg-files\" content=\"[^\"]*\">|<meta name=\"ghg-files\" content=\"$files\">|" \
			"$B/index.html" > "$work/index.html"
		grep -q "content=\"$data_url\"" "$work/index.html" || { echo "index.html has no ghg-data tag to set"; exit 1; }
		grep -q "name=\"ghg-cars\" content=\"$cars_url\"" "$work/index.html" || { echo "index.html has no ghg-cars tag to set"; exit 1; }
		grep -q "content=\"$engine_size\"" "$work/index.html" || { echo "index.html has no ghg-engine tag to set"; exit 1; }
		grep -q "content=\"$files\"" "$work/index.html" || { echo "index.html has no ghg-files tag to set"; exit 1; }
		# The version is the page's own hash, of all that it names
		version="$(sha256 "$work/index.html" | cut -c1-16)"
		sed -e "s|<meta name=\"ghg-version\" content=\"\">|<meta name=\"ghg-version\" content=\"$version\">|" "$work/index.html" > "$d/index.html"
		grep -q "content=\"$version\"" "$d/index.html" || { echo "index.html has no ghg-version tag to set"; exit 1; }
		sed -e "s|@VERSION@|$VERSION|" -e "s|@DATAURL@|$data_url|" -e "s|@CARSURL@|${cars_url:-none}|" "$P/web/README.txt" > "$d/README.txt"
		cp "$P/web/nginx.conf" "$P/web/r2-cors.json" "$d/"
		cp "$ROOT/LICENSE" "$d/LICENSE"
		out="$DIST/gearhead-garage-web.zip"; rm -f "$out"
		(cd "$work" && zip -qr "$out" gearhead-garage-web)
		;;
	*)
		echo "unknown package $target (windows, macos, linux, portmaster, miyoo, web)"; exit 1 ;;
	esac
	rm -rf "$work"
	echo "$out ($(du -h "$out" | cut -f1))"
done
