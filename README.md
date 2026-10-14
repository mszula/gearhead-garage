# Gearhead Garage

A portable reimplementation of the engine of *Gearhead Garage* (1999), the virtual car-repair game,
for PCs, handhelds and Android. It needs the data files of the original game, which are not part of
this project.

**Status:** phase 0. The repository holds the build system and a "hello SDL2" program that proves
the toolchains and the 640×480 presentation path; the engine itself moves here in the next phases.

| Target | Toolchain | State |
| --- | --- | --- |
| macOS | Clang + Homebrew SDL2 | builds and runs |
| Windows x86_64 | MinGW-w64 cross + SDL2 MinGW package | builds, runs under Wine |
| Miyoo Mini | aemiii91/miyoomini-toolchain (GCC 8.3) in Docker | C++17 check builds and runs (ARMv7 emulation); no SDL2 yet |
| Linux, PortMaster handhelds, Steam Deck | GCC/Clang + SDL2 | not set up yet |
| Android, PS Vita, Nintendo Switch | NDK, VitaSDK, devkitPro | not set up yet |

See [docs/BUILDING.md](docs/BUILDING.md).

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). Gearhead Garage and Snap-on are trademarks of their
respective owners; this project is not affiliated with them.
