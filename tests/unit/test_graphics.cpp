// SPDX-License-Identifier: GPL-3.0-or-later
// The optional graphics of the rasteriser (docs/GRAPHICS.md): supersampling and mipmaps
#include <cmath>
#include <vector>

#include "render/mipmap.h"
#include "render/rasterizer.h"
#include "test.h"

using namespace Render;

namespace {

/** A view-space vertex at depth @p z that projects to pixel (px, py) of a 64x64 viewport (d = 1, aspect 1) */
Vertex at(float px, float py, float z, float r = 1, float g = 1, float b = 1, float a = 1) {
	const float nx = px / 32.0f - 1.0f, ny = 1.0f - py / 32.0f;
	return Vertex{ nx * z, ny * z, z, 0, 0, r, g, b, a };
}

std::uint16_t rgb565(int r, int g, int b) {
	return (std::uint16_t)(r << 11 | g << 5 | b);
}

/** The 64x64 picture of a rasteriser, resolved */
std::vector<std::uint16_t> picture(Rasterizer &r) {
	std::vector<std::uint16_t> px(64 * 64);
	r.resolve(0, 0, 64, 64, px.data(), 64 * 2);
	return px;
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

/**
 * A floor seen at a grazing angle filling the 64x64 view: y = -1 below the eye, from z = 1.5 to
 * 400, the texture repeated every 2 units, so the far rows are strongly minified
 */
void drawFloor(Rasterizer &r, const Texture &t) {
	DrawState st;
	st.texture = &t;
	st.depthTest = false;
	const float x0 = -400, x1 = 400, z0 = 1.5f, z1 = 400;
	auto v = [](float x, float z) { return Vertex{ x, -1.0f, z, x / 2.0f, z / 2.0f, 1, 1, 1, 1 }; };
	r.drawTriangle(v(x0, z0), v(x1, z0), v(x1, z1), st);
	r.drawTriangle(v(x0, z0), v(x1, z1), v(x0, z1), st);
}

/** The variance of the green channel over rows [y0, y1) */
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

TEST(downsample_2x2_rounds) {
	// Each channel: the average of four samples, rounded half up, in its own 5 or 6 bits
	const std::uint16_t src[2 * 4] = {
		rgb565(0, 0, 0), rgb565(1, 1, 1), rgb565(31, 63, 31), rgb565(31, 63, 31),
		rgb565(1, 1, 1), rgb565(1, 2, 1), rgb565(31, 63, 31), rgb565(30, 60, 29)
	};
	std::uint16_t dst[2];
	downsample2x2(src, 4, 2, 1, dst, 4);
	// (0 + 1 + 1 + 1 + 2) / 4 = 1; green (0 + 1 + 1 + 2 + 2) / 4 = 1
	CHECK_EQ(dst[0], rgb565(1, 1, 1));
	// red (31 * 3 + 30 + 2) / 4 = 31, green (63 * 3 + 60 + 2) / 4 = 62, blue (31 * 3 + 29 + 2) / 4 = 31
	CHECK_EQ(dst[1], rgb565(31, 62, 31));
	// Half way rounds up, a quarter down
	const std::uint16_t half[4] = { rgb565(0, 0, 0), rgb565(2, 2, 2), rgb565(0, 0, 0), rgb565(0, 0, 0) };
	downsample2x2(half, 2, 1, 1, dst, 2);
	CHECK_EQ(dst[0], rgb565(1, 1, 1));
	const std::uint16_t quarter[4] = { rgb565(0, 0, 0), rgb565(1, 1, 1), rgb565(0, 0, 0), rgb565(0, 0, 0) };
	downsample2x2(quarter, 2, 1, 1, dst, 2);
	CHECK_EQ(dst[0], (std::uint16_t)0);
}

TEST(raster_supersample_edges) {
	// A white triangle on black: inside white, outside black, the pixels its edge crosses grey
	Rasterizer r(64, 64);
	r.setSupersample(2);
	CHECK_EQ(r.supersample(), 2);
	r.setProjection(1.0f, 1.0f, 1000.0f);
	r.clear(0, 0, 0);
	DrawState st;
	st.depthTest = false;
	r.drawTriangle(at(4, 4, 3), at(60, 4, 3), at(4, 60, 3), st);
	const std::vector<std::uint16_t> px = picture(r);
	int white = 0, grey = 0;
	for (std::uint16_t c : px) {
		white += c == 0xFFFF;
		grey += c != 0xFFFF && c != 0;
	}
	CHECK_EQ(px[10 * 64 + 10], (std::uint16_t)0xFFFF);
	CHECK_EQ(px[50 * 64 + 50], (std::uint16_t)0);
	// The diagonal from (60,4) to (4,60) crosses some 56 pixels, each partly covered
	CHECK(grey >= 40 && grey <= 120);
	// About half of the 56 x 56 square
	CHECK(white > 1400 && white < 1600);
	// The same clear colour everywhere resolves to itself
	Rasterizer c(64, 64);
	c.setSupersample(2);
	c.clear(0.3f, 0.29f, 0.3f);
	Rasterizer one(64, 64);
	one.clear(0.3f, 0.29f, 0.3f);
	CHECK(picture(c) == picture(one));
}

TEST(raster_supersample_threads_viewport) {
	// Supersampled with 4 threads as with 1, and only inside the viewport
	Rasterizer one(64, 64), four(64, 64);
	four.setThreads(4);
	for (Rasterizer *r : { &one, &four }) {
		r->setSupersample(2);
		r->setProjection(1.0f, 1.0f, 1000.0f);
		r->clear(0, 0, 0);
		r->setViewport(8, 8, 40, 40);
		r->clear(0.2f, 0.4f, 0.6f);
		DrawState st;
		st.blendSrc = kSrcAlpha;
		st.blendDst = kInvSrcAlpha;
		for (int i = 0; i < 20; i++)
			r->drawTriangle(at(-20 + i * 3, 0, 4, 1, 0.5f, 0, 0.5f), at(70, 10 + i, 6, 0, 1, 0, 0.5f), at(10, 70 - i, 5, 0, 0, 1, 0.5f), st);
	}
	const std::vector<std::uint16_t> a = picture(one), b = picture(four);
	CHECK(a == b);
	// Nothing outside the viewport (32 x 32 pixels at 8, 8)
	int outside = 0;
	for (int y = 0; y < 64; y++)
		for (int x = 0; x < 64; x++)
			if ((x < 8 || x >= 40 || y < 8 || y >= 40) && a[y * 64 + x] != 0)
				outside++;
	CHECK_EQ(outside, 0);
}

TEST(mipmap_box_filter) {
	// A 4x4 checkerboard of single texels: every level below is mid grey
	const std::vector<std::uint8_t> t = checker(4, 1);
	MipChain m;
	m.build(t.data(), 4);
	CHECK_EQ(m.levels(), 3);
	for (int k = 1; k < 3; k++)
		for (int i = 0; i < (4 >> k) * (4 >> k); i++) {
			CHECK_EQ((int)m.level(k)[i * 4], 128);
			CHECK_EQ((int)m.level(k)[i * 4 + 3], 255);
		}
	// Colours are weighted by alpha: one opaque red texel among transparent black ones stays red
	const std::uint8_t red[16] = { 255, 0, 0, 255, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	MipChain r;
	r.build(red, 2);
	CHECK_EQ(r.levels(), 2);
	CHECK_EQ((int)r.level(1)[0], 255);
	CHECK_EQ((int)r.level(1)[1], 0);
	CHECK_EQ((int)r.level(1)[3], 64);
	// Not a power of two: no levels
	MipChain n;
	n.build(t.data(), 3);
	CHECK_EQ(n.levels(), 0);
}

TEST(raster_trilinear_floor) {
	// The far rows of a checkered floor: the original's sampling picks black or white texels
	// (aliasing), the mipmaps give the grey average
	const std::vector<std::uint8_t> texels = checker(64, 4);
	Texture t;
	t.size = 64;
	t.rgba = texels.data();
	t.bilinear = true;
	t.id = 7;
	std::vector<std::uint16_t> px[2];
	for (int f = 0; f < 2; f++) {
		Rasterizer r(64, 64);
		r.setTextureFilter(f ? kFilterTrilinear : kFilterOriginal);
		r.setProjection(1.0f, 1.0f, 1000.0f);
		r.clear(0, 0, 0);
		drawFloor(r, t);
		px[f] = picture(r);
	}
	// Rows 33..40 are far away (the horizon is at row 32), 60..63 near
	const double farOriginal = rowVariance(px[0], 33, 41), farTrilinear = rowVariance(px[1], 33, 41);
	CHECK(farOriginal > 100.0);
	CHECK(farTrilinear < farOriginal / 10.0);
	// Grey on average where it is minified
	double sum = 0;
	for (int y = 33; y < 41; y++)
		for (int x = 0; x < 64; x++)
			sum += (px[1][y * 64 + x] >> 5) & 63;
	const double mean = sum / (8 * 64);
	CHECK(mean > 24.0 && mean < 40.0);
}

TEST(raster_trilinear_magnified_same) {
	// Magnified, the trilinear filter samples level 0 exactly as the bilinear one
	const std::vector<std::uint8_t> texels = checker(8, 1);
	Texture t;
	t.size = 8;
	t.rgba = texels.data();
	t.bilinear = true;
	t.id = 9;
	std::vector<std::uint16_t> px[2];
	for (int f = 0; f < 2; f++) {
		Rasterizer r(64, 64);
		r.setTextureFilter(f ? kFilterTrilinear : kFilterOriginal);
		r.setProjection(1.0f, 1.0f, 1000.0f);
		r.clear(0, 0, 0);
		DrawState st;
		st.texture = &t;
		st.depthTest = false;
		auto v = [](float px, float py, float u, float tv) {
			Vertex o = at(px, py, 3);
			o.u = u;
			o.v = tv;
			return o;
		};
		r.drawTriangle(v(2, 2, 0, 0), v(62, 2, 1, 0), v(62, 62, 1, 1), st);
		r.drawTriangle(v(2, 2, 0, 0), v(62, 62, 1, 1), v(2, 62, 0, 1), st);
		px[f] = picture(r);
	}
	CHECK(px[0] == px[1]);
}

TEST(raster_texture_sprite_no_mipmaps) {
	// A texture that says no to mipmaps (screen sprites) is drawn as without the filter
	const std::vector<std::uint8_t> texels = checker(64, 4);
	Texture t;
	t.size = 64;
	t.rgba = texels.data();
	t.bilinear = true;
	t.id = 11;
	t.mipmaps = false;
	std::vector<std::uint16_t> px[2];
	for (int f = 0; f < 2; f++) {
		Rasterizer r(64, 64);
		r.setTextureFilter(f ? kFilterTrilinear : kFilterOriginal);
		r.setProjection(1.0f, 1.0f, 1000.0f);
		r.clear(0, 0, 0);
		drawFloor(r, t);
		px[f] = picture(r);
	}
	CHECK(px[0] == px[1]);
}
