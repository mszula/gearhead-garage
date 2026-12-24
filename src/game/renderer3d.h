// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_RENDERER3D_H
#define GEARHEAD_RENDERER3D_H

#include <memory>

#include "game/base.h"
#include "game/cardata.h"
#include "game/math3d.h"
#include "core/perf.h"
#include "render/lighting.h"
#include "render/rasterizer.h"

namespace Gearhead {

class Gfx;

/**
 * lighting=enhanced and photo=raytraced: how a surface under the gloss layer shines (reflectance at
 * normal incidence, and 1 for a metal that tints its reflection). The original's materials say
 * nothing of it, so this goes by what they are: the paint (@p paint) and glass a clear coat, bright
 * neutral grey chrome, worn and scrap parts not at all, everything else a little.
 */
void glossSurface(const Material3D *m, const Material3D *paint, float &reflect, float &metal);

struct Light3D {
	enum Type {
		kDirectional = 0,
		kPoint = 1
	};
	Type type = kPoint;
	Vec3 position;          ///< world space (point lights)
	Vec3 direction;         ///< world space (directional lights)
	Vec3 colour = Vec3(1, 1, 1);
	float k1 = 1.0f;        ///< intensity
	float k2 = 0.01f;       ///< intensity / range
};

/**
 * The optional graphics settings (docs/GRAPHICS.md) as they are in effect: Renderer3D::applySettings()
 * reads them (renderer, antialiasing, texture_filter, lighting, photo), each "auto" by default,
 * which is everything on a GPU worth it and the original's look otherwise
 */
struct GraphicsOptions {
	enum Antialiasing {
		kAAOff,          ///< antialiasing=off
		kAASupersample,  ///< antialiasing=ssaa: 2x2 samples a pixel, box filtered
		kAAMultisample   ///< antialiasing=msaa: 4x MSAA on the GPU (else ssaa)
	};
	Antialiasing antialiasing = kAAOff;
	Render::TextureFilter textureFilter = Render::kFilterOriginal; ///< texture_filter
	bool enhancedLighting = false;                                 ///< lighting=enhanced (GPU)
	bool raytracedPhotos = false;                                  ///< photo=raytraced
};

/**
 * Software 3D device modelled on the VMech video drivers:
 * the driver transforms and lights on the CPU (ambient + directional + point
 * lights with linear fall-off, vertex colour added), culls with the stored
 * face normals and defers translucent polygons, sorted back to front.
 * Rasterisation (Z buffer, texture MODULATE, blending) is done by Render::Rasterizer,
 * or on the GPU (setting renderer=gles2 in builds with GHG_GLES2, docs/GLES2.md).
 */
class Renderer3D {
public:
	Renderer3D();
	~Renderer3D();

	bool init(const PixelFormat &format);

	void beginFrame(const Rect &viewport, const Vec3 &clearColour);
	/** Device_setViewport without clearing (part list cells) */
	void setViewport(const Rect &viewport);
	/**
	 * Camera world matrix (rows right, up, forward, position); zoom = cot(fovY / 2).
	 * SetPerspective uses aspect = (viewport w / h) * aspectMul.
	 */
	void setCamera(const Mat4 &cameraWorld, float zoom, float nearZ, float farZ, float aspectMul = 1.0f);
	void setAmbient(const Vec3 &ambient) { _ambient = ambient; }
	void clearLights() { _lights.clear(); }
	void addLight(const Light3D &light) { _lights.push_back(light); }

	/**
	 * DrawMesh: @p materials holds one material per polygon (nullptr = skip);
	 * @p vertexColours optionally replaces the vertex colours (the gloss pass writes them).
	 * lighting=enhanced: @p under, for a gloss mesh, the materials of the mesh it copies polygon
	 * for polygon (they tell paint, glass and chrome apart)
	 */
	void drawMesh(const Mesh3D &mesh, const Mat4 &world, const std::vector<const Material3D *> &materials,
	              const std::vector<Vec3> *vertexColours = nullptr, const std::vector<const Material3D *> *under = nullptr);
	/**
	 * lighting=enhanced: the next drawMesh() calls draw the gloss layer per pixel, the original's
	 * pow(N.L, @p exponent) * @p scale (at most @p maxValue) from a point light at @p lightWorld
	 * (CarGloss_mesh computes it per vertex), with a highlight and a reflection of the workshop on
	 * shiny surfaces (@p paint is the car paint). Nothing changes without enhanced lighting.
	 */
	void setGloss(const Vec3 &lightWorld, float exponent, float scale, float maxValue, const Material3D *paint);
	void clearGloss() { _gloss = false; }
	/**
	 * lighting=enhanced: a soft shadow on the floor under the box @p bmin..@p bmax (world space,
	 * y up), fading out as the camera comes down to the floor; nothing otherwise
	 */
	void drawContactShadow(const Vec3 &bmin, const Vec3 &bmax);
	/**
	 * SpriteGroup render + Billboard_draw: a screen-aligned
	 * quad around the projected @p pos whose half size is @p halfSize world units
	 * at that depth (scale = viewport h * d / 2 / z pixels per unit). Only the
	 * depth is pulled @p depthBias units towards the camera (not closer than 1),
	 * so the quad is drawn over the geometry around it.
	 */
	void drawBillboard(const Vec3 &pos, float halfSize, float depthBias, const Material3D *mat);
	/**
	 * DrawSprite (device slot 42): a textured screen rectangle @p r (screen pixels)
	 * at view depth @p depth, white vertex colour
	 */
	void drawScreenQuad(const Rect &r, float u0, float v0, float u1, float v1, const Material3D *mat, float depth);
	/** Scene(1): draw the deferred translucent polygons now (next layer) */
	void flushTranslucent();
	/**
	 * Draw the deferred translucent polygons and copy the viewport to the front page. False when the
	 * GPU was lost while it drew this view: there is no picture, and the caller draws the view again
	 * from beginFrame(), now with the software rasteriser (which never fails)
	 */
	[[nodiscard]] bool endFrame(Gfx &gfx);

	int trianglesDrawn() const { return _triangles; }
	/** Threads of the rasteriser (0: as many as the CPU has, at most 4) */
	void setThreads(int threads);
	/** The views are drawn on the GPU (else by the software rasteriser) */
	bool usesGPU() const { return _gpu != nullptr; }
	/** The build has the GPU renderer (GHG_GLES2) */
	static bool hasGpuRenderer();
	/** The graphics options in effect (after the fallbacks of what the renderer cannot do) */
	const GraphicsOptions &options() const { return _options; }
	/**
	 * Reads the graphics settings and puts them into effect, also while the game runs (the pause
	 * menu): makes or drops the GPU renderer as needed. Returns what could not be done of what was
	 * asked for, for the player (empty when all is as set; "auto" never complains). Also tries the
	 * GPU again after it was lost.
	 */
	std::string applySettings() { return applySettings(true); }

private:
	struct Vert {
		Vec3 pos; ///< view space
		float u, v;
		float r, g, b, a;
	};
	struct Tri {
		Vert v[3];
		const Material3D *mat;
		float depth;
		bool sprite = false; ///< drawScreenQuad: textures without mipmaps
		int lit = -1;        ///< lighting=enhanced, deferred: its entry in _litTris
	};
	/** lighting=enhanced: the per-pixel lighting of a deferred triangle */
	struct LitTri {
		Render::LitVertex v[3];
		int lighting; ///< in _lightingList
	};

	Vec3 light(const Vec3 &p, const Vec3 &n, const Vec3 &base, bool unlit,
	           const std::vector<Light3D> &objLights) const;
	/** Draws an opaque triangle (or a deferred one when its turn comes) */
	void emit(const Tri &t);
	/** With @p lit and @p lighting: lit per pixel (lighting=enhanced on the GPU) */
	void draw(const Tri &t, bool depthTest, const Render::LitVertex *lit = nullptr, const Render::Lighting *lighting = nullptr);

	struct Gpu;
	/** Binds the GPU's context (until endFrame()) */
	Gpu *gpu();

	/** A GPU renderer with the options @p want; nullptr and @p why when there is none */
	std::unique_ptr<Gpu> makeGpu(const GraphicsOptions &want, std::string &why);
	/** With @p tryGpu false the software rasteriser draws, whatever the settings say */
	std::string applySettings(bool tryGpu);
	/** The GPU draws no more (its context was lost): the software rasteriser from now on */
	void gpuLost();

	Render::Rasterizer _raster;
	std::unique_ptr<Gpu> _gpu;  ///< the GPU renderer, or none
	GraphicsOptions _gpuWanted; ///< what _gpu was made with
	GraphicsOptions _options;
	Rect _viewport;
	Mat4 _view;
	Vec3 _cameraPos;
	float _zoom, _aspect, _far;
	Vec3 _ambient;
	std::vector<Light3D> _lights;
	std::vector<Tri> _deferred;
	int _triangles;
	Stopwatch _viewClock, _viewCpu;  ///< since beginFrame()
	// lighting=enhanced
	std::vector<LitTri> _litTris;              ///< of the deferred triangles
	std::vector<Render::Lighting> _lightingList;
	bool _gloss = false;
	Vec3 _glossLight;
	float _glossParams[3] = {};
	const Material3D *_glossPaint = nullptr;
	Material3D _shadowMaterial;
	Vec3 _clearColour; ///< of beginFrame() (the shadow darkens it)
};

} // End of namespace Gearhead

#endif // GEARHEAD_RENDERER3D_H
