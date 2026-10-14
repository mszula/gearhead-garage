# Building

The project uses CMake (3.13 or newer; presets need 3.19) and C++17. The game needs SDL2;
`-DGHG_WITH_SDL=OFF` builds only `cxx-check`, a dependency-free program that exercises the C++17
features the code relies on.

Two programs are built:

* `gearhead-garage` — for now the phase 0 "hello SDL2": a 640×480 RGB565 frame scaled to the window,
  with a cursor moved by mouse, touch, the left stick or the d-pad. Esc or Select+Start quits.
  * `--info` prints the compiler, SDL version, video and render drivers, and the display mode.
  * `--smoke N` draws N frames and exits; `--shot FILE.bmp` saves the last frame.
  * `--fullscreen` starts in desktop fullscreen.
* `cxx-check` — prints the compiler and `OK`, or the number of the first failed check.

## macOS

```bash
brew install cmake sdl2
cmake --preset macos
cmake --build build/macos
./build/macos/gearhead-garage --smoke 120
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
wine build/windows-mingw/gearhead-garage.exe --info
```

## Miyoo Mini

In Docker with the `aemiii91/miyoomini-toolchain` image (GCC 8.3, CMake 3.13). The image has only
SDL 1.2, so for now only `cxx-check` is built; when the `arm32v7/debian:bullseye-slim` image is
present, the script also runs it under ARMv7 emulation.

```bash
tools/build-miyoo-mini.sh
```

## Not set up yet

The `vita` and `switch` presets expect `VITASDK` and `DEVKITPRO`; PortMaster (aarch64/armhf),
Steam Deck and Android come next.
