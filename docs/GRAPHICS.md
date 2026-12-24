# Optional graphics

The 3D views look like the original on a 16-bit Direct3D card of 1999: RGB565, bilinear textures
without mipmaps, Gouraud shading of the original's light model, the gloss layer as its only shine.
That look is always there, pixel for pixel. Four settings add what a modern machine can afford,
each on its own, and the renderer can be the GPU:

| Setting | Values | Software rasteriser | GPU renderer |
| --- | --- | --- | --- |
| `renderer` | `auto`, `software`, `gles2` | | `gles2` in builds with the GPU renderer (`GHG_GLES2`: the desktop builds and the browser's) |
| `antialiasing` | `auto`, `off`, `ssaa`, `msaa` | `ssaa`; `msaa` draws `ssaa` (a note) | all three; `msaa` falls back to `ssaa` (a note) where the GL has no multisampling |
| `texture_filter` | `auto`, `original`, `trilinear`, `anisotropic` | `trilinear`; `anisotropic` draws trilinear | all three; `anisotropic` falls back to trilinear (a note) without `EXT_texture_filter_anisotropic` |
| `lighting` | `auto`, `original`, `enhanced` | `original` only (`enhanced`: a note) | both |
| `photo` | `auto`, `original`, `raytraced` | both (the ray tracer runs on the CPU) | both |

`auto`, the default of each, is the most the machine does well: when the views can be drawn on a
GPU worth it (a working GL context that is not a GL in software such as Mesa's llvmpipe), the GPU
with 4x MSAA, anisotropic textures, enhanced lighting and ray-traced photos (in a browser too,
where a photo takes about 4 s on one thread, its passes shown as they come); otherwise the software
rasteriser with the original's look, as on the handhelds and the Miyoo Mini, whose builds have no GPU
renderer. Automated runs (a `--script`) always take the original's look for `auto`: the test
scripts stay the same on every machine. `photo_samples` (default 16) sets the samples a pixel of a
ray-traced photo; `render_threads`, when set, also limits its threads (otherwise it uses every core).

The pause menu's "Graphics..." page changes them while the game runs: each item cycles through its
values, "Automatic" shows in brackets what it does here, and a note says what the machine cannot do
of an explicit value. `Renderer3D::applySettings()` puts them into effect (it makes or drops the GPU
renderer); the settings are saved with the others. When the GPU is lost while the game runs, the
software rasteriser takes over with what it can do of the options, and the next change on this page
tries the GPU again (docs/GLES2.md, section 3).

## Trying it

```bash
cmake --preset macos && cmake --build build/macos     # both renderers (the desktop builds have the GPU)
GAME=/path/to/the/installed/game
build/macos/gearhead-garage --data "$GAME"            # auto: the GPU, everything on
# The software rasteriser with its options
build/macos/gearhead-garage --data "$GAME" --set renderer=software --set antialiasing=ssaa --set texture_filter=trilinear --set photo=raytraced
```

The same `key=value` lines can go into the settings file (`<user dir>/gearhead.cfg`, or `--config
FILE`). The test tools take them from `GHG_SET`, e.g.
`GHG_SET="renderer=gles2 lighting=enhanced" tests/run_all.sh`; `tests/scripts/graphics_menu.txt`
goes through the pause menu's page.
`--debugflags graphics` logs what the renderer chose (the GL, the formats, the antialiasing, the
filter). The pictures of this document come from `tests/scripts/graphics.txt` (a dark blue car:
`gearhead_carid=4 gearhead_seed=5`) through `tools/graphics_compare.py`, which runs a script once per
configuration and puts the same part of a screenshot side by side, e.g.

```bash
tools/graphics_compare.py --args "gearhead_carid=4 gearhead_seed=5" --crop 110,150,350,300 --scale 2 \
    runs/graphics/aa-car.png tests/scripts/graphics.txt g1_side.png \
    "software, off:" "software, ssaa: antialiasing=ssaa" "GPU, msaa: renderer=gles2 antialiasing=msaa"
```

## 1. Antialiasing (`antialiasing`)

**ssaa**: the view is drawn into a frame twice as large in each direction (1280×960 for the full
screen) by the same rules (RGB565 samples, the blends rounded into RGB565 as before), and every pixel
of the page becomes the rounded average of its 2×2 samples. Everything after the view (the 2D drawn
over it, the dialogs, the camera, picking) is unchanged: the page holds the same kind of pixels.

* Software: `Rasterizer::setSupersample(2)` (the viewport, clears and the depth buffer in samples;
  `resolve()` copies, or with supersampling calls `downsample2x2()`, three channels at once in one
  32-bit word with rounding). Same picture for any number of threads.
* GPU: a 1280×960 framebuffer object whose colour is an RGB565 texture (RGBA8 where that is not
  renderable) and a depth renderbuffer. `read()` first draws one quad over the view's rectangle into
  the 640×480 frame: one bilinear tap at the corner the four samples share is their average, rounded
  to RGB565 in the shader like `downsample2x2()`. The result differs from the rasteriser's ssaa as
  much as the GPU's plain picture does from the rasteriser's (2.1 % of the car view's pixels, almost
  all by one RGB565 step).

**msaa** (GPU): 4 samples a pixel (`min(4, GL_MAX_SAMPLES)`), each triangle shaded once a pixel, so
it smooths the edges but not the textures or the shading inside them. Two ways, tried in this order:
`EXT_multisampled_render_to_texture` on OpenGL ES (the samples stay in the tile memory of Mali,
Adreno and PowerVR GPUs and are resolved when the tile is written out: almost free there), then
multisampled renderbuffers (OpenGL 3.0, OpenGL ES 3.0) resolved by `glBlitFramebuffer` into the frame
before the readback (in the frame's own format: ES 3.0 resolves only between equal formats). Without
either the device takes ssaa and the game warns once.

![The same car with each antialiasing setting](img/aa-car.webp)

2× enlarged: software off and ssaa, GPU off, ssaa and msaa.

## 2. Texture filtering (`texture_filter`)

The original asks for mipmaps only where a texture's flags say so (`TEX_FLAGS` bit 1,
`Texture_buildMipmaps`: a 2×2 box filter); no texture of the shipped data sets it (they are all `1`,
bilinear). So `original` samples level 0 only, and the strongly minified ground near the horizon of
the Car Lot and the JunkYard picks texels at random: noise in a still picture, shimmer in motion.

* **Mipmaps**: `Render::MipChain` (src/render/mipmap.*) builds the levels on the CPU with the 2×2
  box filter of the original, the colours weighted by alpha (so that transparent texels do not
  darken the edges of what is left; opaque textures get the plain average). The rasteriser and the
  GPU use the same levels. They are made when a texture is first drawn and again when its version
  changes (the paint texture after a stroke: a 256×256 chain takes 0.16 ms on the M1), and
  dropped when a texture has not been drawn for 4096 views.
* **Software trilinear**: the level comes from the exact screen derivatives of the perspective-correct
  texture coordinates (from the triangle's planes of u/w, v/w and 1/w: `du/dx = (d(u/w)/dx − u·d(1/w)/dx)·w`
  and so on): `log2` of the longer side of the pixel's footprint in texels, at both ends of each
  16-pixel segment (where the rasteriser computes exact coordinates anyway) and linear in between, so
  it changes smoothly along a span. Each pixel
  blends the bilinear samples of the two levels around it (the level-k coordinates are the 16.16
  level-0 ones shifted right by k). Magnified texels are sampled exactly as before (a test checks it).
  `anisotropic` draws the same in software.
* **GPU**: the levels uploaded with the texture, `GL_LINEAR_MIPMAP_LINEAR`; `anisotropic` adds
  `GL_TEXTURE_MAX_ANISOTROPY = min(16, the GPU's maximum)`. Uploads and parameter changes no longer
  draw what is queued unless a queued triangle uses that texture.
* Screen sprites (the Car Lot's sky, the auction's backdrop) keep the original sampling: they do not
  move against the screen, so they cannot shimmer, and mipmaps would only blur them.
* Nearest textures (none in the data) keep nearest sampling.

**Per-triangle level selection** (the cheapest software variant: one level per triangle, from its
texel area against its pixel area) is not worth it. The Car Lot floor is two triangles ("Floor": 4
vertices, UVs −33..39, and the larger "yolo3", 16 398 × 28 197 units with UVs 0..8 × 0..16) reaching
from the camera's feet to the horizon, so one level per triangle either blurs the near tarmac or
leaves the far one shimmering. The JunkYard floor is an 8 × 8 grid (128 triangles over 3383 × 1973
units, UVs 0..5): there the levels would change in steps from cell to cell, visible as seams. The
per-segment selection above costs two `log2` approximations and a few multiplications every 16
pixels.

**Shimmer, measured**: 12 consecutive frames while walking (the JunkYard, then the Car Lot), the
mean absolute luminance change between neighbouring frames in a band of far ground and in a band of
near ground (where the texture is magnified and only the motion changes it), and the spatial noise
(the mean absolute difference to a 3×3 box blur) of the far band. Lower is calmer. Software and GPU
agree; `msaa` alone does not help textures, as expected.

| Configuration | Car Lot far | Car Lot near | Car Lot noise | JunkYard far | JunkYard noise |
| --- | --- | --- | --- | --- | --- |
| original | 12.85 | 9.55 | 7.87 | 20.65 | 8.57 |
| trilinear (software / GPU) | 5.17 / 5.09 | 8.61 | 3.35 / 3.28 | 15.99 / 15.81 | 4.81 / 4.68 |
| anisotropic (GPU) | 7.61 | 9.50 | 4.68 | 19.18 | 7.22 |
| ssaa (software / GPU) | 9.68 / 9.70 | 8.90 | 5.36 / 5.37 | 18.65 / 18.64 | 6.71 |
| ssaa + trilinear (software) | 6.14 | 8.90 | 3.20 | 18.20 | 6.35 |
| msaa (GPU) | 12.59 | 9.56 | 7.21 | 20.48 | 8.44 |
| msaa + anisotropic (GPU) | 7.49 | 9.50 | 4.02 | 19.06 | 7.10 |

In the original the far band changes more from frame to frame than the near one, though it moves
less on the screen: that is the shimmer. Trilinear removes 60 % of it, anisotropic 41 % while keeping
the texture's detail.

![The Car Lot with each texture filter](img/filter-carlot.webp)

![The JunkYard with each texture filter](img/filter-junkyard.webp)

The Car Lot and the JunkYard: software original and trilinear, GPU original, trilinear, anisotropic,
anisotropic + msaa.

## 3. Lighting (`lighting=enhanced`, GPU)

**How the original lights the car** (`CarView_render3D`): the
workshop clears to (0.3, 0.29, 0.3) and has an ambient of 0.3 and one point light fixed to the camera
at (−400, 1000, −600) in camera space (left, above, behind), k1 = 2, k2 = 2/3000. The drivers light
the vertices on the CPU: `lit = vertex colour + ambient + Σ (k1/|L| − k2)·(N·L)` (L not normalised,
so that is `(k1 − k2·|L|)·cos θ` ≈ 1.2 cos θ at the car), at most 1, Gouraud-interpolated linearly on
the screen and multiplied with the texture; flat materials are lit once a face at its first vertex.
There are no shadows and no reflections. The only shine is the gloss layer: CD_SPECMESH meshes,
polygon-for-polygon copies of the body meshes (all 13 cars, checked), drawn additively from a camera
moved one unit forward with the vertex colours `min(pow(N·L̂, 15)·0.55, 0.99)` towards the same light
(CarGloss_mesh). The artists marked what is shiny by giving it a gloss mesh: in the Mustang the paint,
the glass, the tinted glass and the bright trim, no engine or running-gear part.

**What `enhanced` does** (the same lights, the same places, only better evaluated):

* Every Gouraud-lit polygon, in every view, is lit per pixel with the original's formula (the
  interpolated normal normalised, the light at the pixel's position). Flat and unlit polygons stay
  as they are. The original lights in object space; for the rigid matrices of every car mesh the
  device lights in world space, which gives the same picture (checked: no pixel differs) and one set
  of lights for the whole view (a set per mesh would split the draw calls into one per mesh).
* The gloss layer is evaluated per pixel with the same formula: round, sharp-edged highlights where
  the original's vertex values give blotches along the polygons.
* On the shiny surfaces under the gloss layer: a small Blinn-Phong highlight of the same light
  (exponent 64) and a reflection of a procedural workshop (a dark floor, the grey of the backdrop at
  the horizon, a lighter ceiling with two strip lights along the car), weighted by Schlick's Fresnel
  term. How shiny a surface is follows from the material under the gloss polygon (`glossSurface()` in
  renderer3d.cpp): paint, glass and textured parts 0.05 (a clear coat: barely at the centre, strong
  at grazing angles), untextured bright neutral grey (chrome) 0.6 tinted by its colour, worn and scrap
  parts nothing, everything else 0.04.
* A soft shadow under the car in the workshop: a (1 − r²)² blob 35 % larger than what is shown of
  the car (not the model of "Model in Photo"), on the floor under its lowest point, fading out as the
  camera comes down to the floor (from below it would lie in front of the car). It is drawn opaquely
  right after the clear: the shader darkens the stored backdrop colour and dithers it into RGB565 with
  a 4×4 ordered pattern, as 16-bit cards of the time did. A plain alpha blend of the gradient broke
  into rings that change tint, because red and blue step at different places than green.

![The car from the side, original and enhanced lighting](img/lighting-side.webp)

![The car from above, original and enhanced lighting](img/lighting-top.webp)

2× enlarged: original, then enhanced. The original's look against everything on (msaa, anisotropic,
enhanced), in the [workshop](img/all-workshop.webp) and on the [Car Lot](img/all-carlot.webp).

## 4. Ray-traced photos (`photo=raytraced`)

Real-time ray tracing is out of reach for GLES2 handhelds: no ray-tracing hardware, and a compute
budget a hundred times too small. The camera tool, though, renders one still picture
(CameraTool_takePicture: the car full screen, the logo, saved as JPEG and a BMP thumbnail), so a
photo can take a few seconds. `photo=raytraced` renders it with an offline CPU ray tracer.

**Design, as built** (src/render/raytracer.*, `CarView::buildRayScene`, `CameraTool::rayTracePicture`):

* **Scene**: exactly what `CarView::renderScene` draws: the meshes shown with their per-polygon
  materials, in world space (the rigid mesh matrices), the camera (the original's projection,
  `d = cot(fovY/2)`, the viewport's aspect), the ambient and the camera's point light. The gloss
  meshes are not traced: the surfaces under them get the gloss highlight (the original's formula) and
  the shininess of `lighting=enhanced`. Materials follow the rasteriser's rules: textured (the texel ×
  the light) or coloured, flat or Gouraud, unlit, alpha-blended glass (material, vertex and texel
  alpha), additive glows (no shadow), one-sided polygons invisible from behind (the original culls
  them).
* **Light**: the original's model, kept on purpose (its saturated, slightly flat look is the game's):
  vertex colour + ambient + the lights with their linear fall-off, at most 1, times the colour. What
  ray tracing adds: the light is a sphere (radius 120 units, some 6° from the car), so each sample
  aims a shadow ray at a point of it (soft shadows; glass lets some light through); the ambient term
  is multiplied by ambient occlusion (a cosine-weighted ray within 12 % of the car's size); shiny
  surfaces reflect the car and the workshop (Schlick, three bounces); glass shows what is behind.
* **Floor**: an invisible plane under the car's lowest point that shows only the shadows (of the
  light and the ambient occlusion) and a faint reflection of the car (3 to 9 %, fading within three
  occlusion distances), so the backdrop stays the colour the original clears to (the white one of
  `gearhead_printablesnaps` too).
* **Sampling**: `photo_samples` passes over the picture; each adds a sample a pixel. The samples are a
  Halton sequence shifted per pixel (Cranley-Patterson), so the result depends on the pixel and the
  sample number only: the same picture for any number of threads, and the test scripts stay
  repeatable (the virtual clock does not move while the photo renders). A BVH (binned SAH, up to 4
  triangles a leaf, 16 where no split pays) over the 2 000 to 3 000 triangles of a car takes 1.1 ms
  to build.
* **Display and file**: after 1, 2, 4, 8 ... passes the picture so far goes to the screen (dithered to
  RGB565) with the logo, so the photo visibly sharpens; the saved picture keeps 24 bits (the original
  saves its 16-bit page). Everything else of the camera tool is as before.

**Cost** (640×480, a car of 2281 triangles, M1 Pro, medians of 3): 16 samples 3.15 s on one core,
0.87 s on 4, 0.59 s on all 8 (6 performance and 2 efficiency cores); 64 samples 12.6 / 3.5 / 2.1 s.
That is 0.65 µs per sample a pixel and core; with some 4 to 5 rays a sample, about 7 million rays a
second and core.

![The camera's photo, original and ray traced](img/photo.webp)

The original photo, the same with `lighting=enhanced`, ray traced with 16
and with 64 samples.

**Effort**: the prototype is some 700 lines (about a day of work); a finished feature needs about two
to three days more: cancelling a long render (release the button), an estimate of the time per device
(samples by the measured speed of the first pass), texture filtering for minified textures, a less
noisy light sampling (stratified, or a denoising pass for low sample counts), and the Car Lot and
auction views as a second use.

## Measurements

Apple M1 Pro, macOS, a machine loaded by other programs; null platform builds (`build/macos-null`,
`build/macos-null-gles2`), `tests/scripts/bench.txt`, 7 interleaved rounds of all configurations,
medians in ms per view. The software
path with 1 thread shows its whole CPU work; with 4 threads the view's wall time.

| Software rasteriser | workshop, car turning | JunkYard walk | Car Lot walk |
| --- | --- | --- | --- |
| 1 thread: original | 0.65 | 0.64 | 1.35 |
| 1 thread: ssaa | 1.49 (×2.3) | 2.33 (×3.6) | 5.40 (×4.0) |
| 1 thread: trilinear | 0.76 (+17 %) | 0.99 (+55 %) | 2.23 (+65 %) |
| 4 threads: original / ssaa / trilinear / ssaa + trilinear | 0.41 / 0.78 / 0.49 / 0.77 | 0.26 / 0.76 / 0.34 / 0.99 | 0.51 / 1.67 / 0.69 / 2.28 |

| GPU renderer (view; main-thread CPU) | workshop, car turning | JunkYard walk | Car Lot walk |
| --- | --- | --- | --- |
| original | 0.61–0.70; 0.32 | 0.35–0.39; 0.15 | 0.41–0.45; 0.18 |
| ssaa | 0.68; 0.36 | 0.47; 0.18 | 0.51; 0.21 |
| msaa | 0.67; 0.36 | 0.46; 0.18 | 0.50; 0.21 |
| trilinear | 0.62; 0.34 | 0.36; 0.15 | 0.41; 0.19 |
| anisotropic | 0.62; 0.34 | 0.38; 0.16 | 0.46; 0.19 |
| lighting=enhanced | 0.63; 0.37 | 0.34; 0.15 | 0.38; 0.18 |
| everything on (msaa, anisotropic, enhanced) | 0.64; 0.38 | 0.40; 0.17 | 0.44; 0.20 |

On this GPU every option is within the noise of the readback round trip (docs/GLES2.md §4); the
enhanced lighting adds 0.05 ms of CPU (the corners' lighting attributes). Memory: ssaa 5.5 MB more
in software (a 1280×960 colour and float depth buffer instead of the 640×480 ones), about 7.4 MB on
the GPU (an RGB565 texture and a depth buffer of 1280×960 next to the frame); msaa (blit) 7.4 MB on
the GPU, only tile memory with `EXT_multisampled_render_to_texture`.

**Expected cost on the target devices** (estimates from the work each option adds; to be measured
with `GHG_SET=... tools/bench.sh` on the devices):

| Option | Miyoo Mini (2× A7, no 3D GPU) | Mali-G31 (RK3326, H700) | Mali-G52 (RK3566) | PS Vita (SGX543MP4+) | Switch (Maxwell) |
| --- | --- | --- | --- | --- | --- |
| ssaa | too slow (2.3–4× the view) | high: 4× the fragments, a 1280×960 target and its resolve | medium | high | low |
| msaa | n/a (draws ssaa) | low with `EXT_multisampled_render_to_texture`, else ES 3.0 blit (medium) or ssaa | low | depends on vitaGL's FBO multisampling, else ssaa | low |
| trilinear | +17–65 % CPU a view | low (two-level filtering at half rate) | low | low | low |
| anisotropic | (trilinear) | where the driver has the extension; cost grows with the degree on the floor | low–medium | n/a: trilinear | low |
| lighting=enhanced | n/a | medium: a per-pixel loop of two lights and `pow` on the car | low–medium | medium–high (mediump) | low |
| photo=raytraced, 16 samples | ~30–40 s: use `photo_samples=4` | ~6–8 s | ~4–5 s | ~25 s: `photo_samples=4` | ~6–7 s |

The photo times scale the measured 3.15 s per core by the cores' relative speed and count (A35/A53
at 1.5 GHz some 7–8× slower than an M1 core, A55 at 1.8 GHz 5–6×, A57 at 1 GHz ~7×, A9 at 444 MHz
~25×, A7 at 1.2 GHz ~20×).

## What differs from the original look

* With the original's look (the software rasteriser, every option off or original, which is what
  `auto` is without a GPU worth it and in automated runs): nothing. `tests/run_all.sh` gives the same
  screenshots and logs as before the options existed, and the GPU renderer with its options off
  the same as before them (`tests/compare_batches.py`: 0 scripts changed).
* `antialiasing`: smooth polygon edges and lines (the Car Lot's white lines); with ssaa the textures
  are also a little smoother (sampled four times a pixel).
* `texture_filter`: the far ground is calm and on average a little darker (the bright speckles of the
  aliasing are gone); trilinear blurs it towards the horizon (one level for the longer side of the
  pixel's footprint), anisotropic keeps its detail.
* `lighting=enhanced`: smoother shading on curved panels (no Gouraud facets), lower panels a little
  darker where the interpolated normal faces away from the light, round gloss highlights, subtle
  reflections (mostly at grazing angles), a soft dark patch under the car in the workshop.
* `photo=raytraced`: soft shadows under the car on an invisible floor, ambient occlusion in the wheel
  wells and under the body, the car reflected faintly in the floor and in itself, smooth edges, a
  24-bit file; the light, the colours and the backdrop are the original's.

## Tests

* `gearhead-tests`: `downsample_2x2_rounds`, `raster_supersample_edges`,
  `raster_supersample_threads_viewport`, `mipmap_box_filter`, `raster_trilinear_floor` (the far rows
  of a checkered floor at a grazing angle: aliasing with the original filter, grey with trilinear),
  `raster_trilinear_magnified_same`, `raster_texture_sprite_no_mipmaps`, `raytracer_bvh_brute_force`,
  `raytracer_floor_shadow` (backdrop exact where unshadowed, 1 and 4 threads alike, progress and
  stopping), `raytracer_shadow_under_cube`, `raytracer_environment`.
* GLES2 build (macOS): `gles2_supersample` (against the rasteriser's ssaa), `gles2_multisample`,
  `gles2_trilinear` (against the rasteriser's trilinear), `gles2_anisotropic`,
  `gles2_lit_directional` (per-pixel light equals the original's colour), `gles2_lit_point_gloss_shadow`
  (the point light's formula at the centre, the gloss formula, the shadow's exact backdrop and its
  average darkening).
* `tests/scripts/graphics.txt`: the car from three sides, a photo, the JunkYard and the Car Lot (in
  `tests/run_all.sh` with the default settings; with `GHG_SET` for the options).
* The whole of `tests/run_all.sh` with the options on (software `ssaa` + `trilinear`; GPU `msaa` +
  `anisotropic`; GPU `enhanced`): no warnings, no log differs from the default runs (only the 3D
  pictures). AddressSanitizer + UndefinedBehaviorSanitizer (`-DGHG_SANITIZE=ON -DGHG_GLES2=ON`): the
  unit tests and the graphics, paint and camera scripts with the options on, clean. GCC 8.3 (the
  Miyoo Mini toolchain, `tools/build-miyoo-mini.sh`): the null-platform game and the unit tests
  build without warnings and the unit tests pass on ARMv7 (emulated); `tools/docker/syntax-check.sh`
  passes for every source, also with `-DGHG_GLES2 -Wpedantic`.

## What is left

1. **Devices**: measure every option on a G31 and a G52 handheld, the Vita and the Switch; the
   `EXT_multisampled_render_to_texture` path is written to the extension's rules but untested (there
   is no such GPU here), and so are the new shaders on mediump-only GPUs (Mali-400 class).
2. **Which GPUs are worth it** for `auto`: now any GL that is not one in software. A weak handheld
   GPU (a Mali-G31) would want the options off even where a GL context is possible; the handheld
   builds have no GPU renderer for now, so the question waits for those measurements.
3. **Software ssaa** is the expensive one (4× the fill). An edge-only variant (supersample only the
   pixels that triangle edges cross) would cost a fraction; worth it only if software antialiasing is
   wanted on handhelds.
4. **The ray-traced photo** as a finished feature (see its effort above).
