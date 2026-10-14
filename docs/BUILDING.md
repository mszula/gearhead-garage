# Building

The project uses CMake (3.13 or newer; presets need 3.19) and C++17. The game needs SDL2;
`-DGHG_WITH_SDL=OFF` builds only `cxx-check`, a dependency-free program that exercises the C++17
features the code relies on.

Three programs are built:

* `gearhead-garage` — the game (`--help` lists the options). `--hello [--smoke N]` tests the
  display, the cursor and the input without the game data (a scrolling gradient; Esc quits).
* `gearhead-tests [FILTER]` — the unit tests (no game data, no SDL): strings, streams, surfaces,
  settings, inflate, TGA/BMP/JPEG, the InstallShield cabinet, WAV and the mixer, the rasteriser
  (fill rule, depth, clipping, textures), TLV and the MSVC random generator.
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

## Windows (MinGW-w64 cross build)

Needs the `x86_64-w64-mingw32` cross compiler and the SDL2 MinGW development package
(`SDL2-devel-<version>-mingw`). `GHG_SDL2_MINGW` points at its `x86_64-w64-mingw32` directory; the
preset uses it as `GHG_SDL2_ROOT`, so SDL2's own CMake config is not needed (the 2.30.10 package
ships a broken one). The executable is linked statically against the GCC runtime; `SDL2.dll` is
copied next to it.

```bash
export GHG_SDL2_MINGW=/path/to/SDL2-2.30.10/x86_64-w64-mingw32
cmake --preset windows-mingw
cmake --build build/windows-mingw
wine build/windows-mingw/gearhead-garage.exe --data /path/to/the/installed/game
```

## Miyoo Mini

In Docker with the `aemiii91/miyoomini-toolchain` image (GCC 8.3, CMake 3.13). The image has only
SDL 1.2, so for now only `cxx-check` is built; when the `arm32v7/debian:bullseye-slim` image is
present, the script also runs it under ARMv7 emulation. The other sources can be compiled
(without SDL) with `tools/docker/syntax-check.sh`.

```bash
tools/build-miyoo-mini.sh
```

## Not set up yet

The `vita` and `switch` presets expect `VITASDK` and `DEVKITPRO`; PortMaster (aarch64/armhf),
Steam Deck and Android come next.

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
the original game taken under Wine.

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
