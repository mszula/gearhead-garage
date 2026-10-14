// SPDX-License-Identifier: GPL-3.0-or-later
// Software triangle rasteriser for the 3D views, modelled on what the original's
// 16-bit Direct3D driver (d3d.vd) asks of the hardware: perspective-correct
// textures modulated by Gouraud colours, a Z buffer, alpha blending, into an
// RGB565 frame. Pixels are sampled at their centres with the top-left fill rule,
// so triangles that share an edge never cover a pixel twice.
// Optional, off by default (docs/GRAPHICS.md): 2x2 supersampling and mipmapped textures.
#ifndef RENDER_RASTERIZER_H
#define RENDER_RASTERIZER_H

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include "render/mipmap.h"

namespace Render {

struct Texture {
	int size = 0;                       ///< square, size x size texels
	const std::uint8_t *rgba = nullptr; ///< R, G, B, A, top row first
	bool bilinear = false;
	bool clampU = false, clampV = false;
	/** For renderers that keep copies of the texels (the GPU, the mipmaps): who the texture is, and its revision */
	std::uint32_t id = 0, version = 0;
	/**
	 * The texture filter may use mipmaps here. Screen sprites say no: they do not move against the
	 * screen, so they cannot shimmer, and mipmaps would only blur them.
	 */
	bool mipmaps = true;
};

/** The texture filters (setting texture_filter); the original samples without mipmaps */
enum TextureFilter {
	kFilterOriginal = 0, ///< the texture's own filter (bilinear or nearest), no mipmaps
	kFilterTrilinear,    ///< bilinear textures with an id: mipmaps, blended between the two nearest levels
	kFilterAnisotropic   ///< trilinear, and on the GPU anisotropic (the rasteriser draws it as trilinear)
};

/** Blend factors, numbered like the original's materials */
enum BlendFactor {
	kZero = 0, kOne, kSrcColor, kInvSrcColor, kSrcAlpha, kInvSrcAlpha, kDstColor, kInvDstColor, kDstAlpha, kInvDstAlpha
};

struct DrawState {
	const Texture *texture = nullptr;
	int blendSrc = kOne, blendDst = kZero;
	bool depthTest = true;
	bool depthWrite = true;
};

/** A vertex in view space (x right, y up, z forward), with its texture coordinates and colour (0..1) */
struct Vertex {
	float x, y, z;
	float u, v;
	float r, g, b, a;
};

/**
 * The 2x2 box filter of supersampling: @p w x @p h pixels of @p dst (RGB565 rows of
 * @p dstPitchBytes) from 2w x 2h samples at @p src (rows of @p srcPitch pixels), each channel the
 * rounded average of its four samples
 */
void downsample2x2(const std::uint16_t *src, int srcPitch, int w, int h, std::uint16_t *dst, int dstPitchBytes);

class Rasterizer {
public:
	Rasterizer(int width, int height);
	~Rasterizer();

	/**
	 * Draw with @p threads threads (1: at once, in the calling thread). With more,
	 * the triangles are queued and drawn by finish(), each thread taking every
	 * n-th row in submission order: the result is the same for any number.
	 */
	void setThreads(int threads);
	int threads() const { return _threads; }
	/** Draws what is queued; needed before reading pixels() */
	void finish();

	/**
	 * Supersampling (antialiasing=ssaa): the frame has @p factor x @p factor samples a pixel (1 or 2)
	 * and resolve() averages them. Viewports, clears and resolve() stay in pixels of width() x
	 * height(). Clears the frame.
	 */
	void setSupersample(int factor);
	int supersample() const { return _ss; }
	/** texture_filter: kFilterAnisotropic is drawn as kFilterTrilinear */
	void setTextureFilter(TextureFilter filter);
	TextureFilter textureFilter() const { return _filter; }

	int width() const { return _w; }
	int height() const { return _h; }
	/** The frame: width() * supersample() samples a row, height() * supersample() rows */
	const std::uint16_t *pixels() const { return _color.data(); }
	std::uint16_t *pixels() { return _color.data(); }
	/**
	 * Finishes and copies the rectangle (pixels, clipped to the frame) into @p dst, RGB565 rows of
	 * @p pitchBytes starting at its top-left pixel; with supersampling each pixel is the rounded
	 * average of its samples (downsample2x2)
	 */
	void resolve(int left, int top, int right, int bottom, std::uint16_t *dst, int pitchBytes);

	/** The target rectangle in pixels (top-left origin); the views are clipped to it */
	void setViewport(int left, int top, int right, int bottom);
	/**
	 * The original's SetPerspective: x_ndc = x * d / (aspect * z), y_ndc = y * d / z,
	 * depth = (1 - d / z) / (1 - d / far); everything from z = d to z = far is drawn
	 */
	void setProjection(float d, float aspect, float far);
	/** Colour and depth of the viewport */
	void clear(float r, float g, float b);

	void drawTriangle(const Vertex &a, const Vertex &b, const Vertex &c, const DrawState &state);

private:
	struct ClipVert {
		float x, y, z, w; ///< clip space
		float u, v, r, g, b, a;
	};
	struct ScreenVert {
		float x, y, z, invW;
		float uw, vw; ///< u / w, v / w
		float r, g, b, a;
	};
	/** The mipmaps of a texture (by Texture::id) */
	struct Mips {
		std::uint32_t version = 0;
		int size = 0;
		MipChain chain;
		std::vector<const std::uint8_t *> levels; ///< 0 is the texture, then the chain's
		std::uint64_t lastUse = 0;
	};

	class Batch;

	ClipVert toClip(const Vertex &v) const;
	void rasterize(const ScreenVert &a, const ScreenVert &b, const ScreenVert &c, const DrawState &state);
	/** The mipmaps of @p t for the trilinear filter, or nullptr (no id, not a power of two) */
	const Mips *mipsOf(const Texture &t);

	int _w, _h;            ///< pixels
	int _ss = 1;           ///< samples a pixel in each direction
	int _fw, _fh;          ///< the frame in samples
	std::vector<std::uint16_t> _color;
	std::vector<float> _depth;
	int _view[4] = {};     ///< the viewport in pixels
	int _vpLeft = 0, _vpTop = 0, _vpRight = 0, _vpBottom = 0; ///< in samples
	float _d = 1.0f, _aspect = 1.0f, _q = 1.0f;
	int _threads = 1;
	std::unique_ptr<Batch> _batch;
	TextureFilter _filter = kFilterOriginal;
	std::unordered_map<std::uint32_t, Mips> _mips;
	std::uint64_t _resolves = 0;
};

} // namespace Render

#endif
