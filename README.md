# Gearhead Garage

A portable reimplementation of the engine of *Gearhead Garage* (1999), the virtual car-repair game,
for PCs, handhelds and Android. It needs the data files of the original game, which are not part of
this project.

**Status:** phase 5 of the port ([docs/PLAN.md](docs/PLAN.md)). The whole game runs (the workshop
and its jobs, the Car Lot, the JunkYard, the Auction, the Catalog, Body Paint, the camera), from an
installed game or straight from the CD, with a pause menu for the save slots and the settings, and it
can be played with a mouse, a game controller or a touch screen alone. Everything is the project's own
code on plain C++17 and SDL2 (SDL 1.2 on the Miyoo Mini): decoders for the game's file formats, the
InstallShield cabinet reader and a software rasteriser for the 3D views. The engine was first
written as a ScummVM engine; its history came along.

| Target | Toolchain | Package | State |
| --- | --- | --- | --- |
| macOS | Clang + Homebrew SDL2 | `gearhead-garage-macos.zip` (Gearhead Garage.app) | the game runs; unit tests, all test scripts, on mouse, pad and touch, and the campaign bot pass (also with ASan/UBSan). The app is for Apple silicon and the macOS version SDL2 was built for (15 here) |
| Windows x86_64 | MinGW-w64 cross + SDL2 MinGW package | `gearhead-garage-windows-x86_64.zip` | the game and the unit tests run (checked under Wine) |
| Linux x86_64, Steam Deck | GCC 10 + SDL2 2.0.14, Debian 11 in Docker | `gearhead-garage-linux-x86_64.tar.gz` | unit tests and all test scripts pass in the container; needs the system's SDL2 and glibc 2.27 |
| PortMaster handhelds (aarch64, armhf) | the same Docker builds | `gearhead-garage-portmaster.zip` | unit tests and all test scripts pass in the containers (mouse, pad and touch); the launcher is not tried on a device yet |
| Miyoo Mini (OnionOS) | aemiii91/miyoomini-toolchain (GCC 8.3, SDL 1.2) in Docker | `gearhead-garage-miyoo-mini.zip` | runs under ARMv7 emulation (no screen: SDL's dummy driver); not tried on a device yet |
| Android, PS Vita, Nintendo Switch | NDK, VitaSDK, devkitPro | | not set up yet (the toolchains are not installed) |

## Running

The game needs the original's files: the CD, or the folder of the installed game (with `ghg.exe`
and `Data`). It finds them by itself as a CD in a drive or a mounted image of it (the drive letters on
Windows, `/Volumes` on macOS, `/media`, `/run/media` and `/mnt` on Linux), in a `data` folder next to
the program (or next to Gearhead Garage.app), or where the original installs itself. If they are
nowhere, the game asks for the folder with the system's folder dialog and remembers it (the setting
`data_dir`). `--data` names the folder at the command line:

```
gearhead-garage --data "C:\Program Files\Snap-on\Gearhead Garage"
gearhead-garage --data /Volumes/GEARHEAD
```

On handhelds the files go into the `data` folder of the port (see the README.txt in each package).

Mechanics and snapshots go to the user directory (`--saves` changes it); mechanics of an installed
original (`Data\Mechanics`) are imported on the first start. Esc or F10 opens the pause menu: saving and
loading the mechanics of the ten slots, fullscreen, scaling, sound volume and "Fix original bugs"
(off by default: the game behaves exactly like the original; [docs/FIXES.md](docs/FIXES.md) lists what
it fixes). Alt+Enter toggles fullscreen. `--help` lists the options, among them the original's
`-CarID`, `-JobID`, `-Skill` and `-PrintableSnaps`.

### Controls

The game follows the device used last (the pause menu's "Controls" item fixes one):

| | Mouse and keyboard | Game controller | Touch screen |
| --- | --- | --- | --- |
| Pointer | the mouse | left stick (L1/R1 held: slowly) | the finger |
| Left button (click, hold, drag) | left button | A | tap, or hold / drag the finger |
| Right button (turn the car) | right button drag | B held + left stick | two fingers dragged |
| Arrows (turn the car, walk) | arrow keys or W A S D | d-pad or right stick | two fingers / the on-screen arrows |
| Pause menu | Esc or F10 | Start | tap the black bar beside the picture (where the pause sign is), three fingers, or Android's back |
| In the pause menu | arrows or W / S, Enter, Esc | d-pad, A, B | tap the items |
| Typing the name | the keyboard | on-screen keyboard: d-pad, A types, B deletes, X space, Y shift, Start done, Back cancel | on-screen keyboard (or the system's, pause menu "Text entry") |

A controller without sticks (the Miyoo Mini, some handhelds) moves the pointer with the d-pad: a
press moves it one pixel, held it runs; X + d-pad are then the arrows (`pad_pointer`: auto, stick,
dpad; also in the pause menu).

The settings behind them (`gearhead.cfg`, or `--set KEY=VALUE`): `controls` (auto, mouse, pad,
touch), `keyboard` (auto: the on-screen keyboard, system: the system's keyboard for touch, off),
`pad_pointer` and `pad_speed` (pointer pixels per second at full stick, default 700), `wasd`
(default on: W A S D are also the arrows, wherever they are on the layout, and letters while a name
is typed).

### Graphics options

The pause menu's "Graphics..." page (or `gearhead.cfg`, `--set`) sets the renderer (`renderer`: the
GPU or the software rasteriser), `antialiasing` (supersampling, multisampling), `texture_filter`
(trilinear, anisotropic), `lighting=enhanced` and `photo=raytraced` (the camera's pictures by a ray
tracer, `photo_samples`). Each is "Automatic" by default: everything on where the 3D views can be
drawn on a GPU worth it (the desktop builds have the GPU renderer), the original's look exactly
otherwise, as on the handhelds. See [docs/GRAPHICS.md](docs/GRAPHICS.md) and
[docs/GLES2.md](docs/GLES2.md).

### Game versions

Mekada released updates for the game (`.upd` files, installed by the original's updater; see
[docs/re/UPDATES.md](docs/re/UPDATES.md)). The game follows the build whose `ghg.exe` is in the data
(setting `game_version`, pause menu "Game version": `auto`, `1.0`, `sp1`, `cf1`, `2002`):

- **1.0** (the CD): the original as released.
- **Service Pack 1**: random jobs once every job of the files is done ("Get A Job" never runs dry), part
  prices and repair costs, the junkyard fixes destroyed parts, bigger auction bonuses for complete regions
  and custom parts, the "Impact Wrench", the top skill "Mekada", and a hidden key: Delete + Page Down in
  the workshop repairs everything of the current mode that can be repaired (and pays for it).
- **Crash Fix 1**: outbidding everyone on one's own car at the auction costs a 5 % fee ("Sale Cancelled").
- **2002** (Video Driver Fix): "an" also before part names that start with a capital vowel (the rest of
  that build concerns the Windows program: a frame limit, saving through a temporary file).

The data of Service Pack 1 (the job fees, `Data\Jobs\random.dat` with the customers) come from an installed
game that was updated; with the CD the rules of a later build can be chosen, but there are no random jobs.
The console (`--console`) has `version [name]` and `genjob [n]` (random jobs without offering them).
Details: [docs/re/logic/sp1_changes.md](docs/re/logic/sp1_changes.md),
[docs/re/logic/jobgen.md](docs/re/logic/jobgen.md), [docs/re/logic/cf1_2002_changes.md](docs/re/logic/cf1_2002_changes.md).

The reverse-engineering notes the engine is built on are in [docs/re](docs/re/README.md), the tools
and the symbol tables of the original's program in [re](re/README.md).

See [docs/BUILDING.md](docs/BUILDING.md) for building and the test scripts.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). `src/third_party/stb/stb_image_write.h` is public domain /
MIT. Gearhead Garage and Snap-on are trademarks of their respective owners; this project is not
affiliated with them.
