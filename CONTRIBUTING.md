# Contributing

Thank you for looking under the hood. Bug reports, tries on real devices, fixes and ports are all welcome.

## Reporting a problem

Open an [issue](https://github.com/mszula/gearhead-garage/issues/new/choose) and say what you did, what
happened and what you expected. These help most:

* the version, the platform and which game you play from (the CD, an installed copy, an updated one);
* the log: start the game with `-d 1 --debugflags all`;
* whether the original does the same. The port keeps the original's bugs on purpose, so it may be a known
  one: see [docs/FIXES.md](docs/FIXES.md).

A saved mechanic (`.mek`) is fine to attach. Please don't attach files of the game itself.

The packages for the handhelds have only run under emulation so far. If you have a PortMaster handheld, a
Steam Deck or a Miyoo Mini, a short report of how the game starts, looks, sounds and plays is a real help.

## Changing the code

1. Build it and run the unit tests ([docs/BUILDING.md](docs/BUILDING.md)). They need no game data, and the CI
   runs them on every pull request.
2. If you have the game, run the test scripts before and after your change and compare the two:

   ```bash
   ln -s /path/to/the/installed/game data
   tests/run_all.sh                 # writes runs/batch-<time>.txt; fails when a script does
   tests/compare_batches.py runs/batch-<before>.txt runs/batch-<after>.txt
   ```

   They need `timeout` (macOS: `brew install coreutils`) and Python with Pillow. If you don't have the
   game, say so in the pull request, and the scripts will be run for you.
3. Open a pull request with one topic in it. For something large, such as a new platform or a change to how
   the game plays, open an issue first.

### What a change has to respect

* **No files of the game**, and nothing made from them: no pictures, sounds, data files or decompiled code,
  not even in an issue or a test. Tests make up their own data.
* **Faithful by default.** The original's behaviour stays, its bugs included. A fix goes behind "Fix
  original bugs" and into the table of [docs/FIXES.md](docs/FIXES.md).
* **Your own code.** Describe what the original does and write the engine's code from that; never paste or
  translate decompiled code. Say in the pull request how you found out what the original does.
* **Portable.** C++17 as GCC 8.3 knows it, no new dependencies without talking about it first, and SDL only in
  `src/platform`. The software rasteriser draws the same picture on every platform.
* **The style of the code around it**: tabs, `_members`, `kConstants`, and an SPDX line at the top of new files.

### Commits

One change per commit, and each commit builds. The subject is an imperative sentence of at most 65 characters
("Open the pause menu with Esc"), and the body says why the change is needed and how you checked it. The
subjects become the release notes.

## License of contributions

The project is under the [GPL-3.0-or-later](LICENSE). By contributing you agree to publish your work under the
same license, and you confirm that you have the right to do so.

Everyone taking part follows the [code of conduct](CODE_OF_CONDUCT.md).
