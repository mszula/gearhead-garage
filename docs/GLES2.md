# The 3D views on the GPU (OpenGL ES 2.0)

The game builds a frame in two 640×480 RGB565 pages, and the CPU draws the 2D into them. The 3D
views come from the software rasteriser or, in the desktop and browser builds on a machine with a
GPU worth it, from the GPU renderer. SDL's renderer scales the finished frame to the window. This
document compares three ways to draw the 3D views on the GPU at the OpenGL ES 2.0 level (also with
the Mali-G31/G52 handhelds, Android, the Vita through vitaGL and the Switch in mind). It recommends
one of them and describes what was built of it, with measurements. The software rasteriser stays the
reference, and the only renderer of the other builds: the Miyoo Mini has no 3D GPU, and the test
scripts compare pictures pixel by pixel.

**Recommendation**: (a). Draw each view on the GPU and read it back into the page. The game stays
as it is. The desktop builds have it (`GHG_GLES2`); `renderer=auto`, the default, uses it where the
GPU is worth it (with the graphics options of docs/GRAPHICS.md on), and the software rasteriser
stays the reference and the renderer everywhere else. The cost is one synchronous readback per view. Go further, to (b) for
the workshop car view, only if a real device shows that this readback costs more than the
rasteriser it replaces.

## 1. How a frame is built (what the choice rests on)

* `Gfx` (src/game/gfx.*) has two RGB565 pages. The game blits its 2D into the front page (and into
  the back page, a clean copy of the static UI used for restores).
* A 3D view runs `Renderer3D::beginFrame(viewport)` → `setCamera` / `drawMesh` / `drawBillboard` /
  `drawScreenQuad` → `endFrame(gfx)`. The renderer transforms and lights on the CPU, culls with the
  stored face normals, and defers the translucent polygons, sorted back to front.
  `Render::Rasterizer` fills a private 640×480 RGB565 buffer and a float Z buffer. `endFrame()` copies
  the viewport into the front page. A view is drawn again only when it changes.
* After `endFrame()` the game **draws over the view and reads the page**:

| Where | What it does with the pixels of a view |
| --- | --- |
| `CarView::drawOverlays` (workshop, every redraw) | `blitAdditive` of "Use arrow keys" and the ASSEMBLED light over the car: reads the 3D pixels |
| `LotPane::render` (Car Lot) | `blitAdditive` of the hover arrow over the bottom of the view |
| `PartList::draw` (parts bin, catalog) | several views in one page (one per cell), then the names (keyed text) and the condition frames over them |
| `Dialog::open` / close (ui.cpp) | saves the front page under the dialog (often over the car) and puts it back later |
| `PauseMenu::run` / `draw` | copies the whole front page and darkens it |
| `CameraTool::takePicture` | draws the car over the whole screen, then grabs the front page: that is the photo |
| `PartsBin::dragImage` | grabs a cell (a 3D thumbnail) from the front page and drags it around |
| `Gfx::saveScreenshot` | the test scripts' screenshots |

* `Platform::present()` copies the front page and the cursor into a streaming SDL texture and
  draws it scaled. This uploads 600 KB to the GPU every frame, on every target already.
* The original worked the same way. Its `d3d.vd` drew into the DirectDraw back buffer. The game then
  locked the surfaces (`Lock(3)` front, `Lock(2)` back) and copied raw rows for the UI, the fonts and
  the screenshots. On 1999 hardware that lock was a readback from video memory.

## 2. Three approaches

### (a) Each view on the GPU, read back into the page

`Renderer3D` sends its triangles to a GL device instead of the rasteriser. The device has the same
interface: view-space triangles, the original's projection, colour × texel, the blend factors,
LEQUAL depth, and the viewport as scissor. `endFrame()` reads the viewport back into the front
page. Everything after that (overlays, dialogs, pause menu, camera, drag, screenshots, tests) works
unchanged, because the page holds the same kind of pixels as before.

* **Changes**: renderer3d.cpp (a branch in six functions), a new device (render/gles2), a GL context
  from the platform, and a texture identity (`Texture3D::id`). The game modules stay as they are, but
  for one line in each view: it draws itself again when `endFrame()` says that the GPU was lost.
* **Cost**: `glReadPixels` in ES 2.0 is synchronous (there are no pixel buffer objects or fences
  before ES 3.0). The driver flushes the queued commands. On a tile-based GPU (Mali, PowerVR,
  Adreno) it then runs the whole render pass of the framebuffer object. The CPU waits, then copies
  the pixels out of GPU memory. CPU and GPU work one after the other, never in parallel. Per view
  that is the GPU's own draw time, the submit-and-wait latency of the driver, and the copy of
  200–270 KB (a 380×257 to 465×288 view in RGB565, 600 KB for the camera's full screen). The page
  upload at present time stays as it is today.
* **Effort**: small. The device side is this prototype. What is left is integration (§5).
* **Risks**: the readback stall on slow drivers. A second GL context next to SDL's renderer is not
  possible everywhere (KMSDRM/fbdev devices have one EGL window surface), so production code has to
  share one context with the presentation. Driver differences in the RGB565 read formats. Small
  picture differences (§4).

### (b) The views composited on the GPU at present time

The views stay in GPU textures. At present time the platform draws the page, the view textures in
their rectangles, and then whatever 2D the game drew over them.

* **The 2D over the views**: the page holds no 3D pixels any more, so every 2D operation inside a
  view rectangle must also say which pixels it covers. That needs a coverage mask or a second
  RGBA overlay page written by `Gfx`. The additive overlays read the 3D pixels, so they have to be
  replayed on the GPU as additive sprites. `restoreFromBack` inside a view must mean "show the 3D
  again". The parts bin's cells, names and frames make one view rectangle with many small 2D
  pieces.
* **The pixel reads**: `Dialog::open`, the pause menu, the camera, the drag image and the
  screenshots read `gfx.front()` directly (a `Surface &`). Each of them needs a resolve first:
  composite on the GPU and read back. That is approach (a) again, done lazily. Every direct
  `front()` user (about ten places) must go through it. One missed place shows stale pixels, and
  the tests would not see it unless they resolve too.
* **Cost**: no readback in the common frames (the turning car with its two additive overlays). The
  page upload stays. Add one mask or overlay upload per frame and one composite pass. CPU and GPU
  can overlap.
* **Effort**: medium to large. It touches Gfx, the platform's present (sdl2_platform.cpp), Renderer3D,
  the overlay code of three screens and every reader of the front page.
* **Risks**: correctness (missed read sites, ordering of 2D and 3D), and the tests must compare the
  composited frame. **Gain**: besides the stall, the views could be drawn at the display's
  resolution (sharper 3D on 720p/1080p screens), which (a) cannot do because the page is 640×480.

### (c) The whole frame on the GPU

`Gfx` becomes a GPU 2D renderer: images and fonts become textures, the two pages become render
targets, and blits become quads (nearest, colour key, additive).

* All direct pixel work must be redone with render targets and readbacks: the pause menu's
  darkening, the dialogs' save/restore, the paint tool, the snapshots, the camera, the drag image,
  `Surface` copies in the screens, and the tests' screenshots.
* **Cost**: the lowest CPU load, no page upload, everything at native resolution.
* **Effort**: large. Most of src/game changes, and the 2D must stay pixel-exact with the original's
  640×480 UI.
* **Risks**: high. This rewrites the memory-page model that the reverse-engineered code follows
  line by line, for a 2D UI that costs the CPU little today.

### Comparison

|   | (a) readback | (b) composite at present | (c) whole frame |
| --- | --- | --- | --- |
| Game code touched | Renderer3D only | Gfx, present, overlays, every `front()` reader | most of src/game |
| Per view on the GPU | draw + **synchronous readback** | draw, no readback (until something reads) | draw |
| Per frame | page upload (as today) | page + mask upload, composite pass | none |
| CPU/GPU overlap | no | yes | yes |
| 3D above 640×480 | no | possible | yes |
| Same picture rules as the software path | yes (§4) | yes | 2D must be re-verified |
| Effort / risk | small / low | medium–large / medium | large / high |

### On the target devices

* **Miyoo Mini**: no 3D GPU. Software only.
* **Mali-G31/G52 handhelds** (RK3326, RK3566, H700: Cortex-A35/A53/A55): the rasteriser on 4 cores
  already fits the frame. On the M1 it takes 0.4–0.5 ms per view; an A53/A55 core is several times
  slower. The readback round trip on these drivers is typically about a millisecond plus the copy
  (an estimate, not measured here). The GPU path frees the CPU (less heat and battery use) rather
  than making views faster. Measure on the device before turning it on there.
* **PS Vita** (4 × Cortex-A9 at 333–444 MHz, SGX543MP4+): this is where the CPU is weakest and the
  GPU path is likely to win clearly, readback included. vitaGL has FBOs and `glReadPixels`, and it
  translates GLSL at run time. RGB565 render targets and the read path need checking there.
* **Switch** (4 × A57): software is fast enough. The GPU path works through Mesa's desktop GL or ES
  (the kApiGLCore / kApiES2 shaders).
* **Android**: the speed depends on the device. The GL context is lost on pause, so the device must
  be rebuilt and the textures uploaded again (the texture cache makes the second part automatic).

## 3. The prototype (approach (a))

The desktop builds have it (`GHG_GLES2`, on by default for macOS, Windows and Linux on x86_64);
`renderer=gles2` always uses it, `renderer=auto` (the default) where it is worth it, and the
automated runs take the software rasteriser unless told otherwise. The test tools take the setting
from `GHG_SET`:

```bash
cmake --preset macos && cmake --build build/macos
GHG_SET=renderer=gles2 tests/run_all.sh
cmake -S . -B build/macos-null-gles2 -DGHG_PLATFORM=null -DGHG_GLES2=ON && cmake --build build/macos-null-gles2
GHG_SET=renderer=gles2 GHG_BIN=build/macos-null-gles2/gearhead-garage tools/bench.sh 3
```

If the GPU cannot be used (no context, a missing entry point, a shader or framebuffer error), the
software rasteriser draws: `renderer=gles2` says so once, `renderer=auto` quietly. The same happens
with `renderer=gles2` in a build without the option.

A GPU that worked can also be lost while the game runs: a driver starts again, the memory runs out, a
browser takes the context away. `glReadPixels` then gives nothing new, so each view asks. In a
browser it is the context's own flag, which costs no wait; elsewhere `glGetError` after the
readback, when the GPU has just finished. `endFrame()` then returns false, the GPU renderer is
dropped with a warning in the log, and the view is drawn again by the software rasteriser, as are all
after it. Nothing tries the GPU again by itself, as what broke once may break at every view: the next
change on the pause menu's "Graphics..." page does, or the next start.

The same device also draws the antialiasing,
texture filters and per-pixel lighting of docs/GRAPHICS.md. `--debugflags graphics` logs the GL and
the formats chosen.

| File | Contents |
| --- | --- |
| `src/render/gles2/gl_api.h` | the ES 2.0 subset used, as a table of entry points loaded at run time (no GL headers or libraries at build time) |
| `src/render/gles2/gles2_device.*` | `Render::GLES2Device`: the interface of `Render::Rasterizer`, drawn into a 640×480 framebuffer object and read back |
| `src/platform/gl_context.h` | a GL context of the renderer's own, without a window |
| `src/platform/gl_context_cgl.cpp` | macOS: offscreen CGL, OpenGL 4.1 core. Needs no SDL, so it also works on the null platform and with SDL's dummy driver (the test scripts) |
| `src/platform/gl_context_sdl2.cpp` | elsewhere: a hidden 1×1 SDL window, ES 2.0 if the system has it, else desktop GL (`GHG_GLES2_SDL_CONTEXT=ON` uses it on macOS too) |
| `src/platform/gl_context_web.cpp` | the browser: WebGL 2 (else 1) on a hidden canvas, a new one for each context, next to SDL's context on the page's canvas (docs/WEB.md, "The GPU renderer") |
| `tests/gles2/test_gles2.cpp` | the GPU against the rasteriser in `gearhead-tests` (macOS builds with the option; skipped without a GPU) |

How it keeps the picture close to the rasteriser:

* **Frame**: an RGB565 renderbuffer like the page, so blending reads RGB565 destinations as the
  rasteriser does. If that is unavailable it falls back to RGBA8 (`OES_rgb8_rgba8`), truncated to
  565 when read. WebGL takes RGBA8 first: browsers read it straight and RGB565 slowly. Depth is 24 bits (`OES_depth24`) or else 16. Dithering is off. The readback asks
  for `GL_RGB`/`GL_UNSIGNED_SHORT_5_6_5` where `IMPLEMENTATION_COLOR_READ_FORMAT/TYPE` allow it,
  else for RGBA8888 with a conversion. Only the viewport rectangle is read.
* **Geometry**: the device projects and clips on the CPU exactly like `Rasterizer::drawTriangle`
  (Sutherland–Hodgman against the view volume, attributes linear in clip space), so the cut edges
  get the same colours. GL then gets only triangles inside the volume, already in clip space, with
  y turned over so that the framebuffer's rows are the page's rows. Depth maps to the original's
  `(1 − d/z)/q`.
* **Colour**: the rasteriser interpolates colours linearly on the screen (as much hardware of the
  time did) and textures with perspective. The vertex shader passes colour × w and w, and their ratio per
  fragment is the screen-linear colour. The fragment shader rounds like the integer rasteriser:
  colour in 16.16 fixed point × 8-bit texel `>> 16`, and the RGB565 truncation for unblended writes
  (an RGB565 frame would round). That needs `highp`. Without it (Mali-400 class) a simpler rounding
  is used.
* **State**: the triangles of a view are recorded with their state (texture, blend factors, depth
  test and write, viewport) and replayed at the readback. That is one vertex upload per view and
  one draw per run of equal state. Textures are uploaded once per `Texture3D::id` and `version`, so
  painting re-uploads the paint texture. Textures not used for a few thousand views are freed.
  `kDstAlpha` is 1, as in the rasteriser.

## 4. Measurements and picture differences

An Apple M1 Pro (macOS, OpenGL 4.1 on Metal), on a machine loaded by other programs. 8 interleaved
rounds of tests/scripts/bench.txt (software with 4 threads, software with 1 thread, GPU). Medians in
ms, the fastest run in brackets. *View CPU* is the main thread's CPU time of a view. For the
software path with 4 threads it leaves out the 3 worker threads, so the 1-thread row shows the
software path's whole CPU work.

| Scene (view size) | software, 4 threads: view / CPU | software, 1 thread: view / CPU | GPU: view / CPU | GPU draw + readback |
| --- | --- | --- | --- | --- |
| workshop, car turning (380×257, 1.7k triangles) | 0.45 (0.41) / 0.38 | 0.67 (0.64) / 0.65 | 0.79 (0.65) / 0.36 | 0.66 (0.53) |
| workshop, still | 0.40 (0.38) / 0.38 | 0.68 (0.60) / 0.65 | 0.63 (0.54) / 0.35 | 0.50 (0.43) |
| JunkYard walk (418×253 + a small view) | 0.30 (0.24) / 0.22 | 0.70 (0.63) / 0.67 | 0.47 (0.33) / 0.17 | 0.45 (0.31) |
| Car Lot walk (465×288, big textured floor) | 0.50 (0.44) / 0.41 | 1.44 (1.31) / 1.36 | 0.54 (0.38) / 0.21 | 0.52 (0.36) |

`tools/bench.sh 3`, run twice for each in turn, gives the same picture. Views: software
0.42–0.46 (car turning), 0.23–0.27 (JunkYard), 0.44–0.55 (Car Lot). GPU 0.63–0.71, 0.36–0.43,
0.41–0.46.

* On this machine the GPU is not faster in wall time. The rasteriser is quick on an M1, and almost
  all of the GPU's time is the wait. A one-off split of the readback for the car gave 0.04–0.1 ms
  to submit, 0.35–0.45 ms in `glFinish` (Apple's GL-on-Metal round trip) and 0.1 ms to copy
  200–270 KB.
* The CPU work drops: by 45 % for the car (0.65 → 0.36 ms; what remains is mostly the transform
  and lighting) and by 75–85 % for the fill-heavy JunkYard and Car Lot. On a handheld the
  rasteriser's share is larger, and that is the CPU the GPU path saves. The readback wait there
  decides whether views also get faster. The perf line now prints "GPU draw + readback", so
  `tools/bench.sh` on the device answers it.

**Pictures**: `tests/run_all.sh` with `renderer=gles2`, compared with the software batch by
`tests/compare_batches.py`. Only screenshots differ: no log differs, the logic and picking are the
same, and no run has warnings. The default build, compared the same way, is unchanged (0 of 27
scripts).

* 119 screenshots. 33 are identical (no 3D in them). The other 86 have 2.0 % of their pixels
  different, and 94.8 % of those differ by one RGB565 step. In total: 1 step 509,830 px, 2 steps
  13,130, 3–8 steps 11,817, more than 8 steps 2,788 (about 32 per screenshot).
* **Car views** (workshop, jobs, paint, camera, render_views): 0.5–2 % of the screen, almost all
  single steps. They are the Gouraud gradients (the rasteriser steps its 16.16 colours along each
  span, and that truncation cannot be replayed per fragment), the additive gloss and the glass
  (rounding of blends into RGB565), and the bilinear rims. 10–30 pixels per shot on silhouette
  edges differ more (sub-pixel precision and fill convention of the GPU).
* **Walkabouts** (JunkYard 4.5–6.7 %, Car Lot 7–8.4 %, auction 2.3–2.5 %): mostly single-step
  noise on the textured ground, and denser near the horizon. The textures there are strongly
  minified and neither renderer has mipmaps, so the GPU's exact per-pixel perspective and the
  rasteriser's every-16-pixels perspective pick different texels.
* **Parts bin / catalog thumbnails**: up to 0.05 % of the screen (minified rim textures, door edges).
* Side by side, the pictures cannot be told apart. `gearhead-tests` checks this on synthetic
  scenes: clears and viewport scissoring exactly equal, nearest texturing exact, Gouraud with depth
  under 1 % of pixels more than one step, and a 200-triangle blended scene within bounds.

## 5. What is left

1. **One context with the presentation** (production): on handhelds and Android, create the window
   with `SDL_WINDOW_OPENGL` and present the page with GL from the platform: upload a texture and
   draw one quad, which is what SDL's renderer does now. Then hand that context to `Renderer3D`
   instead of making a second one. This touches sdl2_platform.cpp, so it comes after phase 4.
   Approach (b) would need the same step.
2. **Context loss**: a lost GPU leaves the views to the software rasteriser (section 3). Android takes
   the context at every pause, so there the device should be made again on resume; the texture cache
   uploads again by itself. In a browser a fault of the whole GPU process also takes the context SDL
   shows the frame with, and the page stays black: the platform would have to make SDL's renderer again.
3. **Devices**: run `tools/bench.sh` with `renderer=gles2` on a G31 and a G52 handheld, the Vita
   (vitaGL: RGB565 FBO, readback format, run-time GLSL) and the Switch. Pick the default renderer
   per platform from that.
4. **mediump-only GPUs** (Mali-400/450): check the approximate rounding path. Consider RGB565 or
   RGBA4444 textures where memory is short.
5. **(b) for the car view**, if a device shows the readback is the bottleneck. Keep the workshop
   view on the GPU while only its two additive overlays are drawn on it, and fall back to the
   readback for anything else. Draw it at display resolution as a bonus.
