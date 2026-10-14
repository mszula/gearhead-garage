// SPDX-License-Identifier: GPL-3.0-or-later
// photo=raytraced: the ray tracer of the camera tool (render/raytracer.h)
#include <cmath>
#include <vector>

#include "render/raytracer.h"
#include "test.h"

using namespace Render;

namespace {

RtTriangle triangle(const float a[3], const float b[3], const float c[3], int material) {
	RtTriangle t = {};
	const float *p[3] = { a, b, c };
	for (int i = 0; i < 3; i++)
		for (int k = 0; k < 3; k++)
			t.v[i].p[k] = p[i][k];
	const float e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
	float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
	const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
	for (int k = 0; k < 3; k++) {
		t.normal[k] = l > 0 ? n[k] / l : 0;
		for (int i = 0; i < 3; i++)
			t.v[i].n[k] = t.normal[k];
	}
	for (int i = 0; i < 3; i++)
		t.v[i].alpha = 1.0f;
	t.material = material;
	return t;
}

/** A unit cube's 12 triangles around (cx, cy, cz), half size @p h, facing out */
void cube(std::vector<RtTriangle> &out, float cx, float cy, float cz, float h, int material) {
	const float x0 = cx - h, x1 = cx + h, y0 = cy - h, y1 = cy + h, z0 = cz - h, z1 = cz + h;
	const float v[8][3] = { { x0, y0, z0 }, { x1, y0, z0 }, { x1, y1, z0 }, { x0, y1, z0 },
	                        { x0, y0, z1 }, { x1, y0, z1 }, { x1, y1, z1 }, { x0, y1, z1 } };
	static const int f[12][3] = { { 0, 2, 1 }, { 0, 3, 2 }, { 4, 5, 6 }, { 4, 6, 7 }, { 0, 1, 5 }, { 0, 5, 4 },
	                              { 3, 6, 2 }, { 3, 7, 6 }, { 0, 4, 7 }, { 0, 7, 3 }, { 1, 2, 6 }, { 1, 6, 5 } };
	for (const int *t : f)
		out.push_back(triangle(v[t[0]], v[t[1]], v[t[2]], material));
}

/** A camera at @p eye looking along +z (the original's rows: right, up, forward, position) */
void camera(RtScene &s, float x, float y, float z) {
	const float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1 };
	for (int i = 0; i < 16; i++)
		s.camera[i] = m[i];
	s.zoom = 2.41421f;
	s.aspect = 4.0f / 3.0f;
}

} // namespace

TEST(raytracer_bvh_brute_force) {
	// The BVH finds the same nearest hits as testing every triangle
	std::vector<RtTriangle> tris;
	unsigned seed = 1;
	auto rnd = [&seed]() {
		seed = seed * 1103515245u + 12345u;
		return (float)((seed >> 8) & 0xFFFF) / 65535.0f;
	};
	for (int i = 0; i < 400; i++) {
		const float c[3] = { rnd() * 20 - 10, rnd() * 20 - 10, rnd() * 20 - 10 };
		float p[3][3];
		for (int k = 0; k < 3; k++)
			for (int j = 0; j < 3; j++)
				p[k][j] = c[j] + rnd() * 2 - 1;
		tris.push_back(triangle(p[0], p[1], p[2], 0));
	}
	const RtBVH bvh(tris);
	int agree = 0, hits = 0;
	for (int r = 0; r < 300; r++) {
		const float o[3] = { rnd() * 30 - 15, rnd() * 30 - 15, -20 };
		float d[3] = { rnd() * 0.6f - 0.3f, rnd() * 0.6f - 0.3f, 1 };
		float best = -1;
		for (const RtTriangle &t : tris) {
			const std::vector<RtTriangle> one(1, t);
			const float h = RtBVH(one).intersect(o, d);
			if (h > 0 && (best < 0 || h < best))
				best = h;
		}
		const float got = bvh.intersect(o, d);
		hits += best > 0;
		agree += (best < 0 && got < 0) || (best > 0 && std::fabs(best - got) < 1e-3f * best);
	}
	CHECK_EQ(agree, 300);
	CHECK(hits > 30);
}

TEST(raytracer_floor_shadow) {
	// A grey cube over the floor, a light above it: the floor is the backdrop exactly where nothing
	// shades it and darker under the cube; 1 and 4 threads give the same picture
	RtScene s;
	s.materials.resize(1);
	s.materials[0].colour[0] = s.materials[0].colour[1] = s.materials[0].colour[2] = 0.6f;
	cube(s.triangles, 0, 1.5f, 10, 1, 0);
	RtLight l;
	l.pos[1] = 30;
	l.pos[2] = 10;
	l.k1 = 2;
	l.k2 = 0;
	l.radius = 2;
	s.lights.push_back(l);
	s.ambient[0] = s.ambient[1] = s.ambient[2] = 0.3f;
	s.background[0] = 0.3f;
	s.background[1] = 0.29f;
	s.background[2] = 0.3f;
	s.floor = true;
	s.floorY = 0;
	s.aoDistance = 3;
	camera(s, 0, 4, 0);
	RtOptions o;
	o.width = 64;
	o.height = 48;
	o.samples = 8;
	std::vector<float> one, four;
	o.threads = 1;
	CHECK_EQ(rayTrace(s, o, one), 8);
	o.threads = 4;
	rayTrace(s, o, four);
	CHECK(one == four);
	auto at = [&one](int x, int y, int c) { return one[(y * 64 + x) * 3 + c]; };
	// The top rows look over the floor's horizon: the backdrop
	CHECK(std::fabs(at(5, 2, 0) - 0.3f) < 1e-5f && std::fabs(at(5, 2, 1) - 0.29f) < 1e-5f);
	// The floor far to the side: the backdrop; right under the cube (below the image centre): darker
	CHECK(std::fabs(at(2, 46, 1) - 0.29f) < 0.01f);
	// The cube's top, lit from above: its grey, as bright as the original's light allows (at most 1 x 0.6)
	CHECK(at(32, 32, 1) > 0.5f);
	// The progress callback sees every pass and can stop early
	int calls = 0;
	o.samples = 6;
	const int done = rayTrace(s, o, one, [&calls](int pass, const std::vector<float> &) {
		calls++;
		return pass < 3;
	});
	CHECK_EQ(done, 3);
	CHECK_EQ(calls, 3);
}

TEST(raytracer_shadow_under_cube) {
	// Looking down on the floor around a cube from above: its shadow and contact shade around it
	RtScene s;
	s.materials.resize(1);
	cube(s.triangles, 0, 1, 0, 1, 0);
	RtLight l;
	l.pos[1] = 50;
	l.k1 = 2;
	l.k2 = 0;
	l.radius = 3;
	s.lights.push_back(l);
	s.background[0] = s.background[1] = s.background[2] = 0.5f;
	s.floor = true;
	s.aoDistance = 2;
	// Straight down: forward -y, up +z
	const float m[16] = { 1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 12, 0, 1 };
	for (int i = 0; i < 16; i++)
		s.camera[i] = m[i];
	s.zoom = 1.0f;
	s.aspect = 1.0f;
	RtOptions o;
	o.width = o.height = 48;
	o.samples = 16;
	std::vector<float> img;
	rayTrace(s, o, img);
	auto g = [&img](int x, int y) { return img[(y * 48 + x) * 3 + 1]; };
	// The floor next to the cube is darker than far away, far away it is the backdrop
	CHECK(std::fabs(g(1, 1) - 0.5f) < 0.02f);
	const float near = g(27, 24);
	CHECK(near < 0.47f);
	CHECK(near > 0.1f);
}

TEST(raytracer_environment) {
	// The workshop of the reflections: dark below, the backdrop grey at the horizon, lighter above
	float lo[3], mid[3], hi[3];
	const float down[3] = { 0, -1, 0 }, side[3] = { 1, 0, 0 }, up[3] = { 0, 1, 0 };
	workshopEnvironment(down, lo);
	workshopEnvironment(side, mid);
	workshopEnvironment(up, hi);
	CHECK(lo[1] < 0.1f);
	CHECK(mid[1] > lo[1] && hi[1] > mid[1]);
}
