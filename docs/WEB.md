# The port in a web browser

A plan for a browser build of the port: the same engine compiled to WebAssembly with Emscripten, on
a site of its own domain that also serves the game's `data1.cab` (from the CD), fetched in pieces:
only what the game is about to read, first in the order the game reads it, the rest in the
background, and nothing twice. A prototype (below) already plays in Chrome without a line of the
game's code changed, so most of the work is around the engine: the data, the saves, the browser's
habits, and the release.

**Recommendation**: Emscripten with SDL2 (its port), **Asyncify** for the game's loops, **one
thread**, the **software rasteriser only**; the original **`data1.cab` unchanged** on the server
with a small **manifest** next to it, read with HTTP range requests in 64 KB blocks, kept in the
browser's storage; the page and the data on one origin of a **separate domain** (not GitHub Pages).
No server code, no special HTTP headers.

## 1. What the prototype showed

Built on 2026-11-07 from `main` (57cc351), outside the repository, with the Emscripten 5.0.7 of
Homebrew and its SDL 2.32.10 port (both were already installed and in its cache; nothing was
downloaded).

* **The whole code compiles unchanged**: `emcmake cmake -DGHG_GLES2=OFF` with `-sUSE_SDL=2`. The
  only warning is the unused `firstLine` of `data_search.cpp` (no folder dialog there).
* **The game runs in the browser unchanged** with `-sASYNCIFY`: SDL's `SDL_Delay` becomes
  `emscripten_sleep` when Asyncify is on, so every loop of the game (`runFrame`, `pollOnly`,
  `waitMs`, the dialogs, the pause menu, the parts drag) gives the browser its turn. Start-up, the
  sign-in screen, the workshop (`-CarID 4`), the mouse (tabs, the glove cursor) and the keys (the
  arrows turn the car) work. The data was packed into the prototype for a local test only.
* **The pictures are the same as on the PC**: the null platform built to WebAssembly and run by
  Node played the 30 scripts of `tests/run_all.sh`; `tests/compare_batches.py` against the native
  batch of 2026-10-15: 29 identical to the pixel; `graphics_menu` differs only where it uses the
  GPU renderer, which this build does not have (its "Renderer" line reads "Software" instead of
  "Automatic (software)", and the shot after switching to the GPU stays the software picture).
  Every software-drawn 3D view is identical.
* **The unit tests pass**: 44 of 44 (the 10 GPU tests are macOS-only) in a build with threads;
  without threads the tests that start rasteriser threads abort ("thread constructor failed").
* **Speed is no concern** (one thread, ms per 3D view, the fastest of 3 runs of `tools/bench.sh`):

  | Scene | native macOS | WebAssembly in Node | WebAssembly in Chrome (Asyncify) |
  | --- | --- | --- | --- |
  | Car Lot walk | 1.39 | 2.20 | 1.93 |
  | JunkYard walk (2 views a frame) | 0.71 | 0.94 | 0.92 |
  | workshop, turning car | 0.73 | 0.89 | 0.96 |

  The game kept about 58 frames per second in Chrome. A frame there costs 5 to 7 ms even when no
  3D view is drawn (0.01 ms in the native null build), so `present()` through SDL's WebGL
  renderer, or Asyncify, takes more time than the rasteriser: worth a look (W3), not a blocker.
* **Size**: the game is 1.47 MB of WebAssembly without Asyncify and 2.14 MB with it (680 KB
  gzip, 500 KB brotli), plus 186 KB of JavaScript. The heap was 128 MB (the initial size given);
  the data in memory another ~37 MB.
* Gotchas: Homebrew's `emcmake` fails with macOS's Python 3.9 (`EMSDK_PYTHON` must point to a
  Python 3.10+, e.g. Homebrew's); Emscripten's `NODERAWFS` does not follow the `./data` symlink
  (give `--data` the real path, `work/game/Everything`).

## 2. The data from the server

### What `data1.cab` is (measured)

The CD's cabinet is 27,970,716 bytes: 119 files in 11 directories. **Every file is stored as
independent DEFLATE chunks** (`[u16 size][raw DEFLATE]`, each inflated on its own), and every chunk
but a file's last unpacks to exactly **10,240 bytes**. So any byte range of any file can be had by
fetching and inflating only its chunks: chunk `offset / 10240`. What a client needs to find a chunk
in the cabinet is the compressed size of each chunk before it: 3,790 numbers for the whole CD.

What the 16-bit game uses is **21.7 MB** of the 28 (compressed): `Gfx24.dat` 7.5 MB, `Sound16.dat`
10.5 MB, `Scenes.dat` 0.3 MB, the 13 cars 2.4 MB, the 8 job packs 0.6 MB, the 5 decal packs 0.1 MB,
and the first chunk of `ghg.exe` (the version stamp). Never fetched: `Gfx8.dat`, `Sound8.dat`, the
8-bit drivers, `Help\`, the setup programs.

`Gfx24.dat`, `Sound16.dat` and `Scenes.dat` are the game's own cLib archives, whose members are
compressed already (the cabinet does not shrink them). Their directory is a linked list of entries,
each one right before its member's data, so opening an archive reads one entry in each member:
53 chunks of `Gfx24.dat`, 81 of `Sound16.dat`, 15 of `Scenes.dat`, spread over the file.

### What the game reads, and when (measured)

The read log of the campaign (all 31 jobs) and of every test script, mapped onto the cabinet's
chunks (compressed bytes needed from the start, in the order the game reads them), with the engine
as the original has it and with E1 and E2 below (done):

| Moment | Like the original | With E1 and E2 | What it is |
| --- | --- | --- | --- |
| the Mekada logo | 534 KB | 534 KB | almost all of it the walk through `Gfx24.dat`'s directory |
| the loading screen | 964 KB | 964 KB | `Splash\Loading1.tga` |
| its music starts | 3.4 MB | 3.4 MB | `misc\gamego.wav`, `music\loop2.wav` (1.5 MB) |
| the main loop | 13.9 MB | **5.2 MB** | like the original: 90 % of `Gfx24.dat` (every screen loads its pictures at start), 3.7 MB of sounds, all 13 cars read whole for their headers; now: the splash screens, the sign-in screen, the dialogs, the jobs and decals, and 1.0 MB of chunks read only for the archives' directories |
| the sign-in screen | 15.4 MB | **6.8 MB** | `music\loop1.wav` (1.6 MB) |
| the workshop | 15.5 MB | 7.5 MB | its pictures (0.7 MB) |
| the whole campaign | 16.2 MB | 9.2 MB | the rest is the screens it visits and the sounds it plays |
| every script and the campaign together | 17.9 MB | 16.3 MB | of the 21.7 MB; the rest is never read |

Up to the sign-in screen that is only about **30 HTTP ranges** (27 when adjacent chunks are merged
across gaps of up to 16 KB, for 0.2 MB more than needed), so the start is limited by bandwidth, not
by requests. With the archives' directories in the manifest (see "The design") the main loop would
need 4.2 MB and the sign-in screen 5.8 MB.

### The design

* **The server keeps `data1.cab` as it is** (byte for byte the CD's file, checked by its SHA-256)
  and `data1.manifest.json` next to it. Nothing else of the game is there, and nothing is
  repacked. Both live under a path with the cabinet's hash in it, cached for good.
* **The manifest** is made by a tool of this repository (`tools/web_manifest.py`) from the
  cabinet and a read log of the game, and lives next to the cabinet on the data domain. It holds
  no pictures or sounds: the cabinet's size and hash, the file table (name, directory, offset, the
  chunk sizes), the SHA-256 of each 64 KB block, the archives' directory entries (so that opening
  an archive fetches nothing: 1.0 MB less before the sign-in screen), and the **orders of first
  use**: the blocks of the start in the order the game reads them, then those of each screen and
  of the jobs in the campaign's order. About 100 KB compressed.
* **Blocks of 64 KB** of the cabinet are the unit of fetching and of caching (the 21.7 MB used are
  about 340 of them): consecutive blocks go in one range request, identical ranges for every
  player (good for a CDN cache), and a chunk that straddles two blocks just needs both.
* **The engine sees an installed game**: the web platform's file layer shows `Data\Gfx24.dat`,
  `Data\Cars\*.car` and the rest as files (listings from the manifest's file table), and a read of
  a byte range inflates the chunks under it (the port's `inflateRawFlushed`). The engine itself
  keeps its installed-game path and is not changed for this.
* **Three queues** in the page's data loader, at most 4 to 6 requests at a time:
  1. *The start*: from the first moment, the start's blocks in the game's reading order. The game
     starts at once and waits only where it gets ahead of the stream; the original's own progress
     bar then shows real progress.
  2. *A miss*: a read of a block not there yet (Asyncify lets the C++ read wait on a `fetch`)
     goes before everything else; after 150 ms the page shows a small "Loading" sign over the
     picture.
  3. *The background*: the rest in the order of first use (the next screens, the jobs' sounds),
     paused while the game waits for a miss, off when the browser asks to save data
     (`navigator.connection.saveData`) or the player turns it off; then only the start and the
     misses are fetched.
* **The browser keeps every block it got** (IndexedDB, keyed by the cabinet's hash and the block),
  checked against the manifest's hashes, and asks for persistent storage. A second visit fetches
  nothing; a new cabinet hash (another CD) starts a new cache. The engine's chunks are inflated in
  memory as read (all the used data is 22 MB unpacked, which fits).
* **Fallback**: the same loader reads blocks from a `data1.cab` the player chooses
  (`File.slice` instead of `fetch`), for when the data domain is down or gone.

### First visit (bandwidth only, the engine's ~0.6 MB included)

| To the sign-in screen | 10 Mbit/s | 50 Mbit/s | 200 Mbit/s |
| --- | --- | --- | --- |
| like the original: 15.4 MB | 13 s | 2.6 s | 0.6 s |
| with E1 and E2: 6.8 MB | 5.9 s | 1.2 s | 0.3 s |
| and the directories in the manifest: 5.8 MB | 5.1 s | 1.0 s | 0.3 s |

Every later visit: nothing from the server. The loading screen and its music come within the
first 3.4 MB, so even on a slow line the player sees and hears the game start at once.

### Changes to the engine that start it with less (done)

Both are in every build, not only the browser's, and change nothing the game does: the 30 test
scripts give the same pictures and saves, and the campaign ends the same (18 jobs, $119,650.33,
skill 3, the same `.mek` byte for byte). The native start (to a script's first command) went from
0.44 s to 0.09 s and from about 60 MB to 30 MB of memory, which the Miyoo Mini will feel too.

* **E1, car headers**: `CarModel::loadHeader` parsed the whole `.car` file for three values of its
  `CARDATA` chunk; in every car they are its first three children, within the first 80 bytes.
  `TLVReader::parseHeader` walks the tree only until they are found, seeking over the rest: one
  10 KB chunk per car instead of 2.4 MB (13 cars, 10 MB unpacked). Unlike the full parse it would
  not reject a car broken further on; the CD's cars are not.
* **E2, pictures and sounds when first needed**: the original's start-up loads every screen's
  pictures, sounds and scenes. Now the workshop, the catalog, the auction, the car lot, the
  junkyard and the credits run their `init()` at their first activation (the Decal Browser at its
  first opening), and `SoundManager::get` reads a WAV at its first play (a missing one is still
  fatal at once, from the archive's directory). What must stay at start stays: the auction's
  bidders take random numbers, so `AuctionScreen::init()` still makes them there and the rest moved
  to `loadAssets()`; the progress bar takes its 13 steps. The scenes' debug lines (the junkyard's
  areas, the auction block) now appear when those screens are first shown, or not at all.

What is left before the sign-in screen is the splash screens and their music, the sign-in screen,
the dialogs, the jobs and decals, and 1.0 MB of chunks read only to walk the archives'
directories. The manifest can carry those directory entries (197 entries of 316 bytes) so that
opening the archives fetches nothing; that belongs to W1.

### The server

* Any static host that answers range requests (`Accept-Ranges: bytes`, `206`), serves
  `data1.cab` without `Content-Encoding` (it is compressed already) and
  `Cache-Control: public, max-age=31536000, immutable` under its hashed path. For example
  Cloudflare R2 behind the domain (no egress fees, ranges served from the cache), or nginx on a
  small VPS.
* The page, the engine and the data on the same origin: no CORS. If the data moves to another
  origin (a CDN), it needs `Access-Control-Allow-Origin` and `Access-Control-Expose-Headers:
  Content-Range`.
* Serving `data1.cab` publishes the game's copyrighted data (Ratloop, published by Mekada; "Snap-on"
  is a trademark). The separate domain keeps the engine's repository, its releases and the
  project's web page apart from it; if the data has to go, the page keeps working with the
  player's own `data1.cab` (the fallback).

## 3. Decisions

1. **Emscripten + SDL2 port**, the same `sdl2_platform.cpp` with a few `#ifdef __EMSCRIPTEN__`
   (prefDir, the folder dialog, quitting). A preset `web` (`emcmake`), the link options in
   `CMakeLists.txt` under `if(EMSCRIPTEN)`. `GHG_GLES2` is already off there by its computed
   default (Emscripten's processor is `x86`).
2. **Asyncify** for the loops, not a rewrite into a frame callback. The game has about ten nested
   loops (the original's modal dialogs and waits); turning them into states would touch the
   faithful structure of the engine for no gain the player sees. Asyncify also lets a file read
   wait for the network (section 2). The cost is a bigger and slightly slower binary; it can be cut
   later with `ASYNCIFY_ONLY`/`ASYNCIFY_REMOVE` lists, or replaced by **JSPI** (the same idea done
   by the engine, no instrumentation) once every target browser has it.
3. **One thread.** Threads need `SharedArrayBuffer`, which needs the page to be cross-origin
   isolated (the COOP/COEP headers); one thread is fast enough (the table above) and keeps any
   static host possible. In code: `Core::kThreads` (false where `__EMSCRIPTEN_PTHREADS__` is
   undefined) keeps the rasteriser and the ray tracer on one thread; the unit tests pass so too.
4. **The software rasteriser only**, like the handhelds: the original's look, "auto" settings
   resolve to it. The ray-traced photo stays an option (slower on one thread; to measure).
5. **The data from the server** as in section 2: the original `data1.cab`, a manifest, 64 KB blocks,
   the start first, the rest in the background, kept in the browser.
6. **A separate domain** for the page, the engine and the data; the project's web page (GitHub
   Pages) links to it.
7. **Saves and settings** in IndexedDB (Emscripten's IDBFS mounted at the prefDir), written back
   after every save and settings write. The page asks for persistent storage
   (`navigator.storage.persist()`) and can export and import the saves (the `.mek` files, the same
   as the PC's and the original's).
8. **When the tab goes away** (`visibilitychange` to hidden, `pagehide`) the game does what closing
   the window does on the PC: it saves the mechanic like Alt+F4 (no job running) and writes the
   files back. A phone browser kills background tabs without warning, so this is the only safe
   moment. The game goes on if the player comes back.

## 4. The work

### The build

Done (W0, 2026-11-07; how to build: [BUILDING.md](BUILDING.md#browser-webassembly)):

* Presets `web` (the browser: the SDL2 platform) and `web-node` (the null platform and the unit
  tests in Node), with Emscripten's own toolchain file (`EMSCRIPTEN_ROOT`). SDL2 is Emscripten's
  port (`-sUSE_SDL=2`, `cmake/sdl2.cmake`). The game: `-sASYNCIFY` with a 128 KB Asyncify stack,
  a 1 MB stack, 64 MB of memory to start with (it grows), `-sINVOKE_RUN=0` and `callMain`, `FS`
  exported, so that the page starts it after the Play click. 2.1 MB of WebAssembly.
* One thread: `Core::kThreads` is false without pthreads, and the rasteriser and the ray tracer
  then draw on one, whatever `render_threads` says (so the unit tests pass on one thread too).
* `data_search.cpp`: no folder dialog and no disc search there (already so, without the warning).
* `--read-log`: every read of a data file with its offset and length, among the debug lines.
* `web/index.html`, a development page: a canvas filling the window at 4:3, Play, `?args=`;
  `GHG_WEB_DATA` packs an installed game next to it, for local tests only.
* `tools/web_tests.sh <native batch>`: the unit tests (45 of 45) and the scripts in Node, compared
  with a native batch: 30 of 31 the same, the campaign included; `graphics_menu` only in the GPU
  renderer's line. In Chrome the game starts, the workshop and the auction (loaded when first
  shown) play with the mouse.

Left for the next phases:

* `src/platform/web_data.cpp` (Emscripten only, W1): the data files from the manifest, reads through
  the chunk cache, a miss waits on the page's loader (`EM_ASYNC_JS`); `openData`, `dataExists` and
  `listData` go there under Emscripten.
* `sdl2_platform.cpp` (W2): `prefDir()` a fixed folder that the page mounts as IDBFS (SDL's pref
  path is a plain memory folder there), holding `gearhead.cfg` and `saves/` as on the PC (`-lidbfs.js`);
  `showError` through the page instead of `SDL_ShowSimpleMessageBox`; exported functions for the
  page (save now, write back).
* `tools/web_manifest.py <data1.cab> <runs/batch.txt>` (W1): the manifest from the cabinet and the
  read logs of a batch (the campaign gives the order of first use). Run before a release, with the
  game's data, so not in CI; a stale manifest only fetches in a worse order, never wrongly.

### The page (`web/` in the repository)

* Its own HTML, in the look of `site/` (the game's screens, the ochre plates): a start screen with
  "Play" (the click the browser needs before it allows sound and full screen) while the start's
  blocks already download, with the progress in bytes; on later visits it is all there.
* The data loader of section 2: the three queues, the IndexedDB cache, the hash checks, a "Loading" sign
  for misses, a setting to fetch only what is played; and the fallback "use my own data1.cab".
* The canvas fills the window at 4:3 with black bars; device pixel ratio for sharp pixels; the
  scaling setting (sharp, integer, smooth) as before.
* A small bar outside the picture: full screen, pause (the pause menu), sound, saves (export,
  import), "forget the downloaded game".
* The sign-in screen's Exit cannot close a tab: when `main()` returns, the page shows its start
  screen again, with the saves already written back.
* A web manifest and a service worker that caches the engine (the data is in IndexedDB already):
  the game plays offline once downloaded and can be put on a phone's home screen, which on an
  iPhone is also the only way to get the whole screen (Safari has no full-screen API there except
  for video).

### The browser's habits

* **Frame pacing**: wait for the next `requestAnimationFrame` instead of a 10 ms timer, so frames
  follow the display. The start-up progress bar presents without waiting; there the page needs a
  yield or the bar never moves (with the data streaming in, it matters more).
* **Keys**: in full screen the browser takes Esc to leave it; leaving full screen then opens the
  pause menu (and where the Keyboard Lock API exists, Esc can stay the game's). F10 is kept from
  the browser's menu bar, Alt+Enter asks for full screen, the right button's menu is off.
* **Touch**: SDL gives finger events, so the touch profile, the pause sign in the black bars and
  the on-screen keyboard work as on Android. The system keyboard is never needed.
* **Game controllers**: the Gamepad API through SDL; to check that the standard mapping arrives as
  a game controller (A, B, the sticks, the d-pad pointer).
* **Sound**: SDL's Web Audio output, resumed on the first click (SDL does it itself). The mixer's
  mutex costs nothing on one thread.
* **The cost of a frame** outside the 3D views (5 to 7 ms in Chrome): measure `present()`; if SDL's
  renderer is the cost, draw the frame with our own WebGL texture upload or `putImageData`.

### Tests

* The unit tests in Node (`web-node`), in CI; also the manifest's chunk arithmetic and the
  block cache (no game data needed: a small cabinet made in the test).
* `tools/web_tests.sh`: the script batch with the WebAssembly null build in Node, compared with the
  native batch by `tests/compare_batches.py` (needs the game's data, so local only, like the
  native batch).
* The data loader against a local server that throttles and drops requests: the game must reach
  the same pictures, only later.
* A browser smoke test without the data: `--hello --smoke N` in headless Chrome in CI.
* By hand before a release: Chrome, Firefox and Safari on a desktop; Chrome on Android, Safari on
  an iPhone or iPad; a slow line (the browser's throttling); one game controller.

### The release

* A CI job with emsdk pinned to the version tested here (5.0.7) builds the page and the engine
  (versioned file names) as a release asset; it is copied to the domain by hand or by a deploy
  step with the domain's credentials. `data1.cab` and its manifest are uploaded once, by hand.
* On the project's web page: a "Play in the browser" link in the Download machine picker, and FAQ
  entries (what is downloaded and kept, how to forget it).

## 5. Phases

| Phase | Scope | Done when |
| --- | --- | --- |
| W0. Build | preset `web`, link options, one thread by default, the `#ifdef`s, the Node targets, the read log | the preset builds; unit tests and the script batch in Node match the PC (but the GPU line): **done 2026-11-07** |
| W1. Data from the server | `web_data.cpp`, the manifest tool, the loader with its queues and cache, a local range server | on a throttled line the game starts at once, plays the same, and a second visit fetches nothing |
| W2. Saves | IDBFS, writing back after saves, saving when the tab goes away, export/import, Exit | the saves survive a reload and a killed tab; an exported save loads in the PC build |
| W3. Browsers and devices | frame pacing, keys and full screen, touch, pads, sound, PWA, the cost of a frame | the game plays through with a mouse in Chrome, Firefox and Safari, with touch on Android and iOS |
| W4. Release | the domain and its host, CI, the deploy, the project page's link | a `v*` tag gives the browser version, deployed to the domain |
| W5. Later (optional) | a smaller binary (Asyncify lists or JSPI), threads with cross-origin isolation, a WebGL 2 GPU renderer | each when there is a reason |

## 6. To decide

* **The domain and the host** (Cloudflare R2 with the domain, a VPS with nginx, ...).
* **Saving when the tab goes away** (decision 8): it behaves like closing the window, which the
  original only does at the end; without it a phone loses the progress since the last job.

## 7. Risks

* **The game's copyright** (section 2, "The server"): a takedown would hit the data domain; the fallback
  keeps the page usable with the player's own file.
* **The first visit on mobile data**: 6.8 MB before the sign-in screen (5.8 MB with the
  directories in the manifest); the page says how much it will fetch, and "fetch only what is
  played" stops the background.
* **Safari** keeps script-written storage only 7 days without a visit unless the page is on the
  home screen or storage is persistent: the saves could vanish on an iPhone, and the downloaded
  data would be fetched again. Hence the export, the persistence request and the home-screen
  install; the page must say so.
* **Range requests and caches**: some proxies or CDNs answer a range with the whole file; the
  loader must notice a `200` and keep what it got rather than fetch 28 MB again per block.
* **Memory on phones**: up to 22 MB of unpacked data plus a 128 MB heap at the start; the initial
  heap can be smaller, and the unpacked chunks can be dropped and inflated again from the cache.
* **Asyncify and the audio callback**: the browser calls the mixer while the game sleeps in
  Asyncify; that is allowed (the callback never sleeps) but to keep in mind if the mixer changes.
* **The look in the browser**: the canvas must not be smoothed by the page (CSS `image-rendering`)
  unless the smooth setting asks for it.
