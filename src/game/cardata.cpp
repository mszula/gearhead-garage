// SPDX-License-Identifier: GPL-3.0-or-later

#include "formats/image.h"
#include "game/base.h"
#include "game/cardata.h"
#include "game/detection.h"
#include "game/gearhead.h"
#include "game/random.h"
#include "game/renderer3d.h"
#include "game/resources.h"
#include "game/sound.h"
#include "game/tlv.h"
#include "platform/fs.h"

namespace Gearhead {

// ---------------------------------------------------------------- Texture3D

static uint32 g_nextTextureId = 0;

Texture3D::Texture3D() : id(++g_nextTextureId) {
}

void Texture3D::create(int sz) {
	size = sz;
	rgba.resize(sz * sz * 4);
	fill(0, 0, 0);
}

void Texture3D::fill(byte r, byte g, byte b) {
	for (uint i = 0; i + 3 < rgba.size(); i += 4) {
		rgba[i] = r;
		rgba[i + 1] = g;
		rgba[i + 2] = b;
		rgba[i + 3] = 255;
	}
	version++;
}

void Texture3D::setPixel(int x, int y, byte r, byte g, byte b) {
	if (x < 0 || y < 0 || x >= size || y >= size)
		return;
	byte *p = &rgba[(y * size + x) * 4];
	p[0] = r;
	p[1] = g;
	p[2] = b;
	p[3] = 255;
	version++;
}

static int pow2Floor(int v) {
	int p = 1;
	while (p * 2 <= v)
		p *= 2;
	return p;
}

bool decodeBitmapPixels(const TLVChunk &bm, int &w, int &h, std::vector<byte> &src) {
	w = bm.getInt(kTag_BITMAP_WIDTH);
	h = bm.getInt(kTag_BITMAP_HEIGHT);
	const int fmt = bm.getInt(kTag_BITMAP_FORMAT);
	const TLVChunk *dataChunk = bm.find(kTag_BITMAP_DATA);
	const TLVChunk *palChunk = bm.find(kTag_BITMAP_PALETTE);
	if (w <= 0 || h <= 0 || w > Formats::kMaxImageSize || h > Formats::kMaxImageSize || !dataChunk)
		return false;
	const byte *data = dataChunk->data().data();
	const uint32 dataSize = dataChunk->data().size();
	// Every format has at least a byte per pixel: a few bytes of a file are not worth 64 MB of black
	if ((uint32)(w * h) > dataSize)
		return false;

	src.resize(w * h * 4);
	for (int i = 0; i < w * h; i++) {
		byte r = 0, g = 0, b = 0;
		if (fmt == 16 && (uint32)i * 2 + 1 < dataSize) {
			const uint16 v = readLE16(data + i * 2);
			r = ((v >> 11) & 31) << 3 | ((v >> 11) & 31) >> 2;
			g = ((v >> 5) & 63) << 2 | ((v >> 5) & 63) >> 4;
			b = (v & 31) << 3 | (v & 31) >> 2;
		} else if (fmt == 24 && (uint32)i * 3 + 2 < dataSize) {
			b = data[i * 3];
			g = data[i * 3 + 1];
			r = data[i * 3 + 2];
		} else if ((fmt == 8 || fmt == 0xb) && (uint32)i < dataSize && palChunk) {
			const byte idx = data[i];
			const std::vector<byte> &pal = palChunk->data();
			if ((uint)idx * 3 + 2 < pal.size()) {
				r = pal[idx * 3];
				g = pal[idx * 3 + 1];
				b = pal[idx * 3 + 2];
			}
		} else if (fmt == 0x20 && (uint32)i * 4 + 3 < dataSize) {
			b = data[i * 4];
			g = data[i * 4 + 1];
			r = data[i * 4 + 2];
		}
		src[i * 4] = r;
		src[i * 4 + 1] = g;
		src[i * 4 + 2] = b;
		src[i * 4 + 3] = 255;
	}
	return true;
}

Surface *decodeBitmapSurface(const TLVChunk &bm, const PixelFormat &format) {
	int w, h;
	std::vector<byte> src;
	if (!decodeBitmapPixels(bm, w, h, src))
		return nullptr;
	Surface *s = new Surface(w, h, format);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			const byte *p = &src[(y * w + x) * 4];
			s->setPixel(x, y, format.RGBToColor(p[0], p[1], p[2]));
		}
	return s;
}

void resizeRGBA(int w, int h, const std::vector<byte> &src, int dw, int dh, std::vector<byte> &dst) {
	// Bitmap_resize for true-colour bitmaps: 2x2 bilinear, 16.16 steps, 4-bit weights
	dst.resize(dw * dh * 4);
	if (w <= 0 || h <= 0)
		return;
	const uint32 stepX = ((uint32)w << 16) / dw, stepY = ((uint32)h << 16) / dh;
	for (int y = 0; y < dh; y++) {
		const uint32 sy = y * stepY;
		const int y0 = std::min<int>(sy >> 16, h - 1), y1 = std::min(y0 + 1, h - 1);
		const int fy = (sy >> 12) & 15;
		for (int x = 0; x < dw; x++) {
			const uint32 sx = x * stepX;
			const int x0 = std::min<int>(sx >> 16, w - 1), x1 = std::min(x0 + 1, w - 1);
			const int fx = (sx >> 12) & 15;
			for (int c = 0; c < 4; c++) {
				const int a = src[(y0 * w + x0) * 4 + c] * (16 - fx) + src[(y0 * w + x1) * 4 + c] * fx;
				const int b = src[(y1 * w + x0) * 4 + c] * (16 - fx) + src[(y1 * w + x1) * 4 + c] * fx;
				dst[(y * dw + x) * 4 + c] = (byte)((a * (16 - fy) + b * fy) >> 8);
			}
		}
	}
}

void textureFromRGBA(int w, int h, const std::vector<byte> &src, Texture3D &tex) {
	const int size = std::min<int>(std::max(pow2Floor(w), pow2Floor(h)), kMaxTextureSize);
	tex.create(size);
	if (size == w && size == h) {
		memcpy(tex.rgba.data(), src.data(), src.size());
		return;
	}
	for (int y = 0; y < size; y++) {
		const float fy = std::max(0.0f, (y + 0.5f) * h / size - 0.5f);
		const int y0 = std::min<int>((int)fy, h - 1), y1 = std::min(y0 + 1, h - 1);
		const float ty = fy - y0;
		for (int x = 0; x < size; x++) {
			const float fx = std::max(0.0f, (x + 0.5f) * w / size - 0.5f);
			const int x0 = std::min<int>((int)fx, w - 1), x1 = std::min(x0 + 1, w - 1);
			const float tx = fx - x0;
			for (int c = 0; c < 4; c++) {
				const float a = src[(y0 * w + x0) * 4 + c] * (1 - tx) + src[(y0 * w + x1) * 4 + c] * tx;
				const float b = src[(y1 * w + x0) * 4 + c] * (1 - tx) + src[(y1 * w + x1) * 4 + c] * tx;
				tex.rgba[(y * size + x) * 4 + c] = (byte)(a * (1 - ty) + b * ty + 0.5f);
			}
		}
	}
	tex.version++;
}

void decodeTextureBitmap(const TLVChunk &bm, Texture3D &tex) {
	int w, h;
	std::vector<byte> src;
	if (!decodeBitmapPixels(bm, w, h, src)) {
		tex.create(1);
		return;
	}
	textureFromRGBA(w, h, src, tex);
}

// ---------------------------------------------------------------- Material3D

void Material3D::updateTranslucency() {
	const bool opaque = (blendSrc == 1 && blendDst == 0 && shadeAlpha <= 0) ||
	                    (blendDst == 0 && (blendSrc == 4 || blendSrc == 5)) ||
	                    ((blendDst == 2 || blendDst == 6) && (blendSrc == 3 || blendSrc == 7));
	if (opaque)
		flags &= ~kFlagTranslucent;
	else
		flags |= kFlagTranslucent;
}

static Vec3 readVec3(const TLVChunk *c) {
	if (!c)
		return Vec3();
	const std::vector<float> f = c->asFloatArray();
	return f.size() >= 3 ? Vec3(f[0], f[1], f[2]) : Vec3();
}

// ---------------------------------------------------------------- CarModel

CarModel::CarModel() : _id(-1), _minSkill(0), _loaded(false) {
}

CarModel::~CarModel() {
	clear();
}

void CarModel::clear() {
	for (uint i = 0; i < _textures.size(); i++)
		delete _textures[i];
	for (uint i = 0; i < _materials.size(); i++)
		delete _materials[i];
	for (uint i = 0; i < _meshes.size(); i++)
		delete _meshes[i];
	for (uint i = 0; i < _specMeshes.size(); i++)
		delete _specMeshes[i];
	for (uint i = 0; i < _parts.size(); i++)
		delete _parts[i];
	for (uint i = 0; i < _ignitionSounds.size(); i++)
		delete _ignitionSounds[i].sound;
	_ignitionSounds.clear();
	_textures.clear();
	_materials.clear();
	_meshes.clear();
	_specMeshes.clear();
	_parts.clear();
	_hasFactoryColour = false;
	_loaded = false;
}

void CarModel::unload() {
	std::vector<PartDef *> parts;
	parts.swap(_parts);
	clear();
	_parts.swap(parts);
}

SeekableReadStream *CarModel::open(Resources &res) const {
	return _extra ? Platform::openFile(_path) : res.open(_path);
}

bool CarModel::loadHeader(Resources &res, const std::string &path) {
	_path = path;
	SeekableReadStream *s = open(res);
	if (!s)
		return false;
	// Only the three values, first in every car's CARDATA: the 3D data is read when the car is
	// loaded (the original parses the whole file here)
	TLVChunk *cd = TLVReader::parseHeader(*s, kTag_CARFILE, kTag_CARDATA, { kTag_CD_ID, kTag_CD_NAME, kTag_CD_MINSKILL });
	delete s;
	if (!cd)
		return false;
	_id = cd->getInt(kTag_CD_ID, -1);
	_name = cd->getString(kTag_CD_NAME);
	_minSkill = cd->getInt(kTag_CD_MINSKILL);
	delete cd;
	return true;
}

Mesh3D *CarModel::readMesh(const TLVChunk &c) {
	Mesh3D *m = new Mesh3D();
	m->name = c.getString(kTag_MESH_NAME);
	m->index = c.getInt(kTag_MESH_INDEX, -1);
	m->local = Mat4::fromAxes(readVec3(c.find(kTag_MESH_MATRIXX)), readVec3(c.find(kTag_MESH_MATRIXY)),
	                          readVec3(c.find(kTag_MESH_MATRIXZ)), readVec3(c.find(kTag_MESH_LOC)));

	const std::vector<const TLVChunk *> verts = c.findAll(kTag_MESH_VERT);
	m->vertices.resize(verts.size());
	for (uint i = 0; i < verts.size(); i++) {
		m->vertices[i].pos = readVec3(verts[i]->find(kTag_VERT_LOC));
		m->vertices[i].normal = readVec3(verts[i]->find(kTag_VERT_NORMAL));
	}

	// (without vertices there is nothing the polygons could mean; everything that draws or picks them reads three)
	const std::vector<const TLVChunk *> polys = verts.empty() ? std::vector<const TLVChunk *>() : c.findAll(kTag_MESH_POLY);
	m->polys.resize(polys.size());
	static const uint kVertTags[3] = { kTag_POLY_VERTINDEX1, kTag_POLY_VERTINDEX2, kTag_POLY_VERTINDEX3 };
	static const uint kMapTags[3] = { kTag_POLY_MAP1, kTag_POLY_MAP2, kTag_POLY_MAP3 };
	for (uint i = 0; i < polys.size(); i++) {
		MeshPoly &p = m->polys[i];
		for (int k = 0; k < 3; k++) {
			p.v[k] = clip<int>(polys[i]->getInt(kVertTags[k]), 0, (int)m->vertices.size() - 1);
			const TLVChunk *uv = polys[i]->find(kMapTags[k]);
			const std::vector<float> f = uv ? uv->asFloatArray() : std::vector<float>();
			p.uv[k][0] = f.size() > 0 ? f[0] : 0.0f;
			p.uv[k][1] = f.size() > 1 ? f[1] : 0.0f;
		}
		p.fileMaterial = polys[i]->getInt(kTag_POLY_MATINDEX, 0);
		const Vec3 &a = m->vertices[p.v[0]].pos, &b = m->vertices[p.v[1]].pos, &cc = m->vertices[p.v[2]].pos;
		p.normal = (b - a).cross(cc - a).normalized();
	}

	// World-space bounds
	for (uint i = 0; i < m->vertices.size(); i++) {
		const Vec3 w = m->local.transformPoint(m->vertices[i].pos);
		if (i == 0) {
			m->boundsMin = m->boundsMax = w;
		} else {
			m->boundsMin = Vec3(std::min(m->boundsMin.x, w.x), std::min(m->boundsMin.y, w.y), std::min(m->boundsMin.z, w.z));
			m->boundsMax = Vec3(std::max(m->boundsMax.x, w.x), std::max(m->boundsMax.y, w.y), std::max(m->boundsMax.z, w.z));
		}
	}
	return m;
}

static bool isPaintTextureName(const std::string &name) {
	std::string n = name;
	toLower(n);
	return startsWith(n, "painton") || endsWith(n, "tex.jpg");
}

bool CarModel::load(Resources &res) {
	if (_loaded)
		return true;
	// The definitions of a model that was unloaded stay the ones that parts point to
	std::vector<PartDef *> known;
	known.swap(_parts);
	bool ok = read(res);
	if (known.empty())
		return ok;
	bool same = ok && _parts.size() == known.size();
	for (uint i = 0; same && i < known.size(); i++)
		same = _parts[i]->id == known[i]->id && _parts[i]->meshIndex == known[i]->meshIndex &&
		       _parts[i]->paintPolys == known[i]->paintPolys;
	if (!same) {
		// (another file by now: as good as none)
		clear();
		ok = false;
	}
	for (PartDef *p : _parts)
		delete p;
	_parts.swap(known);
	return ok;
}

bool CarModel::read(Resources &res) {
	clear();
	SeekableReadStream *s = open(res);
	if (!s)
		return false;
	TLVChunk *root = TLVReader::parseFile(*s, kTag_CARFILE);
	delete s;
	if (!root)
		return false;
	const TLVChunk *cd = root->find(kTag_CARDATA);
	if (!cd) {
		delete root;
		return false;
	}

	for (uint i = 0; i < cd->children().size(); i++) {
		const TLVChunk &c = *cd->children()[i];
		switch (c.id()) {
		case kTag_CD_ID:
			_id = c.asInt();
			break;
		case kTag_CD_NAME:
			_name = c.asString();
			break;
		case kTag_CD_MINSKILL:
			_minSkill = c.asInt();
			break;
		case kTag_CD_FACTORYCOLOR: {
			// (as in PaintColors.tga at most 255 / 256: 1.0 is too much for the 16-bit red of fillPaint())
			const Vec3 v = readVec3(&c);
			auto channel = [](float f) { return f > 0.0f ? std::min(f, 255.0f / 256.0f) : 0.0f; };
			_factoryColour = Vec3(channel(v.x), channel(v.y), channel(v.z));
			_hasFactoryColour = true;
			break;
		}
		case kTag_CD_TEXTURE: {
			Texture3D *t = new Texture3D();
			t->name = c.getString(kTag_TEX_NAME);
			t->flags = c.getInt(kTag_TEX_FLAGS, 1);
			const TLVChunk *bm = c.find(kTag_TEX_BITMAP);
			if (bm)
				decodeTextureBitmap(*bm, *t);
			else
				t->create(1);
			_textures.push_back(t);
			break;
		}
		case kTag_CD_MATERIAL: {
			Material3D *m = new Material3D();
			m->name = c.getString(kTag_MAT_NAME);
			if (c.find(kTag_MAT_COLOR))
				m->color = readVec3(c.find(kTag_MAT_COLOR));
			m->shadeAlpha = c.getInt(kTag_MAT_SHADEALPHA, 0);
			m->shadeColor = c.getInt(kTag_MAT_SHADECOLOR, 2);
			m->blendSrc = c.getInt(kTag_MAT_BLENDSRC, 1);
			m->blendDst = c.getInt(kTag_MAT_BLENDDST, 0);
			m->alpha = c.getFloat(kTag_MAT_ALPHA, 1.0f);
			const int tex = c.getInt(kTag_MAT_TEXINDEX1, -1);
			if (tex >= 0 && tex < (int)_textures.size())
				m->texture = _textures[tex];
			m->updateTranslucency();
			// The file's MAT_FLAGS is read after the automatic translucency and wins
			if (c.find(kTag_MAT_FLAGS))
				m->flags = c.getInt(kTag_MAT_FLAGS);
			_materials.push_back(m);
			break;
		}
		case kTag_CD_PARTDATA: {
			PartDef *p = new PartDef();
			p->id = c.getInt(kTag_PD_ID, -1);
			p->name = c.getString(kTag_PD_NAME);
			p->custom = c.getInt(kTag_PD_CUSTOM) != 0;
			p->region = c.getInt(kTag_PD_REGION, -1);
			p->meshName = c.getString(kTag_PD_MESHNAME);
			p->costMin = c.getFloat(kTag_PD_COSTMIN);
			p->costMax = c.getFloat(kTag_PD_COSTMAX);
			if (c.find(kTag_PD_ATTACHDEP))
				p->attachDep = c.find(kTag_PD_ATTACHDEP)->asIntArray();
			if (c.find(kTag_PD_REMOVEDEP))
				p->removeDep = c.find(kTag_PD_REMOVEDEP)->asIntArray();
			p->mutexSet = (uint32)c.getInt(kTag_PD_MUTEXCSET);
			p->amea = c.getInt(kTag_PD_AMEA) != 0;
			p->visibleInCar = c.getInt(kTag_PD_VIC, 1) != 0;
			p->special = c.getInt(kTag_PD_SPECIAL);
			const std::vector<const TLVChunk *> bolts = c.findAll(kTag_PD_BOLT);
			for (uint b = 0; b < bolts.size(); b++)
				p->bolts.push_back(readVec3(bolts[b]));
			const TLVChunk *mm = c.find(kTag_PD_MULTIMAT);
			if (mm) {
				const std::vector<const TLVChunk *> mats = mm->findAll(kTag_MMAT_MATERIALINDEX);
				for (uint k = 0; k < mats.size(); k++)
					p->multiMaterials.push_back(mats[k]->asInt());
				if (mm->find(kTag_MMAT_SWITCHPOLYLIST))
					p->switchPolys = mm->find(kTag_MMAT_SWITCHPOLYLIST)->asIntArray();
			}
			_parts.push_back(p);
			break;
		}
		case kTag_CD_AUTOMESH:
		case kTag_CD_SPECMESH: {
			Mesh3D *m = readMesh(c);
			std::vector<Mesh3D *> &list = (c.id() == kTag_CD_AUTOMESH) ? _meshes : _specMeshes;
			if (m->index < 0 || m->index >= kMaxMeshes) {
				delete m;
				break;
			}
			if ((int)list.size() <= m->index)
				list.resize(m->index + 1);
			delete list[m->index];
			list[m->index] = m;
			break;
		}
		case kTag_CD_SOUND_IGNITION: {
			// AutoData_readIgnitionSound: IS_WAVFILE holds the WAV data itself
			IgnitionSound is;
			is.partId = c.getInt(kTag_IS_PARTID, -1);
			const TLVChunk *wav = c.find(kTag_IS_WAVFILE);
			if (wav && !wav->data().empty()) {
				is.sound = new Sound();
				if (!is.sound->load(wav->data().data(), wav->data().size())) {
					delete is.sound;
					is.sound = nullptr;
				}
			}
			_ignitionSounds.push_back(is);
			break;
		}
		default:
			// CD_SOUND_NOSTARTER / FALSESTART are never read by the original
			break;
		}
	}
	delete root;
	if (_parts.empty()) {
		// (not a car; the junkyard and the jobs take random parts of it)
		clear();
		return false;
	}

	_specMeshes.resize(std::max(_specMeshes.size(), _meshes.size()));

	// Bind meshes to parts: for each mesh, the first part with that mesh name
	for (uint i = 0; i < _meshes.size(); i++) {
		if (!_meshes[i])
			continue;
		for (uint p = 0; p < _parts.size(); p++) {
			if (equalsIgnoreCase(_parts[p]->meshName, _meshes[i]->name)) {
				_parts[p]->meshIndex = i;
				break;
			}
		}
	}

	// PartData_collectPaintPolys: body parts only
	for (uint p = 0; p < _parts.size(); p++) {
		PartDef *pd = _parts[p];
		if (pd->meshIndex < 0 || pd->region != 2)
			continue;
		const Mesh3D *m = _meshes[pd->meshIndex];
		for (uint k = 0; k < m->polys.size(); k++) {
			const int fm = m->polys[k].fileMaterial;
			const bool paint = fm == kPaintMaterialIndex ||
			                   (fm >= 0 && fm < (int)_materials.size() && _materials[fm]->texture &&
			                    isPaintTextureName(_materials[fm]->texture->name));
			if (paint)
				pd->paintPolys.push_back(k);
		}
	}

	_loaded = true;
	debugC(1, kDebugGame, "Loaded car %d '%s': %d textures, %d materials, %d meshes, %d parts", _id, _name.c_str(),
	       (int)_textures.size(), (int)_materials.size(), (int)_meshes.size(), (int)_parts.size());
	return true;
}

const PartDef *CarModel::findPart(int id) const {
	for (uint i = 0; i < _parts.size(); i++)
		if (_parts[i]->id == id)
			return _parts[i];
	return nullptr;
}

// ---------------------------------------------------------------- CarList

CarList::~CarList() {
	for (uint i = 0; i < _models.size(); i++)
		delete _models[i];
}

void CarList::loadAll(Resources &res) {
	_res = &res;
	const std::vector<std::string> files = res.list("Data\\Cars", "*.car");
	for (uint i = 0; i < files.size(); i++)
		add(res, "Data\\Cars\\" + files[i], false);
	if (Platform::carsDir().empty())
		return;
	// The folder's cars, then those of each folder in it
	std::vector<std::string> folders(1, Platform::carsDir());
	for (uint i = 0; i < folders.size(); i++) {
		const std::string folder = folders[i];
		const uint before = _extra.size();
		std::vector<std::string> names = Platform::listDirectory(folder);
		std::sort(names.begin(), names.end());
		for (const std::string &n : names) {
			const std::string path = Platform::joinPath(folder, n);
			if (n[0] == '.')
				continue;
			if (Platform::matchPattern(n.c_str(), "*.car"))
				add(res, path, true);
			else if (i == 0 && Platform::isDirectory(path))
				folders.push_back(path);
		}
		if (_extra.size() > before)
			_extraFolders.emplace_back(_extra.begin() + before, _extra.end());
	}
	debugC(1, kDebugGame, "%d cars of the game, %d more in %s", (int)_own.size(), (int)_extra.size(), Platform::carsDir().c_str());
}

void CarList::add(Resources &res, const std::string &path, bool extra) {
	CarModel *m = new CarModel();
	m->_extra = extra;
	if (!m->loadHeader(res, path)) {
		warning("Cannot read the car file %s: the game goes on without this car", m->_path.c_str());
		delete m;
		_hasNameless = true;
		return;
	}
	// (a folder of cars often has the game's own too)
	if (extra && find(m->_id, false)) {
		debugC(1, kDebugGame, "Car %d is there already: %s is left out", m->_id, path.c_str());
		delete m;
		return;
	}
	_models.push_back(m);
	(extra ? _extra : _own).push_back(m);
	debugC(1, kDebugGame, "Car %d: %s (%s)", m->_id, m->_name.c_str(), path.substr(path.find_last_of("/\\") + 1).c_str());
}

const std::vector<CarModel *> &CarList::randomPool(MsvcRandom &rnd, int skill) const {
	if (_extra.empty())
		return _models;
	auto allowed = [skill](const std::vector<CarModel *> &list) {
		return std::count_if(list.begin(), list.end(), [skill](const CarModel *m) { return m->_minSkill <= skill; });
	};
	const float own = (float)allowed(_own), extra = (float)allowed(_extra);
	if (own == 0.0f || extra == 0.0f)
		return extra == 0.0f && !_own.empty() ? _own : _extra;
	const float share = std::min(0.5f, extra / (own + extra));
	float r = rnd.frand(1.0f);
	if (r >= share)
		return _own;
	// The same number tells which folder
	std::vector<float> weights;
	float sum = 0.0f;
	for (const std::vector<CarModel *> &folder : _extraFolders) {
		weights.push_back(std::min((float)allowed(folder), own));
		sum += weights.back();
	}
	r *= sum / share;
	const std::vector<CarModel *> *pool = &_extra;
	for (uint i = 0; i < weights.size() && r >= 0.0f; i++) {
		if (weights[i] == 0.0f)
			continue;
		pool = &_extraFolders[i];
		r -= weights[i];
	}
	return *pool;
}

void CarList::unloadUnused(uint keep) {
	std::vector<CarModel *> unused;
	for (CarModel *m : _extra)
		if (m->isLoaded() && !m->_instances)
			unused.push_back(m);
	if (unused.size() <= keep)
		return;
	for (CarModel *m : unused)
		m->unload();
}

CarModel *CarList::find(int id, bool load) {
	for (uint i = 0; i < _models.size(); i++) {
		if (_models[i]->_id == id) {
			// (without its parts a model must not be used: the player's would be dropped, and lost at the next save)
			if (load && !_models[i]->isLoaded() && !(_res && _models[i]->load(*_res))) {
				warning("Cannot read the car file %s", _models[i]->_path.c_str());
				return nullptr;
			}
			return _models[i];
		}
	}
	return nullptr;
}

// ---------------------------------------------------------------- condition levels, paint colours

const char *conditionName(int condition) {
	static const char *const kNames[4] = { "Scrap", "Barely", "Worn", "Perfect" };
	return kNames[clip(condition, 0, 3)];
}

const Material3D *conditionMaterial(int condition) {
	return g_engine->_conditionMaterials.material(condition);
}

// CondLevels_initColors, 16-bit (D3D) status colours
static const float kStatusColour[4][3] = { { 0.25f, 0.25f, 0.25f }, { 0.75f, 0.05f, 0.05f }, { 0.75f, 0.75f, 0.05f }, { 0.05f, 0.5f, 0.05f } };

Vec3 conditionColour(int condition) {
	const float *c = kStatusColour[clip(condition, 0, 3)];
	return Vec3(c[0], c[1], c[2]);
}

const Material3D *conditionHighlight(int condition) {
	return g_engine->_conditionMaterials.highlight(condition);
}

ConditionMaterials::ConditionMaterials() {
	// CondLevels_initColors, 16-bit mode: tint / 255, Gouraud, two-sided
	static const float kTint[4][3] = { { 71, 49, 38 }, { 85, 78, 67 }, { 153, 134, 128 }, { 255, 255, 255 } };
	for (int i = 0; i < 4; i++) {
		Material3D &m = _material[i];
		m.shadeColor = 2;
		m.flags = Material3D::kFlagTwoSided;
		m.color = Vec3(kTint[i][0] / 255.0f, kTint[i][1] / 255.0f, kTint[i][2] / 255.0f);
		m.name = conditionName(i);
		// CondLevel_ctor: the highlight is additive, vertex alpha, Gouraud, two-sided
		Material3D &h = _highlight[i];
		h.blendSrc = 1;
		h.blendDst = 1;
		h.shadeAlpha = 2;
		h.shadeColor = 2;
		h.updateTranslucency();
		h.flags |= Material3D::kFlagTwoSided;
		h.color = conditionColour(i);
		h.name = conditionName(i);
	}
}

const Material3D *ConditionMaterials::material(int condition) const {
	return &_material[clip(condition, 0, 3)];
}

const Material3D *ConditionMaterials::highlight(int condition) const {
	return &_highlight[clip(condition, 0, 3)];
}

void loadPaintColors(Resources &res) {
	const PixelFormat rgb24 = PixelFormat::createFormatRGB24();
	Surface *img = res.loadImage("Data\\Gfx24\\PaintColors.tga", &rgb24);
	if (!img)
		error("Error loading bitmap resource. Data\\Gfx24\\PaintColors.tga");
	for (int i = 0; i < kNumPaintColors; i++) {
		const int x = i % img->w, y = i / img->w;
		if (y >= img->h)
			break;
		byte r, g, b;
		img->format.colorToRGB(img->getPixel(x, y), r, g, b);
		g_engine->_paintColors[i] = Vec3(r / 256.0f, g / 256.0f, b / 256.0f);
	}
	delete img;
}

Vec3 paintColor(int index) {
	return g_engine->_paintColors[clip(index, 0, kNumPaintColors - 1)];
}

} // End of namespace Gearhead
