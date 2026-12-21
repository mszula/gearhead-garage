# Building

The project uses CMake (3.13 or newer; presets need 3.19) and C++17. The game needs SDL2;
`-DGHG_WITH_SDL=OFF` builds only `cxx-check`, a dependency-free program that exercises the C++17
features the code relies on.

Three programs are built:

* `gearhead-garage` — the game (`--help` lists the options). `--hello [--smoke N]` tests the
  display, the cursor and the input without the game data (a scrolling gradient; Esc quits).
* `gearhead-tests [FILTER]` — the unit tests (no game data, no SDL): strings, streams, surfaces,
  settings, inflate, TGA/BMP/JPEG, the InstallShield cabinet, WAV and the mixer, the rasteriser
  (fill rule, depth, clipping, textures, supersampling, mipmaps), the ray tracer of the photos, TLV
  and the MSVC random generator.
* `cxx-check` — prints the compiler and `OK`, or the number of the first failed check.

`GHG_SANITIZE=ON` (presets `macos-asan`, `linux-asan`) builds everything with AddressSanitizer and
UndefinedBehaviorSanitizer. `GHG_PLATFORM=null` builds the game without SDL: no window, input or
sound, for automated runs and measurements on toolchains without SDL2 (the Miyoo Mini image).

## Source layout

| Directory | Contents |
| --- | --- |
| `src/game` | the engine: screens, jobs, auction, paint, ... (moved from the ScummVM engine with its history) |
| `src/platform` | the only code that uses SDL: window and presentation, input events, mixer, files and saves |
| `src/render` | the software rasteriser of the 3D views (integer shading, optionally on several threads) |
| `src/formats` | inflate (cLib archives), InstallShield cabinets (the CD), TGA / BMP / JPEG decoders, PNG / JPEG / BMP writers |
| `src/core` | strings, geometry, streams, surfaces, log, settings, the C++17 check |
| `src/third_party` | `stb_image_write.h` |
| `tests/unit` | unit tests |
| `tests/scripts` | automation scripts (see below) |
| `docs/re` | the reverse-engineering notes |
| `re` | the reverse-engineering tools and the symbol tables of the original's program ([re/README.md](../re/README.md)) |
| `site` | the project's web page |

## macOS

```bash
brew install cmake sdl2
cmake --preset macos
cmake --build build/macos
./build/macos/gearhead-garage --data /path/to/the/installed/game
```

## Linux

```bash
sudo apt install cmake g++ libsdl2-dev
cmake --preset linux
cmake --build build/linux
```

The packages for Linux x86_64 (also the Steam Deck) and for the PortMaster handhelds (aarch64,
armhf) are built in Docker on Debian 11 (glibc 2.31, GCC 10, SDL2 2.0.14), so that they run on old
firmwares too; libstdc++ and libgcc are linked statically, only glibc and SDL2 are needed on the
device. Debian 11 has left the mirrors: the image takes its packages from snapshot.debian.org
(`tools/docker/linux.Dockerfile`). arm64 runs natively on Apple silicon, armhf and x86_64 under
emulation.

```bash
tools/build-linux.sh                        # arm64, armhf and x86_64: build/linux-ARCH
GHG_SCRIPTS="signin_new pause_menu" tools/build-linux.sh arm64   # and some test scripts in the container
```

## Windows (MinGW-w64 cross build)

Needs the `x86_64-w64-mingw32` cross compiler and the SDL2 MinGW development package
(`SDL2-devel-<version>-mingw`). `GHG_SDL2_MINGW` points at its `x86_64-w64-mingw32` directory; the
preset uses it as `GHG_SDL2_ROOT`, so SDL2's own CMake config is not needed (the 2.30.10 package
ships a broken one). The executable is linked statically against the GCC runtime; `SDL2.dll` is
copied next to it. It is a window program: started from a console it prints there, redirected
output goes to the file.

```bash
export GHG_SDL2_MINGW=/path/to/SDL2-2.30.10/x86_64-w64-mingw32
cmake --preset windows-mingw
cmake --build build/windows-mingw
wine build/windows-mingw/gearhead-garage.exe --data /path/to/the/installed/game
```

## Miyoo Mini

In Docker with the `aemiii91/miyoomini-toolchain` image (GCC 8.3, CMake 3.13), which has SDL 1.2:
the game uses its own SDL 1.2 platform (`GHG_PLATFORM=sdl12`, `src/platform/sdl12_platform.cpp`)
with the device's buttons as a game controller without sticks (`GHG_SDL12_MIYOO`; the keys OnionOS's
SDL gives them). The screen is the game's 640x480; `screen_rotate=180` turns the picture if a
firmware shows it upside down. With the `arm32v7/debian:bullseye-slim` image the script runs the
unit tests, and with `GHG_SCRIPTS` test scripts, under ARMv7 emulation (SDL's dummy drivers).

```bash
tools/build-miyoo-mini.sh
GHG_DEVICE=pad GHG_SCRIPTS="signin_new pause_menu pad_dpad" tools/build-miyoo-mini.sh
```

## Browser (WebAssembly)

Emscripten with its SDL2 port (emcc fetches and builds the port on first use); how it
works, the measurements and what is left are in [WEB.md](WEB.md). Homebrew's emscripten needs a Python 3.10 or
newer for its scripts (macOS's own is 3.9):

```bash
brew install emscripten
export EMSDK_PYTHON=/opt/homebrew/bin/python3.14
export EMSCRIPTEN_ROOT=$(em-config EMSCRIPTEN_ROOT)
cmake --preset web
cmake --build build/web --target gearhead-garage
```

`build/web` gets `gearhead-garage.js` and `.wasm` (the game, with Asyncify for its loops and one
thread), `index.html`, the development page (`web/index.html`), its data loader (`data.js`), its
saves (`saves.js`), a service worker for playing offline (`sw.js`) and a web manifest with the
project page's icons.
Play starts the game, `?args=...` adds options (`?args=-CarID%204` starts in the workshop).

The game data is the newest version: the CD's `data1.cab`, unchanged, and `updates.cab` with the
files of every official update (Service Pack 1's data, the 2002 `ghg.exe`, the Santa car), with a
manifest that tells where each file's pieces are and in which order to fetch them (docs/WEB.md).
`tools/latest_game.sh` applies the updates (`work/updates`, docs/re/UPDATES.md) to the installed
CD game; the manifest is made from the cabinet, that game and the read logs of a batch run on it
with `--read-log`, the campaign's first; the page finds them under `data/` (`tools/web_serve.py`
serves `work/web-data` there, with range requests, and can be slow on purpose):

```bash
tools/latest_game.sh                        # work/game/Everything + the updates -> work/game/Latest
GHG_DATA=work/game/Latest GHG_ARGS=--read-log tests/run_all.sh --campaign
tools/web_manifest.py work/iso/data1.cab work/web-data/data1.manifest --game work/game/Latest runs/<campaign>/log.txt runs/<other runs>/log.txt ...
ln -s ../iso/data1.cab work/web-data/data1.cab   # (updates.cab is written next to the manifest)
tools/web_serve.py                          # http://localhost:8643/
tools/web_serve.py --rate 1250 --latency 60 --fail 0.05   # 10 Mbit/s, a lost request in 20
tools/web_serve.py --port 8646 --root work/web-data --cors # the data for a page served from another origin
tools/web_serve.py --port 8642 --site site                 # the project's web page, the game at play/
```

The saves and the settings stay in the browser (IndexedDB, `web/saves.js`): the start screen
exports them as a zip of the PC version's files and imports one, or `.mek` files.

`--web-data work/web-data/data1.manifest` makes the native build read its data the same way (the
cabinet's files next to the manifest; with `GHG_DATA=/data` for the test scripts, whose `--data`
would win), and `GHG_WEB_DATA=<manifest> tools/web_tests.sh ...` the Node one.
Without a manifest, a build with `-DGHG_WEB_DATA=/path/to/the/installed/game` packs that game into
`gearhead-garage.data` next to the page instead: for local tests only, never to be published.

The `web-node` preset builds the null platform and the unit tests for Node instead, and
`tools/web_tests.sh` runs them against a native batch (the same pictures, only the GPU renderer's
menu line differs):

```bash
tools/web_tests.sh runs/batch-<native>.txt [--campaign] [script names...]
```

The browser build has the GPU renderer on WebGL 2. `tests/web/gpu_test.js` checks it in a
headless Chrome (`$CHROME`, default Google Chrome) against `tools/web_serve.py`: "auto" on the
machine's GPU and on SwiftShader, and `renderer=gles2` forced on SwiftShader against the rasteriser:

```bash
node tests/web/gpu_test.js [http://localhost:8643/]
```

`--read-log` prints every read of the game data with its offset and length, among the debug
lines: what the game reads and when, from which the browser version's downloads are ordered.

## Packages

`tools/package.sh` makes the packages for the players in `dist/` from the builds above (each with
the program, README.txt, LICENSE and an empty `data` folder for the game):

| Package | From | Inside |
| --- | --- | --- |
| `gearhead-garage-windows-x86_64.zip` | `build/windows-mingw` | `gearhead-garage\`: the exe, SDL2.dll |
| `gearhead-garage-macos.zip` | `build/macos` | `Gearhead Garage.app` with Homebrew's SDL2, signed ad hoc |
| `gearhead-garage-linux-x86_64.tar.gz` | `build/linux-x86_64` | `gearhead-garage/` (needs the system's SDL2) |
| `gearhead-garage-portmaster.zip` | `build/linux-arm64`, `build/linux-armhf` | `Gearhead Garage.sh`, `gearheadgarage/` with both programs and port.json |
| `gearhead-garage-miyoo-mini.zip` | `build/miyoo-mini` | `App/GearheadGarage/` for OnionOS (launch.sh, config.json) |
| `gearhead-garage-web.zip` | `build/web` | `gearhead-garage-web/`: the page and the engine for a web server, its set-up (README.txt, nginx.conf, r2-cors.json); `GHG_WEB_DATA_URL` sets where it finds the data |

The CI (`.github/workflows/build.yml`) builds them all and attaches them to a GitHub Release when a
`v*` tag is pushed.

## Not set up yet

Android (NDK), PS Vita (VitaSDK) and Nintendo Switch (devkitPro): the toolchains are not installed
here. The `vita` and `switch` presets expect `VITASDK` and `DEVKITPRO`.

## Test scripts

The game can be driven by an automation script (`src/game/autoscript.h`): clicks, keys, waits,
screenshots, console commands and a bot that plays the whole campaign. `tests/scripts` holds the
regression scripts; they run without a window or sound:

```bash
ln -s /path/to/the/installed/game data      # or GHG_DATA=... (the CD works too)
tools/run_script.sh tests/scripts/signin_new.txt
tests/run_all.sh                            # every script but the campaign, ~1 minute
tests/run_all.sh --campaign campaign        # the campaign bot, ~25 seconds
tests/compare_batches.py runs/batch-A.txt runs/batch-B.txt
```

The scripts run on virtual time (`--virtual-time`: the clock moves only when the game waits), so a
build gives the same screenshots every time; `tests/compare_batches.py` compares two runs of
`run_all.sh` pixel by pixel and line by line, which is how changes to the engine are checked.
`GHG_BIN=build/macos-asan/gearhead-garage` runs them on the sanitizer build. Each run writes
`runs/<timestamp>/` (log, screenshots, saves). `tools/compare.py` puts a screenshot next to one of
the original game taken under Wine ([docs/re/WINE.md](re/WINE.md)).

The rules of the official updates (setting `game_version`) need a game folder with Service Pack 1
installed (in the reverse-engineering workspace, [re/README.md](../re/README.md):
`work/wine-sp1/prefix/drive_c/GearheadGarage`); `tests/scripts/sp1` holds their scripts, which
`run_all.sh` leaves out:

```bash
GHG_DATA=/path/to/the/SP1/folder tools/run_script.sh tests/scripts/sp1/random_jobs.txt gearhead_seed=1
```

The campaign bot does not get through Service Pack 1's prices: job 22 (the Escort) pays $800 instead of
$2066, the sport parts cost more than the bot has, and it does not sell parts to raise the money.

The same scripts play the game with a game controller or a touch screen alone:

```bash
GHG_DEVICE=pad tests/run_all.sh             # the stick steers the pointer, the name is typed on the on-screen keyboard
GHG_DEVICE=touch tests/run_all.sh           # taps, drags, two fingers, the pause menu's items, the black bars
GHG_VIRTUAL_PAD=1 GHG_DEVICE=pad tests/run_all.sh        # through a virtual SDL game controller
GHG_VIRTUAL_TOUCH=wide GHG_DEVICE=touch tests/run_all.sh # through SDL finger events on a 16:9 window
```

The mouse and key commands are then played on that device the way a player would (the setting
`script_device`, see `src/game/autoscript.h`). A key the device has no way to give is sent as a key
and counted in the "fallbacks" column: with the pad only the PgUp+Insert cheat of `job_chain`, with
touch also the arrows of `workshop_car`, which turn the car behind an open dialog (a keyboard-only
quirk of the original). The game's state in the logs is the same as with the mouse, except where it
depends on time (the auctions' bidding, how long a key is held).

## Measuring

The console command `perf` (also in scripts) prints the time of a frame and of a 3D view and the
triangles and pixels per view since the last `perf`. `tests/scripts/bench.txt` times the views the
game draws most (the turning car in the workshop, the JunkYard and Car Lot walks):

```bash
cmake -S . -B build/macos-null -DGHG_PLATFORM=null && cmake --build build/macos-null
tools/bench.sh 3        # the fastest of 3 runs per scene
tools/bench-arm.sh      # 32-bit ARM: the Miyoo Mini build under emulation (only comparable with itself)
```

The setting `render_threads` (0 = as many as the CPU has, at most 4) sets the rasteriser's threads;
the picture is the same for any number.

## Graphics options

`antialiasing` (off, ssaa, msaa), `texture_filter` (original, trilinear, anisotropic), `lighting`
(original, enhanced: GPU) and `photo` (original, raytraced) add what the original could not draw.
Each is `auto` by default: all on where the GPU renderer runs, the original's look otherwise; the
pause menu's Graphics page changes them while the game runs. docs/GRAPHICS.md describes them, their cost and the pictures;
`tools/graphics_compare.py` puts the same screenshot of several configurations side by side.

## GPU renderer (optional)

`GHG_GLES2` builds a GPU renderer of the 3D views at the OpenGL ES 2.0 level; it is on by default in
the desktop builds (macOS, Windows, Linux on x86_64) and the browser's (WebGL 2), and off for the
handhelds, the Miyoo Mini and the null platform. `renderer=auto` (the default) uses it where there is a GPU worth it, `gles2`
always (without a GL context the game says so and the software rasteriser draws), `software` never;
the software rasteriser stays the reference of the tests, which take the original's look for every
`auto`. Each view is drawn into a framebuffer object and read back into the page, so the rest of
the game is unchanged. The test tools pass settings from `GHG_SET`, e.g. `GHG_SET=renderer=gles2
tests/run_all.sh`. docs/GLES2.md compares the possible designs and lists the measurements and the
picture differences.
