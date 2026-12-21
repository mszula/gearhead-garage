# Gearhead Garage: notes for Claude Code

A portable C++17 / SDL2 reimplementation of the engine of *Gearhead Garage* (1999), made by reverse
engineering `ghg.exe`. [README.md](README.md) introduces it, [docs/PLAN.md](docs/PLAN.md) holds the goals,
decisions and what is next. [CONTRIBUTING.md](CONTRIBUTING.md) applies to every change.

## Rules that are easy to break

* **Never commit the game's files or anything made from them**: `data/`, `work/`, `runs/`, extracted
  pictures and sounds, decompiled code. They stay in the ignored folders. Screenshots of the port on
  `site/` and in `docs/img/` are the only exception.
* **Faithful by default.** The game behaves like the original, its bugs included. A fix goes behind the
  setting `fix_original_bugs` and into the table of [docs/FIXES.md](docs/FIXES.md).
* **The same picture on every platform.** The software rasteriser is the reference; `-ffp-contract=off`
  keeps the platforms alike. A change that is not meant to change the picture must leave the test
  scripts' screenshots identical to the pixel.
* **The engine follows the notes** in [docs/re](docs/re/README.md), and its comments give the original's
  function names (`String_nextToken`). When you learn something new about the
  original, correct the note too.
* **SDL only in `src/platform`** (and the entry point); the rest builds without it (`GHG_PLATFORM=null`).
* **No ScummVM code.** The engine began as a ScummVM engine; only std and `src/core` are used now.
* The oldest compiler is **GCC 8.3** (the Miyoo Mini): no C++20, and no C++17 library parts it lacks.

## Commands

```bash
cmake --preset macos && cmake --build build/macos -j   # Linux: preset linux; also macos-asan, linux-asan
(cd build/macos && ./gearhead-tests [FILTER])          # the unit tests: no game data, no SDL
node tests/web/data_test.js                            # the browser version's data loader

# These need the game's files: ln -s /path/to/the/installed/game data
tools/run_script.sh tests/scripts/signin_new.txt       # one script, without a window or sound
tests/run_all.sh                                       # every script but the campaign, about a minute
tests/run_all.sh --campaign campaign                   # the bot that plays the whole campaign
tests/compare_batches.py runs/batch-A.txt runs/batch-B.txt   # two runs of run_all.sh, pixel by pixel
```

To check a change to the engine, run `tests/run_all.sh` before and after it and compare the two batches.
`GHG_BIN=build/macos-asan/gearhead-garage` runs the scripts on the sanitizer build, `GHG_DEVICE=pad` or
`touch` plays them on another device. [docs/BUILDING.md](docs/BUILDING.md) has the other targets, the
packages and the browser build.

## Where things are

| Path | Contents |
| --- | --- |
| `src/game` | the engine: screens, jobs, auction, paint, controls, pause menu, automation scripts |
| `src/render` | the software rasteriser, the ray tracer; `gles2/` the GPU renderer |
| `src/platform` | window, input, mixer, files, the search for the game's data; SDL2, SDL 1.2, null and browser |
| `src/formats` | inflate, InstallShield cabinets, picture decoders and writers |
| `src/core` | strings, streams, surfaces, settings, log |
| `web` | the browser version's page, data loader, saves and service worker |
| `site` | the project's web page (GitHub Pages; `pages.yml` publishes every push to `main`) |
| `docs/re`, `re` | the reverse-engineering notes; the tools and symbol tables |
| `tools`, `tests` | packaging, measuring, the web server for development; unit tests and scripts |

## Conventions

* Tabs in C++, CMake and scripts, two spaces in Markdown and YAML ([.editorconfig](.editorconfig)).
  Members start with `_`, constants with `k`, types are `PascalCase`, functions `camelCase`.
* Every source file starts with `// SPDX-License-Identifier: GPL-3.0-or-later`.
* Comments and documents are in plain English and say why, not only what.
* A change that players or builders notice goes into the matching document in the same commit;
  `site/` has the guides for players and must agree with the packages.
* Commits: an imperative subject of at most 65 characters without a prefix or a full stop ("Read the sounds
  when they are first played"), then a body wrapped at 72 that says why and how it was checked. Each
  commit builds. **No `Co-Authored-By`, "Generated with" or other trailers.** Release notes are made from
  the subjects.

## Gotchas

* Settings that default to `auto` draw the original's look in scripted runs, whatever the machine has;
  ask for the extras with `GHG_SET="renderer=gles2 ..."`.
* Scripts run on virtual time: with the same seed two runs give the same screenshots. Without
  `gearhead_seed` the developer car (`gearhead_carid`) is random, which is not a regression.
* Pushing to `main` publishes the web page; pushing a `v*` tag makes a release.
* Homebrew's Emscripten needs `EMSDK_PYTHON` to point at a Python 3.10 or newer.
