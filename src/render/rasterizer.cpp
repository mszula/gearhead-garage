// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>

#include "core/perf.h"
#include "render/rasterizer.h"

namespace Render {

namespace {

constexpr int kSubBits = 4; ///< vertex positions snapped to 1/16 pixel
constexpr int kSub = 1 << kSubBits;

/** [0, 1]; NaN gives 0 */
inline float clamp01(float v) {
	return v > 0.0f ? (v < 1.0f ? v : 1.0f) : 0.0f;
}

/**
 * The texel index of texel coordinate @p f (floor, then repeat or clamp). Near
 * the edges of a triangle seen almost edge-on the perspective division can give
 * huge values: they are reduced before the conversion to int.
 */
inline int texIndex(float f, int size, bool clamp) {
	if (!(f == f))
		return 0; // NaN
	if (clamp)
		return f <= 0.0f ? 0 : (f >= (float)(size - 1) ? size - 1 : (int)f);
	if (f < -1.0e7f || f > 1.0e7f)
		f = std::fmod(f, (float)size);
	const int i = (int)std::floor(f) % size;
	return i < 0 ? i + size : i;
}

inline void texel(const Texture &t, int x, int y, float *out) {
	const std::uint8_t *p = t.rgba + ((std::size_t)y * t.size + x) * 4;
	out[0] = p[0] * (1.0f / 255.0f);
	out[1] = p[1] * (1.0f / 255.0f);
	out[2] = p[2] * (1.0f / 255.0f);
	out[3] = p[3] * (1.0f / 255.0f);
}

/** Sample at texture coordinates (u, v), texel i covering [i, i+1) / size */
inline void sample(const Texture &t, float u, float v, float *out) {
	const float fu = u * t.size, fv = v * t.size;
	if (!t.bilinear) {
		texel(t, texIndex(fu, t.size, t.clampU), texIndex(fv, t.size, t.clampV), out);
		return;
	}
	const float x = fu - 0.5f, y = fv - 0.5f;
	const float x0f = std::floor(x), y0f = std::floor(y);
	const float ax = x - x0f, ay = y - y0f;
	const int xa = texIndex(x0f, t.size, t.clampU), xb = texIndex(x0f + 1.0f, t.size, t.clampU);
	const int ya = texIndex(y0f, t.size, t.clampV), yb = texIndex(y0f + 1.0f, t.size, t.clampV);
	float c00[4], c10[4], c01[4], c11[4];
	texel(t, xa, ya, c00);
	texel(t, xb, ya, c10);
	texel(t, xa, yb, c01);
	texel(t, xb, yb, c11);
	for (int i = 0; i < 4; i++) {
		const float top = c00[i] + (c10[i] - c00[i]) * ax, bottom = c01[i] + (c11[i] - c01[i]) * ax;
		out[i] = top + (bottom - top) * ay;
	}
}

inline float factor(int f, int channel, const float *src, const float *dst) {
	switch (f) {
	case kZero: return 0.0f;
	case kOne: return 1.0f;
	case kSrcColor: return src[channel];
	case kInvSrcColor: return 1.0f - src[channel];
	case kSrcAlpha: return src[3];
	case kInvSrcAlpha: return 1.0f - src[3];
	case kDstColor: return dst[channel];
	case kInvDstColor: return 1.0f - dst[channel];
	case kDstAlpha: return 1.0f;      // the RGB565 frame has no alpha: 1
	case kInvDstAlpha: return 0.0f;
	default: return 1.0f;
	}
}

inline std::uint16_t pack565(float r, float g, float b) {
	const int ri = (int)(clamp01(r) * 255.0f), gi = (int)(clamp01(g) * 255.0f), bi = (int)(clamp01(b) * 255.0f);
	return (std::uint16_t)((ri >> 3) << 11 | (gi >> 2) << 5 | (bi >> 3));
}

inline void unpack565(std::uint16_t c, float *out) {
	const int r = c >> 11, g = (c >> 5) & 63, b = c & 31;
	out[0] = (float)(r << 3 | r >> 2) * (1.0f / 255.0f);
	out[1] = (float)(g << 2 | g >> 4) * (1.0f / 255.0f);
	out[2] = (float)(b << 3 | b >> 2) * (1.0f / 255.0f);
	out[3] = 1.0f;
}

} // namespace

Rasterizer::Rasterizer(int width, int height)
	: _w(width), _h(height), _color((std::size_t)width * height), _depth((std::size_t)width * height, 1.0f) {
	setViewport(0, 0, width, height);
}

void Rasterizer::setViewport(int left, int top, int right, int bottom) {
	_vpLeft = left;
	_vpTop = top;
	_vpRight = right;
	_vpBottom = bottom;
}

void Rasterizer::setProjection(float d, float aspect, float far) {
	_d = d;
	_aspect = aspect;
	_q = 1.0f - d / far;
}

void Rasterizer::clear(float r, float g, float b) {
	std::fill(_color.begin(), _color.end(), pack565(r, g, b));
	std::fill(_depth.begin(), _depth.end(), 1.0f);
}

Rasterizer::ClipVert Rasterizer::toClip(const Vertex &v) const {
	ClipVert c;
	c.x = v.x * _d / _aspect;
	c.y = v.y * _d;
	c.z = (v.z - _d) / _q; // z / w = (1 - d / z) / q
	c.w = v.z;
	c.u = v.u;
	c.v = v.v;
	c.r = v.r;
	c.g = v.g;
	c.b = v.b;
	c.a = v.a;
	return c;
}

void Rasterizer::drawTriangle(const Vertex &a, const Vertex &b, const Vertex &c, const DrawState &state) {
	if (_vpRight <= _vpLeft || _vpBottom <= _vpTop)
		return;
	// Clip against the six planes of the view volume (Sutherland-Hodgman)
	ClipVert buf[2][12];
	int n = 3;
	buf[0][0] = toClip(a);
	buf[0][1] = toClip(b);
	buf[0][2] = toClip(c);
	int cur = 0;
	for (int plane = 0; plane < 6 && n >= 3; plane++) {
		auto dist = [plane](const ClipVert &v) {
			switch (plane) {
			case 0: return v.w + v.x;
			case 1: return v.w - v.x;
			case 2: return v.w + v.y;
			case 3: return v.w - v.y;
			case 4: return v.z;
			default: return v.w - v.z;
			}
		};
		bool allIn = true;
		for (int i = 0; i < n && allIn; i++)
			allIn = dist(buf[cur][i]) >= 0.0f;
		if (allIn)
			continue;
		const ClipVert *in = buf[cur];
		ClipVert *out = buf[cur ^ 1];
		int m = 0;
		for (int i = 0; i < n; i++) {
			const ClipVert &p = in[i], &q = in[(i + 1) % n];
			const float dp = dist(p), dq = dist(q);
			if (dp >= 0.0f)
				out[m++] = p;
			if ((dp >= 0.0f) != (dq >= 0.0f) && m < 12) {
				const float t = dp / (dp - dq);
				ClipVert r;
				r.x = p.x + (q.x - p.x) * t;
				r.y = p.y + (q.y - p.y) * t;
				r.z = p.z + (q.z - p.z) * t;
				r.w = p.w + (q.w - p.w) * t;
				r.u = p.u + (q.u - p.u) * t;
				r.v = p.v + (q.v - p.v) * t;
				r.r = p.r + (q.r - p.r) * t;
				r.g = p.g + (q.g - p.g) * t;
				r.b = p.b + (q.b - p.b) * t;
				r.a = p.a + (q.a - p.a) * t;
				out[m++] = r;
			}
		}
		n = m;
		cur ^= 1;
	}
	if (n < 3)
		return;

	// To the viewport (y down), as a fan
	const float vw = (float)(_vpRight - _vpLeft), vh = (float)(_vpBottom - _vpTop);
	ScreenVert s[12];
	for (int i = 0; i < n; i++) {
		const ClipVert &v = buf[cur][i];
		const float iw = 1.0f / v.w;
		ScreenVert &o = s[i];
		o.x = _vpLeft + (v.x * iw + 1.0f) * 0.5f * vw;
		o.y = _vpTop + (1.0f - v.y * iw) * 0.5f * vh;
		o.z = v.z * iw;
		o.invW = iw;
		o.uw = v.u * iw;
		o.vw = v.v * iw;
		o.r = v.r;
		o.g = v.g;
		o.b = v.b;
		o.a = v.a;
	}
	for (int i = 1; i + 1 < n; i++)
		rasterize(s[0], s[i], s[i + 1], state);
}

void Rasterizer::rasterize(const ScreenVert &a, const ScreenVert &b0, const ScreenVert &c0, const DrawState &state) {
	// Fixed-point vertex positions
	auto fx = [](float v) { return (std::int64_t)std::lround(v * kSub); };
	std::int64_t x0 = fx(a.x), y0 = fx(a.y), x1 = fx(b0.x), y1 = fx(b0.y), x2 = fx(c0.x), y2 = fx(c0.y);
	const ScreenVert *pb = &b0, *pc = &c0;
	std::int64_t area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
	if (area == 0)
		return;
	if (area < 0) {
		std::swap(x1, x2);
		std::swap(y1, y2);
		std::swap(pb, pc);
		area = -area;
	}
	const ScreenVert &b = *pb, &c = *pc;

	int minX = (int)(std::min(x0, std::min(x1, x2)) >> kSubBits);
	int maxX = (int)((std::max(x0, std::max(x1, x2)) + kSub - 1) >> kSubBits);
	int minY = (int)(std::min(y0, std::min(y1, y2)) >> kSubBits);
	int maxY = (int)((std::max(y0, std::max(y1, y2)) + kSub - 1) >> kSubBits);
	minX = std::max(minX, std::max(_vpLeft, 0));
	minY = std::max(minY, std::max(_vpTop, 0));
	maxX = std::min(maxX, std::min(_vpRight, _w) - 1);
	maxY = std::min(maxY, std::min(_vpBottom, _h) - 1);
	if (minX > maxX || minY > maxY)
		return;

	// Edge functions E(p) = (B - A) x (p - A), inside >= 0; the bias leaves out
	// the pixels exactly on edges that are not top or left edges
	struct Edge {
		std::int64_t a, b, c; ///< E = a * x + b * y + c (x, y in sub-pixels)
		std::int64_t bias;
	};
	auto makeEdge = [](std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by) {
		Edge e;
		const std::int64_t dx = bx - ax, dy = by - ay;
		e.a = -dy;
		e.b = dx;
		e.c = dy * ax - dx * ay;
		const bool topLeft = dy < 0 || (dy == 0 && dx > 0);
		e.bias = topLeft ? 0 : -1;
		return e;
	};
	const Edge e0 = makeEdge(x1, y1, x2, y2); // opposite vertex a
	const Edge e1 = makeEdge(x2, y2, x0, y0); // opposite vertex b
	const Edge e2 = makeEdge(x0, y0, x1, y1); // opposite vertex c

	// Attribute planes over the pixel grid, from the snapped positions
	const float fx0 = x0 / (float)kSub, fy0 = y0 / (float)kSub;
	const float fx1 = x1 / (float)kSub, fy1 = y1 / (float)kSub;
	const float fx2 = x2 / (float)kSub, fy2 = y2 / (float)kSub;
	const float det = (fx1 - fx0) * (fy2 - fy0) - (fx2 - fx0) * (fy1 - fy0);
	const float idet = 1.0f / det;
	struct Plane {
		float dx, dy, c;
		float at(float x, float y) const { return c + dx * x + dy * y; }
	};
	auto plane = [&](float v0, float v1, float v2) {
		Plane p;
		p.dx = ((v1 - v0) * (fy2 - fy0) - (v2 - v0) * (fy1 - fy0)) * idet;
		p.dy = ((v2 - v0) * (fx1 - fx0) - (v1 - v0) * (fx2 - fx0)) * idet;
		p.c = v0 - p.dx * fx0 - p.dy * fy0;
		return p;
	};
	const Plane pz = plane(a.z, b.z, c.z);
	const Plane pw = plane(a.invW, b.invW, c.invW);
	const Plane pu = plane(a.uw, b.uw, c.uw);
	const Plane pv = plane(a.vw, b.vw, c.vw);
	const Plane pr = plane(a.r, b.r, c.r);
	const Plane pg = plane(a.g, b.g, c.g);
	const Plane pbl = plane(a.b, b.b, c.b);
	const Plane pa = plane(a.a, b.a, c.a);

	const Texture *tex = state.texture && state.texture->size > 0 && state.texture->rgba ? state.texture : nullptr;
	const bool blend = !(state.blendSrc == kOne && state.blendDst == kZero);
	std::uint64_t covered = 0, drawn = 0;

	for (int y = minY; y <= maxY; y++) {
		const std::int64_t py = (std::int64_t)y * kSub + kSub / 2;
		std::int64_t px = (std::int64_t)minX * kSub + kSub / 2;
		std::int64_t w0 = e0.a * px + e0.b * py + e0.c + e0.bias;
		std::int64_t w1 = e1.a * px + e1.b * py + e1.c + e1.bias;
		std::int64_t w2 = e2.a * px + e2.b * py + e2.c + e2.bias;
		const std::int64_t s0 = e0.a * kSub, s1 = e1.a * kSub, s2 = e2.a * kSub;
		const float cy = y + 0.5f;
		std::uint16_t *crow = &_color[(std::size_t)y * _w];
		float *zrow = &_depth[(std::size_t)y * _w];
		for (int x = minX; x <= maxX; x++, w0 += s0, w1 += s1, w2 += s2) {
			if ((w0 | w1 | w2) < 0)
				continue;
			covered++;
			const float cx = x + 0.5f;
			const float z = pz.at(cx, cy);
			if (state.depthTest && z > zrow[x])
				continue;
			float col[4] = { clamp01(pr.at(cx, cy)), clamp01(pg.at(cx, cy)), clamp01(pbl.at(cx, cy)), clamp01(pa.at(cx, cy)) };
			if (tex) {
				const float iw = 1.0f / pw.at(cx, cy);
				float t[4];
				sample(*tex, pu.at(cx, cy) * iw, pv.at(cx, cy) * iw, t);
				for (int i = 0; i < 4; i++)
					col[i] *= t[i];
			}
			if (blend) {
				float dst[4];
				unpack565(crow[x], dst);
				float out[3];
				for (int i = 0; i < 3; i++)
					out[i] = col[i] * factor(state.blendSrc, i, col, dst) + dst[i] * factor(state.blendDst, i, col, dst);
				crow[x] = pack565(out[0], out[1], out[2]);
			} else {
				crow[x] = pack565(col[0], col[1], col[2]);
			}
			if (state.depthWrite)
				zrow[x] = z;
			drawn++;
		}
	}
	Core::Perf &perf = Core::perf();
	perf.triangles++;
	perf.pixelsCovered += covered;
	perf.pixelsDrawn += drawn;
}

} // namespace Render
