// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_CARDATA_H
#define GEARHEAD_CARDATA_H

#include "game/base.h"
#include "game/math3d.h"

namespace Gearhead {

class MsvcRandom;
class Resources;
class Sound;
class TLVChunk;

enum {
	kPaintMaterialIndex = 666, ///< POLY_MATINDEX of body-paint polygons
	kMaxTextureSize = 256,
	kMaxMeshes = 4096,         ///< MESH_INDEX is below (the game's cars: 66 at most)
	kMaxPartDepth = 64,        ///< parts that need each other in a row (the game's cars: 5 at most)
	kNumPaintColors = 27
};

/** Square power-of-two RGBA texture (Texture_makePow2: at most 256) */
struct Texture3D {
	std::string name;
	int size = 0;
	uint32 flags = 1;              ///< TEX_FLAGS: bit0 bilinear, bit2/3 clamp U/V
	std::vector<byte> rgba;      ///< size * size * 4, top row first
	uint32 version = 0;            ///< bumped whenever the pixels change (for a renderer that keeps copies)
	const uint32 id;               ///< unique in the run (with version: which copy a renderer has)

	Texture3D();
	Texture3D(const Texture3D &) = delete;
	Texture3D &operator=(const Texture3D &) = delete;
	void create(int sz);
	void fill(byte r, byte g, byte b);
	void setPixel(int x, int y, byte r, byte g, byte b);
};

/** Material (0x40 bytes in the original, Material_ctor) */
struct Material3D {
	enum {
		kFlagTranslucent = 1,
		kFlagTwoSided = 2,
		kFlagUnlit = 0x800
	};

	int shadeColor = 2;            ///< 0 unlit, 1 flat, 2 Gouraud
	int shadeAlpha = 0;            ///< 0 opaque, 1 material alpha, 2 vertex alpha
	int blendSrc = 1;              ///< blend enum: 0 ZERO 1 ONE 2 SRC_COLOR 3 INV_SRC_COLOR 4 SRC_ALPHA 5 INV_SRC_ALPHA ...
	int blendDst = 0;
	std::string name;
	Texture3D *texture = nullptr;  ///< MAT_TEXINDEX1, modulated with the lit colour
	Vec3 color = Vec3(0.5f, 0.5f, 0.6f);
	float alpha = 1.0f;
	Vec3 emissive;
	uint32 flags = 0;

	bool translucent() const { return flags & kFlagTranslucent; }
	bool twoSided() const { return flags & kFlagTwoSided; }
	/** Material_updateTranslucency for materials created at runtime */
	void updateTranslucency();
};

struct MeshVertex {
	Vec3 pos;
	Vec3 normal;
	Vec3 colour;   ///< added to the lit colour (0 unless the gloss pass writes it)
	float alpha = 1.0f;
};

struct MeshPoly {
	int v[3];
	float uv[3][2];
	int fileMaterial;  ///< POLY_MATINDEX (kPaintMaterialIndex = paint)
	Vec3 normal;       ///< face normal, normalize((v1 - v0) x (v2 - v0))
};

/** A mesh of a car model (CD_AUTOMESH / CD_SPECMESH) */
struct Mesh3D {
	std::string name;
	int index = -1;
	Mat4 local;        ///< rows MESH_MATRIXX/Y/Z, translation MESH_LOC
	std::vector<MeshVertex> vertices;
	std::vector<MeshPoly> polys;
	Vec3 boundsMin, boundsMax;   ///< in world (car) space

	/** Shell meshes ("$01", "^01_"...): second character '0', always shown */
	bool isShell() const { return name.size() > 1 && name[1] == '0'; }
};

/** CD_PARTDATA (PartData, 0xe4 bytes) */
struct PartDef {
	int id = -1;
	std::string name;
	std::string meshName;
	int region = -1;                     ///< 1 engine, 2 body, 3 running gear
	float costMin = 0.0f, costMax = 0.0f;
	std::vector<int> attachDep, removeDep;
	uint32 mutexSet = 0;
	bool custom = false;
	bool visibleInCar = true;            ///< PD_VIC
	bool amea = false;
	int special = 0;
	std::vector<Vec3> bolts;
	std::vector<int> multiMaterials;   ///< indices into CarModel::materials
	std::vector<int> switchPolys;      ///< cumulative poly counts, -1 terminated
	int meshIndex = -1;
	std::vector<int> paintPolys;       ///< polys of the mesh drawn with the car paint (region 2 only)
};

/** CD_SOUND_IGNITION: an ignition sound that replaces misc\\carstart.wav while the part is installed */
struct IgnitionSound {
	int partId = -1;
	Sound *sound = nullptr; ///< owned
};

/** A car model loaded from a .car file (AutoData) */
class CarModel {
public:
	CarModel();
	~CarModel();

	/** Header only (CD_ID, CD_NAME, CD_MINSKILL), like AutoData_loadHeader */
	bool loadHeader(Resources &res, const std::string &path);
	/** Full load (AutoData_load) */
	bool load(Resources &res);
	/** Frees all but the header and the parts' definitions, which parts of the player's may point to */
	void unload();
	bool isLoaded() const { return _loaded; }

	const PartDef *findPart(int id) const;

	/**
	 * The paint of a new car: the factory's, which only files made for this port name, or else @p random,
	 * as the original paints every car
	 */
	Vec3 newPaint(const Vec3 &random) const { return _hasFactoryColour ? _factoryColour : random; }

	int _id;
	std::string _name;
	int _minSkill;
	std::string _path;
	bool _extra = false; ///< not the game's own: of Platform::carsDir()
	int _instances = 0;  ///< the CarInstances of it, which use its meshes and materials

	std::vector<Texture3D *> _textures;
	std::vector<Material3D *> _materials;
	std::vector<Mesh3D *> _meshes;       ///< indexed by MESH_INDEX (may contain nullptr)
	std::vector<Mesh3D *> _specMeshes;   ///< same indexing
	std::vector<PartDef *> _parts;       ///< file order
	std::vector<IgnitionSound> _ignitionSounds;
	bool _hasFactoryColour = false;      ///< CD_FACTORYCOLOR
	Vec3 _factoryColour;

private:
	SeekableReadStream *open(Resources &res) const;
	bool read(Resources &res);
	Mesh3D *readMesh(const TLVChunk &c);
	void clear();
	bool _loaded;
};

/**
 * Every car model of Data\Cars, loaded (header only) at start-up (AutoDataList), and then those of
 * Platform::carsDir(): fan-made ones, which the original finds in Data\Cars when a player puts them there.
 * The folders in it are groups of their own for randomPool()
 */
class CarList {
public:
	~CarList();
	void loadAll(Resources &res);
	/** AutoData_find: optionally loads the full model (nullptr also when its file cannot be read) */
	CarModel *find(int id, bool load);
	/**
	 * The game has the model, but its file cannot be read. A file whose header is damaged too (it was cut
	 * short) does not say which model it is: with one of those any unknown model may be the one
	 */
	bool isUnreadable(int id) { return find(id, false) ? !find(id, true) : _hasNameless; }
	const std::vector<CarModel *> &models() const { return _models; }
	/** The game's own ones */
	const std::vector<CarModel *> &ownModels() const { return _own; }
	/**
	 * What a random car for a mechanic of @p skill is drawn from: every model, as in the original. With
	 * extra ones, those or the game's own by the number of each that the skill allows, but the extra ones
	 * at most every second time: there may be ten times as many. Of several folders of extra ones each has
	 * its share by the number of its cars too, a big one no more than the game's own would have: a few cars
	 * beside a hundred would hardly ever come up otherwise
	 */
	const std::vector<CarModel *> &randomPool(MsvcRandom &rnd, int skill) const;
	/**
	 * Unloads the extra models that no car uses, when there are more than @p keep: the original never
	 * does, but it has a dozen of them, not hundreds. Not while a screen shows parts of one
	 */
	void unloadUnused(uint keep = 0);

private:
	void add(Resources &res, const std::string &path, bool extra);

	std::vector<CarModel *> _models; ///< _own, then _extra (owned)
	std::vector<CarModel *> _own, _extra;
	std::vector<std::vector<CarModel *>> _extraFolders; ///< _extra by the folder they are in
	Resources *_res = nullptr;
	bool _hasNameless = false; ///< a car file could not even be listed
};

/** Part condition levels (g_CondLevels): 0 Scrap, 1 Barely, 2 Worn, 3 Perfect */
const char *conditionName(int condition);
/** Material drawn on every polygon of a damaged part (CondLevel +0x94) */
const Material3D *conditionMaterial(int condition);
/** Highlight material (CondLevel +0x14): Show Condition, hovered parts, bin markers */
const Material3D *conditionHighlight(int condition);
/** CondLevel +0x08 status colour (16-bit modes) */
Vec3 conditionColour(int condition);

/** The materials of the four condition levels (CondLevels_initColors), owned by the engine */
class ConditionMaterials {
public:
	ConditionMaterials();
	const Material3D *material(int condition) const;
	const Material3D *highlight(int condition) const;

private:
	Material3D _material[4];
	Material3D _highlight[4];
};

/** TEX_BITMAP -> square power-of-two RGBA texture (bilinear resample when needed) */
void decodeTextureBitmap(const TLVChunk &bm, Texture3D &tex);
/** Texture_makePow2: RGBA pixels -> square power of two, at most 256 */
void textureFromRGBA(int w, int h, const std::vector<byte> &rgba, Texture3D &tex);
/** BITMAP_* chunk -> RGBA pixels (formats 8, 0xb, 16, 24, 0x20) */
bool decodeBitmapPixels(const TLVChunk &bm, int &w, int &h, std::vector<byte> &rgba);
/** Bitmap_resize of a true-colour bitmap */
void resizeRGBA(int w, int h, const std::vector<byte> &src, int dw, int dh, std::vector<byte> &dst);

/** TLV bitmap (TEX_BITMAP, JOBPHASEIMAGE, DD_IMAGE) converted to a 2D surface */
Surface *decodeBitmapSurface(const TLVChunk &bm, const PixelFormat &format);

/** g_PaintColors from Gfx24\PaintColors.tga (27 colours, divided by 256) */
void loadPaintColors(Resources &res);
Vec3 paintColor(int index);

} // End of namespace Gearhead

#endif // GEARHEAD_CARDATA_H
