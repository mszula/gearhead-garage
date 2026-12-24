# Plan

What the port is for, the decisions it rests on, its phases, and what is left.

## Goals

* The whole game, faithful to the original: its bugs by default, the fixes behind an option
  ([FIXES.md](FIXES.md)). The engine was first written as a ScummVM engine; when that was dropped it moved
  here with its history and now stands on its own code.
* PCs, handhelds of every kind and Android are required. The PS Vita, the Nintendo Switch and the Miyoo
  Mini are prepared for from the start: their toolchains, builds and platform code belong to the same
  layer as the rest.
* Only the original's 16-bit mode (the `Gfx24` and `Sound16` data, the look of the `d3d.vd` driver). Its
  8-bit mode (`Gfx8`, `Sound8`, `soft8bit.vd`) is left out for good.
* The player brings the game's files (the CD or an installed game). The repository and the packages
  never contain them. The browser version reads the CD's `data1.cab` in pieces from the web server
  that its operator sets up with their own copy ([WEB.md](WEB.md)).

## Decisions

1. **C++17**, checked on every toolchain in phase 0 (the oldest compiler: GCC 8.3 of the Miyoo toolchain).
2. **CMake** with presets and toolchain files; the cross builds run in Docker (Debian 11 for Linux and
   PortMaster, the Miyoo toolchain image).
3. **SDL2** as the platform library, used only in `src/platform`, so that SDL3 can replace it once it is
   available on the handhelds; SDL 1.2 for the Miyoo Mini.
4. **No ScummVM code**: std and the small types of `src/core`. GPL-3.0-or-later.
5. **A software rasteriser** with the look of the original's 16-bit driver (Gouraud, textures, blending,
   the gloss layer), the same picture on every platform (`-ffp-contract=off`) and integer inner loops for
   weak ARM CPUs. The GPU scales the frame; on the desktops it can also draw the 3D views, with the
   graphics options ([GLES2.md](GLES2.md), [GRAPHICS.md](GRAPHICS.md)).
6. **The data**: an installed game or the CD (its InstallShield cabinet is read directly), found on the
   drives and volumes, next to the program, in the original's install folder, or picked with the
   system's folder dialog.
7. **Controls**: three profiles (mouse, game controller, touch screen) that follow the device used last
   ([PLAYING.md](PLAYING.md#controls)).

## Platforms

| Priority | Platform | Build | State |
| --- | --- | --- | --- |
| required | Windows, macOS, Linux (x86_64, arm64) | CMake, CI | packages; tests pass |
| required | Windows handhelds (ROG Ally, Legion Go, ...), Steam Deck | the PC builds | the PC packages; not tried on a device |
| required | PortMaster handhelds (Anbernic, Retroid, Trimui, Powkiddy, Miyoo Flip, ...; ArkOS, ROCKNIX, muOS, Knulli, ...) | Docker, aarch64 and armhf | package; tests pass under emulation; not tried on a device |
| required | Android (phones, tablets, Retroid, AYN Odin, ...) | Gradle + NDK + SDL2 | not started (no NDK here) |
| prepared | PS Vita | VitaSDK + SDL2 | preset only (no VitaSDK here) |
| prepared | Nintendo Switch (homebrew) | devkitPro / libnx + SDL2 | preset only (no devkitPro here) |
| prepared | Miyoo Mini / Mini Plus (OnionOS) | Docker, Miyoo toolchain, SDL 1.2 | package; runs under ARMv7 emulation; not tried on a device |
| optional | a browser | Emscripten + SDL2, Asyncify (presets `web`, `web-node`) | plays in Chrome, Firefox and Safari (offline too after a first visit, checked in Chrome) with the data fetched from the CD's cabinet as it is read and the saves kept in the browser; tests pass in Node; how it works: [WEB.md](WEB.md) |

The game is 640×480 (4:3): integer scaling where it fits, otherwise smooth scaling with black bars.
The 3D views take only part of the screen (the car view 380×257, the scenes about 500×190), so the
rasteriser is enough even for Cortex-A7/A9 CPUs. The aim is 60 frames per second on PCs and mid-range
handhelds and at least 30 on the Miyoo Mini and the Vita. About 29 MB of data are needed, loaded when
used; the Miyoo Mini has 128 MB of RAM.

## Phases

| Phase | Scope | Done when | State |
| --- | --- | --- | --- |
| 0. Start | repository, CMake, CI, "hello SDL2" on every toolchain | each toolchain builds an empty program; the C++ standard is chosen | done 2026-10-14 (Android, Vita and Switch need their toolchains) |
| 1. The PC like the ScummVM engine | core types, the SDL layer, the formats, the engine with its history, the automation scripts | the game runs on Windows, macOS and Linux as it did in ScummVM; the scripts and the campaign bot pass | done 2026-10-14 |
| 2. Independence and quality | std instead of the compatibility layer, the CD, settings, pause menu, unit tests, ASan/UBSan | no ScummVM code; tests in CI without the game's data | done 2026-10-14 |
| 3. Own renderer | the rasteriser's speed, measurements on a weak ARM | pictures without artefacts; measured on ARM | done 2026-10-14 (ARM under emulation) |
| 4. Controls | mouse, pad and touch profiles, on-screen keyboard, the pause menu on a pad | the whole game can be played with a pad alone and with touch alone | done 2026-10-14 |
| 5. Ports | PortMaster (and the Steam Deck), Android, Vita, Switch, Miyoo Mini | the game plays through on each device | under way |
| 6. Releases | CI for every target, GitHub Releases, a web page with guides, itch.io | release 1.0 | 0.1.0, 0.1.1 and 0.1.2 are out (December 2026): the CI makes the packages and a release on a `v*` tag; the web page is in `site/` |

What each phase brought:

* **1** — the engine's code with its history in `src/game`, the platform layer on SDL2, own decoders (inflate
  after zlib's `puff.c`, TGA, BMP, JPEG), and already the own rasteriser instead of TinyGL. The campaign
  bot played the same jobs to the same end as in ScummVM (18 jobs, $119,650.33, skill 3).
* **2** — the game on std and `src/core`; virtual time (`--virtual-time`), which makes every script
  repeatable to the pixel, and `tests/compare_batches.py`; the unit tests; ASan/UBSan, which found two
  bugs; the CD through an own InstallShield 5 reader; the pause menu.
* **3** — the rasteriser became 1.5 to 9 times faster on one thread (integer shading, perspective every
  16 pixels, specialised span loops), and it can use up to 4 threads; the picture is the same on every
  platform and for any number of threads:

  | ms per 3D view | phase 2, macOS | phase 3, macOS, 1 / 4 threads | phase 2, ARMv7 (emulated) | phase 3, ARMv7, 1 / 2 / 4 threads |
  | --- | --- | --- | --- | --- |
  | Car Lot walk | 6.2 | 1.36 / 0.47 | 170 | 19.5 / 11.0 / 6.2 |
  | JunkYard walk (2 views a frame) | 1.9 | 0.64 / 0.24 | 67 | 11.3 / 6.3 / 3.9 |
  | workshop, turning car | 1.0 | 0.65 / 0.44 | 37 | 12.0 / 8.7 / 7.1 |

  The ARMv7 numbers come from QEMU and only compare with each other (`tools/bench-arm.sh`).
* **4** — `src/game/controls`: everything a pad or a finger does becomes the pointer, the two mouse
  buttons and keys, so the game's code does not know them; the on-screen keyboard. Every test script
  plays on each device (`GHG_DEVICE=pad|touch`), and the campaign ends the same on all three.
* **5** — Linux, PortMaster and Steam Deck builds on Debian 11 (glibc 2.31), the SDL 1.2 platform of the
  Miyoo Mini, the d-pad pointer of stickless pads, the data search and the folder picker, the packages
  and the CI, the same picture on every platform, the GPU renderer with the graphics options, and the
  rules of the official updates (Service Pack 1's random jobs, Crash Fix 1, the 2002 build).

## Next

* Real devices: the PortMaster handhelds, the Steam Deck and the Miyoo Mini (launcher, screen, buttons,
  sound), a real game controller and touch screen.
* macOS: a universal SDL2 in the CI build, for Intel Macs and older macOS versions.
* Android, the PS Vita and the Switch: their toolchains (NDK, VitaSDK, devkitPro) are to be installed first.
* Icons and covers for the packages.

## Risks

* **Pad and touch** in an interface built on dragging (parts, the spray can, bolts): solved with the
  profiles and played through on virtual devices; real hardware is still to come.
* **Speed on the weakest ARM CPUs** (Miyoo Mini, Vita): integer loops, threads, and the views are drawn
  again only when they change (as in the original); NEON is not used yet.
* **Toolchains**: C++17 and SDL2 on each platform.
* **Data**: the player needs the CD or an installed game.
