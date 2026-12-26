<p align="center">
  <a href="https://gearhead.dx9.eu/"><img src="site/og.png" alt="Gearhead Garage: the 1999 car-repair game, rebuilt to play in your browser" width="720"></a>
</p>

<p align="center">
  <a href="https://github.com/mszula/gearhead-garage/actions/workflows/build.yml"><img src="https://github.com/mszula/gearhead-garage/actions/workflows/build.yml/badge.svg?branch=main" alt="Build status"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue" alt="License: GPL-3.0-or-later"></a>
  <img src="https://img.shields.io/badge/C%2B%2B17-SDL2-555555" alt="C++17 and SDL2">
  <a href="https://gearhead.dx9.eu/"><img src="https://img.shields.io/badge/website-gearhead.dx9.eu-c98a1b" alt="Website"></a>
  <a href="https://discord.dx9.eu/"><img src="https://img.shields.io/badge/chat-discord.dx9.eu-5865f2" alt="Discord"></a>
</p>

# Gearhead Garage

A portable reimplementation of the engine of *Gearhead Garage* (1999), the virtual car-repair game,
for PCs, handhelds and the browser. The engine was rebuilt by reverse engineering the original, down
to its quirks, on plain C++17 and SDL2.

**It needs the files of the original game**, which are not part of this project: the CD, or the folder
of an installed copy.

| The workshop | The Car Lot | The JunkYard |
| --- | --- | --- |
| ![The workshop](site/assets/screens/workshop.webp) | ![The Car Lot](site/assets/screens/carlot.webp) | ![The JunkYard](site/assets/screens/junkyard.webp) |

## What works

* **The whole game**: the workshop and its jobs, the Car Lot, the JunkYard, the Auction, the Catalog,
  Body Paint and the camera. A bot that plays the whole campaign is part of the tests.
* **Faithful by default**, the original's bugs included. ["Fix original bugs"](docs/FIXES.md) in the
  pause menu turns the fixes on.
* **Straight from the CD** or from an installed game, with a pause menu for the save slots and the settings.
* **Mouse, game controller or touch screen**: each is enough to play the whole game.
* **The original's look or a sharper one**: its own software rasteriser draws like a 16-bit card of 1999;
  a GPU renderer adds [antialiasing, better lighting and ray-traced photos](docs/GRAPHICS.md).
* **Every official version**: the rules of the CD's 1.0, Service Pack 1 with its random jobs, Crash Fix 1
  and the 2002 build.

## Getting it

The packages come with each [release](https://github.com/mszula/gearhead-garage/releases):

| Platform | Package | State |
| --- | --- | --- |
| Windows x86_64 | `gearhead-garage-windows-x86_64.zip` | the game and the unit tests run (checked under Wine) |
| macOS, Apple silicon | `gearhead-garage-macos.zip` | the game runs, every test passes |
| Linux x86_64, Steam Deck | `gearhead-garage-linux-x86_64.tar.gz` | every test passes in a container; needs the system's SDL2 (2.0.14 or newer) and glibc 2.27 or newer: Debian 11, Ubuntu 22.04 and later |
| PortMaster handhelds (aarch64, armhf) | `gearhead-garage-portmaster.zip` | every test passes in containers; not tried on a device yet |
| Miyoo Mini (OnionOS) | `gearhead-garage-miyoo-mini.zip` | runs under emulation; not tried on a device yet |
| A web server | `gearhead-garage-web.zip` | plays in Chrome, Firefox and Safari; you provide the data ([docs/WEB.md](docs/WEB.md)) |

Android, the PS Vita and the Nintendo Switch are planned ([docs/PLAN.md](docs/PLAN.md)). If you have one of
the untried devices, a report of how it goes is very welcome.

## Playing

The game finds the CD in a drive or a mounted image of it, the original where it installs itself, and a
`data` folder next to the program. If there is none, it asks for the folder. At the command line:

```bash
gearhead-garage --data /path/to/the/game
```

| | Mouse and keyboard | Game controller | Touch screen |
| --- | --- | --- | --- |
| Pointer and left button | the mouse | left stick, A | tap, hold, drag |
| Turn the car | right button drag, arrows or W A S D | d-pad or right stick | two fingers |
| Pause menu | Esc or F10 | Start | the black bar beside the picture |

[docs/PLAYING.md](docs/PLAYING.md) has all the controls, the settings and the game versions.

## Building

```bash
brew install cmake sdl2                    # Linux: sudo apt install cmake g++ libsdl2-dev
cmake --preset macos                       # Linux: --preset linux
cmake --build build/macos
(cd build/macos && ./gearhead-tests)       # the unit tests need no game data
./build/macos/gearhead-garage --data /path/to/the/game
```

SDL2 has to be 2.0.14 or newer (Debian 11, Ubuntu 22.04). [docs/BUILDING.md](docs/BUILDING.md) covers
every target, the packages and the test scripts.

## Documentation

| Document | Contents |
| --- | --- |
| [docs/PLAYING.md](docs/PLAYING.md) | the game's files, the controls, the settings, the game versions |
| [docs/BUILDING.md](docs/BUILDING.md) | building, packaging, testing, measuring |
| [docs/PLAN.md](docs/PLAN.md) | goals, decisions, platforms, what is next |
| [docs/FIXES.md](docs/FIXES.md) | the original's bugs that can be fixed |
| [docs/GRAPHICS.md](docs/GRAPHICS.md), [docs/GLES2.md](docs/GLES2.md) | the graphics options and the GPU renderer |
| [docs/WEB.md](docs/WEB.md) | the browser version |

[How it was made](https://gearhead.dx9.eu/how-it-was-made.html) tells the story.

## Contributing

Bug reports, tries on real devices and pull requests are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md).

## Support

The port is free and stays free. If it brought the garage back for you, you can leave a tip
[on Ko-fi](https://ko-fi.com/mszula) or, with BLIK, [on Suppi](https://suppi.pl/mszula). Tips go to the
author of the port, not to the makers of the game. The game itself asks after half an hour of play;
"Don't ask again" (or `support_note=false`, see [docs/PLAYING.md](docs/PLAYING.md#the-tip-jar)) ends that.

## License

Copyright (C) 2026 Mateusz Szuła. The code is free software under the GNU General Public License,
version 3 or later: see [LICENSE](LICENSE). `src/third_party/stb/stb_image_write.h` is public domain or
MIT, at your choice. `src/formats/inflate.cpp` is an altered version of zlib's `puff.c`, © 2002-2013 Mark
Adler, whose license is at the top of the file.

Gearhead Garage (© 1999 Ratloop, Inc.) was developed by Mekada and published by Head Games. This is an
unofficial reimplementation of its engine and contains none of the game's files; the screenshots here and
on the project's page show the original's artwork, which belongs to its owners and is not covered by the
GPL. Gearhead Garage and Snap-on are trademarks of their respective owners. This project is not
affiliated with them.
