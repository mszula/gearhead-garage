// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

#include "core/perf.h"
#include "core/types.h"
#include "render/rasterizer.h"

namespace Render {

namespace {

constexpr int kSubBits = 4; ///< vertex positions snapped to 1/16 pixel
constexpr int kSub = 1 << kSubBits;
#ifndef GHG_RASTER_SEGMENT
#define GHG_RASTER_SEGMENT 16
#endif
constexpr int kSegment = GHG_RASTER_SEGMENT; ///< pixels between perspective-correct texture coordinates
constexpr int kMaxMipLevels = 16;            ///< textures up to 32768 texels square

/** [0, 1]; NaN gives 0 */
inline float clamp01(float v) {
	return v > 0.0f ? (v < 1.0f ? v : 1.0f) : 0.0f;
}

/** floor() to int without the libm call (ARMv7's VFP has no rounding instruction) */
inline int floorToInt(float f) {
	const int i = (int)f;
	return i - (f < (float)i);
}

/** A texture as the inner loop reads it */
struct TexelSource {
	const std::uint8_t *rgba;
	int size;
	int mask;      ///< size - 1 for a power of two (repeat with &), else 0
	float fsize;
	bool clampU, clampV, bilinear;
};

/**
 * A texel coordinate in a range an int holds. Near the edges of a triangle seen
 * almost edge-on the perspective division can give huge values (and some floors
 * have huge texture coordinates): above 2^24 floats are whole numbers, so the
 * reduction does not change which texel is read.
 */
inline float reduceCoord(float f, float size, bool clamp) {
	if (!(f == f))
		return 0.0f; // NaN
	if (f < -1.0e9f || f > 1.0e9f)
		return clamp ? (f < 0.0f ? -1.0f : size) : std::fmod(f, size);
	return f;
}

inline int wrapIndex(int i, const TexelSource &t, bool clamp) {
	if (clamp)
		return i < 0 ? 0 : (i >= t.size ? t.size - 1 : i);
	if (t.mask)
		return i & t.mask;
	i %= t.size;
	return i < 0 ? i + t.size : i;
}

/** A texel as R | G << 8 | B << 16 | A << 24 */
inline std::uint32_t texel32(const TexelSource &t, int x, int y) {
	const std::uint8_t *p = t.rgba + ((std::size_t)y * t.size + x) * 4;
	return (std::uint32_t)p[0] | (std::uint32_t)p[1] << 8 | (std::uint32_t)p[2] << 16 | (std::uint32_t)p[3] << 24;
}

/** a + (b - a) * w / 256 on the four 8-bit channels at once, two per multiplication (w 0..256) */
inline std::uint32_t lerp32(std::uint32_t a, std::uint32_t b, std::uint32_t w) {
	const std::uint32_t iw = 256 - w;
	const std::uint32_t rb = (((a & 0x00FF00FF) * iw + (b & 0x00FF00FF) * w) >> 8) & 0x00FF00FF;
	const std::uint32_t ga = ((((a >> 8) & 0x00FF00FF) * iw + ((b >> 8) & 0x00FF00FF) * w) >> 8) & 0x00FF00FF;
	return rb | ga << 8;
}

/** The texel at 16.16 fixed-point texel coordinates (already reduced to a small range) */
template<bool Bilinear>
inline std::uint32_t sampleFixed(const TexelSource &t, int u, int v) {
	if (!Bilinear)
		return texel32(t, wrapIndex(u >> 16, t, t.clampU), wrapIndex(v >> 16, t, t.clampV));
	const int x = u - 32768, y = v - 32768; // texel centres
	const int x0 = x >> 16, y0 = y >> 16;
	const std::uint32_t ax = ((std::uint32_t)x >> 8) & 255, ay = ((std::uint32_t)y >> 8) & 255;
	const int xa = wrapIndex(x0, t, t.clampU), xb = wrapIndex(x0 + 1, t, t.clampU);
	const int ya = wrapIndex(y0, t, t.clampV), yb = wrapIndex(y0 + 1, t, t.clampV);
	return lerp32(lerp32(texel32(t, xa, ya), texel32(t, xb, ya), ax), lerp32(texel32(t, xa, yb), texel32(t, xb, yb), ax), ay);
}

/**
 * Trilinear (texture_filter): the bilinear samples of the two mipmap levels around @p lod (16.16,
 * >= 0), blended. @p u, @p v are 16.16 texel coordinates of level 0; a level's are those shifted
 * right by the level (the levels halve, and they are powers of two).
 */
inline std::uint32_t sampleTrilinear(const TexelSource &t, const std::uint8_t *const *mip, int mipMax, int u, int v, int lod) {
	int level = lod >> 16;
	std::uint32_t frac = ((std::uint32_t)lod >> 8) & 255;
	if (level >= mipMax) {
		level = mipMax;
		frac = 0;
	}
	TexelSource s = t;
	s.rgba = mip[level];
	s.size = t.size >> level;
	s.mask = s.size - 1;
	const std::uint32_t a = sampleFixed<true>(s, u >> level, v >> level);
	if (!frac)
		return a;
	s.rgba = mip[level + 1];
	s.size >>= 1;
	s.mask = s.size - 1;
	return lerp32(a, sampleFixed<true>(s, u >> (level + 1), v >> (level + 1)), frac);
}

/** log2(x) for x > 0, linear between powers of two (off by at most 0.09, as in hardware); tiny or NaN: -100 */
inline float log2Approx(float x) {
	if (!(x > 1.0e-30f))
		return -100.0f;
	if (x > 1.0e30f)
		return 100.0f;
	std::uint32_t b;
	std::memcpy(&b, &x, sizeof b);
	return (float)((int)(b >> 23) - 127) + (float)(b & 0x7FFFFF) * (1.0f / 8388608.0f);
}

/**
 * The texel coordinates at both ends of a segment, in 16.16 fixed point: shifted by the same
 * whole number of repeats so that they are small (an int holds them), and limited
 */
inline void segmentCoords(float a, float b, float size, bool clamp, int &fa, int &step, int n) {
	a = reduceCoord(a, size, clamp);
	b = reduceCoord(b, size, clamp);
	if (clamp) {
		a = std::max(-size, std::min(2.0f * size, a));
		b = std::max(-size, std::min(2.0f * size, b));
	} else {
		const float k = (float)floorToInt(a / size) * size;
		a -= k;
		b -= k;
		b = std::max(-16384.0f, std::min(16384.0f, b));
	}
	fa = (int)(a * 65536.0f);
	step = (int)((b - a) * 65536.0f / (float)n);
}

/** A blend factor, 0..255 */
inline int factor(int f, int channel, const int *src, const int *dst) {
	switch (f) {
	case kZero: return 0;
	case kOne: return 255;
	case kSrcColor: return src[channel];
	case kInvSrcColor: return 255 - src[channel];
	case kSrcAlpha: return src[3];
	case kInvSrcAlpha: return 255 - src[3];
	case kDstColor: return dst[channel];
	case kInvDstColor: return 255 - dst[channel];
	case kDstAlpha: return 255;      // the RGB565 frame has no alpha: 1
	case kInvDstAlpha: return 0;
	default: return 255;
	}
}

inline std::uint16_t pack565(float r, float g, float b) {
	const int ri = (int)(clamp01(r) * 255.0f), gi = (int)(clamp01(g) * 255.0f), bi = (int)(clamp01(b) * 255.0f);
	return (std::uint16_t)((ri >> 3) << 11 | (gi >> 2) << 5 | (bi >> 3));
}

inline std::uint16_t pack565(int r, int g, int b) {
	return (std::uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
}

inline void unpack565(std::uint16_t c, int *out) {
	const int r = c >> 11, g = (c >> 5) & 63, b = c & 31;
	out[0] = r << 3 | r >> 2;
	out[1] = g << 2 | g >> 4;
	out[2] = b << 3 | b >> 2;
	out[3] = 255;
}

/** 16.16 fixed point of a colour (0..1 -> 0..65536), limited so that a span's steps cannot overflow */
inline int toFixed(float v) {
	return (int)(std::max(-4.0f, std::min(4.0f, v)) * 65536.0f);
}

inline int clampFixed(int v) {
	return v < 0 ? 0 : (v > 65536 ? 65536 : v);
}

} // namespace

Rasterizer::Rasterizer(int width, int height)
	: _w(width), _h(height), _fw(width), _fh(height), _color((std::size_t)width * height), _depth((std::size_t)width * height, 1.0f) {
	setViewport(0, 0, width, height);
}

void Rasterizer::setSupersample(int factor) {
	finish();
	_ss = factor >= 2 ? 2 : 1;
	_fw = _w * _ss;
	_fh = _h * _ss;
	_color.assign((std::size_t)_fw * _fh, 0);
	_depth.assign((std::size_t)_fw * _fh, 1.0f);
	setViewport(_view[0], _view[1], _view[2], _view[3]);
}

void Rasterizer::setTextureFilter(TextureFilter filter) {
	finish();
	_filter = filter;
}

void Rasterizer::setViewport(int left, int top, int right, int bottom) {
	_view[0] = left;
	_view[1] = top;
	_view[2] = right;
	_view[3] = bottom;
	_vpLeft = left * _ss;
	_vpTop = top * _ss;
	_vpRight = right * _ss;
	_vpBottom = bottom * _ss;
}

void Rasterizer::setProjection(float d, float aspect, float far) {
	_d = d;
	_aspect = aspect;
	_q = 1.0f - d / far;
}

void Rasterizer::clear(float r, float g, float b) {
	finish();
	const int x0 = std::max(_vpLeft, 0), x1 = std::min(_vpRight, _fw), y0 = std::max(_vpTop, 0), y1 = std::min(_vpBottom, _fh);
	if (x0 >= x1)
		return;
	const std::uint16_t c = pack565(r, g, b);
	for (int y = y0; y < y1; y++) {
		std::fill(_color.begin() + (std::size_t)y * _fw + x0, _color.begin() + (std::size_t)y * _fw + x1, c);
		std::fill(_depth.begin() + (std::size_t)y * _fw + x0, _depth.begin() + (std::size_t)y * _fw + x1, 1.0f);
	}
}

void downsample2x2(const std::uint16_t *src, int srcPitch, int w, int h, std::uint16_t *dst, int dstPitchBytes) {
	// The three channels of a pixel at once: green in the upper half, red and blue in the lower,
	// with room for the sum of four and the rounding (+2 each) between them
	auto spread = [](std::uint32_t c) { return (c | c << 16) & 0x07E0F81Fu; };
	for (int y = 0; y < h; y++) {
		const std::uint16_t *a = src + (std::size_t)(2 * y) * srcPitch, *b = a + srcPitch;
		std::uint16_t *o = (std::uint16_t *)((std::uint8_t *)dst + (std::size_t)y * dstPitchBytes);
		for (int x = 0; x < w; x++, a += 2, b += 2) {
			std::uint32_t s = spread(a[0]) + spread(a[1]) + spread(b[0]) + spread(b[1]) + 0x00401002u;
			s = (s >> 2) & 0x07E0F81Fu;
			o[x] = (std::uint16_t)(s | s >> 16);
		}
	}
}

void Rasterizer::resolve(int left, int top, int right, int bottom, std::uint16_t *dst, int pitchBytes) {
	finish();
	left = std::max(left, 0);
	top = std::max(top, 0);
	right = std::min(right, _w);
	bottom = std::min(bottom, _h);
	if (left < right && top < bottom) {
		if (_ss == 1) {
			for (int y = top; y < bottom; y++)
				std::memcpy((std::uint8_t *)dst + (std::size_t)(y - top) * pitchBytes, _color.data() + (std::size_t)y * _fw + left,
				            (std::size_t)(right - left) * 2);
		} else {
			downsample2x2(_color.data() + (std::size_t)(2 * top) * _fw + 2 * left, _fw, right - left, bottom - top, dst, pitchBytes);
		}
	}
	// Mipmaps of textures not drawn for a long time (cars and scenes that are gone) are dropped
	if (++_resolves % 1024 == 0) {
		for (auto it = _mips.begin(); it != _mips.end();) {
			if (_resolves - it->second.lastUse > 4096)
				it = _mips.erase(it);
			else
				++it;
		}
	}
}

const Rasterizer::Mips *Rasterizer::mipsOf(const Texture &t) {
	if (!t.id || t.size < 2 || (t.size & (t.size - 1)) != 0)
		return nullptr;
	Mips &m = _mips[t.id];
	m.lastUse = _resolves;
	if (m.size != t.size || m.version != t.version || m.levels.empty()) {
		finish(); // queued triangles may still read the old levels
		m.chain.build(t.rgba, t.size);
		m.size = t.size;
		m.version = t.version;
		m.levels.clear();
		for (int k = 0; k < std::min(m.chain.levels(), kMaxMipLevels); k++)
			m.levels.push_back(k ? m.chain.level(k) : t.rgba);
	}
	// Level 0 is the texture itself (the same texels while the version is the same)
	if (m.levels.empty())
		return nullptr;
	m.levels[0] = t.rgba;
	return &m;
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
	// Outcodes: a triangle entirely inside needs no clipping, one outside a plane is not drawn
	auto outcode = [](const ClipVert &v) {
		return (v.w + v.x < 0.0f) | (v.w - v.x < 0.0f) << 1 | (v.w + v.y < 0.0f) << 2 | (v.w - v.y < 0.0f) << 3 |
		       (v.z < 0.0f) << 4 | (v.w - v.z < 0.0f) << 5;
	};
	const int oa = outcode(buf[0][0]), ob = outcode(buf[0][1]), oc = outcode(buf[0][2]);
	if (oa & ob & oc)
		return;
	for (int plane = 0; plane < 6 && n >= 3 && (oa | ob | oc); plane++) {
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

namespace {

enum TexKind { kTexNone, kTexNearest, kTexBilinear, kTexTrilinear };
enum BlendKind { kBlendOpaque, kBlendAdd, kBlendAlpha, kBlendGeneric };

/** Edge function E = a * x + b * y + c (x, y in sub-pixels), inside >= 0 with the bias */
struct Edge {
	std::int64_t a, b, c, bias;
};

/** An attribute over the pixel grid */
struct Plane {
	float dx, dy, c;
	float at(float x, float y) const { return c + dx * x + dy * y; }
};

/** Everything the span loop needs for one triangle */
struct Setup {
	int minX, maxX, minY, maxY;
	Edge e[3];
	Plane z, w, u, v, r, g, b, a;
	TexelSource tex;
	int blendSrc, blendDst;
	bool depthWrite;
	std::uint16_t *color;
	float *depth;
	int pitch;
	// kTexTrilinear: the levels (0 is the texture), the last one, and size^2 (level 0 texels)
	const std::uint8_t *const *mip;
	int mipMax;
	float lodScale;
};

/**
 * The mipmap level (16.16, 0 .. mipMax) at a point of a span with u / w, v / w, 1 / w = @p uw,
 * @p vw, 1 / @p w: log2 of the longer of the pixel's two sides in texels, from the exact screen
 * derivatives of the perspective-correct coordinates
 */
inline int lodAt(const Setup &st, float uw, float vw, float w) {
	const float u = uw * w, v = vw * w;
	const float ux = (st.u.dx - u * st.w.dx) * w, uy = (st.u.dy - u * st.w.dy) * w;
	const float vx = (st.v.dx - v * st.w.dx) * w, vy = (st.v.dy - v * st.w.dy) * w;
	const float lod = 0.5f * log2Approx(std::max(ux * ux + vx * vx, uy * uy + vy * vy) * st.lodScale);
	if (!(lod > 0.0f))
		return 0; // magnified (or NaN)
	return (int)(std::min(lod, (float)st.mipMax) * 65536.0f);
}

/** Rows rowFirst, rowFirst + rowStep, ... of the triangle */
template<int Tex, int Blend, bool DepthTest>
void drawSpans(const Setup &st, int rowFirst, int rowStep, std::uint64_t &coveredOut, std::uint64_t &drawnOut) {
	// Locals: the stores to the frame and the depth buffer could alias the setup otherwise
	const int dcr = toFixed(st.r.dx), dcg = toFixed(st.g.dx), dcb = toFixed(st.b.dx), dca = toFixed(st.a.dx);
	const float dz = st.z.dx, dw = st.w.dx, duw = st.u.dx, dvw = st.v.dx;
	const TexelSource tex = st.tex;
	const bool depthWrite = st.depthWrite;
	const int blendSrc = st.blendSrc, blendDst = st.blendDst;
	std::uint64_t covered = 0, drawn = 0;
	for (int y = rowFirst; y <= st.maxY; y += rowStep) {
		// The span of the row: where all three edge functions are >= 0. They are exact
		// integers and linear in x, so the bounds follow from one division per edge.
		const std::int64_t py = (std::int64_t)y * kSub + kSub / 2;
		const std::int64_t px = (std::int64_t)st.minX * kSub + kSub / 2;
		std::int64_t xs = st.minX, xe = st.maxX;
		for (const Edge &e : st.e) {
			const std::int64_t w = e.a * px + e.b * py + e.c + e.bias, step = e.a * kSub;
			// After the clipping the values fit 32 bits (64-bit division is a library call on 32-bit ARM)
			const bool small = w > -0x40000000 && w < 0x40000000 && step > -0x40000000 && step < 0x40000000;
			if (step > 0) {
				if (w < 0)
					xs = std::max<std::int64_t>(xs, st.minX + (small ? (std::int32_t)(-w + step - 1) / (std::int32_t)step : (-w + step - 1) / step));
			} else if (step < 0) {
				xe = w < 0 ? xs - 1 : std::min<std::int64_t>(xe, st.minX + (small ? (std::int32_t)w / (std::int32_t)-step : w / -step));
			} else if (w < 0) {
				xe = xs - 1;
			}
		}
		if (xs > xe)
			continue;
		covered += (std::uint64_t)(xe - xs + 1);
		// The attributes at the first pixel centre, then stepped along the row. The texture
		// coordinates are exact (perspective-correct) every kSegment pixels and linear between.
		const float cx = (float)xs + 0.5f, cy = (float)y + 0.5f;
		float z = st.z.at(cx, cy), iw = st.w.at(cx, cy), uw = st.u.at(cx, cy), vw = st.v.at(cx, cy);
		int cr = toFixed(st.r.at(cx, cy)), cg = toFixed(st.g.at(cx, cy)), cb = toFixed(st.b.at(cx, cy)), ca = toFixed(st.a.at(cx, cy));
		std::uint16_t *crow = st.color + (std::size_t)y * st.pitch;
		float *zrow = st.depth + (std::size_t)y * st.pitch;
		for (int x = (int)xs; x <= (int)xe;) {
			const int n = std::min(kSegment, (int)xe - x + 1);
			int tu = 0, tv = 0, du = 0, dv = 0;
			int lod = 0, dlod = 0; // kTexTrilinear: the level, linear along the segment
			if (Tex != kTexNone) {
				const float iw1 = iw + dw * (float)n, uw1 = uw + duw * (float)n, vw1 = vw + dvw * (float)n;
				const float w0 = 1.0f / iw, w1 = 1.0f / iw1;
				segmentCoords(uw * w0 * tex.fsize, uw1 * w1 * tex.fsize, tex.fsize, tex.clampU, tu, du, n);
				segmentCoords(vw * w0 * tex.fsize, vw1 * w1 * tex.fsize, tex.fsize, tex.clampV, tv, dv, n);
				if (Tex == kTexTrilinear) {
					lod = lodAt(st, uw, vw, w0);
					dlod = (lodAt(st, uw1, vw1, w1) - lod) / n;
				}
				iw = iw1;
				uw = uw1;
				vw = vw1;
			}
			for (int k = 0; k < n; k++, x++, z += dz, cr += dcr, cg += dcg, cb += dcb, ca += dca, tu += du, tv += dv, lod += dlod) {
				if (DepthTest && z > zrow[x])
					continue;
				// Colour x texel (MODULATE), 0..255
				int src[4];
				const int col[4] = { clampFixed(cr), clampFixed(cg), clampFixed(cb), clampFixed(ca) };
				if (Tex != kTexNone) {
					const std::uint32_t t = Tex == kTexTrilinear ? sampleTrilinear(tex, st.mip, st.mipMax, tu, tv, lod)
					                                             : sampleFixed<Tex == kTexBilinear>(tex, tu, tv);
					for (int i = 0; i < 4; i++)
						src[i] = (col[i] * (int)((t >> (8 * i)) & 255)) >> 16;
				} else {
					for (int i = 0; i < 4; i++)
						src[i] = (col[i] * 255) >> 16;
				}
				if (Blend == kBlendOpaque) {
					crow[x] = pack565(src[0], src[1], src[2]);
				} else {
					int dst[4];
					unpack565(crow[x], dst);
					int out[3];
					for (int i = 0; i < 3; i++) {
						int o;
						if (Blend == kBlendAdd)
							o = src[i] + dst[i];
						else if (Blend == kBlendAlpha)
							o = (src[i] * src[3] + dst[i] * (255 - src[3])) / 255;
						else
							o = (src[i] * factor(blendSrc, i, src, dst) + dst[i] * factor(blendDst, i, src, dst)) / 255;
						out[i] = o > 255 ? 255 : o;
					}
					crow[x] = pack565(out[0], out[1], out[2]);
				}
				if (depthWrite)
					zrow[x] = z;
				drawn++;
			}
		}
	}
	coveredOut += covered;
	drawnOut += drawn;
}

typedef void (*SpanFunc)(const Setup &, int, int, std::uint64_t &, std::uint64_t &);

struct Command {
	Setup setup;
	SpanFunc fn;
};

template<int Tex, int Blend>
SpanFunc spanFunc(bool depthTest) {
	return depthTest ? drawSpans<Tex, Blend, true> : drawSpans<Tex, Blend, false>;
}

template<int Tex>
SpanFunc spanFunc(int blend, bool depthTest) {
	switch (blend) {
	case kBlendOpaque: return spanFunc<Tex, kBlendOpaque>(depthTest);
	case kBlendAdd: return spanFunc<Tex, kBlendAdd>(depthTest);
	case kBlendAlpha: return spanFunc<Tex, kBlendAlpha>(depthTest);
	default: return spanFunc<Tex, kBlendGeneric>(depthTest);
	}
}

} // namespace

/** The queued triangles of the threaded mode and the worker threads that draw them */
class Rasterizer::Batch {
public:
	explicit Batch(int threads) : _n(threads) {
		for (int k = 1; k < _n; k++)
			_workers.emplace_back([this, k]() { loop(k); });
	}

	~Batch() {
		{
			std::lock_guard<std::mutex> l(_m);
			_quit = true;
		}
		_wake.notify_all();
		for (std::thread &t : _workers)
			t.join();
	}

	std::vector<Command> commands;

	/** Every thread (this one too) draws its rows of all the commands */
	void run() {
		if (commands.empty())
			return;
		{
			std::lock_guard<std::mutex> l(_m);
			_busy = _n - 1;
			_generation++;
		}
		_wake.notify_all();
		work(0);
		std::unique_lock<std::mutex> l(_m);
		_done.wait(l, [this]() { return _busy == 0; });
		commands.clear();
	}

private:
	void loop(int k) {
		std::uint64_t seen = 0;
		for (;;) {
			{
				std::unique_lock<std::mutex> l(_m);
				_wake.wait(l, [&]() { return _quit || _generation != seen; });
				if (_quit)
					return;
				seen = _generation;
			}
			work(k);
			{
				std::lock_guard<std::mutex> l(_m);
				_busy--;
			}
			_done.notify_one();
		}
	}

	void work(int k) {
		std::uint64_t covered = 0, drawn = 0;
		for (const Command &c : commands) {
			const int first = c.setup.minY + ((k - c.setup.minY % _n) % _n + _n) % _n;
			c.fn(c.setup, first, _n, covered, drawn);
		}
		std::lock_guard<std::mutex> l(_m);
		Core::perf().pixelsCovered += covered;
		Core::perf().pixelsDrawn += drawn;
	}

	int _n;
	std::vector<std::thread> _workers;
	std::mutex _m;
	std::condition_variable _wake, _done;
	std::uint64_t _generation = 0;
	int _busy = 0;
	bool _quit = false;
};

Rasterizer::~Rasterizer() {
}

void Rasterizer::setThreads(int threads) {
	finish();
	_threads = Core::kThreads ? std::max(1, std::min(16, threads)) : 1;
	_batch.reset(_threads > 1 ? new Batch(_threads) : nullptr);
}

void Rasterizer::finish() {
	if (_batch)
		_batch->run();
}

void Rasterizer::rasterize(const ScreenVert &a, const ScreenVert &b0, const ScreenVert &c0, const DrawState &state) {
	// A damaged model can have corners at infinity or nowhere; what is allowed keeps the products below in 64 bits
	const float kMaxPosition = 1 << 25;
	for (const ScreenVert *v : { &a, &b0, &c0 })
		if (!(std::fabs(v->x) <= kMaxPosition && std::fabs(v->y) <= kMaxPosition))
			return;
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

	Setup st;
	st.minX = std::max((int)(std::min(x0, std::min(x1, x2)) >> kSubBits), std::max(_vpLeft, 0));
	st.maxX = std::min((int)((std::max(x0, std::max(x1, x2)) + kSub - 1) >> kSubBits), std::min(_vpRight, _fw) - 1);
	st.minY = std::max((int)(std::min(y0, std::min(y1, y2)) >> kSubBits), std::max(_vpTop, 0));
	st.maxY = std::min((int)((std::max(y0, std::max(y1, y2)) + kSub - 1) >> kSubBits), std::min(_vpBottom, _fh) - 1);
	if (st.minX > st.maxX || st.minY > st.maxY)
		return;

	// Edge functions E(p) = (B - A) x (p - A), inside >= 0; the bias leaves out
	// the pixels exactly on edges that are not top or left edges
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
	st.e[0] = makeEdge(x1, y1, x2, y2); // opposite vertex a
	st.e[1] = makeEdge(x2, y2, x0, y0); // opposite vertex b
	st.e[2] = makeEdge(x0, y0, x1, y1); // opposite vertex c

	// Attribute planes over the pixel grid, from the snapped positions
	const float fx0 = x0 / (float)kSub, fy0 = y0 / (float)kSub;
	const float fx1 = x1 / (float)kSub, fy1 = y1 / (float)kSub;
	const float fx2 = x2 / (float)kSub, fy2 = y2 / (float)kSub;
	const float idet = 1.0f / ((fx1 - fx0) * (fy2 - fy0) - (fx2 - fx0) * (fy1 - fy0));
	auto plane = [&](float v0, float v1, float v2) {
		Plane p;
		p.dx = ((v1 - v0) * (fy2 - fy0) - (v2 - v0) * (fy1 - fy0)) * idet;
		p.dy = ((v2 - v0) * (fx1 - fx0) - (v1 - v0) * (fx2 - fx0)) * idet;
		p.c = v0 - p.dx * fx0 - p.dy * fy0;
		return p;
	};
	st.z = plane(a.z, b.z, c.z);
	st.r = plane(a.r, b.r, c.r);
	st.g = plane(a.g, b.g, c.g);
	st.b = plane(a.b, b.b, c.b);
	st.a = plane(a.a, b.a, c.a);

	int tex = kTexNone;
	st.tex = TexelSource();
	st.mip = nullptr;
	st.mipMax = 0;
	st.lodScale = 0.0f;
	if (state.texture && state.texture->size > 0 && state.texture->rgba) {
		const Texture &t = *state.texture;
		st.tex.rgba = t.rgba;
		st.tex.size = t.size;
		st.tex.mask = (t.size & (t.size - 1)) == 0 ? t.size - 1 : 0;
		st.tex.fsize = (float)t.size;
		st.tex.clampU = t.clampU;
		st.tex.clampV = t.clampV;
		st.tex.bilinear = t.bilinear;
		tex = t.bilinear ? kTexBilinear : kTexNearest;
		st.w = plane(a.invW, b.invW, c.invW);
		st.u = plane(a.uw, b.uw, c.uw);
		st.v = plane(a.vw, b.vw, c.vw);
		if (_filter != kFilterOriginal && t.bilinear && t.mipmaps) {
			if (const Mips *m = mipsOf(t)) {
				tex = kTexTrilinear;
				st.mip = m->levels.data();
				st.mipMax = (int)m->levels.size() - 1;
				st.lodScale = (float)t.size * (float)t.size;
			}
		}
	} else {
		st.w = st.u = st.v = Plane{ 0, 0, 1 };
	}
	int blend = kBlendGeneric;
	if (state.blendSrc == kOne && state.blendDst == kZero)
		blend = kBlendOpaque;
	else if (state.blendSrc == kOne && state.blendDst == kOne)
		blend = kBlendAdd;
	else if (state.blendSrc == kSrcAlpha && state.blendDst == kInvSrcAlpha)
		blend = kBlendAlpha;
	st.blendSrc = state.blendSrc;
	st.blendDst = state.blendDst;
	st.depthWrite = state.depthWrite;
	st.color = _color.data();
	st.depth = _depth.data();
	st.pitch = _fw;

	const SpanFunc f = tex == kTexBilinear ? spanFunc<kTexBilinear>(blend, state.depthTest)
	                 : tex == kTexNearest ? spanFunc<kTexNearest>(blend, state.depthTest)
	                 : tex == kTexTrilinear ? spanFunc<kTexTrilinear>(blend, state.depthTest)
	                                        : spanFunc<kTexNone>(blend, state.depthTest);
	Core::Perf &perf = Core::perf();
	perf.triangles++;
	if (_batch) {
		_batch->commands.push_back(Command{ st, f });
		return;
	}
	f(st, st.minY, 1, perf.pixelsCovered, perf.pixelsDrawn);
}

} // namespace Render
