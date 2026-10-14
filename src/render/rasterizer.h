// SPDX-License-Identifier: GPL-3.0-or-later
// Software triangle rasteriser for the 3D views, modelled on what the original's
// 16-bit Direct3D driver (d3d.vd) asks of the hardware: perspective-correct
// textures modulated by Gouraud colours, a Z buffer, alpha blending, into an
// RGB565 frame. Pixels are sampled at their centres with the top-left fill rule,
// so triangles that share an edge never cover a pixel twice.
#ifndef RENDER_RASTERIZER_H
#define RENDER_RASTERIZER_H

#include <cstdint>
#include <memory>
#include <vector>

namespace Render {

struct Texture {
	int size = 0;                       ///< square, size x size texels
	const std::uint8_t *rgba = nullptr; ///< R, G, B, A, top row first
	bool bilinear = false;
	bool clampU = false, clampV = false;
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

	int width() const { return _w; }
	int height() const { return _h; }
	const std::uint16_t *pixels() const { return _color.data(); }
	std::uint16_t *pixels() { return _color.data(); }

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

	class Batch;

	ClipVert toClip(const Vertex &v) const;
	void rasterize(const ScreenVert &a, const ScreenVert &b, const ScreenVert &c, const DrawState &state);

	int _w, _h;
	std::vector<std::uint16_t> _color;
	std::vector<float> _depth;
	int _vpLeft = 0, _vpTop = 0, _vpRight = 0, _vpBottom = 0;
	float _d = 1.0f, _aspect = 1.0f, _q = 1.0f;
	int _threads = 1;
	std::unique_ptr<Batch> _batch;
};

} // namespace Render

#endif
