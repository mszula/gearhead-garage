// SPDX-License-Identifier: GPL-3.0-or-later
// photo=raytraced (docs/GRAPHICS.md): an offline CPU ray tracer for the camera tool's pictures. It
// takes the scene the workshop view draws (the car's triangles, materials, textures and lights, in
// world space) and keeps the original's light model (ambient + point lights with its linear
// fall-off, the vertex colour added, at most 1), adding what a rasteriser of 1999 could not:
// soft shadows of the light, ambient occlusion, reflections (Fresnel) of the car on itself and of
// the workshop, see-through glass, and a floor that shows only the car's shadow and a faint
// reflection, so that the backdrop stays the colour the original clears to.
// Deterministic: every sample comes from its pixel and its number, whatever the thread count.
#ifndef RENDER_RAYTRACER_H
#define RENDER_RAYTRACER_H

#include <deque>
#include <functional>
#include <vector>

#include "render/rasterizer.h"

namespace Render {

struct RtMaterial {
	float colour[3] = { 1, 1, 1 };  ///< the surface colour (with a texture: what modulates it)
	const Texture *texture = nullptr;
	bool blend = false;             ///< alpha blending (SRC_ALPHA, INV_SRC_ALPHA): see-through by its alpha
	float opacity = 1.0f;           ///< with blend: the alpha (times the texel's), the rest passes straight through
	bool vertexAlpha = false;       ///< with blend: the alpha times the corners' alpha
	bool additive = false;          ///< blend ONE/ONE: adds to what is behind, casts no shadow
	bool emissive = false;          ///< unlit: its colour times the corners' colour (no light)
	bool flat = false;              ///< flat shaded: the face normal
	bool twoSided = false;          ///< else seen from behind it is not there (the original culls it)
	float reflect = 0.0f;           ///< reflectance at normal incidence (Schlick); 0: matte
	float metal = 0.0f;             ///< 1: the reflection is tinted with the colour
	bool gloss = false;             ///< under the gloss layer: the original's pow(N.L, 15) * 0.55 highlight
};

struct RtVertex {
	float p[3];   ///< world space
	float n[3];
	float uv[2];
	float c[3];   ///< added to the light (the original's vertex colour); unlit materials: what the colour is multiplied by
	float alpha;
};

struct RtTriangle {
	RtVertex v[3];
	float normal[3]; ///< the stored face normal (culling, flat shading)
	int material;
};

/** The original's point light ((k1 / |L| - k2) N.L) or a directional one (N.D), soft: a sphere */
struct RtLight {
	bool directional = false;
	float pos[3] = {};    ///< point light
	float dir[3] = {};    ///< directional: towards the light, not normalised (N.D as in the original)
	float colour[3] = { 1, 1, 1 };
	float k1 = 1.0f, k2 = 0.0f;
	float radius = 0.0f;  ///< of the sphere the shadow rays aim at (0: hard shadows)
};

struct RtScene {
	std::vector<RtTriangle> triangles;
	std::vector<RtMaterial> materials;
	std::deque<Texture> textures;      ///< for the materials to point at (the texels stay the caller's)
	std::vector<RtLight> lights;
	float ambient[3] = {};
	float background[3] = { 0, 0, 0 }; ///< the backdrop (what the original clears to)
	bool floor = false;                ///< a floor at floorY that shows only the shadows and a reflection
	float floorY = 0.0f;
	float aoDistance = 0.0f;           ///< ambient occlusion up to this far (0: none)
	float camera[16] = {};             ///< the world matrix of the camera (rows right, up, forward, position)
	float zoom = 1.0f;                 ///< cot(fovY / 2), the original's d
	float aspect = 1.0f;               ///< (viewport w / h) * aspectMul
};

struct RtOptions {
	int width = 640, height = 480;
	int samples = 16;     ///< a pixel (each pass adds one)
	int threads = 0;      ///< 0: as many as the CPU has
	int depth = 3;        ///< reflections and glass, one inside the other
};

/**
 * Renders @p scene into @p rgb (width * height * 3, 0..1, top row first). After each pass (one
 * more sample a pixel) @p progress gets the passes done and the picture so far; it returns false
 * to stop there. Returns the passes done.
 */
int rayTrace(const RtScene &scene, const RtOptions &options, std::vector<float> &rgb,
             const std::function<bool(int, const std::vector<float> &)> &progress = nullptr);

/** The workshop of the reflections (world space, y up), the same as the GPU's lighting=enhanced */
void workshopEnvironment(const float dir[3], float out[3]);

/** A ray against the scene's triangles (the BVH alone, for the tests): the nearest hit's distance or -1 */
class RtBVH {
public:
	explicit RtBVH(const std::vector<RtTriangle> &triangles);
	~RtBVH();
	float intersect(const float origin[3], const float dir[3], int *triangle = nullptr) const;

private:
	friend class RtRenderer;
	struct Impl;
	Impl *_impl;
};

} // namespace Render

#endif
