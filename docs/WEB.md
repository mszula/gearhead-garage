# The port in a web browser

How the browser build of the port works: the same engine compiled to WebAssembly with Emscripten,
reading the original's `data1.cab` from a web server in pieces: only what the game is about to read,
first in the order the game reads it, the rest in the background, and nothing twice. The game's code
runs unchanged, so most of the work was around the engine: the data, the saves, the browser's
habits, and the release.

**The game's data is not part of this project.** Neither the repository nor the packages contain it;
whoever sets up a copy of the page provides the files of their own game and needs the right to put
them where the page reads them. For playing on your own computer `tools/web_serve.py` is enough
([BUILDING.md](BUILDING.md#browser-webassembly)).

**In short**: Emscripten with SDL2 (its port), **Asyncify** for the game's loops, **one
thread**, the **software rasteriser**, and the **GPU renderer on WebGL 2** where the browser has a
real GPU; the original **`data1.cab` unchanged** on the server
with a small **manifest** next to it, read with HTTP range requests in 16 KB blocks, kept in the
browser's storage. The page and the engine are static files (`play/` of the project's web page, also
in its home page's Workshop view); the data may be on the same server or on another one (CORS). No
server code, no special HTTP headers.

## 1. What the prototype showed

Built on 2026-11-07, before any of the work below, with the Emscripten 5.0.7 of
Homebrew and its SDL 2.32.10 port.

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

  The game kept about 58 frames per second in Chrome. A frame there cost 5 to 7 ms even when no
  3D view was drawn (0.01 ms in the native null build): SDL's port sleeps after every frame it
  shows (W3 took that out: section 4, "The browser's habits").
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

Built in W1 (2026-11-07): `tools/web_manifest.py`, `src/platform/web_data.cpp` (with
`web_page.cpp`, its bridge to the page), `web/data.js`, `tools/web_serve.py`.

* **The server keeps `data1.cab` as it is** (byte for byte the CD's file, checked by its SHA-256)
  and `data1.manifest` next to it. Nothing else of the game is there, and nothing is repacked.
  Both should live under a path with the cabinet's hash in it, cached for good.
* **The manifest** is made by `tools/web_manifest.py` from the cabinet and the read logs of the
  campaign and the test scripts (`--read-log`); it lives next to the cabinet. It is binary, read
  by both the engine and the page, and holds no pictures or sounds: the cabinet's size and hash,
  the SHA-256 of every block, the file table of the 30 files the game reads (path, size, the
  cabinet offset and the size of each chunk), the cLib archives' banners and directory entries
  (so that opening an archive fetches nothing), and the **orders of first use**: the start's
  blocks in the order the campaign reads them up to the sign-in screen, then every other block of
  the needed files in the order the campaign and the scripts first read them. 130 KB (123 KB
  gzipped).
* **Blocks of 16 KB** of the cabinet are the unit of fetching, checking and caching (1362 of
  them for the 21.7 MB used). 64 KB blocks would make the start 7.1 MB instead of 6.0 (the
  members the start reads lie apart, and every one rounds up to whole blocks) for a 40 KB smaller
  manifest. Consecutive blocks go in one range request of up to 512 KB.
* **The engine sees an installed game**: `--web-data MANIFEST` mounts the files at `/data`
  (`Platform::mountVirtualFiles`, under the file layer's host functions), so the data detection,
  the archives and the listings run as on a PC. A read inflates only the chunks under it (the
  port's `inflateRawFlushed`) and keeps them; the engine itself is not changed for this. Outside
  the browser the same layer reads the cabinet next to the manifest, which lets every test script
  run through it, natively and in Node.
* **The queues** of the page's loader, at most 4 requests at a time:
  1. *A miss*: the game reads a block that is not there; the read waits for it (Asyncify), its
     request goes first and takes the needed blocks after it along; after 150 ms the page shows
     a "Loading" sign over the picture.
  2. *The start*: from the page's first moment, the start's blocks in the game's reading order.
     The player can press Play at once: the game waits only where it gets ahead of the stream.
  3. *The background*: everything else the game may read, in the order of first use. It waits
     while any start or miss block is wanted, so as not to share the line, and stays off when
     the browser asks to save data (`navigator.connection.saveData`).
* **Retries and checks**: a request that fails for want of a line or a server (no answer, nothing
  for 30 s, 5xx, 429) is made again until it works: after 0.5 s, then twice as long each time, at most
  10 s, and at once when the browser is online again or the game reads something new. Meanwhile the
  bar and the sign over the picture say so. What is wrong with the file itself (404, a block that
  does not match its SHA-256, which is then asked for past the browser's cache) is given up after 5
  tries, and the page shows why with Try Again; in the game only when the game reads that block.
* **A server that ignores ranges** sends the whole file for each request: the first such answer is
  read and all of it kept, and the other requests for that file are dropped and wait for it.
* **The browser keeps every block** (IndexedDB, keyed by the cabinet's hash and the block) and asks
  for persistent storage at Play. A later visit fetches nothing and reads the start's blocks in one
  transaction before the player presses Play; another cabinet (hash) gets a cache of its own, and
  once its start is all here the page deletes the blocks of the others (`GhgData.forgetOthers()`),
  unless an open tab still plays from them: each page holds a shared Web Lock named by its cabinet,
  and without Web Locks nothing is deleted. Without IndexedDB (a private window) the blocks come
  from the network every time.
* **Fallback** (not built yet): the same loader reading a `data1.cab` the player chooses
  (`File.slice` instead of `fetch`), so that the page needs no data on a server at all.

### Measured in the browser

Chrome, `tools/web_serve.py` on this machine, a fresh profile (nothing kept), Play pressed as soon
as it can be:

| Line | To the sign-in screen after Play | Everything the game reads |
| --- | --- | --- |
| local, unthrottled | under 2 s | a few seconds |
| 10 Mbit/s, 60 ms per request, 5 % of requests failing | 5.7 s (the game waited 4.0 s for data in 20 waits) | 18 s after Play |
| a later visit (all kept) | 1.8 s, nothing fetched | |

1.5 s of each of these is the Mekada logo, which the original shows that long. Straight into the
workshop (`-CarID 4`) on the slow line: 7.9 s, the workshop's pictures and the car fetched as
misses. The start's 382 blocks alone took 6.2 s on that line from the page's load.

### First visit (bandwidth only, the engine's ~0.6 MB included)

| To the sign-in screen | 10 Mbit/s | 50 Mbit/s | 200 Mbit/s |
| --- | --- | --- | --- |
| like the original: 15.4 MB | 13 s | 2.6 s | 0.6 s |
| with E1 and E2: 6.8 MB | 5.9 s | 1.2 s | 0.3 s |
| and the directories in the manifest (built): 6.0 MB in 16 KB blocks | 5.3 s | 1.1 s | 0.3 s |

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
the dialogs, the jobs and decals. The 1.0 MB of chunks read only to walk the archives'
directories is gone too: the manifest carries those directory entries (197 of 316 bytes).

### The newest version (done 2026-11-08)

The browser version plays the newest game with every official update, as an
installed game that took them all: Service Pack 1's data (its random jobs, `Data\Jobs\random.dat`
with 29 customer faces; the new job fees in the `.jpk` files; the reworked dune buggy and the
Indycar's sounds; "Impact Wrench" in the workshop's pictures), the Santa car, and the 2002
`ghg.exe`, from which "auto" takes the 2002 rules. They are not on the CD:

* `tools/latest_game.sh` applies the updates (`work/updates`) to the installed CD game
  (`work/game/Latest`); `tools/web_manifest.py --game` puts the needed files that differ from the
  CD's (16: three cars, `Gfx24.dat`, `Sound16.dat`, `Scenes.dat`, eight `.jpk`, `random.dat`,
  `santa.car`, `ghg.exe`) into `updates.cab`, 23.7 MB, in the cabinet's own form (10240-byte raw
  DEFLATE chunks), and describes both files in a manifest of format 2: the parts one after the
  other from a block, so the engine sees one cabinet (`src/platform/web_data.cpp`: the offsets are
  in the whole; the native reader opens a file per part), and the loader fetches each block from
  its part's file, a request never crossing two (`web/data.js`).
* SP1 rewrote whole archives (their bytes differ from byte 78 on, the same content scrambled
  anew), so the updates are whole files, not differences; the manifest's overlays could not carry
  them.
* The start stays 6.0 MB (385 blocks, from a campaign run on the updated game); the rest is
  18.7 MB instead of 15.3 MB, in the background.
* Checked: the 31 scripts on the updated game and from the format-2 manifest (`--web-data`) give
  the same pictures and logs (only the read lines differ); in Chrome the game reports "2002" and
  the Santa car, the GPU with every extra.

### Fan-made cars (optional, built 2026-12-31)

Players made cars for the game, `.car` files like its own. A collection of 166 (153 without the
game's) runs unchanged in the port, but does not belong in the game's data: it is 608 MB, 128 MB
packed, and with ten times the cars the game is another one. So it is a pack of its own, which the
player can turn off. It is on until then: hardly anybody would find a switch that is off.

* **The files**: `tools/web_manifest.py --cars` makes `cars.cab` and `cars.manifest` in the form of
  the updates' (blocks of 64 KB: a car is read whole). Its two lists are empty, nothing is fetched
  ahead. The game reads the header of every car at its start; the headers are overlays in the
  manifest, so that costs its 0.2 MB instead of a block of every car.
* **This port's own cars**: thirty made from scratch are in the same pack, five in the folder `classics`
  (2027-01-01), six in `classics2` (2027-01-02), nineteen in `classics3` (2027-01-02). The tool puts each
  folder into a cabinet of its own (`classics.cab`, 6 MB, `classics2.cab`, 8 MB, and `classics3.cab`,
  30 MB), so they came without the 128 MB again. A cabinet is served as never changing: new cars go into
  a new folder, not into one that is out already. The manifest's hash is the key of the browser's cache,
  so a changed pack fetches the players' cars again as they come up.
* **The page**: the meta tag `ghg-cars` says where the pack is; empty (the default), nothing of
  this shows. Else the start screen has a switch, on at first and remembered (`ghg-cars` in
  localStorage: `off`). On, the manifest is fetched with the start, and the game gets `--web-cars`
  beside `--web-data`. Embedded in the home page the game starts at once, so the switch is there, by
  the first Play; a change reaches the frame as a `storage` event while it loads, and a game that runs
  keeps its cars until its next start. The home page reads the meta tag of `play/` too: without a pack
  it takes out the switch and what it says about the cars (`data-cars`). Without the manifest the game
  starts with its own cars and says so.
* **The loader**: a second `GhgData`, `optional`. The first read of a car asks for all of it, in
  requests of up to 512 KB, and the background waits meanwhile; the memory keeps only the last car,
  IndexedDB all of them (keys of their own, so neither data forgets the other's). On 10 Mbit/s the
  game waited 0.3 to 1.4 s for a car. The game's own data is waited for as long as it takes, but a
  car is given up after 3 tries, at once without a connection, and for half a minute after that none
  is asked for. The game then takes one of its own cars.
* **The engine**: `/cars` is mounted beside `/data`. The extra models come after the game's
  (`CarList`), and a random car is drawn from one of the two groups, at most every second time from
  the extra ones: drawn from one list, the game's own would hardly come up. Of the extra ones each
  folder has a share by the number of its cars, a big one no more than the game's own would have: one of
  this port's own comes up about as often as a car of the game, not once in 300 times. Without a pack the
  draw takes the same random numbers as before. The original keeps every model it loaded, about 8 MB
  each; extra ones that no car uses are unloaded before the next is drawn (after 70 cars at the
  auction 0.2 GB natively instead of 0.6; the browser's heap stayed at 77 MB).
* **The saves**: the original drops cars it does not know from a mechanic without a word, and the
  next save loses them. With a switch that would happen soon, so the sign-in asks first ("Cars
  missing"); Cancel leaves the save as it is.
* **Whose they are**: players', and the files do not name them. The web page says so and asks them to
  get in touch, to be named or to have a car taken out.
* **The list on the web page** (2027-01-01): the home page shows this port's own cars turning, in three
  groups (classics, modern ones from 2000 on, and those after films and cartoons), and a few of the
  players', `site/cars.html` all of them, each under where it is from. Both read
  `site/assets/cars/cars.json`. `tools/site_cars.py` adds the cars of the pack's folder that it lacks and
  has the game take their pictures (the camera's ray-traced photo), so after a change of the pack:

  ```bash
  tools/site_cars.py work/cars-pack --game work/game/Latest   # needs Pillow; a turntable takes minutes
  ```

  Then give the new ones their `kind`, and our own their `text` and `colour`, by hand in the list. The
  game draws each car's state as at the auction; where a part is missing in the photo, another `seed`
  gives another state (`--again` with the car's number takes the pictures anew).
* Checked in Chrome (a slow line, no connection, the server gone in the middle of the game), Firefox
  151 and Safari 18.1.

### The server

* Any static host that answers range requests (`Accept-Ranges: bytes`, `206`), serves `data1.cab`
  without `Content-Encoding` (it is compressed already) and `Cache-Control: public,
  max-age=31536000, immutable`; the engine as `application/wasm`; the page best with `Cache-Control:
  no-cache` (revalidated, so a new version reaches the players at once). GitHub Pages sends
  `max-age=600` for everything and cannot be told otherwise, so a player may get the old page for
  ten minutes after a deploy, but always whole: the page names its files with their contents' hash
  ("Versions" below). And https (the service worker, IndexedDB and the hash checks need a secure
  context). `data1.cab` is 28 MB, more than some static hosts take in one file.
* Two layouts, both in the release package (`tools/package/web/`: README.txt, nginx.conf,
  r2-cors.json):
  1. *One server* (nginx): the page at the root, the data in `data/`; no CORS.
  2. *The page and the data on two origins* (a static host and an object store, say): the data's
     origin allows the page's with CORS (the `Range` header). The package takes the data's URL
     (`GHG_WEB_DATA_URL`, written into the page's `ghg-data` tag). Tried locally: the package's
     page on one origin and the data on another (`tools/web_serve.py --cors`) reach the sign-in
     screen.
* The extra cars (`cars.cab`, `classics.cab`, `classics2.cab`, `classics3.cab`, `cars.manifest`) are served
  like the data, from the address in `GHG_WEB_CARS_URL`; none, and the page does not offer them.

## 3. Decisions

1. **Emscripten + SDL2 port**, the same `sdl2_platform.cpp` with a few `#ifdef __EMSCRIPTEN__`
   (prefDir, the folder dialog, quitting). A preset `web` (`emcmake`), the link options in
   `CMakeLists.txt` under `if(EMSCRIPTEN)`. `GHG_GLES2` is on by its computed default in `web`
   (the GPU renderer on WebGL 2, decision 4) and off in `web-node` (the null platform: no WebGL).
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
4. **Both renderers**: the software rasteriser, as on the handhelds, and the GPU renderer on
   WebGL 2 (built after W4: "The GPU renderer" below). "auto" takes the GPU where the browser's
   WebGL runs on a real one, the rasteriser where it is a GL in software (SwiftShader) or missing.
   With the GPU "auto" takes every extra, the ray-traced photo too (2026-11-08: the browser
   version serves the newest with everything): 3.8 s on one thread (3.2 s natively on one)
   against a fraction of a second on a PC's cores, its passes shown as they come.
5. **The data from the server** as in section 2: the original `data1.cab` and `updates.cab` with
   the official updates' files (the newest version), a manifest, 16 KB blocks, the start first,
   the rest in the background, kept in the browser.
6. **The game on the project's web page**, https://gearhead.dx9.eu: the page and the engine under
   `play/` of GitHub Pages, built from main by its deploy, and started right in the home page's
   Workshop view; one origin, so the game embedded there and on its own page share the saves and the
   downloaded data. The game's files are never on GitHub: `GHG_WEB_DATA_URL` names where the page
   looks for them (section 2, "The server"), and without them `play/` says the data is not there.
7. **Saves and settings** in IndexedDB (the prefDir is a folder in memory that `web/saves.js` keeps in
   step with it, in the form of Emscripten's IDBFS), written back after every save and settings
   write. The page asks for persistent storage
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
  exported, so that the page starts it after the Play click. WebGL 2 for the GPU renderer
  (`-sMAX_WEBGL_VERSION=2 -sGL_ENABLE_GET_PROC_ADDRESS=1`). 2.25 MB of WebAssembly.
* One thread: `Core::kThreads` is false without pthreads, and the rasteriser and the ray tracer
  then draw on one, whatever `render_threads` says (so the unit tests pass on one thread too).
* `data_search.cpp`: no folder dialog and no disc search there (already so, without the warning).
* `--read-log`: every read of a data file with its offset and length, among the debug lines.
* `web/index.html`, a development page: a canvas filling the window at 4:3, Play, `?args=` (on
  localhost; what a published page takes of it: "The page" below); `GHG_WEB_DATA` packs an installed
  game next to it, for local tests only.
* `tools/web_tests.sh <native batch>`: the unit tests (45 of 45) and the scripts in Node, compared
  with a native batch: 30 of 31 the same, the campaign included; `graphics_menu` only in the GPU
  renderer's line. In Chrome the game starts, the workshop and the auction (loaded when first
  shown) play with the mouse.

The data (W1) is in section 2; the saves (W2) in "The saves" below. Left: `showError` through the
page instead of `SDL_ShowSimpleMessageBox` (W3).

### The saves

Done (W2, 2026-11-07):

* `prefDir()` is `/persist/` in the browser, which the page fills from IndexedDB (`web/saves.js`)
  before the game starts: `gearhead.cfg` and `saves/` as on a PC. Every finished write and removed
  save tells the page (`fs.cpp`), which writes the changes back 300 ms later, one write at a time.
* **Merged, not copied** (2026-12-24). Before that the page used Emscripten's IDBFS, whose
  `syncfs()` makes the store equal to the page's folder: a second tab, even one where nobody had
  pressed Play, deleted or rolled back on its next hiding what another had saved, and a page that
  had failed to read the store emptied it. Now `GhgSaves.merge()` compares three things for each
  file in one transaction: the folder, the store, and what both had in common the last time.
  * Changed or deleted here only: written to the store. Changed or deleted there only: taken into the
    folder, but not while the game runs (it would save over it unseen).
  * Changed in both: the store's stays, and this page's goes beside it as the first free
    `mechanicN.mek` with that number inside (`MECH_ID`, which the game goes by), where the page then
    keeps saving it; the page tells the player. From the eleventh mechanic on the sign-in sheet has no
    row for it, and it is only in the export. Of the settings the last change stays.
  * The store is still IDBFS's to the letter (database `/persist`, version 21, `FILE_DATA`), so older
    saves load, and `-lidbfs.js` stays linked for a page from a browser's cache that still wants it.
* **One tab plays at a time**: Play takes a Web Lock (`gearhead-garage-game`); where another tab has
  it, the page says so and offers Try Again or to play all the same. A browser without Web Locks
  goes without the question; the merge keeps both games' saves there too.
* **When the storage fails.** Read at start: tried 4 times in 4 s, then the page says that the saves
  could not be read and offers Try Again or to play without them; nothing is ever written without
  having read the store in the same transaction, so what is there stays, and a mechanic made
  meanwhile goes beside it. Written later (a full disk): a note over the page or the game with an
  export button, and a new try every 10 s; import says it too.
* When the page is hidden or left (`visibilitychange`, `beforeunload`, `pagehide`) it calls
  `ghg_page_hidden()`: between two frames the game saves at once what closing the window saves
  (`saveAsOnClose()`: the mechanic, unless a job is under way or he has signed out, and the
  settings); in the middle of a frame (waiting for data) at its next `delay()`. The page writes the
  folder back at once.
* **Safari's back-forward cache**: a page left for another one is kept frozen in it, and frozen
  only when the next page comes, a moment after `pagehide`; Safari also sends the
  `visibilitychange` after `pagehide`, the other way round from Chrome. The page then started its
  write-back in that moment, the write froze half done, and IndexedDB stayed held: the game's next
  page in that tab never mounted its saves (Play stayed disabled), whether the game had been
  started or not, until the frozen page came back. A page going into that cache
  (`pagehide` with `persisted`) now aborts its open transactions and starts none (`GhgSaves.hold()`,
  `GhgData.held`); coming back (`pageshow`) it writes the saves (`release()`). A write frozen there
  would never have ended anyway, so nothing is lost that was kept before. Checked in Safari: three
  rounds of leaving the game for another page in the same tab, each next page ready at once, and a
  mechanic made just before leaving, written when the page came back and read by the next one.
  A page that comes back while another plays, or after one has saved, starts over (a reload) with
  the saves of both.
  Chrome keeps the game's page out of its cache (`persisted` false) and goes the old way.
* The sign-in screen's Exit ends `main()`; `Platform::shutdown()` hands over to the page, which
  writes the saves back and shows "Play again" (a reload).
* The start screen exports the saves as a zip (stored, the PC's file names) and imports one, or
  `.mek` files; the original's `N.mek` becomes `mechanicN.mek`, and replacing a save asks first.
* **Continue on the home page** (2026-11-08): after the folder is read and after every write-back
  the page notes the newest `mechanicN.mek` the store has (by its time) in `localStorage` as
  `ghg-mechanic` (`{slot, name, cash}`, read from its `MECH_NAME` and `MECH_CASH`), or removes the
  note when there is none. The home page (the same origin) then offers "Continue: name" and starts
  the game with `--load slot`, which signs that mechanic in, or shows the sign-in sheet when the
  slot is empty. Checked in Chrome: a mechanic written into the folder gives the note, removing it
  takes it away, and Continue starts the frame with `--load`.
* Checked in Chrome: a save made by the hidden-page path and the settings survive a reload; a new
  mechanic, Exit, "Play again"; an exported zip passes `zipfile`'s test and its mechanic signs in
  in the PC build (`--load 0`); the import of the zip and of `3.mek`. The engine's test batch is
  unchanged (31 of 31).
* A page that goes away does not wait for a write it starts then. Until 2026-12-24 what the game
  saved at that moment was mostly lost (Chrome, 2 saves: kept 1 time of 15 when the tab was closed,
  never when it went to another address). Now the merge is one short transaction, committed at once
  (`commit()`), and `beforeunload` starts it while the page still lives: 15 of 15 and 10 of 10. A
  phone may send no `beforeunload` and relies on being hidden first.
* Not checked: a phone browser really killing a hidden tab, and Safari keeping the storage for
  more than 7 days without a visit (section 7).

### The page (`web/` in the repository)

* Its own HTML in the look of `site/` (the game's screens: the logo, the ochre plates, the
  Workshop's grey): `play/` of the project's web page. A **loading bar** (a segmented ochre gauge
  in a sunken slot) counts every byte of the start as it arrives, in MB: the data's manifest, the
  engine and the data the game reads first, with three steps (Engine, Game data, Saves); on later
  visits it is full at once. The engine is fetched by the page itself and handed to Emscripten
  (`Module.wasmBinary`), which would fetch it without telling how far it got; a server that
  compresses it gives no usable length, so the package writes the engine's size into the page
  (`ghg-engine`). "Play" works before it is all there and starts the game when it is.
* The bar on a slow line (fixed 2026-11-08, after "on 3G it did not load, then jumped to 80%"):
  it waited for the manifest, which shared the line with the engine, before it showed anything,
  and the data only counted when a whole range (up to 512 KB, four at a time) had arrived. Now a
  script in the page's head asks for the manifest (with priority) and the engine before anything
  else, the page's own script comes before `data.js` and `saves.js` (it waits for them where it
  needs them), the loader counts the bytes of start blocks still arriving (`GhgData.streaming`,
  read from the answer's stream), and sizes not known yet are guessed for a moment (the start's,
  6.0 MB, until the manifest tells it); the bar never goes back. Measured in Chrome with its
  network emulation: on Fast 3G (1.6 Mbit/s, 560 ms) the bar moves from 1.4 s, by at most 0.6%
  a sample, to 100% at 46 s; on Slow 3G (400 kbit/s, 2 s) from 4.4 s, one round trip after the
  page shows, by at most 0.2%, to 100% at 182 s; the same embedded on the home page, and full at
  once on a second visit.
  A missing manifest is an error unless the build packs the game (`GHG_WEB_DATA`), as is an error
  of the game: a line and "Try Again".
* **What a link may set.** On localhost `?args=` takes the whole command line and `?data=` any URL.
  A published page ignores `?data=` and takes from `?args=` only `--load N` (the home page's
  Continue) and the log's `-d`, `--debuglevel` and `--debugflags`: a script (`--script`) writes files,
  so a link could otherwise replace the saves of whoever follows it and presses Play.
* **Versions.** `tools/package.sh web` writes the SHA-256 of the engine's two files, `data.js` and
  `saves.js` into the page (`ghg-files`: `gearhead-garage.wasm?v=...`), and a version made from the
  page itself (`ghg-version`). The page fetches them by those addresses and checks each before it
  runs; one that is not the file it names comes from a cache or a half finished deploy, so the page
  asks whether there is a newer page (and loads it, once), else asks for the file again past the
  caches, five times, then says that a new version is being published. So the two halves of the
  engine are always of one build. A page of the build folder has no hashes and checks nothing.
* **Embedded** (`play/?embed=1`, done 2026-11-07): the home page's Play opens `play/` in a frame
  in its Workshop view, 4:3 and as large as the window allows; the page there shows only the bar
  and starts the game as soon as it is loaded (the click was on the home page; the browser allows
  sound after the first click in the game). Under the frame: Full Screen (the frame's: the game
  counts it as its own, and leaving it opens the pause menu, as in `play/`) and "Play In A Tab Of
  Its Own" (the game writes its saves first, then the tab goes to `play/`). The page tells the
  home page where the game is (`postMessage`: loading, playing, ended, error). On a phone (narrow
  or low) Play goes to `play/` on the whole screen instead. Checked in headless Chrome and
  Firefox, with the data on a throttled line and from another origin, and the site assembled the
  way the deploy does it.
* The data loader of section 2 is there (`web/data.js`); left: a setting to fetch only what is
  played (now only the browser's save-data hint), "forget the downloaded game" (`clear()` exists),
  and the fallback "use my own data1.cab".
* The canvas fills the window at 4:3 with black bars; device pixel ratio for sharp pixels; the
  scaling setting (sharp, integer, smooth) as before. Done (W3).
* A small bar outside the picture: full screen, pause (the pause menu), sound, saves (export,
  import; now only on the start screen), "forget the downloaded game".
* The sign-in screen's Exit cannot close a tab: the page shows its start screen again ("Play
  again"), with the saves written back (done, W2).
* A web manifest and a service worker that caches the page, the engine and the data's manifest (the
  data is in IndexedDB already): after one visit the game starts offline (the manifest from the
  data's own host too: "The browser's habits" below), and it can be put on a phone's home screen,
  which on an iPhone is also the only way to get the whole screen (Safari has no full-screen API
  there except for video). Done (W3); the home screen not tried on a phone.

### The browser's habits

Done in W3 (2026-11-07), checked in Chrome (the app's browser pane and a headless Chrome driven
through its DevTools protocol):

* **The cost of a frame**: the 5 to 7 ms was a wait, not work. SDL's port sleeps
  (`emscripten_sleep(0)`, ~5 ms) after every frame it shows when Asyncify is there, and the main
  loop slept again in `delay()`. `SDL_HINT_EMSCRIPTEN_ASYNCIFY` is off now, and `present()` costs
  0.6 ms (a new `perf` counter, on every platform).
* **Frame pacing**: `delay()` waits for the browser's next display frame (`requestAnimationFrame`),
  so the frames follow the display: 61 a second on a 60 Hz one, 0.7 to 2.8 ms of work each. A
  page without display frames (hidden, or in a view that is not shown) gets 25 a second from a
  timer, or as few as the browser allows; a longer wait (`pausetest`) takes as many frames as it
  needs.
* **The canvas fills the window**: SDL sizes its drawing buffer to the window in device pixels and
  puts the 4:3 picture in it with black bars, scaled as on a PC (sharp, integer, smooth), so the
  touch profile's pause sign and the bars work too. The mouse lands right with bars and a device
  pixel ratio of 2.
* **Full screen** is the whole page's: SDL's own request would wait for the next click, so the
  platform asks the page, which the browser allows for a moment after a click or a key. Alt+Enter
  and the pause menu's item work; `isFullscreen()` reads the page.
* **Esc in full screen** leaves it (the browser's), and leaving it opens the pause menu: the page
  sends `kPauseMenu`, which the controls turn into F10 unless the menu is open already (an Esc that
  also reached the game would close it again).
* **Errors** of the game (`Platform::showError`) are shown on the page, not in an alert box.
* **Offline and the home screen**: a web manifest (the project page's icons) and a service worker
  (`web/sw.js`) that takes the page and the data's manifest from the network, and from a cache
  without one; the engine and the scripts, whose addresses name their contents, from the cache
  first; the cabinet's ranges it leaves to the loader. With the server stopped, a reload played from
  the cache and IndexedDB.
  The worker only reads the caches. The page fills one per version (`gearhead-garage-<version>`)
  once the start is all here (`keepForOffline()`): the four files from the bytes it checked, the
  manifest, and the page itself last; then it deletes the earlier ones, the first worker's
  `gearhead-garage` too. So a cache that has a page has all of its version, a full storage costs
  only playing offline, and a version that did not fit leaves the one before to play.
  **On the data's own host** (fixed 2026-11-08): the worker took only requests of its own origin,
  so with the data on another host, as published, the manifest was never kept and a start without
  a network failed. It now also takes a `.manifest` of any origin. And on the first visit the page,
  the engine and the manifest come before the worker is there, so it kept them only from the
  second visit on; hence `keepForOffline()`. Checked in Chrome on a fresh origin with the
  data on another one (`?data=` the CORS server): one visit, both servers stopped, a reload, and
  Play starts the game. What the background had not fetched yet still needs the network.
* **Phone sizes**: in landscape the picture fills the height with bars at the sides; the start
  screen fits.

**Firefox** (151, headless, driven through WebDriver BiDi, 2026-11-07): the game starts and
fetches its data, the mouse and the keys work (the arrows, typing a name, F10 and Esc for the
pause menu), a new mechanic is still there after a reload (IndexedDB), the service worker takes
the page over, the sound's AudioContext runs (48 kHz), and the page logs no warnings. Alt+Enter
asks the page for full screen; a headless Firefox refuses every full screen, so that is to see in
a window. Its display gave 117 frames a second, and the game drew as many: a 120 Hz screen in any
browser does the same, which changes nothing of the game's pace (the car turns and the walks move
by the time a frame took, as natively, where the loop runs at about 100 frames a second).

**Safari** (18.1, through `safaridriver`, a window of its own, 2026-11-07): the game starts on the
GPU ("Apple GPU"), the canvas takes the screen's pixels (2560x1536 for a 1280x768 window), the
keys work (the arrows, F10 and Esc), Alt+Enter goes to full screen, and Esc leaves it and opens the
pause menu; the sound's AudioContext runs, a new mechanic is still there after a reload, the
service worker takes the page over, and the page logs no warnings. `navigator.storage.persisted()`
is false (Safari grants it only to a page on the home screen). Its WebDriver gives the mouse only
while Safari is the active app, so the clicks of the test were sent by the page's script (SDL
takes them alike). It found the back-forward cache's hold on the saves ("The saves" above).

Not checked here (no such browser or device in this environment), to do by hand before a release:

* **Full screen in Firefox** in a window (a headless one refuses it).
* **Touch** on Android and iOS: SDL gives finger events, so the touch profile, the pause sign in
  the bars and the on-screen keyboard should work as on Android; the browser pane's phone mode
  sends clicks, not touches.
* **Game controllers** (the Gamepad API through SDL: the standard mapping as a game controller).
* **Sound** (SDL's Web Audio output, resumed by the first click; the console warns that it uses
  the old ScriptProcessorNode).
* Text typed by a tool that inserts text without key events (the browser pane's `type`) does not
  reach the game; real keys do. A phone's own keyboard is not used (the game's on-screen one is).

### The GPU renderer

Done after W4 (2026-11-07; W5's "WebGL 2 GPU renderer"), checked in headless Chrome on an M1 Pro
(ANGLE on Metal) and with `--disable-gpu` (WebGL on SwiftShader):

* **A context of its own**: `src/platform/gl_context_web.cpp` makes a WebGL 2 context (else 1) on a
  hidden 1×1 canvas; the device draws into a framebuffer object and reads it back, as on the PC
  (docs/GLES2.md). SDL's renderer keeps its WebGL 1 context on the page's canvas. The renderer's
  context is current from a frame's first GL call to its readback, then SDL's again: `makeCurrent()`
  is called many times a frame and only the first may remember SDL's (else the page's canvas
  stops at the picture it had when the GPU renderer started).
* **A new canvas for each context**: a change of the graphics options makes the device again, and a
  canvas gives its old context back, with the state it was left in and without the answer about
  software below. The old context is given up at once (`WEBGL_lose_context`): browsers keep about 16
  and drop the oldest for one more, which is SDL's.
* **Emscripten's string cache**: `glGetString` answers come from one cache for every context, so
  the device read SDL's WebGL 1 version and extensions as its own; the cache is forgotten at each
  switch.
* **WebGL 2 is OpenGL ES 3.0**: 24-bit depth and RGBA8 renderbuffers without the extensions of
  ES 2.0, which the device asked for.
* **An RGBA8 frame**: Chrome on ANGLE reads an RGB565 frame slowly (converted pixel by pixel):
  3.5 to 6.3 ms a view, against 1.0 to 1.7 ms for RGBA8 read as RGBA8 (one row reads in ~1 ms
  either way: the wait for the GPU). The device takes RGBA8 when its GL is WebGL; the picture
  stays the same (truncated to RGB565 when read).
* **"auto"** has two signs of a GL in software. The context is asked first with
  `failIfMajorPerformanceCaveat`, which the browser refuses where it would draw in software
  (Chrome on SwiftShader); a context made only without it says "in software". And the name from
  `WEBGL_debug_renderer_info` (`GL_RENDERER` is just "WebKit WebGL"): "ANGLE (Apple, ANGLE Metal
  Renderer: Apple M1 Pro...)" takes the GPU, "...SwiftShader..." the rasteriser. Firefox masks the
  name ("Apple M1, or similar") and Safari gives "Apple GPU", hence the first sign.
  `--debugflags graphics` says which and why.
* **The ray-traced photo** (part of "auto" with the GPU) gives the browser its turn after each
  pass (`Platform::delay(0)`), so the passes show and the page does not hang.
* **Speed** (headless Chrome on the M1 Pro, the bench's `perf` lines, ms a 3D view):

  | Scene | software rasteriser | GPU: 4x MSAA, anisotropic, enhanced lighting | GPU with an RGB565 frame |
  | --- | --- | --- | --- |
  | Car Lot walk | 1.94 | 1.68 | 7.79 |
  | JunkYard walk (2 views a frame) | 0.92 | 1.19 | 3.69 |
  | workshop, turning car | 1.10 | 2.15 | 3.71 |

  In a browser the GPU buys the look, not speed: a view costs about what the rasteriser's does,
  most of it the readback. Firefox (headless, the same bench; its clock counts whole ms): the
  rasteriser 2.26, 1.02 and 1.35 ms, the GPU 3.31, 1.84 and 3.28 ms (its readback is slower).
* **The pictures**: with the original's settings the GPU draws `render_views` like the
  rasteriser, edges apart (0.1 to 0.3% of a car view's pixels off by more than one RGB565 step,
  0.7% of the Car Lot on SwiftShader), and like the native macOS GPU (the Car Lot identical).

Firefox takes the GPU too (WebGL 2, its GPU named "Apple M1, or similar"); with WebGL turned off
(`webgl.forbid-hardware`) the rasteriser draws. Safari takes it (WebGL 2, "Apple GPU"; a view
costs 3.14, 2.36 and 2.22 ms there, at 59 frames a second). Not checked: a real GL in software
in Firefox or Safari (on macOS Firefox's "software" WebGL is the GPU still), and phones (a weak
GPU, where the rasteriser might be the better "auto").

### Tests

* The unit tests in Node (`web-node`), in CI, among them those of `WebData` (a small cabinet made
  in the test, overlays, reads across chunks, the mount); `tests/web/data_test.js`, the page's
  loader in Node with a made-up cabinet and a fetch that answers ranges, the whole file, fails now
  and then or for long or sends a wrong block, the start before the background, and the optional
  pack (a car whole at once, given up in time, its blocks apart from the game's); and
  `tests/web/saves_test.js`, the saves of several tabs over one IndexedDB (`fake_browser.js`, in
  memory) that fails when told to. None needs the game's data.
* `tools/web_tests.sh`: the script batch with the WebAssembly null build in Node, compared with the
  native batch by `tests/compare_batches.py` (needs the game's data, so local only, like the
  native batch); with `GHG_WEB_DATA=<manifest>` it reads the data from the cabinet as the browser
  does. Both (and `--web-data` with the native build) give the native batch's pictures, the
  campaign included (W1: 31 of 31 natively, 30 of 31 in Node, the GPU renderer's menu line).
* The page against `tools/web_serve.py --rate 1250 --latency 60 --fail 0.05` (10 Mbit/s, a lost
  request in 20): the game reaches the same screens, only later (section 2, "Measured").
* `tests/web/gpu_test.js`: the GPU renderer in headless Chrome against `tools/web_serve.py` (needs
  the data, so local only): "auto" takes the GPU on the machine's and the page keeps showing
  frames, "auto" on SwiftShader takes the rasteriser, and `renderer=gles2` forced on SwiftShader
  draws `render_views` (with `--virtual-time`) like the rasteriser; SwiftShader lets a machine
  without a GPU test it. The rasteriser's shots there equal the native batch's to the pixel. Also
  there: the car is still drawn after Lighting is changed in the pause menu, and the rasteriser takes
  over when the context is lost.
* A browser smoke test without the data: `--hello --smoke N` in headless Chrome in CI.
* By hand before a release: Chrome, Firefox and Safari on a desktop; Chrome on Android, Safari on
  an iPhone or iPad; a slow line (the browser's throttling); one game controller.

### The release

Done (W4, 2026-11-07):

* `tools/package.sh web` makes `gearhead-garage-web.zip` (768 KB): the page, the engine, the data
  loader, the saves, the service worker, the web manifest with the project page's icons, the hashes
  in the page ("Versions" above), and the server's set-up (README.txt with `@DATAURL@` filled in,
  nginx.conf, r2-cors.json). It refuses a build that packs a game (`GHG_WEB_DATA`).
* The CI job `web` (`.github/workflows/build.yml`) builds it in `emscripten/emsdk:5.0.7`, runs the
  unit tests, the loader's and the saves' in Node, and the release job attaches the zip to a `v*` tag's
  release with the other packages; the repository variables `GHG_WEB_DATA_URL` and
  `GHG_WEB_CARS_URL` set the URLs of the data and of the optional cars.

* The project's web page (2026-11-07, browser first): its deploy (`.github/workflows/pages.yml`)
  builds the browser version from main and puts the package's page and engine under `play/`; the
  home page leads with Play (the hero, its Workshop view, the first plate of the rack) and has a
  Help entry on what the browser keeps. `tools/web_serve.py --site site` serves the same layout
  locally (the page at `/`, the game at `play/`, the data at `play/data/`).
  The pages count their visits with Umami, without cookies and only at the real address; the deploy
  copies that script tag into `play/`, so the package for other servers has none.

## 5. Phases

| Phase | Scope | Done when |
| --- | --- | --- |
| W0. Build | preset `web`, link options, one thread by default, the `#ifdef`s, the Node targets, the read log | the preset builds; unit tests and the script batch in Node match the PC (but the GPU line): **done 2026-11-07** |
| W1. Data from the server | `web_data.cpp`, the manifest tool, the loader with its queues and cache, a local range server | on a throttled line the game starts at once, plays the same, and a second visit fetches nothing: **done 2026-11-07** |
| W2. Saves | IDBFS, writing back after saves, saving when the tab goes away, export/import, Exit | the saves survive a reload and a killed tab; an exported save loads in the PC build: **done 2026-11-07** (a real killed tab on a phone not tried) |
| W3. Browsers and devices | frame pacing, keys and full screen, touch, pads, sound, PWA, the cost of a frame | the game plays through with a mouse in Chrome, Firefox and Safari, with touch on Android and iOS: **Chrome, Firefox and Safari done 2026-11-07** (Firefox's full screen in a window left); phones, pads and hearing the sound left to try by hand |
| W4. Release | the package, CI, the deploy, the project page's link | a `v*` tag gives the browser version, and the project's web page plays it: **package, CI, and the game on the project's web page done 2026-11-07** |
| W5. Later (optional) | a smaller binary (Asyncify lists or JSPI), threads with cross-origin isolation, a WebGL 2 GPU renderer | each when there is a reason; **the GPU renderer done 2026-11-07** |

## 6. To decide

* **Saving when the tab goes away** (decision 8): built (W2) as recommended. It behaves like
  closing the window, which the original only does at the end; without it a phone loses the
  progress since the last job. Taking it out is one line of the page (`ghg_page_hidden()`).

## 7. Risks

* **The first visit on mobile data**: 6.8 MB before the sign-in screen (5.8 MB with the
  directories in the manifest); the page says how much it will fetch, and "fetch only what is
  played" stops the background.
* **Safari** clears what a page stored after 7 days of use without a click or a key in it, on a Mac
  as on an iPhone (https://webkit.org/tracking-prevention/), unless the page is on the home screen,
  whose storage is its own: the saves could vanish, and the downloaded data would be fetched again.
  Hence the export, the persistence request and the home-screen install; the home page's Help says
  so.
* **Range requests and caches**: some proxies or CDNs answer a range with the whole file; the
  loader keeps it all (section 2).
* **Memory on phones**: up to 22 MB of unpacked data plus a 128 MB heap at the start; the initial
  heap can be smaller, and the unpacked chunks can be dropped and inflated again from the cache.
* **Asyncify and the audio callback**: the browser calls the mixer while the game sleeps in
  Asyncify; that is allowed (the callback never sleeps) but to keep in mind if the mixer changes.
* **The look in the browser**: the canvas must not be smoothed by the page (CSS `image-rendering`)
  unless the smooth setting asks for it.
