// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <thread>

#include "core/types.h"
#include "render/raytracer.h"

namespace Render {

namespace {

struct V3 {
	float x, y, z;
	V3() : x(0), y(0), z(0) {}
	V3(float a, float b, float c) : x(a), y(b), z(c) {}
	explicit V3(const float *p) : x(p[0]), y(p[1]), z(p[2]) {}
	V3 operator+(const V3 &o) const { return V3(x + o.x, y + o.y, z + o.z); }
	V3 operator-(const V3 &o) const { return V3(x - o.x, y - o.y, z - o.z); }
	V3 operator*(float s) const { return V3(x * s, y * s, z * s); }
	V3 operator-() const { return V3(-x, -y, -z); }
	V3 mul(const V3 &o) const { return V3(x * o.x, y * o.y, z * o.z); }
	float dot(const V3 &o) const { return x * o.x + y * o.y + z * o.z; }
	V3 cross(const V3 &o) const { return V3(y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x); }
	float length() const { return std::sqrt(dot(*this)); }
	V3 normalized() const {
		const float l = length();
		return l > 0.0f ? *this * (1.0f / l) : *this;
	}
	float operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
};

inline V3 vmin(const V3 &a, const V3 &b) { return V3(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)); }
inline V3 vmax(const V3 &a, const V3 &b) { return V3(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)); }

/** lowbias32 (Chris Wellons): a well mixed 32-bit hash */
inline std::uint32_t hash32(std::uint32_t x) {
	x ^= x >> 16;
	x *= 0x7feb352dU;
	x ^= x >> 15;
	x *= 0x846ca68bU;
	x ^= x >> 16;
	return x;
}

inline float toUnit(std::uint32_t h) {
	return (float)(h >> 8) * (1.0f / 16777216.0f);
}

float radicalInverse(int base, std::uint32_t i) {
	const float inv = 1.0f / (float)base;
	float f = inv, r = 0.0f;
	while (i) {
		r += f * (float)(i % (std::uint32_t)base);
		i /= (std::uint32_t)base;
		f *= inv;
	}
	return r;
}

/**
 * The sample values of a pixel: a Halton sequence over the samples, each dimension shifted by a
 * hash of the pixel (Cranley-Patterson), so that neighbours do not repeat each other
 */
class Sampler {
public:
	Sampler(int x, int y, int sample) : _seed(hash32((std::uint32_t)x * 1973u + hash32((std::uint32_t)y * 9277u))), _sample(sample) {}
	float get(int dim) const {
		static const int kBases[16] = { 2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53 };
		const float shift = toUnit(hash32(_seed + (std::uint32_t)dim * 0x9e3779b9U));
		const float h = dim < 16 ? radicalInverse(kBases[dim], (std::uint32_t)_sample + 1) : toUnit(hash32(_seed ^ hash32((std::uint32_t)(dim * 7919 + _sample))));
		const float v = h + shift;
		return v >= 1.0f ? v - 1.0f : v;
	}

private:
	std::uint32_t _seed;
	int _sample;
};

/** A direction around @p n, cosine weighted, from two values in [0, 1) */
V3 cosineDirection(const V3 &n, float u1, float u2) {
	const float r = std::sqrt(u1), phi = 6.2831853f * u2;
	const V3 t = std::fabs(n.x) > 0.5f ? V3(0, 1, 0).cross(n).normalized() : V3(1, 0, 0).cross(n).normalized();
	const V3 b = n.cross(t);
	return (t * (r * std::cos(phi)) + b * (r * std::sin(phi)) + n * std::sqrt(std::max(0.0f, 1.0f - u1))).normalized();
}

/** A point on the disc of radius @p r around @p c facing @p towards */
V3 discPoint(const V3 &c, const V3 &towards, float r, float u1, float u2) {
	const V3 n = towards.normalized();
	const V3 t = std::fabs(n.x) > 0.5f ? V3(0, 1, 0).cross(n).normalized() : V3(1, 0, 0).cross(n).normalized();
	const V3 b = n.cross(t);
	const float rr = r * std::sqrt(u1), phi = 6.2831853f * u2;
	return c + t * (rr * std::cos(phi)) + b * (rr * std::sin(phi));
}

/** A texel, bilinear or nearest, wrapped or clamped like the rasteriser (texel centres at +0.5) */
void sampleTexture(const Texture &t, float u, float v, float out[4]) {
	const int n = t.size;
	auto wrap = [n](int i, bool clamp) {
		if (clamp)
			return i < 0 ? 0 : (i >= n ? n - 1 : i);
		i %= n;
		return i < 0 ? i + n : i;
	};
	const float fu = u * (float)n, fv = v * (float)n;
	if (!(fu == fu) || !(fv == fv) || std::fabs(fu) > 1.0e7f || std::fabs(fv) > 1.0e7f) {
		out[0] = out[1] = out[2] = out[3] = 1.0f;
		return;
	}
	auto texel = [&](int x, int y, float w, float *acc) {
		const std::uint8_t *p = t.rgba + ((std::size_t)wrap(y, t.clampV) * n + wrap(x, t.clampU)) * 4;
		for (int i = 0; i < 4; i++)
			acc[i] += w * p[i] * (1.0f / 255.0f);
	};
	out[0] = out[1] = out[2] = out[3] = 0.0f;
	if (!t.bilinear) {
		texel((int)std::floor(fu), (int)std::floor(fv), 1.0f, out);
		return;
	}
	const float x = fu - 0.5f, y = fv - 0.5f;
	const int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
	const float ax = x - (float)x0, ay = y - (float)y0;
	texel(x0, y0, (1 - ax) * (1 - ay), out);
	texel(x0 + 1, y0, ax * (1 - ay), out);
	texel(x0, y0 + 1, (1 - ax) * ay, out);
	texel(x0 + 1, y0 + 1, ax * ay, out);
}

/** A triangle as the intersection test wants it */
struct HitTri {
	V3 a, e1, e2;
};

struct Node {
	V3 lo, hi;
	int first = 0, count = 0; ///< count > 0: a leaf of triangles first..; else children first, first + 1
};

struct Hit {
	float t = -1.0f, u = 0.0f, v = 0.0f;
	int tri = -1; ///< scene index
};

} // namespace

void workshopEnvironment(const float dir[3], float out[3]) {
	// As the GLSL of lighting=enhanced (render/gles2): a dark floor, the grey backdrop, a lighter
	// ceiling with two strip lights along the car
	auto smoothstep = [](float e0, float e1, float x) {
		const float t = std::min(1.0f, std::max(0.0f, (x - e0) / (e1 - e0)));
		return t * t * (3.0f - 2.0f * t);
	};
	const float y = dir[1];
	const float a = smoothstep(-0.30f, 0.05f, y), b = smoothstep(0.30f, 0.70f, y);
	const float strips = smoothstep(0.72f, 0.88f, y) * (1.0f - smoothstep(0.06f, 0.16f, std::fabs(std::fabs(dir[0]) - 0.30f)));
	const float lo[3] = { 0.07f, 0.07f, 0.08f }, mid[3] = { 0.30f, 0.29f, 0.30f }, hi[3] = { 0.45f, 0.45f, 0.47f };
	for (int i = 0; i < 3; i++) {
		const float c = lo[i] + (mid[i] - lo[i]) * a;
		out[i] = c + (hi[i] - c) * b + 0.8f * strips;
	}
}

struct RtBVH::Impl {
	std::vector<HitTri> tris;   ///< in the order of the leaves
	std::vector<int> index;     ///< leaf order -> scene triangle
	std::vector<Node> nodes;

	struct Ref {
		V3 lo, hi, c;
		int tri;
	};

	explicit Impl(const std::vector<RtTriangle> &scene) {
		std::vector<Ref> refs(scene.size());
		for (std::size_t i = 0; i < scene.size(); i++) {
			const V3 a(scene[i].v[0].p), b(scene[i].v[1].p), c(scene[i].v[2].p);
			refs[i].lo = vmin(a, vmin(b, c));
			refs[i].hi = vmax(a, vmax(b, c));
			refs[i].c = (refs[i].lo + refs[i].hi) * 0.5f;
			refs[i].tri = (int)i;
		}
		nodes.reserve(scene.size() * 2 + 1);
		nodes.push_back(Node());
		if (!refs.empty())
			build(0, refs, 0, (int)refs.size());
		tris.resize(refs.size());
		index.resize(refs.size());
		for (std::size_t i = 0; i < refs.size(); i++) {
			const RtTriangle &t = scene[refs[i].tri];
			const V3 a(t.v[0].p), b(t.v[1].p), c(t.v[2].p);
			tris[i] = HitTri{ a, b - a, c - a };
			index[i] = refs[i].tri;
		}
	}

	/** Binned SAH over the centroids (12 bins an axis), leaves of up to 4 triangles */
	void build(int node, std::vector<Ref> &refs, int first, int count) {
		V3 lo = refs[first].lo, hi = refs[first].hi, clo = refs[first].c, chi = refs[first].c;
		for (int i = first + 1; i < first + count; i++) {
			lo = vmin(lo, refs[i].lo);
			hi = vmax(hi, refs[i].hi);
			clo = vmin(clo, refs[i].c);
			chi = vmax(chi, refs[i].c);
		}
		nodes[node].lo = lo;
		nodes[node].hi = hi;
		if (count <= 4) {
			nodes[node].first = first;
			nodes[node].count = count;
			return;
		}
		auto area = [](const V3 &a, const V3 &b) {
			const V3 d = b - a;
			return d.x * d.y + d.y * d.z + d.z * d.x;
		};
		constexpr int kBins = 12;
		int bestAxis = -1, bestBin = 0;
		float bestCost = (float)count * area(lo, hi);
		for (int axis = 0; axis < 3; axis++) {
			const float extent = chi[axis] - clo[axis];
			if (extent <= 0.0f)
				continue;
			int n[kBins] = {};
			V3 blo[kBins], bhi[kBins];
			for (int i = first; i < first + count; i++) {
				const int b = std::min(kBins - 1, (int)((refs[i].c[axis] - clo[axis]) / extent * kBins));
				blo[b] = n[b] ? vmin(blo[b], refs[i].lo) : refs[i].lo;
				bhi[b] = n[b] ? vmax(bhi[b], refs[i].hi) : refs[i].hi;
				n[b]++;
			}
			// Sweep: the cost of each split between bins
			float rightArea[kBins] = {};
			int rightCount[kBins] = {};
			V3 rlo, rhi;
			int rn = 0;
			for (int b = kBins - 1; b > 0; b--) {
				if (n[b]) {
					rlo = rn ? vmin(rlo, blo[b]) : blo[b];
					rhi = rn ? vmax(rhi, bhi[b]) : bhi[b];
					rn += n[b];
				}
				rightArea[b] = rn ? area(rlo, rhi) : 0.0f;
				rightCount[b] = rn;
			}
			V3 llo, lhi;
			int ln = 0;
			for (int b = 0; b < kBins - 1; b++) {
				if (n[b]) {
					llo = ln ? vmin(llo, blo[b]) : blo[b];
					lhi = ln ? vmax(lhi, bhi[b]) : bhi[b];
					ln += n[b];
				}
				if (!ln || !rightCount[b + 1])
					continue;
				const float cost = (float)ln * area(llo, lhi) + (float)rightCount[b + 1] * rightArea[b + 1];
				if (cost < bestCost) {
					bestCost = cost;
					bestAxis = axis;
					bestBin = b;
				}
			}
		}
		int mid;
		if (bestAxis >= 0) {
			const float extent = chi[bestAxis] - clo[bestAxis];
			Ref *m = std::partition(&refs[first], &refs[first] + count, [&](const Ref &r) {
				return std::min(kBins - 1, (int)((r.c[bestAxis] - clo[bestAxis]) / extent * kBins)) <= bestBin;
			});
			mid = (int)(m - &refs[0]);
		} else if (count <= 16) {
			nodes[node].first = first;
			nodes[node].count = count;
			return;
		} else {
			mid = first + count / 2; // all centroids at one place: just halve
		}
		if (mid <= first || mid >= first + count)
			mid = first + count / 2;
		const int child = (int)nodes.size();
		nodes.push_back(Node());
		nodes.push_back(Node());
		nodes[node].first = child;
		nodes[node].count = 0;
		build(child, refs, first, mid - first);
		build(child + 1, refs, mid, first + count - mid);
	}

	static bool box(const Node &n, const V3 &o, const V3 &inv, float tMax) {
		float t0 = 0.0f, t1 = tMax;
		for (int a = 0; a < 3; a++) {
			float tn = (n.lo[a] - o[a]) * inv[a], tf = (n.hi[a] - o[a]) * inv[a];
			if (tn > tf)
				std::swap(tn, tf);
			t0 = tn > t0 ? tn : t0;
			t1 = tf < t1 ? tf : t1;
			if (t0 > t1)
				return false;
		}
		return true;
	}

	/** Möller-Trumbore: t (and u, v) of a hit closer than tMax, else -1 */
	static float triangle(const HitTri &t, const V3 &o, const V3 &d, float tMax, float &u, float &v) {
		const V3 p = d.cross(t.e2);
		const float det = t.e1.dot(p);
		if (std::fabs(det) < 1.0e-12f)
			return -1.0f;
		const float inv = 1.0f / det;
		const V3 s = o - t.a;
		u = s.dot(p) * inv;
		if (u < 0.0f || u > 1.0f)
			return -1.0f;
		const V3 q = s.cross(t.e1);
		v = d.dot(q) * inv;
		if (v < 0.0f || u + v > 1.0f)
			return -1.0f;
		const float h = t.e2.dot(q) * inv;
		return h > 1.0e-4f && h < tMax ? h : -1.0f;
	}

	/**
	 * Every hit closer than @p tMax, nearest first among the boxes: @p accept(scene triangle, t,
	 * u, v) says whether it counts (and returns false to stop the search, any-hit)
	 */
	template<class F>
	void traverse(const V3 &o, const V3 &d, float &tMax, F &&accept) const {
		if (tris.empty())
			return;
		const V3 inv(1.0f / (d.x != 0.0f ? d.x : 1e-30f), 1.0f / (d.y != 0.0f ? d.y : 1e-30f), 1.0f / (d.z != 0.0f ? d.z : 1e-30f));
		int stack[64];
		int sp = 0;
		stack[sp++] = 0;
		while (sp) {
			const Node &n = nodes[stack[--sp]];
			if (!box(n, o, inv, tMax))
				continue;
			if (n.count) {
				for (int i = n.first; i < n.first + n.count; i++) {
					float u, v;
					const float t = triangle(tris[i], o, d, tMax, u, v);
					if (t > 0.0f && !accept(index[i], t, u, v))
						return;
				}
				continue;
			}
			// The nearer child last on the stack (looked at first)
			const int a = n.first, b = n.first + 1;
			const bool aFirst = d[0] * (nodes[b].lo.x + nodes[b].hi.x - nodes[a].lo.x - nodes[a].hi.x) +
			                    d[1] * (nodes[b].lo.y + nodes[b].hi.y - nodes[a].lo.y - nodes[a].hi.y) +
			                    d[2] * (nodes[b].lo.z + nodes[b].hi.z - nodes[a].lo.z - nodes[a].hi.z) > 0.0f;
			if (sp + 2 > 64) {
				stack[sp++] = a; // too deep for the stack (never with these scenes): no ordering
				continue;
			}
			stack[sp++] = aFirst ? b : a;
			stack[sp++] = aFirst ? a : b;
		}
	}
};

RtBVH::RtBVH(const std::vector<RtTriangle> &triangles) : _impl(new Impl(triangles)) {
}

RtBVH::~RtBVH() {
	delete _impl;
}

float RtBVH::intersect(const float origin[3], const float dir[3], int *triangle) const {
	float tMax = 1.0e30f;
	Hit best;
	_impl->traverse(V3(origin), V3(dir), tMax, [&](int tri, float t, float u, float v) {
		best.t = t;
		best.tri = tri;
		best.u = u;
		best.v = v;
		tMax = t;
		return true;
	});
	if (triangle)
		*triangle = best.tri;
	return best.t;
}

/** The shading of one picture */
class RtRenderer {
public:
	RtRenderer(const RtScene &scene, const RtOptions &options) : _s(scene), _o(options), _bvh(scene.triangles) {
		const float *m = scene.camera;
		_right = V3(m[0], m[1], m[2]);
		_up = V3(m[4], m[5], m[6]);
		_fwd = V3(m[8], m[9], m[10]);
		_eye = V3(m[12], m[13], m[14]);
	}

	/** One sample of a pixel */
	V3 pixel(int x, int y, int sample) const {
		const Sampler s(x, y, sample);
		const float px = ((float)x + s.get(0)) / (float)_o.width * 2.0f - 1.0f;
		const float py = 1.0f - ((float)y + s.get(1)) / (float)_o.height * 2.0f;
		const V3 d = (_right * (px * _s.aspect / _s.zoom) + _up * (py / _s.zoom) + _fwd).normalized();
		return trace(_eye, d, s, 0, true);
	}

private:
	/** The nearest surface the original would draw (one-sided polygons seen from behind are not there) */
	Hit nearest(const V3 &o, const V3 &d) const {
		float tMax = 1.0e30f;
		Hit best;
		_bvh._impl->traverse(o, d, tMax, [&](int tri, float t, float u, float v) {
			const RtTriangle &tr = _s.triangles[tri];
			if (!_s.materials[tr.material].twoSided && V3(tr.normal).dot(d) >= 0.0f)
				return true;
			best.t = t;
			best.u = u;
			best.v = v;
			best.tri = tri;
			tMax = t;
			return true;
		});
		return best;
	}

	/** How much light gets from @p o along @p d over @p dist: glass lets some through, glows cast no shadow */
	float transmission(const V3 &o, const V3 &d, float dist) const {
		float tMax = dist, through = 1.0f;
		_bvh._impl->traverse(o, d, tMax, [&](int tri, float, float, float) {
			const RtMaterial &m = _s.materials[_s.triangles[tri].material];
			if (m.additive)
				return true;
			through *= m.blend && m.opacity < 1.0f ? 1.0f - m.opacity : 0.0f;
			return through > 0.001f;
		});
		return through;
	}

	/** Light @p i seen from @p p: towards a point of it (its sphere: soft shadows), the distance there, and how much gets through */
	float visibility(const RtLight &l, const V3 &p, const V3 &n, const Sampler &s, int dim) const {
		if (l.directional) {
			V3 dir = V3(l.dir).normalized();
			if (l.radius > 0.0f) // an angle, in radians
				dir = (discPoint(dir, dir, l.radius, s.get(dim), s.get(dim + 1))).normalized();
			return transmission(p + n * 1.0e-3f, dir, 1.0e6f);
		}
		const V3 at = l.radius > 0.0f ? discPoint(V3(l.pos), V3(l.pos) - p, l.radius, s.get(dim), s.get(dim + 1)) : V3(l.pos);
		const V3 to = at - p;
		const float len = to.length();
		return len > 0.0f ? transmission(p + n * 1.0e-3f, to * (1.0f / len), len) : 1.0f;
	}

	/** The lights (the original's model) at @p p with normal @p n, shadowed; the first one's direction and visibility */
	V3 direct(const V3 &p, const V3 &n, const Sampler &s, int dim, V3 &keyDir, float &keyVis) const {
		V3 lit;
		keyDir = V3(0, 1, 0);
		keyVis = 0.0f;
		for (std::size_t i = 0; i < _s.lights.size(); i++) {
			const RtLight &l = _s.lights[i];
			const V3 L = l.directional ? V3(l.dir) : V3(l.pos) - p;
			float f;
			if (l.directional) {
				f = n.dot(L);
			} else {
				const float d = n.dot(L), len = L.length();
				f = len > 0.0f && d >= 0.0f ? (l.k1 / len - l.k2) * d : 0.0f;
			}
			if (i == 0)
				keyDir = L.normalized();
			if (f <= 0.0f)
				continue;
			const float vis = visibility(l, p, n, s, dim);
			lit = lit + V3(l.colour) * (f * vis);
			if (i == 0)
				keyVis = vis;
		}
		return lit;
	}

	/** 1 where the hemisphere around @p n is open within the ambient occlusion distance, 0 where not (a sample of it) */
	float ambientOcclusion(const V3 &p, const V3 &n, const Sampler &s, int dim) const {
		if (_s.aoDistance <= 0.0f)
			return 1.0f;
		return transmission(p + n * 1.0e-3f, cosineDirection(n, s.get(dim), s.get(dim + 1)), _s.aoDistance);
	}

	V3 environment(const V3 &d) const {
		float env[3];
		const float dir[3] = { d.x, d.y, d.z };
		workshopEnvironment(dir, env);
		return V3(env);
	}

	/**
	 * The colour seen along a ray. @p primary: the camera's (also through glass), which see the
	 * floor and the backdrop; the others (reflections) see the workshop.
	 */
	V3 trace(const V3 &o, const V3 &d, const Sampler &s, int depth, bool primary) const {
		const Hit h = nearest(o, d);
		const float tFloor = primary && _s.floor && d.y < 0.0f ? (_s.floorY - o.y) / d.y : -1.0f;
		if (tFloor > 0.0f && (h.tri < 0 || tFloor < h.t))
			return floorColour(o + d * tFloor, d, s, depth);
		if (h.tri < 0)
			return primary ? V3(_s.background) : environment(d);
		return shade(h, o, d, s, depth, primary);
	}

	V3 shade(const Hit &h, const V3 &o, const V3 &d, const Sampler &s, int depth, bool primary) const {
		const RtTriangle &tr = _s.triangles[h.tri];
		const RtMaterial &m = _s.materials[tr.material];
		const float w0 = 1.0f - h.u - h.v, w1 = h.u, w2 = h.v;
		const RtVertex &a = tr.v[0], &b = tr.v[1], &c = tr.v[2];
		const V3 p = o + d * h.t;
		V3 face(tr.normal);
		if (face.dot(d) > 0.0f)
			face = -face; // a two-sided polygon from behind
		V3 n = m.flat ? face : (V3(a.n) * w0 + V3(b.n) * w1 + V3(c.n) * w2).normalized();
		if (n.dot(d) > 0.0f)
			n = m.flat ? face : -n;
		if (n.dot(d) > 0.0f)
			n = face;
		float texel[4] = { 1, 1, 1, 1 };
		if (m.texture && m.texture->rgba && m.texture->size > 0)
			sampleTexture(*m.texture, a.uv[0] * w0 + b.uv[0] * w1 + c.uv[0] * w2, a.uv[1] * w0 + b.uv[1] * w1 + c.uv[1] * w2, texel);
		const V3 albedo = V3(m.colour).mul(V3(texel[0], texel[1], texel[2]));
		const V3 added = V3(a.c) * w0 + V3(b.c) * w1 + V3(c.c) * w2;
		float alpha = 1.0f;
		if (m.blend) {
			alpha = m.opacity * texel[3];
			if (m.vertexAlpha)
				alpha *= a.alpha * w0 + b.alpha * w1 + c.alpha * w2;
		}
		const int dim = 2 + depth * 8;
		V3 colour;
		if (m.emissive) {
			colour = albedo.mul(added);
		} else {
			// The original's light: the vertex colour, the ambient (occluded here), the lights (shadowed here); at most 1
			V3 keyDir;
			float keyVis;
			const V3 lights = direct(p, n, s, dim, keyDir, keyVis);
			const V3 lit = added + V3(_s.ambient) * ambientOcclusion(p, n, s, dim + 2) + lights;
			colour = V3(std::min(lit.x, 1.0f), std::min(lit.y, 1.0f), std::min(lit.z, 1.0f)).mul(albedo);
			const V3 view = -d;
			if (m.gloss) {
				// The gloss layer as the original computes it (lighting=enhanced: the same per pixel)
				const float g = std::min(std::pow(std::max(0.0f, n.dot(keyDir)), 15.0f) * 0.55f, 0.99f) * keyVis;
				colour = colour + V3(g, g, g);
			}
			if (m.reflect > 0.0f) {
				const float hl = std::pow(std::max(0.0f, n.dot((keyDir + view).normalized())), 64.0f) * (0.22f + 0.4f * m.metal) * keyVis;
				const float fresnel = m.reflect + (1.0f - m.reflect) * std::pow(1.0f - std::max(0.0f, n.dot(view)), 5.0f);
				const V3 r = (d - n * (2.0f * n.dot(d))).normalized();
				const V3 refl = depth < _o.depth ? trace(p + n * 1.0e-3f, r, s, depth + 1, false) : environment(r);
				colour = colour + V3(hl, hl, hl) + refl.mul(V3(1, 1, 1) * (1.0f - m.metal) + albedo * m.metal) * fresnel;
			}
		}
		// Glass and glows: what is behind shows through
		if (m.additive || alpha < 0.999f) {
			const V3 behind = depth < _o.depth + 2 ? trace(p + d * 1.0e-3f, d, s, depth + 1, primary) : V3(_s.background);
			colour = m.additive ? colour + behind : colour * alpha + behind * (1.0f - alpha);
		}
		return colour;
	}

	/** The floor: the backdrop, darker where the car keeps the light and the sky away, and a faint reflection of the car */
	V3 floorColour(const V3 &p, const V3 &d, const Sampler &s, int depth) const {
		const V3 up(0, 1, 0);
		const int dim = 2 + depth * 8;
		const float lightShade = _s.lights.empty() ? 0.0f : 1.0f - visibility(_s.lights[0], p, up, s, dim);
		const float sky = ambientOcclusion(p, up, s, dim + 2);
		const float dark = std::min(1.0f, 0.45f * lightShade + 0.55f * (1.0f - sky));
		V3 colour = V3(_s.background) * (1.0f - 0.7f * dark);
		if (depth < _o.depth) {
			// Only the car is reflected: elsewhere the backdrop stays as the original clears it
			const V3 r(d.x, -d.y, d.z);
			const Hit h = nearest(p + up * 1.0e-3f, r);
			if (h.tri >= 0) {
				// Fainter where the floor is seen from above and farther from what it reflects (a
				// polished floor, not a mirror)
				const float fade = _s.aoDistance > 0.0f ? std::max(0.0f, 1.0f - h.t / (3.0f * _s.aoDistance)) : 1.0f;
				const float k = (0.03f + 0.06f * (1.0f + d.y) * (1.0f + d.y)) * fade;
				if (k > 0.0f)
					colour = colour * (1.0f - k) + shade(h, p + up * 1.0e-3f, r, s, depth + 1, false) * k;
			}
		}
		return colour;
	}

	const RtScene &_s;
	const RtOptions &_o;
	RtBVH _bvh;
	V3 _right, _up, _fwd, _eye;
};

int rayTrace(const RtScene &scene, const RtOptions &options, std::vector<float> &rgb,
             const std::function<bool(int, const std::vector<float> &)> &progress) {
	const int w = options.width, h = options.height;
	rgb.assign((std::size_t)w * h * 3, 0.0f);
	if (w <= 0 || h <= 0)
		return 0;
	RtRenderer renderer(scene, options);
	std::vector<float> sum((std::size_t)w * h * 3, 0.0f);
	int threads = options.threads > 0 ? options.threads : (int)std::thread::hardware_concurrency();
	threads = Core::kThreads ? std::max(1, std::min(64, threads)) : 1;
	int passes = 0;
	for (int pass = 0; pass < std::max(1, options.samples); pass++) {
		std::atomic<int> nextRow(0);
		auto work = [&]() {
			for (int y = nextRow++; y < h; y = nextRow++)
				for (int x = 0; x < w; x++) {
					const V3 c = renderer.pixel(x, y, pass);
					float *o = &sum[((std::size_t)y * w + x) * 3];
					o[0] += c.x;
					o[1] += c.y;
					o[2] += c.z;
				}
		};
		std::vector<std::thread> pool;
		for (int t = 1; t < threads; t++)
			pool.emplace_back(work);
		work();
		for (std::thread &t : pool)
			t.join();
		passes = pass + 1;
		const float k = 1.0f / (float)passes;
		for (std::size_t i = 0; i < sum.size(); i++)
			rgb[i] = std::min(1.0f, std::max(0.0f, sum[i] * k));
		if (progress && !progress(passes, rgb))
			break;
	}
	return passes;
}

} // namespace Render
