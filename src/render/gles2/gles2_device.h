// SPDX-License-Identifier: GPL-3.0-or-later
// The 3D views on the GPU, at the OpenGL ES 2.0 level (docs/GLES2.md): the interface and the
// picture rules of Render::Rasterizer (view-space triangles, the original's projection, colour x
// texel, the blend factors, a LEQUAL depth test, the viewport as scissor), drawn into a 640x480
// RGB565 framebuffer object and read back into the game's page, so the game draws its 2D over the
// views and reads them as it does with the software rasteriser. The fragment shader rounds like
// the rasteriser (8-bit products, RGB565 by truncation) and the colours are interpolated linearly
// on the screen as there; edges, the bilinear filter and blending into the RGB565 frame can still
// differ by a little.
// Optional, off by default (docs/GRAPHICS.md): antialiasing (2x2 supersampling or 4x MSAA),
// mipmapped and anisotropic textures.
#ifndef RENDER_GLES2_DEVICE_H
#define RENDER_GLES2_DEVICE_H

#include <cstdint>
#include <memory>
#include <string>

#include "render/lighting.h"
#include "render/rasterizer.h"

namespace Render {

class GLES2Device {
public:
	/** Which GL the context gives: the shaders and a few entry points depend on it */
	enum Api {
		kApiES2,      ///< OpenGL ES 2.0 (GLSL ES 1.00)
		kApiGL21,     ///< desktop OpenGL 2.1 (GLSL 1.20)
		kApiGLCore    ///< desktop OpenGL 3.2+ core profile (GLSL 1.50, a vertex array object)
	};
	/** The antialiasing (setting antialiasing) */
	enum Antialiasing {
		kAAOff,
		kAASupersample,  ///< drawn into a 2x2 larger frame, box filtered when read
		kAAMultisample   ///< 4x MSAA: GL 3.0 / ES 3.0 multisampled renderbuffers, or EXT_multisampled_render_to_texture
	};

	GLES2Device(int width, int height);
	~GLES2Device();

	/**
	 * Before init(): what to draw with (default: off, the original sampling, no per-pixel
	 * lighting; @p lighting builds the shaders of drawLitTriangle())
	 */
	void setOptions(Antialiasing aa, TextureFilter filter, bool lighting = false);
	/**
	 * Sets up the framebuffer object, the shaders and the vertex buffer in the current context;
	 * @p getProc resolves the GL entry points. False with the reason in error().
	 */
	bool init(void *(*getProc)(const char *name), Api api);
	const std::string &error() const;
	/** The GL, the GPU and the formats chosen (for the log) */
	std::string describe() const;
	/**
	 * After init(): the antialiasing and texture filter it draws with, which can be less than
	 * setOptions() asked for (MSAA falls back to supersampling, anisotropic to trilinear, the
	 * lighting to the original's: canLight()); the note of each option says why, or is empty
	 */
	Antialiasing antialiasing() const;
	TextureFilter textureFilter() const;
	const std::string &antialiasingNote() const;
	const std::string &textureFilterNote() const;
	const std::string &lightingNote() const;

	int width() const { return _w; }
	int height() const { return _h; }

	// As in Render::Rasterizer; the GL calls wait for read()
	void setViewport(int left, int top, int right, int bottom);
	void setProjection(float d, float aspect, float far);
	void clear(float r, float g, float b);
	/** Texture::id and Texture::version tell when the GPU's copy of the texels is out of date */
	void drawTriangle(const Vertex &a, const Vertex &b, const Vertex &c, const DrawState &state);
	/** The shaders of drawLitTriangle() are there (setOptions() asked for them and they built) */
	bool canLight() const;
	/**
	 * A triangle lit per pixel: @p v as for drawTriangle() but with the material's colour (white
	 * when textured; the gloss layer: the colour a metal tints its reflection with), @p lit the
	 * lighting attributes of its corners, @p lighting the light (copied when it is new)
	 */
	void drawLitTriangle(const Vertex v[3], const LitVertex lit[3], const DrawState &state, const Lighting &lighting);

	/**
	 * Draws what is queued and copies the rectangle (clipped to the frame) into @p dst, RGB565
	 * rows of @p pitchBytes starting at the rectangle's top-left pixel. The GPU has to finish
	 * first: this is the readback the design of docs/GLES2.md pays for. With antialiasing the
	 * samples are resolved first (on the GPU). False when the GL cannot draw any more (its context
	 * lost, no memory): what is in @p dst is not the view then, and the device is of no more use.
	 * WebGL is not asked here: that would be another wait for the GPU, and the browser tells for
	 * nothing (Platform::GLContext::lost()).
	 */
	bool read(int left, int top, int right, int bottom, std::uint16_t *dst, int pitchBytes);

	/** Deletes the GL objects; the context must be current (the destructor cannot know) */
	void release();

private:
	class Impl;
	int _w, _h;
	std::unique_ptr<Impl> _impl;
};

} // namespace Render

#endif
