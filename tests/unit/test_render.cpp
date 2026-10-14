// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/rasterizer.h"
#include "test.h"

using namespace Render;

/** A view-space vertex at depth @p z that projects to pixel (px, py) of a 64x64 viewport (d = 1, aspect 1) */
static Vertex at(float px, float py, float z, float r = 1, float g = 1, float b = 1, float a = 1) {
	const float nx = px / 32.0f - 1.0f, ny = 1.0f - py / 32.0f;
	return Vertex{ nx * z, ny * z, z, 0, 0, r, g, b, a };
}

static int countColour(const Rasterizer &r, std::uint16_t c) {
	int n = 0;
	for (int i = 0; i < r.width() * r.height(); i++)
		n += r.pixels()[i] == c;
	return n;
}

TEST(raster_shared_edge_once) {
	// Two triangles of a quad, added with ONE/ONE at 0.5 grey: a pixel covered twice would be brighter
	Rasterizer r(64, 64);
	r.setProjection(1.0f, 1.0f, 1000.0f);
	r.clear(0, 0, 0);
	DrawState st;
	st.blendSrc = kOne;
	st.blendDst = kOne;
	st.depthTest = false;
	const float g = 0.5f;
	r.drawTriangle(at(8, 8, 2, g, g, g), at(56, 8, 2, g, g, g), at(56, 56, 2, g, g, g), st);
	r.drawTriangle(at(8, 8, 2, g, g, g), at(56, 56, 2, g, g, g), at(8, 56, 2, g, g, g), st);
	const std::uint16_t once = r.pixels()[20 * 64 + 40];
	CHECK(once != 0);
	// Every pixel of the 48x48 square exactly once
	CHECK_EQ(countColour(r, once), 48 * 48);
}

TEST(raster_top_left_rule) {
	// A square from (10,10) to (20,20) covers exactly the pixels 10..19 in x and y
	Rasterizer r(64, 64);
	r.setProjection(1.0f, 1.0f, 1000.0f);
	r.clear(0, 0, 0);
	DrawState st;
	st.depthTest = false;
	r.drawTriangle(at(10, 10, 5), at(20, 10, 5), at(20, 20, 5), st);
	r.drawTriangle(at(10, 10, 5), at(20, 20, 5), at(10, 20, 5), st);
	const std::uint16_t white = 0xFFFF;
	CHECK_EQ(countColour(r, white), 100);
	CHECK(r.pixels()[10 * 64 + 10] == white);
	CHECK(r.pixels()[19 * 64 + 19] == white);
	CHECK(r.pixels()[20 * 64 + 15] == 0);
	CHECK(r.pixels()[15 * 64 + 20] == 0);
}

TEST(raster_depth_and_near_clip) {
	Rasterizer r(64, 64);
	r.setProjection(1.0f, 1.0f, 1000.0f);
	r.clear(0, 0, 0);
	DrawState st;
	// Far red, then near green, then far blue (hidden)
	r.drawTriangle(at(0, 0, 50, 1, 0, 0), at(64, 0, 50, 1, 0, 0), at(0, 64, 50, 1, 0, 0), st);
	r.drawTriangle(at(0, 0, 10, 0, 1, 0), at(64, 0, 10, 0, 1, 0), at(0, 64, 10, 0, 1, 0), st);
	r.drawTriangle(at(0, 0, 60, 0, 0, 1), at(64, 0, 60, 0, 0, 1), at(0, 64, 60, 0, 0, 1), st);
	CHECK_EQ(r.pixels()[5 * 64 + 5], (std::uint16_t)0x07E0);
	// A triangle crossing the near plane (z = d = 1) is clipped, not dropped or wrapped
	Rasterizer n(64, 64);
	n.setProjection(1.0f, 1.0f, 1000.0f);
	n.clear(0, 0, 0);
	n.drawTriangle(Vertex{ -1, -1, 0.5f, 0, 0, 1, 1, 1, 1 }, Vertex{ 1, -1, 4, 0, 0, 1, 1, 1, 1 },
	               Vertex{ 0, 1, 4, 0, 0, 1, 1, 1, 1 }, st);
	const int lit = countColour(n, 0xFFFF);
	CHECK(lit > 0 && lit < 64 * 64);
}

TEST(raster_texture_modulate_nearest) {
	// A 2x2 texture over a 32x32 square: four 16x16 blocks, modulated by half grey
	const std::uint8_t texels[16] = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255 };
	Texture t;
	t.size = 2;
	t.rgba = texels;
	DrawState st;
	st.texture = &t;
	st.depthTest = false;
	Rasterizer r(64, 64);
	r.setProjection(1.0f, 1.0f, 1000.0f);
	r.clear(0, 0, 0);
	auto v = [](float px, float py, float u, float tv) {
		Vertex o = at(px, py, 3);
		o.u = u;
		o.v = tv;
		return o;
	};
	r.drawTriangle(v(0, 0, 0, 0), v(32, 0, 1, 0), v(32, 32, 1, 1), st);
	r.drawTriangle(v(0, 0, 0, 0), v(32, 32, 1, 1), v(0, 32, 0, 1), st);
	CHECK_EQ(r.pixels()[4 * 64 + 4], (std::uint16_t)0xF800);    // red
	CHECK_EQ(r.pixels()[4 * 64 + 20], (std::uint16_t)0x07E0);   // green
	CHECK_EQ(r.pixels()[20 * 64 + 4], (std::uint16_t)0x001F);   // blue
	CHECK_EQ(r.pixels()[20 * 64 + 20], (std::uint16_t)0xFFFF);  // white
}

TEST(raster_threads_same_image) {
	// Many overlapping blended, textured and depth-tested triangles: 1 and 4 threads give the same frame
	std::uint8_t texels[8 * 8 * 4];
	for (int i = 0; i < 8 * 8 * 4; i++)
		texels[i] = (std::uint8_t)(i * 37 + 11);
	Texture t;
	t.size = 8;
	t.rgba = texels;
	t.bilinear = true;
	Rasterizer one(64, 64), four(64, 64);
	four.setThreads(4);
	for (Rasterizer *r : { &one, &four }) {
		r->setProjection(1.0f, 1.0f, 1000.0f);
		r->clear(0.1f, 0.2f, 0.3f);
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
			r->drawTriangle(v[0], v[1], v[2], st);
		}
		r->finish();
	}
	int differ = 0;
	for (int i = 0; i < 64 * 64; i++)
		differ += one.pixels()[i] != four.pixels()[i];
	CHECK_EQ(differ, 0);
}
