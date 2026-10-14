// SPDX-License-Identifier: GPL-3.0-or-later

#include <thread>

#include "game/base.h"
#include "game/detection.h"
#include "game/gfx.h"
#include "game/renderer3d.h"

namespace Gearhead {

Renderer3D::Renderer3D() : _raster(kScreenWidth, kScreenHeight), _zoom(1.0f), _aspect(1.0f), _far(1000.0f), _triangles(0) {
}

Renderer3D::~Renderer3D() {
}

bool Renderer3D::init(const PixelFormat &format) {
	// The rasteriser draws RGB565, the format of the screen
	return format == PixelFormat::createFormatRGB565();
}

void Renderer3D::setThreads(int threads) {
	if (threads <= 0)
		threads = std::min(4, std::max(1, (int)std::thread::hardware_concurrency()));
	_raster.setThreads(threads);
	debugC(1, kDebugGraphics, "Rasteriser: %d thread(s)", _raster.threads());
}

void Renderer3D::beginFrame(const Rect &viewport, const Vec3 &clearColour) {
	_viewClock = Stopwatch();
	_viewCpu = Stopwatch(true);
	_deferred.clear();
	_triangles = 0;
	setViewport(viewport);
	_raster.clear(clearColour.x, clearColour.y, clearColour.z);
}

void Renderer3D::setViewport(const Rect &viewport) {
	// The deferred polygons belong to the current viewport and camera
	flushTranslucent();
	_viewport = viewport;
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

void Renderer3D::drawMesh(const Mesh3D &mesh, const Mat4 &world, const std::vector<const Material3D *> &materials,
                          const std::vector<Vec3> *vertexColours) {
	const Mat4 inv = world.inverse();
	const Mat4 mv = world * _view;
	const Vec3 eye = inv.transformPoint(_cameraPos);

	// Lights in object space (directions are not renormalised, like the original)
	std::vector<Light3D> objLights = _lights;
	for (uint i = 0; i < objLights.size(); i++) {
		objLights[i].position = inv.transformPoint(_lights[i].position);
		objLights[i].direction = inv.transformDir(_lights[i].direction);
	}

	// Gouraud colours and view-space positions per vertex
	const uint nv = mesh.vertices.size();
	std::vector<Vec3> lit(nv), litUnlit(nv), view(nv);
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

void Renderer3D::draw(const Tri &t, bool depthTest) {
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
	_raster.drawTriangle(v[0], v[1], v[2], st);
	_triangles++;
}

void Renderer3D::emit(const Tri &t) {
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
}

void Renderer3D::endFrame(Gfx &gfx) {
	flushTranslucent();
	_raster.finish();
	Surface &front = gfx.front();
	Rect r = _viewport;
	r.clip(Rect(kScreenWidth, kScreenHeight));
	for (int y = r.top; y < r.bottom; y++)
		memcpy(front.getBasePtr(r.left, y), _raster.pixels() + y * kScreenWidth + r.left, r.width() * 2);
	perf().view3d.add(_viewClock.ms());
	perf().view3dCpu.add(_viewCpu.ms());
}

} // End of namespace Gearhead
