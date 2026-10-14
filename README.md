# Gearhead Garage

A portable reimplementation of the engine of *Gearhead Garage* (1999), the virtual car-repair game,
for PCs, handhelds and Android. It needs the data files of the original game, which are not part of
this project.

**Status:** phase 2 of the port. The whole game runs (the workshop and its jobs, the Car Lot, the
JunkYard, the Auction, the Catalog, Body Paint, the camera), from an installed game or straight from
the CD, with a pause menu for the save slots and the settings. Everything is the project's own code
on plain C++17 and SDL2: decoders for the game's file formats, the InstallShield cabinet reader and a
software rasteriser for the 3D views. The engine was first written as a ScummVM engine; its history
came along.

| Target | Toolchain | State |
| --- | --- | --- |
| macOS | Clang + Homebrew SDL2 | the game runs; unit tests, all test scripts and the campaign bot pass (also with ASan/UBSan) |
| Windows x86_64 | MinGW-w64 cross + SDL2 MinGW package | the game and the unit tests run (checked under Wine) |
| Miyoo Mini | aemiii91/miyoomini-toolchain (GCC 8.3) in Docker | the unit tests and the game without a window run (ARMv7 emulation; pictures identical to the other targets); no SDL2 in the image yet |
| Linux, PortMaster handhelds, Steam Deck | GCC/Clang + SDL2 | the sources compile with GCC 12; not built yet |
| Android, PS Vita, Nintendo Switch | NDK, VitaSDK, devkitPro | not set up yet |

## Running

Start the program with `--data` pointing at the installed game (the directory with `ghg.exe` and
`Data`) or at the CD (the directory with `data1.cab`), or put either in a `data` folder next to the
program:

```
gearhead-garage --data "C:\Program Files\Snap-on\Gearhead Garage"
gearhead-garage --data /Volumes/GEARHEAD
```

Mechanics and snapshots go to the user directory (`--saves` changes it); mechanics of an installed
original (`Data\Mechanics`) are imported on the first start. F10 opens the pause menu: saving and
loading the mechanics of the ten slots, fullscreen, scaling, sound volume and "Fix original bugs"
(off by default: the game behaves exactly like the original). Alt+Enter toggles fullscreen. `--help`
lists the options, among them the original's `-CarID`, `-JobID`, `-Skill` and `-PrintableSnaps`.

The reverse-engineering notes the engine is built on are in [docs/re](docs/re/README.md).

See [docs/BUILDING.md](docs/BUILDING.md) for building and the test scripts.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). `src/third_party/stb/stb_image_write.h` is public domain /
MIT. Gearhead Garage and Snap-on are trademarks of their respective owners; this project is not
affiliated with them.
