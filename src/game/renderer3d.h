// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_RENDERER3D_H
#define GEARHEAD_RENDERER3D_H

#include "game/base.h"
#include "game/cardata.h"
#include "game/math3d.h"
#include "core/perf.h"
#include "render/rasterizer.h"

namespace Gearhead {

class Gfx;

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
 * Software 3D device modelled on the VMech video drivers (docs/logic/alibi_api.md):
 * the driver transforms and lights on the CPU (ambient + directional + point
 * lights with linear fall-off, vertex colour added), culls with the stored
 * face normals and defers translucent polygons, sorted back to front.
 * Rasterisation (Z buffer, texture MODULATE, blending) is done by Render::Rasterizer.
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
	 * @p vertexColours optionally replaces the vertex colours (the gloss pass writes them)
	 */
	void drawMesh(const Mesh3D &mesh, const Mat4 &world, const std::vector<const Material3D *> &materials,
	              const std::vector<Vec3> *vertexColours = nullptr);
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
	/** Draw the deferred translucent polygons and copy the viewport to the front page */
	void endFrame(Gfx &gfx);

	int trianglesDrawn() const { return _triangles; }
	/** Threads of the rasteriser (0: as many as the CPU has, at most 4) */
	void setThreads(int threads);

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
	};

	Vec3 light(const Vec3 &p, const Vec3 &n, const Vec3 &base, bool unlit,
	           const std::vector<Light3D> &objLights) const;
	/** Draws an opaque triangle (or a deferred one when its turn comes) */
	void emit(const Tri &t);
	void draw(const Tri &t, bool depthTest);

	Render::Rasterizer _raster;
	Rect _viewport;
	Mat4 _view;
	Vec3 _cameraPos;
	float _zoom, _aspect, _far;
	Vec3 _ambient;
	std::vector<Light3D> _lights;
	std::vector<Tri> _deferred;
	int _triangles;
	Stopwatch _viewClock, _viewCpu;  ///< since beginFrame()
};

} // End of namespace Gearhead

#endif // GEARHEAD_RENDERER3D_H
