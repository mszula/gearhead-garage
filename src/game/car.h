// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_CAR_H
#define GEARHEAD_CAR_H

#include "game/base.h"
#include "game/cardata.h"

namespace Gearhead {

class MsvcRandom;
class TLVChunk;
class TLVWriter;

/**
 * One physical part (Part, 0x18 bytes). Parts move between a car, the
 * player's parts bin and the junkyard stock as objects, so they are always
 * handled by pointer.
 */
struct Part {
	const PartDef *def = nullptr;
	int modelId = 0;     ///< PART_AUTOID
	int condition = 3;   ///< 0 Scrap .. 3 Perfect
	float wiggle = 0.0f; ///< PART_VALUEWIGGLE, rand in [-0.2, -0.1] (Service Pack 1: [-0.1, 0.1])

	/** Part_getValue */
	float value() const;
	/** Part_getJunkPrice: junkyard price and scrap value */
	float junkPrice() const;
	/** Part_getRepairCost */
	float repairCost() const;
};

/** Part_ctor: random wiggle, then Part_init (special 4 parts are always perfect) */
Part *createPart(const CarModel *model, const PartDef *def, int condition, MsvcRandom &rnd);
/** Part_load: the condition defaults to 3; nullptr if the PartData does not exist */
Part *loadPart(const TLVChunk &c);
/** Part_save as list @p tag */
void savePart(TLVWriter &w, uint tag, const Part &p);

/** Mechanic+0x34 (PartCheckResult): why a part cannot be attached or removed */
struct AssemblyError {
	enum {
		kAlreadyInstalled = 1,
		kMissingDeps = 2,
		kBlocked = 3,
		kBroken = 4,
		kReplaces = 5
	};
	int code = 0;
	std::vector<int> ids;
};

/** Image_setPixelColor's RGB565 quantisation, expanded back to 8 bits per channel */
void quantizePaint565(const Vec3 &c, byte &r, byte &g, byte &b);

/** A car instance (Auto, auto.cpp) */
class CarInstance {
public:
	CarInstance(CarModel *model, MsvcRandom &rnd);
	~CarInstance();

	CarModel *model() const { return _model; }

	/** Fill the paint texture with one colour (16 bpp: quantised to RGB565 like the original) */
	void fillPaint(const Vec3 &colour);
	/** Image_setPixelColor on the paint texture (call _paintTexture.version++ after a stroke) */
	void paintTexel(int x, int y, const Vec3 &colour);

	/** Auto_findPart */
	Part *findPart(int id) const;
	bool isInstalled(int id) const { return findPart(id) != nullptr; }
	/** Auto_findMutexPart: an installed part sharing a mutex bit with part @p id */
	Part *findMutexPart(int id) const;
	bool hasMutexConflict(const PartDef *pd) const;

	/** Auto_canRemove */
	bool canRemove(const Part *part, AssemblyError &err) const;
	/** Auto_canInstall: broken parts cannot go on */
	bool canInstall(const Part *part, AssemblyError &err) const;
	/** Auto_canAttachId */
	bool canAttachId(int id, AssemblyError *err) const;

	/**
	 * Auto_installRandomPart: install a part in random condition around
	 * @p centre; if only attach dependencies are missing, every dependency is
	 * installed first (1.0 quirk: an already installed one aborts; SP1 counts it as done). Returns
	 * "more parts wanted" (count < maxParts). @p depth counts the dependencies on the way (kMaxPartDepth).
	 */
	bool installRandomPart(int id, float centre, float spread, int maxParts, bool allowCustom, int depth = 0);
	/** Auto_randomize: a shuffled fraction of the stock parts */
	void randomize(float centre, float spread, float fraction);
	/** Auto_removePartRecursive */
	void removePartRecursive(int id, int depth = 0);
	/** JobStat_apply for one start stat */
	void applyStartStat(int type, int subject, int condition);
	/** Auto_isComplete: no non-custom part of the region missing that could be attached */
	bool isComplete(int region) const;
	/** Auto_getMinCondition: 3 if no part of the region is installed */
	int minCondition(int region) const;

	/** Auto_showRegion: mesh visibility and per-polygon materials */
	void showRegion(int region, bool showSpec);
	/** Part_applyMaterials for one installed part */
	void applyPartMaterials(const Part *part);
	/** Give every polygon of the part's mesh one material (condition highlights) */
	void setPartMaterial(const Part *part, const Material3D *mat);
	/** Mesh index of a part's PD_MESHNAME (-1 if the model has none) */
	int partMesh(const PartDef *pd) const { return pd ? pd->meshIndex : -1; }

	/** Auto_load from a MECH_AUTO list; the model is created by the caller */
	void load(const TLVChunk &c);
	/** Auto_save as MECH_AUTO */
	void save(TLVWriter &w) const;

	/** Auto_tryStart */
	void tryStart();
	/** Auto_updateEngine: false when the engine (or the false start) has stopped */
	bool updateEngine();
	/** Auto_stopEngine */
	void stopEngine();
	bool isRunning() const { return _running; }
	bool isFalseStarting() const { return _falseStart; }

	std::vector<Part *> _parts;   ///< installed parts (owned)
	Texture3D _paintTexture;
	Material3D _paintMaterial;

	int _repairTimeMs;    ///< CAR_REPAIRTIME
	float _repairCost;    ///< CAR_REPAIRCOST
	float _purchaseCost;  ///< CAR_PURCHASECOST
	int _careerNum;       ///< CAR_CAREERNUM
	bool _isTop;          ///< CAR_ISTOP: fully restored, the ledger stops

	std::vector<bool> _meshVisible;
	std::vector<bool> _specVisible;
	std::vector<std::vector<const Material3D *> > _polyMaterials;

private:
	const Material3D *fileMaterial(int index) const;
	void applyBaseMaterials(const Part *part);
	void shakeEngine(const Vec3 &offset);

	CarModel *_model;
	MsvcRandom &_rnd;
	bool _running;
	bool _falseStart;
	Vec3 _shake;
};

} // End of namespace Gearhead

#endif // GEARHEAD_CAR_H
