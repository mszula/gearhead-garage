# Gearhead Garage

A portable reimplementation of the engine of *Gearhead Garage* (1999), the virtual car-repair game,
for PCs, handhelds and Android. It needs the data files of the original game, which are not part of
this project.

**Status:** phase 1 of the port. The whole game runs (the workshop and its jobs, the Car Lot, the
JunkYard, the Auction, the Catalog, Body Paint, the camera) on the project's own layers: SDL2 for
the window, input and sound, own decoders for the game's file formats and an own software
rasteriser for the 3D views. The engine code still uses a small transitional layer with the API of
ScummVM, which the engine was first written for.

| Target | Toolchain | State |
| --- | --- | --- |
| macOS | Clang + Homebrew SDL2 | the game runs; all test scripts and the campaign bot pass |
| Windows x86_64 | MinGW-w64 cross + SDL2 MinGW package | the game builds and runs (checked under Wine) |
| Miyoo Mini | aemiii91/miyoomini-toolchain (GCC 8.3) in Docker | the sources compile; no SDL2 in the image yet |
| Linux, PortMaster handhelds, Steam Deck | GCC/Clang + SDL2 | the sources compile with GCC 12; not built yet |
| Android, PS Vita, Nintendo Switch | NDK, VitaSDK, devkitPro | not set up yet |

## Running

Install the original game (or copy the installed directory, the one with `ghg.exe` and `Data`) and
start the program with `--data` pointing at it, or put it in a `data` folder next to the program:

```
gearhead-garage --data "C:\Program Files\Snap-on\Gearhead Garage"
```

Mechanics and snapshots go to the user directory (`--saves` changes it); mechanics of an installed
original (`Data\Mechanics`) are imported on the first start. `--help` lists the options, among them
the original's `-CarID`, `-JobID`, `-Skill` and `-PrintableSnaps`. Alt+Enter toggles fullscreen.

See [docs/BUILDING.md](docs/BUILDING.md) for building and the test scripts.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). `src/third_party/stb/stb_image_write.h` is public domain /
MIT. Gearhead Garage and Snap-on are trademarks of their respective owners; this project is not
affiliated with them.
