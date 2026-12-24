// SPDX-License-Identifier: GPL-3.0-or-later

#include <initializer_list>
#include <thread>

#include "core/config.h"
#include "core/str.h"
#include "game/base.h"
#include "game/detection.h"
#include "game/gfx.h"
#include "game/renderer3d.h"
#ifdef GHG_GLES2
#include "platform/gl_context.h"
#include "render/gles2/gles2_device.h"
#endif

namespace Gearhead {

/** The GPU renderer (docs/GLES2.md): a GL context of its own and the device that draws in it */
struct Renderer3D::Gpu {
#ifdef GHG_GLES2
	std::unique_ptr<Platform::GLContext> context;
	Render::GLES2Device device;

	Gpu() : device(kScreenWidth, kScreenHeight) {}
	~Gpu() {
		if (context && context->makeCurrent()) {
			device.release();
			context->restore();
		}
	}
#endif
};

Renderer3D::Renderer3D() : _raster(kScreenWidth, kScreenHeight), _zoom(1.0f), _aspect(1.0f), _far(1000.0f), _triangles(0) {
}

Renderer3D::~Renderer3D() {
}

namespace {

/**
 * The index of setting @p key's value in @p names, -1 for "auto" (the default); an unknown
 * value is a warning and "auto"
 */
int choice(const char *key, std::initializer_list<const char *> names) {
	Core::Config &cfg = Core::config();
	cfg.registerDefault(key, std::string("auto"));
	const std::string v = cfg.get(key);
	if (v == "auto")
		return -1;
	int i = 0;
	std::string all;
	for (const char *n : names) {
		if (v == n)
			return i;
		all += std::string(n) + ", ";
		i++;
	}
	warning("Unknown %s \"%s\" (%sauto)", key, v.c_str(), all.c_str());
	return -1;
}

#ifdef GHG_GLES2
/** A GL implemented in software (Mesa's llvmpipe and the like): slower than the rasteriser, no use for "auto" */
bool softwareGL(const std::string &description) {
	std::string d = description;
	toLower(d);
	for (const char *s : { "llvmpipe", "softpipe", "swrast", "software", "swiftshader", "gdi generic", "basic render" })
		if (d.find(s) != std::string::npos)
			return true;
	return false;
}
#endif

} // namespace

bool Renderer3D::hasGpuRenderer() {
#ifdef GHG_GLES2
	return true;
#else
	return false;
#endif
}

std::unique_ptr<Renderer3D::Gpu> Renderer3D::makeGpu(const GraphicsOptions &want, std::string &why) {
#ifdef GHG_GLES2
	std::unique_ptr<Gpu> g(new Gpu());
	g->context.reset(Platform::GLContext::create(why));
	if (!g->context)
		return nullptr;
	if (!g->context->makeCurrent()) {
		why = "cannot make the GL context current";
		return nullptr;
	}
	const Platform::GLContext::Api api = g->context->api();
	const Render::GLES2Device::Api dapi = api == Platform::GLContext::kApiES2 ? Render::GLES2Device::kApiES2
	                                    : api == Platform::GLContext::kApiGL21 ? Render::GLES2Device::kApiGL21
	                                                                          : Render::GLES2Device::kApiGLCore;
	const Render::GLES2Device::Antialiasing aa =
		want.antialiasing == GraphicsOptions::kAAMultisample ? Render::GLES2Device::kAAMultisample
		: want.antialiasing == GraphicsOptions::kAASupersample ? Render::GLES2Device::kAASupersample
		                                                        : Render::GLES2Device::kAAOff;
	g->device.setOptions(aa, want.textureFilter, want.enhancedLighting);
	const bool ok = g->device.init(Platform::GLContext::getProc, dapi);
	if (!ok)
		why = g->device.error();
	g->context->restore();
	if (!ok)
		return nullptr;
	return g;
#else
	(void)want;
	why = "this build has no GPU renderer (GHG_GLES2)";
	return nullptr;
#endif
}

std::string Renderer3D::applySettings(bool tryGpu) {
	Core::Config &cfg = Core::config();
	cfg.registerDefault("photo_samples", 16);
	// "auto", the default of each: the most the machine does well. Everything on when the views are
	// drawn on a GPU worth it, the original's look otherwise (each option costs on a weak machine),
	// and always the original's look in automated runs, the reference of the tests.
	const bool automated = cfg.hasKey("gearhead_script");
	const int renderer = choice("renderer", { "software", "gles2" });
	const int aa = choice("antialiasing", { "off", "ssaa", "msaa" });
	const int filter = choice("texture_filter", { "original", "trilinear", "anisotropic" });
	const int lighting = choice("lighting", { "original", "enhanced" });
	const int photo = choice("photo", { "original", "raytraced" });
	std::string notes;
	auto note = [&notes](const std::string &n) { notes += (notes.empty() ? "" : "; ") + n; };

	bool gpu = false;
	if (!hasGpuRenderer()) {
		if (renderer == 1)
			note("this build has no GPU renderer (GHG_GLES2): the software rasteriser draws");
	} else if (tryGpu && (renderer == 1 || (renderer < 0 && !automated))) {
		GraphicsOptions want;
		want.antialiasing = aa < 0 ? GraphicsOptions::kAAMultisample : (GraphicsOptions::Antialiasing)aa;
		want.textureFilter = filter < 0 ? Render::kFilterAnisotropic : (Render::TextureFilter)filter;
		want.enhancedLighting = lighting != 0;
		// A change of the GPU's options makes a new one (they are fixed when it is made)
		const bool same = _gpu && want.antialiasing == _gpuWanted.antialiasing && want.textureFilter == _gpuWanted.textureFilter &&
		                  want.enhancedLighting == _gpuWanted.enhancedLighting;
		if (!same) {
			_gpu.reset();
			std::string why;
			_gpu = makeGpu(want, why);
			_gpuWanted = want;
			if (!_gpu && renderer == 1)
				note("no GPU renderer (" + why + "): the software rasteriser draws");
			else if (!_gpu)
				debugC(1, kDebugGraphics, "renderer=auto: no GPU (%s), the software rasteriser draws", why.c_str());
		}
#ifdef GHG_GLES2
		if (_gpu && renderer < 0 && softwareGL(_gpu->device.describe() + "; " + _gpu->context->hardware())) {
			debugC(1, kDebugGraphics, "renderer=auto: %s (%s) is a GL in software, the rasteriser draws",
			       _gpu->device.describe().c_str(), _gpu->context->hardware().c_str());
			_gpu.reset();
		}
#endif
		gpu = _gpu != nullptr;
	} else {
		_gpu.reset();
	}

	_options = GraphicsOptions();
#ifdef GHG_GLES2
	if (gpu) {
		// What the GPU does of the options, which can be less than asked
		Render::GLES2Device &d = _gpu->device;
		if (aa >= 0 && !d.antialiasingNote().empty())
			note(d.antialiasingNote());
		if (filter >= 0 && !d.textureFilterNote().empty())
			note(d.textureFilterNote());
		if (lighting >= 0 && !d.lightingNote().empty())
			note(d.lightingNote());
		const Render::GLES2Device::Antialiasing got = d.antialiasing();
		_options.antialiasing = got == Render::GLES2Device::kAAMultisample ? GraphicsOptions::kAAMultisample
		                      : got == Render::GLES2Device::kAASupersample ? GraphicsOptions::kAASupersample
		                                                                    : GraphicsOptions::kAAOff;
		_options.textureFilter = d.textureFilter();
		_options.enhancedLighting = _gpuWanted.enhancedLighting && d.canLight();
		debugC(1, kDebugGraphics, "3D views on the GPU: %s%s%s", d.describe().c_str(), _gpu->context->hardware().empty() ? "" : "; ",
		       _gpu->context->hardware().c_str());
	}
#endif
	if (!gpu) {
		// The software rasteriser: supersampling for both kinds of antialiasing, trilinear for both filters
		if (aa == 2)
			note("antialiasing=msaa needs the GPU renderer: supersampling instead");
		if (lighting == 1)
			note("lighting=enhanced needs the GPU renderer");
		_options.antialiasing = aa <= 0 ? GraphicsOptions::kAAOff : GraphicsOptions::kAASupersample;
		_options.textureFilter = filter <= 0 ? Render::kFilterOriginal : Render::kFilterTrilinear;
	}
	// (in a browser on one thread too: a photo takes about 4 s there, its passes shown as they come)
	_options.raytracedPhotos = photo == 1 || (photo < 0 && gpu);
	_raster.setSupersample(!gpu && _options.antialiasing != GraphicsOptions::kAAOff ? 2 : 1);
	_raster.setTextureFilter(gpu ? Render::kFilterOriginal : _options.textureFilter);
	debugC(1, kDebugGraphics, "Graphics: %s, %s, %s textures, %s lighting, %s photos", gpu ? "GPU" : "software rasteriser",
	       _options.antialiasing == GraphicsOptions::kAAMultisample ? "4x MSAA"
	       : _options.antialiasing == GraphicsOptions::kAASupersample ? "2x2 supersampling" : "no antialiasing",
	       _options.textureFilter == Render::kFilterAnisotropic ? "anisotropic"
	       : _options.textureFilter == Render::kFilterTrilinear ? "trilinear" : "original",
	       _options.enhancedLighting ? "enhanced" : "original", _options.raytracedPhotos ? "ray-traced" : "original");
	return notes;
}

void Renderer3D::gpuLost() {
	warning("The GPU renderer lost its GL context: the software rasteriser draws the 3D views until the next change in the Graphics menu");
	applySettings(false);
}

bool Renderer3D::init(const PixelFormat &format) {
	// The rasteriser draws RGB565, the format of the screen
	if (format != PixelFormat::createFormatRGB565())
		return false;
	const std::string notes = applySettings();
	if (!notes.empty())
		warning("Graphics: %s", notes.c_str());
	return true;
}

Renderer3D::Gpu *Renderer3D::gpu() {
#ifdef GHG_GLES2
	if (_gpu)
		_gpu->context->makeCurrent();
#endif
	return _gpu.get();
}

void Renderer3D::setThreads(int threads) {
	if (threads <= 0)
		threads = std::min(4, std::max(1, (int)std::thread::hardware_concurrency()));
	_raster.setThreads(threads);
	debugC(1, kDebugGraphics, "Rasteriser: %d thread(s)", _raster.threads());
}

void Renderer3D::beginFrame(const Rect &viewport, const Vec3 &clearColour) {
#ifdef GHG_GLES2
	// Lost since the last view
	if (_gpu && (!_gpu->context->makeCurrent() || _gpu->context->lost()))
		gpuLost();
#endif
	_viewClock = Stopwatch();
	_viewCpu = Stopwatch(true);
	_deferred.clear();
	_triangles = 0;
	_clearColour = clearColour;
	setViewport(viewport);
#ifdef GHG_GLES2
	if (Gpu *g = gpu()) {
		g->device.clear(clearColour.x, clearColour.y, clearColour.z);
		return;
	}
#endif
	_raster.clear(clearColour.x, clearColour.y, clearColour.z);
}

void Renderer3D::setViewport(const Rect &viewport) {
	// The deferred polygons belong to the current viewport and camera
	flushTranslucent();
	_viewport = viewport;
#ifdef GHG_GLES2
	if (Gpu *g = gpu()) {
		g->device.setViewport(viewport.left, viewport.top, viewport.right, viewport.bottom);
		return;
	}
#endif
	_raster.setViewport(viewport.left, viewport.top, viewport.right, viewport.bottom);
}

void Renderer3D::setCamera(const Mat4 &cameraWorld, float zoom, float nearZ, float farZ, float aspectMul) {
	flushTranslucent();
	_view = cameraWorld.inverse();
	_cameraPos = cameraWorld.row(3);
	// SetPerspective(d, aspectMul, near, far): x_ndc = x*d/(a*z), y_ndc = y*d/z,
	// depth = (1 - d/z)/q with q = 1 - d/far
	_aspect = (float)_viewport.width() / (float)_viewport.height() * aspectMul;
	_zoom = zoom;
	_far = farZ;
	(void)nearZ;
#ifdef GHG_GLES2
	if (Gpu *g = gpu()) {
		g->device.setProjection(zoom, _aspect, farZ);
		return;
	}
#endif
	_raster.setProjection(zoom, _aspect, farZ);
}
Vec3 Renderer3D::light(const Vec3 &p, const Vec3 &n, const Vec3 &base, bool unlit,
                       const std::vector<Light3D> &objLights) const {
	Vec3 lit = unlit ? base : base + _ambient;
	if (!unlit) {
		for (uint i = 0; i < objLights.size(); i++) {
			const Light3D &l = objLights[i];
			if (l.type == Light3D::kDirectional) {
				const float d = n.dot(l.direction);
				if (d >= 0.0f)
					lit += l.colour * d;
			} else {
				const Vec3 L = l.position - p;
				const float d = n.dot(L);
				if (d >= 0.0f) {
					const float len = L.length();
					const float f = len > 0.0f ? (l.k1 / len - l.k2) * d : 0.0f;
					if (f >= 0.0f)
						lit += l.colour * f;
				}
			}
		}
	}
	return Vec3(std::min(lit.x, 1.0f), std::min(lit.y, 1.0f), std::min(lit.z, 1.0f));
}

void glossSurface(const Material3D *m, const Material3D *paint, float &reflect, float &metal) {
	reflect = metal = 0.0f;
	if (!m)
		return;
	for (int c = 0; c < 3; c++)
		if (m == conditionMaterial(c) || m == conditionHighlight(c))
			return;
	if (m == paint || m->translucent() || m->texture) {
		reflect = 0.05f;
		return;
	}
	const float hi = std::max(m->color.x, std::max(m->color.y, m->color.z));
	const float lo = std::min(m->color.x, std::min(m->color.y, m->color.z));
	if (hi >= 0.6f && hi - lo <= 0.15f * hi) {
		reflect = 0.6f;
		metal = 1.0f;
		return;
	}
	reflect = 0.04f;
}

void Renderer3D::setGloss(const Vec3 &lightWorld, float exponent, float scale, float maxValue, const Material3D *paint) {
	if (!_options.enhancedLighting)
		return;
	_gloss = true;
	_glossLight = lightWorld;
	_glossParams[0] = exponent;
	_glossParams[1] = scale;
	_glossParams[2] = maxValue;
	_glossPaint = paint;
}

void Renderer3D::drawContactShadow(const Vec3 &bmin, const Vec3 &bmax) {
	if (!_options.enhancedLighting || !_gpu)
		return;
	// Fades out as the camera comes down to the floor (from below it would darken the car)
	const float height = std::max(bmax.y - bmin.y, 0.001f);
	const float fade = std::min(1.0f, std::max(0.0f, (_cameraPos.y - bmin.y) / height - 0.15f));
	if (fade <= 0.01f)
		return;
	// Opaque (it darkens the cleared background, as stored, which is all there is under it) and
	// without depth writes: the car drawn next covers it
	_shadowMaterial.name = "ContactShadow";
	_shadowMaterial.shadeColor = 0;
	_shadowMaterial.blendSrc = Render::kOne;
	_shadowMaterial.blendDst = Render::kZero;
	_shadowMaterial.flags = Material3D::kFlagTwoSided | Material3D::kFlagTranslucent;
	Render::Lighting shadow;
	shadow.shadow = true;
	const int ri = (int)(std::min(1.0f, std::max(0.0f, _clearColour.x)) * 255.0f);
	const int gi = (int)(std::min(1.0f, std::max(0.0f, _clearColour.y)) * 255.0f);
	const int bi = (int)(std::min(1.0f, std::max(0.0f, _clearColour.z)) * 255.0f);
	const Vec3 background((ri >> 3) / 31.0f, (gi >> 2) / 63.0f, (bi >> 3) / 31.0f);
	// A little larger than the car, on the floor under it
	const float cx = (bmin.x + bmax.x) * 0.5f, cz = (bmin.z + bmax.z) * 0.5f;
	const float hx = (bmax.x - bmin.x) * 0.5f * 1.35f, hz = (bmax.z - bmin.z) * 0.5f * 1.35f;
	const Vec3 corner[4] = { Vec3(cx - hx, bmin.y, cz - hz), Vec3(cx + hx, bmin.y, cz - hz), Vec3(cx + hx, bmin.y, cz + hz),
	                         Vec3(cx - hx, bmin.y, cz + hz) };
	static const float kUV[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
	static const int kIdx[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
	for (int k = 0; k < 2; k++) {
		Tri t;
		t.mat = &_shadowMaterial;
		t.depth = 0.0f;
		Render::LitVertex lv[3];
		for (int j = 0; j < 3; j++) {
			const int i = kIdx[k][j];
			Vert &o = t.v[j];
			o.pos = _view.transformPoint(corner[i]);
			o.u = kUV[i][0];
			o.v = kUV[i][1];
			o.r = background.x;
			o.g = background.y;
			o.b = background.z;
			o.a = 1.0f;
			lv[j] = Render::LitVertex{ corner[i].x, corner[i].y, corner[i].z, 0, 1, 0, 0, 0, 0, 0.45f * fade, 0 };
		}
		draw(t, true, lv, &shadow);
	}
}

void Renderer3D::drawMesh(const Mesh3D &mesh, const Mat4 &world, const std::vector<const Material3D *> &materials,
                          const std::vector<Vec3> *vertexColours, const std::vector<const Material3D *> *under) {
	const Mat4 inv = world.inverse();
	const Mat4 mv = world * _view;
	const Vec3 eye = inv.transformPoint(_cameraPos);

	// Lights in object space (directions are not renormalised, like the original)
	std::vector<Light3D> objLights = _lights;
	for (uint i = 0; i < objLights.size(); i++) {
		objLights[i].position = inv.transformPoint(_lights[i].position);
		objLights[i].direction = inv.transformDir(_lights[i].direction);
	}

	// lighting=enhanced on the GPU: the Gouraud-lit polygons (and the gloss layer) lit per pixel
	// by the same lights; flat and unlit ones stay as they are. The original lights in object
	// space; where the world matrix is rigid (every car mesh) world space gives the same light and
	// one set of lights for the whole view.
	const bool perPixel = _options.enhancedLighting && _gpu && objLights.size() <= 2;
	Render::Lighting pixelLight;
	int pixelLightIndex = -1; ///< in _lightingList, once a deferred triangle needs it
	bool worldSpace = false;
	std::vector<MeshVertex> worldVerts;
	if (perPixel) {
		worldSpace = true;
		for (int r = 0; r < 3 && worldSpace; r++)
			for (int c = 0; c < 3 && worldSpace; c++)
				worldSpace = std::fabs(world.row(r).dot(world.row(c)) - (r == c ? 1.0f : 0.0f)) < 1.0e-4f;
		if (worldSpace) {
			worldVerts.resize(mesh.vertices.size());
			for (uint i = 0; i < mesh.vertices.size(); i++) {
				worldVerts[i] = mesh.vertices[i];
				worldVerts[i].pos = world.transformPoint(mesh.vertices[i].pos);
				worldVerts[i].normal = world.transformDir(mesh.vertices[i].normal);
			}
		}
		const std::vector<Light3D> &ls = worldSpace ? _lights : objLights;
		pixelLight.lights = (int)ls.size();
		for (uint i = 0; i < ls.size(); i++) {
			const Light3D &l = ls[i];
			const bool point = l.type != Light3D::kDirectional;
			const Vec3 &p = point ? l.position : l.direction;
			pixelLight.lightPos[i][0] = p.x;
			pixelLight.lightPos[i][1] = p.y;
			pixelLight.lightPos[i][2] = p.z;
			pixelLight.lightPos[i][3] = point ? 1.0f : 0.0f;
			pixelLight.lightColour[i][0] = l.colour.x;
			pixelLight.lightColour[i][1] = l.colour.y;
			pixelLight.lightColour[i][2] = l.colour.z;
			pixelLight.lightK[i][0] = l.k1;
			pixelLight.lightK[i][1] = l.k2;
		}
		const Vec3 e = worldSpace ? _cameraPos : eye;
		pixelLight.eye[0] = e.x;
		pixelLight.eye[1] = e.y;
		pixelLight.eye[2] = e.z;
		// Column-major object to world rotation: the rows of the (row-vector) world matrix
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++)
				pixelLight.toWorld[r * 3 + c] = worldSpace ? (r == c ? 1.0f : 0.0f) : world.m[r * 4 + c];
		if (_gloss) {
			const Vec3 g = worldSpace ? _glossLight : inv.transformPoint(_glossLight);
			pixelLight.gloss = true;
			pixelLight.glossLight[0] = g.x;
			pixelLight.glossLight[1] = g.y;
			pixelLight.glossLight[2] = g.z;
			for (int i = 0; i < 3; i++)
				pixelLight.glossParams[i] = _glossParams[i];
		}
	}
	const std::vector<MeshVertex> &litVerts = worldSpace ? worldVerts : mesh.vertices;

	// Gouraud colours and view-space positions per vertex
	const uint nv = mesh.vertices.size();
	std::vector<Vec3> lit(nv), view(nv);
	std::vector<bool> litDone(nv);
	for (uint i = 0; i < nv; i++) {
		view[i] = mv.transformPoint(mesh.vertices[i].pos);
		litDone[i] = false;
	}

	for (uint k = 0; k < mesh.polys.size() && k < materials.size(); k++) {
		const Material3D *m = materials[k];
		if (!m)
			continue;
		const MeshPoly &poly = mesh.polys[k];
		const MeshVertex &v0 = mesh.vertices[poly.v[0]];

		// Back-face test with the stored face normal
		if (!m->twoSided() && poly.normal.dot(eye) <= poly.normal.dot(v0.pos))
			continue;

		const bool unlitFlag = m->flags & Material3D::kFlagUnlit;
		if (perPixel && (_gloss || (m->shadeColor == 2 && !unlitFlag))) {
			// lighting=enhanced: the corners carry what the light needs, the GPU lights each pixel
			Tri t;
			t.mat = m;
			t.depth = 0.0f;
			LitTri lt;
			lt.lighting = -1;
			float reflect = 0.0f, metal = 0.0f;
			Vec3 tint(1, 1, 1);
			if (_gloss) {
				const Material3D *u = under && k < under->size() ? (*under)[k] : nullptr;
				glossSurface(u, _glossPaint, reflect, metal);
				if (u && !u->texture)
					tint = u->color;
			}
			for (int j = 0; j < 3; j++) {
				const int vi = poly.v[j];
				const MeshVertex &mv0 = litVerts[vi];
				Vert &v = t.v[j];
				v.pos = view[vi];
				v.u = poly.uv[j][0];
				v.v = poly.uv[j][1];
				const Vec3 c = _gloss ? tint : (m->texture ? Vec3(1, 1, 1) : m->color);
				v.r = c.x;
				v.g = c.y;
				v.b = c.z;
				v.a = m->shadeAlpha == 1 ? m->alpha : (m->shadeAlpha == 2 ? mv0.alpha : 1.0f);
				t.depth = std::max(t.depth, v.pos.z);
				const Vec3 e = _gloss ? Vec3() : (vertexColours ? (*vertexColours)[vi] : mv0.colour) + _ambient;
				lt.v[j] = Render::LitVertex{ mv0.pos.x, mv0.pos.y, mv0.pos.z, mv0.normal.x, mv0.normal.y, mv0.normal.z,
				                             e.x, e.y, e.z, reflect, metal };
			}
			if (m->translucent()) {
				if (pixelLightIndex < 0) {
					_lightingList.push_back(pixelLight);
					pixelLightIndex = (int)_lightingList.size() - 1;
				}
				lt.lighting = pixelLightIndex;
				_litTris.push_back(lt);
				t.lit = (int)_litTris.size() - 1;
				_deferred.push_back(t);
			} else {
				draw(t, true, lt.v, &pixelLight);
			}
			continue;
		}
		Vec3 cols[3];
		if (m->shadeColor == 0) {
			cols[0] = cols[1] = cols[2] = Vec3(1, 1, 1);
		} else if (m->shadeColor == 1) {
			cols[0] = cols[1] = cols[2] = light(v0.pos, poly.normal, m->emissive, unlitFlag, objLights);
		} else {
			for (int j = 0; j < 3; j++) {
				const int vi = poly.v[j];
				const Vec3 &cv = vertexColours ? (*vertexColours)[vi] : mesh.vertices[vi].colour;
				if (unlitFlag) {
					cols[j] = cv;
				} else {
					if (!litDone[vi]) {
						lit[vi] = light(mesh.vertices[vi].pos, mesh.vertices[vi].normal, cv, false, objLights);
						litDone[vi] = true;
					}
					cols[j] = lit[vi];
				}
			}
		}

		Tri t;
		t.mat = m;
		t.depth = 0.0f;
		for (int j = 0; j < 3; j++) {
			Vert &v = t.v[j];
			v.pos = view[poly.v[j]];
			v.u = poly.uv[j][0];
			v.v = poly.uv[j][1];
			const Vec3 c = m->texture ? cols[j] : cols[j].mul(m->color);
			v.r = c.x;
			v.g = c.y;
			v.b = c.z;
			v.a = m->shadeAlpha == 1 ? m->alpha : (m->shadeAlpha == 2 ? mesh.vertices[poly.v[j]].alpha : 1.0f);
			t.depth = std::max(t.depth, v.pos.z);
		}

		if (m->translucent())
			_deferred.push_back(t);
		else
			emit(t);
	}
}

void Renderer3D::drawBillboard(const Vec3 &pos, float halfSize, float depthBias, const Material3D *mat) {
	Vec3 v = _view.transformPoint(pos);
	if (v.z < 1.0f)
		v.z = 1.0f;
	if (v.z >= _far)
		return;
	// Screen-space (NDC) centre and half size
	const float cx = v.x * _zoom / (_aspect * v.z), cy = v.y * _zoom / v.z;
	const float hx = halfSize * _zoom / (_aspect * v.z), hy = halfSize * _zoom / v.z;
	float z = v.z - depthBias;
	if (z < 1.0f)
		z = 1.0f;
	// The original's pre-transformed vertices are never clipped; our depth range starts at d
	z = std::max(z, _zoom * 1.001f);
	static const float kCorner[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
	static const float kUV[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
	Tri t[2];
	for (int k = 0; k < 2; k++) {
		static const int kIdx[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
		t[k].mat = mat;
		t[k].depth = z;
		for (int j = 0; j < 3; j++) {
			const int i = kIdx[k][j];
			Vert &o = t[k].v[j];
			// A view-space point at depth z that projects to the wanted NDC position
			const float nx = cx + kCorner[i][0] * hx, ny = cy + kCorner[i][1] * hy;
			o.pos = Vec3(nx * _aspect * z / _zoom, ny * z / _zoom, z);
			o.u = kUV[i][0];
			o.v = kUV[i][1];
			o.r = o.g = o.b = 1.0f;
			o.a = mat->alpha;
		}
		if (mat->translucent())
			_deferred.push_back(t[k]);
		else
			emit(t[k]);
	}
}

void Renderer3D::drawScreenQuad(const Rect &r, float u0, float v0, float u1, float v1, const Material3D *mat, float depth) {
	// A sprite at (or near) the far plane is a background: drawn without depth test or write
	const bool background = depth >= _far * 0.9f;
	const float z = background ? _zoom * 2.0f : std::max(depth, _zoom * 1.001f);
	const float vw = (float)_viewport.width(), vh = (float)_viewport.height();
	const float xs[2] = { (r.left - _viewport.left) / vw * 2.0f - 1.0f, (r.right - _viewport.left) / vw * 2.0f - 1.0f };
	const float ys[2] = { 1.0f - (r.top - _viewport.top) / vh * 2.0f, 1.0f - (r.bottom - _viewport.top) / vh * 2.0f };
	const float us[2] = { u0, u1 }, vs[2] = { v0, v1 };
	static const int kCorner[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
	static const int kIdx[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
	for (int k = 0; k < 2; k++) {
		Tri t;
		t.mat = mat;
		t.depth = z;
		t.sprite = true;
		for (int j = 0; j < 3; j++) {
			const int *cn = kCorner[kIdx[k][j]];
			Vert &o = t.v[j];
			o.pos = Vec3(xs[cn[0]] * _aspect * z / _zoom, ys[cn[1]] * z / _zoom, z);
			o.u = us[cn[0]];
			o.v = vs[cn[1]];
			o.r = o.g = o.b = 1.0f;
			o.a = mat->shadeAlpha == 1 ? mat->alpha : 1.0f;
		}
		if (background)
			draw(t, false);
		else if (mat->translucent())
			_deferred.push_back(t);
		else
			emit(t);
	}
}

void Renderer3D::draw(const Tri &t, bool depthTest, const Render::LitVertex *lit, const Render::Lighting *lighting) {
	const Material3D *m = t.mat;
	Render::Texture tex;
	Render::DrawState st;
	if (m->texture && m->texture->size > 0 && !m->texture->rgba.empty()) {
		const Texture3D *t3 = m->texture;
		tex.size = t3->size;
		tex.rgba = t3->rgba.data();
		tex.bilinear = t3->flags & 1;
		tex.clampU = t3->flags & 4;
		tex.clampV = t3->flags & 8;
		tex.id = t3->id;
		tex.version = t3->version;
		tex.mipmaps = !t.sprite;
		st.texture = &tex;
	}
	st.blendSrc = m->blendSrc;
	st.blendDst = m->blendDst;
	st.depthTest = depthTest;
	st.depthWrite = depthTest && !m->translucent();
	Render::Vertex v[3];
	for (int j = 0; j < 3; j++) {
		const Vert &s = t.v[j];
		v[j] = Render::Vertex{ s.pos.x, s.pos.y, s.pos.z, s.u, s.v, s.r, s.g, s.b, s.a };
	}
	_triangles++;
#ifdef GHG_GLES2
	if (Gpu *g = gpu()) {
		if (lit && lighting)
			g->device.drawLitTriangle(v, lit, st, *lighting);
		else
			g->device.drawTriangle(v[0], v[1], v[2], st);
		return;
	}
#else
	(void)lit;
	(void)lighting;
#endif
	_raster.drawTriangle(v[0], v[1], v[2], st);
}

void Renderer3D::emit(const Tri &t) {
	if (t.lit >= 0) {
		const LitTri &lt = _litTris[t.lit];
		draw(t, true, lt.v, &_lightingList[lt.lighting]);
		return;
	}
	draw(t, true);
}

void Renderer3D::flushTranslucent() {
	// Translucent polygons, back to front
	std::vector<Tri *> order;
	for (uint i = 0; i < _deferred.size(); i++)
		order.push_back(&_deferred[i]);
	std::stable_sort(order.begin(), order.end(), [](const Tri *a, const Tri *b) { return a->depth > b->depth; });
	for (uint i = 0; i < order.size(); i++)
		emit(*order[i]);
	_deferred.clear();
	_litTris.clear();
	_lightingList.clear();
}

bool Renderer3D::endFrame(Gfx &gfx) {
	flushTranslucent();
	Surface &front = gfx.front();
	Rect r = _viewport;
	r.clip(Rect(kScreenWidth, kScreenHeight));
#ifdef GHG_GLES2
	if (Gpu *g = gpu()) {
		// The readback: the GPU finishes the view, the game draws over it and reads it like any page
		bool ok;
		if (r.isValidRect() && !r.isEmpty())
			ok = g->device.read(r.left, r.top, r.right, r.bottom, (uint16 *)front.getBasePtr(r.left, r.top), front.pitch);
		else
			ok = g->device.read(0, 0, 0, 0, nullptr, 0);
		ok = ok && !g->context->lost();
		g->context->restore();
		if (!ok) {
			gpuLost();
			return false;
		}
		perf().view3d.add(_viewClock.ms());
		perf().view3dCpu.add(_viewCpu.ms());
		return true;
	}
#endif
	// The viewport into the page (with supersampling, each pixel the average of its samples)
	if (r.isValidRect() && !r.isEmpty())
		_raster.resolve(r.left, r.top, r.right, r.bottom, (uint16 *)front.getBasePtr(r.left, r.top), front.pitch);
	else
		_raster.finish();
	perf().view3d.add(_viewClock.ms());
	perf().view3dCpu.add(_viewCpu.ms());
	return true;
}

} // End of namespace Gearhead
