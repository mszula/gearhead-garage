// SPDX-License-Identifier: GPL-3.0-or-later
// The GPU renderer against the software rasteriser (built with GHG_GLES2 where the tests can make
// a GL context without a window, i.e. macOS; skipped when there is no GPU)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "platform/gl_context.h"
#include "render/gles2/gl_api.h"
#include "render/gles2/gles2_device.h"
#include "render/rasterizer.h"
#include "test.h"

using namespace Render;

namespace {

/** A view-space vertex at depth @p z that projects to pixel (px, py) of a 64x64 viewport (d = 1, aspect 1) */
Vertex at(float px, float py, float z, float r = 1, float g = 1, float b = 1, float a = 1) {
	const float nx = px / 32.0f - 1.0f, ny = 1.0f - py / 32.0f;
	return Vertex{ nx * z, ny * z, z, 0, 0, r, g, b, a };
}

/** A 64x64 device in a context of its own, or none (no GPU: the test is skipped) */
struct Gpu {
	std::unique_ptr<Platform::GLContext> context;
	std::unique_ptr<GLES2Device> device;

	explicit Gpu(GLES2Device::Antialiasing aa = GLES2Device::kAAOff, TextureFilter filter = kFilterOriginal, bool lighting = false) {
		std::string why;
		context.reset(Platform::GLContext::create(why));
		if (!context || !context->makeCurrent()) {
			std::printf("  (no GL context: %s; skipped)\n", why.c_str());
			context.reset();
			return;
		}
		const Platform::GLContext::Api api = context->api();
		device.reset(new GLES2Device(64, 64));
		device->setOptions(aa, filter, lighting);
		if (!device->init(Platform::GLContext::getProc, api == Platform::GLContext::kApiES2 ? GLES2Device::kApiES2
		                                                 : api == Platform::GLContext::kApiGL21 ? GLES2Device::kApiGL21
		                                                                                        : GLES2Device::kApiGLCore)) {
			std::printf("  (GLES2 device: %s; skipped)\n", device->error().c_str());
			device.reset();
		}
	}
	~Gpu() {
		if (device)
			device->release();
		if (context)
			context->restore();
	}
	std::vector<std::uint16_t> read() {
		std::vector<std::uint16_t> px(64 * 64);
		CHECK(device->read(0, 0, 64, 64, px.data(), 64 * 2));
		return px;
	}
};

/** The largest difference of a pixel in RGB565 steps of any channel */
int steps(std::uint16_t a, std::uint16_t b) {
	const int dr = std::abs((a >> 11) - (b >> 11)), dg = std::abs(((a >> 5) & 63) - ((b >> 5) & 63)), db = std::abs((a & 31) - (b & 31));
	return std::max(dr, std::max(dg, db));
}

struct Diff {
	int differ = 0, over1 = 0, over8 = 0;
};

Diff compare(const Rasterizer &r, const std::vector<std::uint16_t> &g) {
	Diff d;
	for (int i = 0; i < 64 * 64; i++) {
		const int s = steps(r.pixels()[i], g[i]);
		d.differ += s > 0;
		d.over1 += s > 1;
		d.over8 += s > 8;
	}
	return d;
}

} // namespace

TEST(gles2_clear_and_viewport) {
	Gpu gpu;
	if (!gpu.device)
		return;
	// Clear colours are stored exactly as the rasteriser stores them, only inside the viewport
	Rasterizer r(64, 64);
	r.setProjection(1.0f, 1.0f, 1000.0f);
	gpu.device->setProjection(1.0f, 1.0f, 1000.0f);
	r.clear(0.3f, 0.29f, 0.3f);
	gpu.device->clear(0.3f, 0.29f, 0.3f);
	r.setViewport(8, 16, 40, 48);
	gpu.device->setViewport(8, 16, 40, 48);
	r.clear(0.4f, 0.4f, 0.5f);
	gpu.device->clear(0.4f, 0.4f, 0.5f);
	// A triangle larger than the viewport is cut at its edges
	DrawState st;
	st.depthTest = false;
	r.drawTriangle(at(-50, -50, 4, 1, 0, 0), at(150, -50, 4, 1, 0, 0), at(-50, 150, 4, 1, 0, 0), st);
	gpu.device->drawTriangle(at(-50, -50, 4, 1, 0, 0), at(150, -50, 4, 1, 0, 0), at(-50, 150, 4, 1, 0, 0), st);
	const std::vector<std::uint16_t> g = gpu.read();
	int differ = 0;
	for (int i = 0; i < 64 * 64; i++)
		differ += r.pixels()[i] != g[i];
	CHECK_EQ(differ, 0);
}

TEST(gles2_texture_nearest) {
	Gpu gpu;
	if (!gpu.device)
		return;
	// A 2x2 texture over a 32x32 square, as raster_texture_modulate_nearest
	const std::uint8_t texels[16] = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255 };
	Texture t;
	t.size = 2;
	t.rgba = texels;
	t.id = 1;
	DrawState st;
	st.texture = &t;
	st.depthTest = false;
	gpu.device->setProjection(1.0f, 1.0f, 1000.0f);
	gpu.device->clear(0, 0, 0);
	auto v = [](float px, float py, float u, float tv) {
		Vertex o = at(px, py, 3);
		o.u = u;
		o.v = tv;
		return o;
	};
	gpu.device->drawTriangle(v(0, 0, 0, 0), v(32, 0, 1, 0), v(32, 32, 1, 1), st);
	gpu.device->drawTriangle(v(0, 0, 0, 0), v(32, 32, 1, 1), v(0, 32, 0, 1), st);
	const std::vector<std::uint16_t> g = gpu.read();
	CHECK_EQ(g[4 * 64 + 4], (std::uint16_t)0xF800);    // red
	CHECK_EQ(g[4 * 64 + 20], (std::uint16_t)0x07E0);   // green
	CHECK_EQ(g[20 * 64 + 4], (std::uint16_t)0x001F);   // blue
	CHECK_EQ(g[20 * 64 + 20], (std::uint16_t)0xFFFF);  // white
	CHECK_EQ(g[40 * 64 + 40], (std::uint16_t)0);       // outside
	// A new version of the texels is uploaded again
	std::uint8_t green[16];
	for (int i = 0; i < 16; i++)
		green[i] = (i % 4 == 1 || i % 4 == 3) ? 255 : 0;
	t.rgba = green;
	t.version = 1;
	gpu.device->drawTriangle(v(0, 0, 0, 0), v(32, 0, 1, 0), v(32, 32, 1, 1), st);
	gpu.device->drawTriangle(v(0, 0, 0, 0), v(32, 32, 1, 1), v(0, 32, 0, 1), st);
	CHECK_EQ(gpu.read()[4 * 64 + 4], (std::uint16_t)0x07E0);
}

TEST(gles2_gouraud_depth) {
	Gpu gpu;
	if (!gpu.device)
		return;
	// Gouraud triangles crossing in depth: the same picture but for single steps and edge pixels
	Rasterizer r(64, 64);
	r.setProjection(1.7f, 1.0f, 1000.0f);
	gpu.device->setProjection(1.7f, 1.0f, 1000.0f);
	r.clear(0.3f, 0.29f, 0.3f);
	gpu.device->clear(0.3f, 0.29f, 0.3f);
	DrawState st;
	const Vertex a[3] = { at(4, 4, 3, 1, 0, 0), at(60, 10, 30, 0, 1, 0), at(10, 60, 3, 0, 0, 1) };
	const Vertex b[3] = { at(60, 60, 3, 1, 1, 0), at(4, 30, 20, 0, 1, 1), at(50, 2, 6, 1, 0.5f, 0.2f) };
	for (const Vertex *t : { a, b }) {
		r.drawTriangle(t[0], t[1], t[2], st);
		gpu.device->drawTriangle(t[0], t[1], t[2], st);
	}
	const Diff d = compare(r, gpu.read());
	CHECK(d.over1 <= 64 * 64 / 100);
	CHECK(d.over8 <= 64);
}

TEST(gles2_blended_scene) {
	Gpu gpu;
	if (!gpu.device)
		return;
	// The scene of raster_threads_same_image: textured, additive and alpha blended, depth tested
	std::uint8_t texels[8 * 8 * 4];
	for (int i = 0; i < 8 * 8 * 4; i++)
		texels[i] = (std::uint8_t)(i * 37 + 11);
	Texture t;
	t.size = 8;
	t.rgba = texels;
	t.bilinear = true;
	t.id = 2;
	Rasterizer r(64, 64);
	r.setProjection(1.0f, 1.0f, 1000.0f);
	gpu.device->setProjection(1.0f, 1.0f, 1000.0f);
	r.clear(0.1f, 0.2f, 0.3f);
	gpu.device->clear(0.1f, 0.2f, 0.3f);
	unsigned seed = 7;
	auto rnd = [&seed]() {
		seed = seed * 1103515245u + 12345u;
		return (float)((seed >> 8) & 0xFFFF) / 65535.0f;
	};
	for (int i = 0; i < 200; i++) {
		DrawState st;
		st.texture = (i & 1) ? &t : nullptr;
		st.blendSrc = (i % 3 == 0) ? kOne : kSrcAlpha;
		st.blendDst = (i % 3 == 0) ? (i % 2 ? kOne : kZero) : kInvSrcAlpha;
		Vertex v[3];
		for (Vertex &p : v) {
			p = at(rnd() * 64, rnd() * 64, 2 + rnd() * 20, rnd(), rnd(), rnd(), rnd());
			p.u = rnd() * 3 - 1;
			p.v = rnd() * 3 - 1;
		}
		r.drawTriangle(v[0], v[1], v[2], st);
		gpu.device->drawTriangle(v[0], v[1], v[2], st);
	}
	const Diff d = compare(r, gpu.read());
	// 200 overlapping triangles, some 25 layers a pixel: the rounding of the blends adds up and
	// there are edges everywhere, but the pictures stay alike (2223 pixels differ, 713 by more
	// than one step, 102 by more than 8 on an Apple M1)
	CHECK(d.differ <= 64 * 64 * 2 / 3);
	CHECK(d.over1 <= 64 * 64 / 4);
	CHECK(d.over8 <= 64 * 64 / 20);
}

namespace {

/** The 64x64 picture of a rasteriser, resolved */
std::vector<std::uint16_t> resolved(Rasterizer &r) {
	std::vector<std::uint16_t> px(64 * 64);
	r.resolve(0, 0, 64, 64, px.data(), 64 * 2);
	return px;
}

Diff compareVectors(const std::vector<std::uint16_t> &a, const std::vector<std::uint16_t> &b) {
	Diff d;
	for (int i = 0; i < 64 * 64; i++) {
		const int s = steps(a[i], b[i]);
		d.differ += s > 0;
		d.over1 += s > 1;
		d.over8 += s > 8;
	}
	return d;
}

/** A checkerboard of @p size texels, @p cell texels a square, black and white */
std::vector<std::uint8_t> checker(int size, int cell) {
	std::vector<std::uint8_t> t((std::size_t)size * size * 4);
	for (int y = 0; y < size; y++)
		for (int x = 0; x < size; x++) {
			const std::uint8_t c = ((x / cell + y / cell) & 1) ? 255 : 0;
			std::uint8_t *p = &t[((std::size_t)y * size + x) * 4];
			p[0] = p[1] = p[2] = c;
			p[3] = 255;
		}
	return t;
}

/** The grazing floor of the rasteriser's trilinear test (tests/unit/test_graphics.cpp) */
template<class Device>
void drawFloor(Device &r, const Texture &t) {
	DrawState st;
	st.texture = &t;
	st.depthTest = false;
	auto v = [](float x, float z) { return Vertex{ x, -1.0f, z, x / 2.0f, z / 2.0f, 1, 1, 1, 1 }; };
	r.drawTriangle(v(-400, 1.5f), v(400, 1.5f), v(400, 400), st);
	r.drawTriangle(v(-400, 1.5f), v(400, 400), v(-400, 400), st);
}

double rowVariance(const std::vector<std::uint16_t> &px, int y0, int y1) {
	double s = 0, s2 = 0;
	int n = 0;
	for (int y = y0; y < y1; y++)
		for (int x = 0; x < 64; x++) {
			const double g = (px[y * 64 + x] >> 5) & 63;
			s += g;
			s2 += g * g;
			n++;
		}
	const double m = s / n;
	return s2 / n - m * m;
}

} // namespace

TEST(gles2_supersample) {
	Gpu gpu(GLES2Device::kAASupersample);
	if (!gpu.device)
		return;
	CHECK(gpu.device->antialiasing() == GLES2Device::kAASupersample);
	// The Gouraud scene of gles2_gouraud_depth, both supersampled: as alike as without
	Rasterizer r(64, 64);
	r.setSupersample(2);
	r.setProjection(1.7f, 1.0f, 1000.0f);
	gpu.device->setProjection(1.7f, 1.0f, 1000.0f);
	r.clear(0.3f, 0.29f, 0.3f);
	gpu.device->clear(0.3f, 0.29f, 0.3f);
	DrawState st;
	const Vertex a[3] = { at(4, 4, 3, 1, 0, 0), at(60, 10, 30, 0, 1, 0), at(10, 60, 3, 0, 0, 1) };
	const Vertex b[3] = { at(60, 60, 3, 1, 1, 0), at(4, 30, 20, 0, 1, 1), at(50, 2, 6, 1, 0.5f, 0.2f) };
	for (const Vertex *t : { a, b }) {
		r.drawTriangle(t[0], t[1], t[2], st);
		gpu.device->drawTriangle(t[0], t[1], t[2], st);
	}
	const Diff d = compareVectors(resolved(r), gpu.read());
	CHECK(d.over1 <= 64 * 64 / 100);
	CHECK(d.over8 <= 32);
	// A clear resolves to exactly the colour
	gpu.device->clear(0.4f, 0.4f, 0.5f);
	Rasterizer c(64, 64);
	c.clear(0.4f, 0.4f, 0.5f);
	CHECK(gpu.read() == resolved(c));
}

TEST(gles2_multisample) {
	Gpu gpu(GLES2Device::kAAMultisample);
	if (!gpu.device)
		return;
	if (gpu.device->antialiasing() != GLES2Device::kAAMultisample)
		std::printf("  (%s)\n", gpu.device->antialiasingNote().c_str());
	CHECK(gpu.device->antialiasing() != GLES2Device::kAAOff);
	// A white triangle on black: the pixels its slanted edge crosses are grey
	gpu.device->setProjection(1.0f, 1.0f, 1000.0f);
	gpu.device->clear(0, 0, 0);
	DrawState st;
	st.depthTest = false;
	gpu.device->drawTriangle(at(4, 4, 3), at(60, 4, 3), at(4, 60, 3), st);
	const std::vector<std::uint16_t> px = gpu.read();
	int white = 0, grey = 0;
	for (std::uint16_t c : px) {
		white += c == 0xFFFF;
		grey += c != 0xFFFF && c != 0;
	}
	CHECK_EQ(px[10 * 64 + 10], (std::uint16_t)0xFFFF);
	CHECK_EQ(px[50 * 64 + 50], (std::uint16_t)0);
	CHECK(grey >= 40 && grey <= 120);
	CHECK(white > 1400 && white < 1600);
}

TEST(gles2_trilinear) {
	// The grazing floor: the mipmaps turn the far rows grey, close to what the rasteriser draws
	const std::vector<std::uint8_t> texels = checker(64, 4);
	Texture t;
	t.size = 64;
	t.rgba = texels.data();
	t.bilinear = true;
	t.id = 7;
	std::vector<std::uint16_t> gpuPx[2];
	for (int f = 0; f < 2; f++) {
		Gpu gpu(GLES2Device::kAAOff, f ? kFilterTrilinear : kFilterOriginal);
		if (!gpu.device)
			return;
		gpu.device->setProjection(1.0f, 1.0f, 1000.0f);
		gpu.device->clear(0, 0, 0);
		drawFloor(*gpu.device, t);
		gpuPx[f] = gpu.read();
	}
	Rasterizer r(64, 64);
	r.setTextureFilter(kFilterTrilinear);
	r.setProjection(1.0f, 1.0f, 1000.0f);
	r.clear(0, 0, 0);
	drawFloor(r, t);
	const std::vector<std::uint16_t> soft = resolved(r);
	CHECK(rowVariance(gpuPx[0], 33, 41) > 100.0);
	CHECK(rowVariance(gpuPx[1], 33, 41) < rowVariance(gpuPx[0], 33, 41) / 10.0);
	// Per row the GPU's and the rasteriser's averages are within a few steps (both use the same levels)
	int worst = 0;
	for (int y = 33; y < 54; y++) {
		int sg = 0, ss = 0;
		for (int x = 0; x < 64; x++) {
			sg += (gpuPx[1][y * 64 + x] >> 5) & 63;
			ss += (soft[y * 64 + x] >> 5) & 63;
		}
		worst = std::max(worst, std::abs(sg - ss) / 64);
	}
	CHECK(worst <= 4);
}

TEST(gles2_anisotropic) {
	// Anisotropic where the GL has it (else trilinear, and says so): the far rows stay grey
	const std::vector<std::uint8_t> texels = checker(64, 4);
	Texture t;
	t.size = 64;
	t.rgba = texels.data();
	t.bilinear = true;
	t.id = 7;
	Gpu gpu(GLES2Device::kAAOff, kFilterAnisotropic);
	if (!gpu.device)
		return;
	if (gpu.device->textureFilter() != kFilterAnisotropic)
		std::printf("  (%s)\n", gpu.device->textureFilterNote().c_str());
	gpu.device->setProjection(1.0f, 1.0f, 1000.0f);
	gpu.device->clear(0, 0, 0);
	drawFloor(*gpu.device, t);
	CHECK(rowVariance(gpu.read(), 33, 41) < 100.0);
}

namespace {

/** A 64x64 GPU with per-pixel lighting, a square of two lit triangles over pixels 8..56 at depth 4 */
struct LitSquare {
	Vertex v[4];
	LitVertex l[4];
	LitSquare(float r, float g, float b, float er, float eg, float eb) {
		const float px[4][2] = { { 8, 8 }, { 56, 8 }, { 56, 56 }, { 8, 56 } };
		for (int i = 0; i < 4; i++) {
			v[i] = at(px[i][0], px[i][1], 4, r, g, b, 1);
			v[i].u = px[i][0] / 32.0f - 1.0f;
			v[i].v = px[i][1] / 32.0f - 1.0f;
			// Object space = view space here: the square faces the camera (normal -z)
			l[i] = LitVertex{ v[i].x, v[i].y, v[i].z, 0, 0, -1, er, eg, eb, 0, 0 };
		}
	}
	void draw(GLES2Device &d, const DrawState &st, const Lighting &light) const {
		const Vertex a[3] = { v[0], v[1], v[2] }, b[3] = { v[0], v[2], v[3] };
		const LitVertex la[3] = { l[0], l[1], l[2] }, lb[3] = { l[0], l[2], l[3] };
		d.drawLitTriangle(a, la, st, light);
		d.drawLitTriangle(b, lb, st, light);
	}
};

} // namespace

TEST(gles2_lit_directional) {
	// A directional light per pixel is the original's colour, the same everywhere on a flat square:
	// min(e + N.D, 1) * colour (D not normalised: N.D = 0.5)
	Gpu gpu(GLES2Device::kAAOff, kFilterOriginal, true);
	if (!gpu.device)
		return;
	CHECK(gpu.device->canLight());
	if (!gpu.device->canLight())
		return;
	gpu.device->setProjection(1.0f, 1.0f, 1000.0f);
	gpu.device->clear(0, 0, 0);
	Lighting light;
	light.lights = 1;
	light.lightPos[0][2] = -0.5f; // towards the camera
	light.lightColour[0][0] = light.lightColour[0][1] = light.lightColour[0][2] = 1.0f;
	const LitSquare sq(1.0f, 0.5f, 0.25f, 0.2f, 0.2f, 0.2f);
	DrawState st;
	sq.draw(*gpu.device, st, light);
	const std::vector<std::uint16_t> px = gpu.read();
	// 0.7 * (1, 0.5, 0.25), truncated to RGB565 as the rasteriser stores it
	Rasterizer r(64, 64);
	r.setProjection(1.0f, 1.0f, 1000.0f);
	r.clear(0, 0, 0);
	r.drawTriangle(at(8, 8, 4, 0.7f, 0.35f, 0.175f), at(56, 8, 4, 0.7f, 0.35f, 0.175f), at(56, 56, 4, 0.7f, 0.35f, 0.175f), st);
	const std::uint16_t expect = resolved(r)[20 * 64 + 40];
	int off = 0;
	for (int y = 9; y < 55; y++)
		for (int x = 9; x < 55; x++)
			off += steps(px[y * 64 + x], expect) > 1;
	CHECK_EQ(off, 0);
	CHECK(steps(px[30 * 64 + 30], expect) == 0);
}

TEST(gles2_lit_point_gloss_shadow) {
	Gpu gpu(GLES2Device::kAAOff, kFilterOriginal, true);
	if (!gpu.device || !gpu.device->canLight())
		return;
	GLES2Device &d = *gpu.device;
	d.setProjection(1.0f, 1.0f, 1000.0f);
	// A point light in front of the square's centre: (k1 / len - k2) N.L, brightest in the middle,
	// symmetric, and at the centre exactly the formula there
	d.clear(0, 0, 0);
	Lighting light;
	light.lights = 1;
	light.lightPos[0][2] = 1.0f;
	light.lightPos[0][3] = 1.0f;
	light.lightColour[0][0] = light.lightColour[0][1] = light.lightColour[0][2] = 1.0f;
	light.lightK[0][0] = 0.6f;
	const LitSquare sq(1, 1, 1, 0, 0, 0);
	DrawState st;
	sq.draw(d, st, light);
	std::vector<std::uint16_t> px = gpu.read();
	auto green = [&px](int x, int y) { return (px[y * 64 + x] >> 5) & 63; };
	// Centre (0, 0, 4): L = (0, 0, -3), N.L = 3, |L| = 3: f = 0.2 * 3 = 0.6
	CHECK(std::abs(green(32, 32) - (int)(0.6f * 255.0f) / 4) <= 1);
	CHECK(green(32, 32) > green(12, 32) && green(32, 32) > green(32, 12));
	CHECK(std::abs(green(12, 32) - green(51, 32)) <= 1 && std::abs(green(32, 12) - green(32, 51)) <= 1);
	// The gloss layer, added: pow(N.L, 15) * 0.55 per pixel; at the centre the light is straight
	// ahead (N.L = 1): 0.55, less to the sides
	d.clear(0, 0, 0);
	Lighting gloss;
	gloss.gloss = true;
	gloss.glossLight[2] = -100.0f;
	gloss.glossParams[0] = 15.0f;
	gloss.glossParams[1] = 0.55f;
	gloss.glossParams[2] = 0.99f;
	gloss.eye[2] = -100.0f;
	gloss.toWorld[0] = gloss.toWorld[4] = gloss.toWorld[8] = 1.0f;
	DrawState add;
	add.blendSrc = kOne;
	add.blendDst = kOne;
	add.depthWrite = false;
	sq.draw(d, add, gloss);
	px = gpu.read();
	CHECK(std::abs(green(32, 32) - (int)(0.55f * 63.0f + 0.5f)) <= 1);
	CHECK(green(9, 32) < green(32, 32));
	// The shadow: the background as stored outside and at the corners, half as bright in the
	// middle (dithered: on average)
	d.clear(0.3f, 0.29f, 0.3f);
	const std::vector<std::uint16_t> bg = gpu.read();
	LitSquare s2((bg[0] >> 11) / 31.0f, ((bg[0] >> 5) & 63) / 63.0f, (bg[0] & 31) / 31.0f, 0, 0, 0);
	for (LitVertex &l : s2.l)
		l.reflect = 0.5f;
	Lighting shadow;
	shadow.shadow = true;
	d.clear(0.3f, 0.29f, 0.3f);
	s2.draw(d, st, shadow);
	px = gpu.read();
	CHECK_EQ(px[9 * 64 + 9], bg[0]);
	CHECK_EQ(px[4 * 64 + 4], bg[0]);
	double centre = 0;
	for (int y = 30; y < 34; y++)
		for (int x = 30; x < 34; x++)
			centre += green(x, y);
	centre /= 16.0;
	CHECK(std::fabs(centre - ((bg[0] >> 5) & 63) * 0.5) <= 1.0);
}

namespace {

GL::GLenum g_nextError = 0; ///< what the GL of lossyProc() answers when asked for its errors

GL::GLenum GHG_GLAPI fakeGetError() {
	return g_nextError;
}

/** The GL's entry points, but glGetError() */
void *lossyProc(const char *name) {
	return std::string(name) == "glGetError" ? (void *)&fakeGetError : Platform::GLContext::getProc(name);
}

} // namespace

TEST(gles2_lost_context) {
	// A GL that says at the readback that it cannot draw any more: read() tells, so that the software
	// rasteriser takes over; an error that spoils nothing is none
	Gpu gpu;
	if (!gpu.device)
		return;
	GLES2Device d(64, 64);
	g_nextError = 0;
	CHECK(d.init(lossyProc, gpu.context->api() == Platform::GLContext::kApiGL21 ? GLES2Device::kApiGL21 : GLES2Device::kApiGLCore));
	std::vector<std::uint16_t> px(64 * 64);
	d.setProjection(1.0f, 1.0f, 1000.0f);
	d.clear(1, 0, 0);
	CHECK(d.read(0, 0, 64, 64, px.data(), 64 * 2));
	CHECK_EQ(px[0], (std::uint16_t)0xF800);
	g_nextError = 0x0500; // INVALID_ENUM
	CHECK(d.read(0, 0, 64, 64, px.data(), 64 * 2));
	for (GL::GLenum e : { GL::CONTEXT_LOST, GL::OUT_OF_MEMORY, GL::INVALID_FRAMEBUFFER_OPERATION }) {
		g_nextError = e;
		CHECK(!d.read(0, 0, 64, 64, px.data(), 64 * 2));
	}
	g_nextError = 0;
	d.release();
}
