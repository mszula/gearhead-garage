// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_MECHANIC_H
#define GEARHEAD_MECHANIC_H

#include "game/base.h"
#include "game/car.h"
#include "game/decals.h"

namespace Gearhead {

class MsvcRandom;
class TLVChunk;
class TLVWriter;
struct Job;

enum {
	kNumMechanicSlots = 10,
	kMechanicIdCarDev = 666,
	kMechanicIdJobDev = 667,
	kCompletedJobWords = 64,
	kMaxLotCars = 12
};

/** SkillLevel table (g_SkillTable): the display clamps the index */
const char *skillName(int index);

/** SkillLevel (0x20 bytes): ranges for random cars (Auto_randomize) */
struct SkillLevel {
	int index;
	const char *name;
	float condCentre[2];   ///< +0x08
	float condSpread[2];   ///< +0x10
	float partFraction[2]; ///< +0x18
};
/** SkillLevel_get: clamped to 0..4 */
const SkillLevel &skillLevel(int index);
/**
 * Auto_randomize with the ranges of a skill level, drawn fraction first, then
 * spread, then centre (Mechanic_addNewCar, Auction_generateCar)
 */
void randomizeForSkill(CarInstance *car, int skillIndex, MsvcRandom &rnd);

/** Seconds as "HH:MM:SS" (FormatDuration, compact) */
std::string formatWorkTime(int seconds);
/** Seconds as "1 hour and 2 minutes and 3 seconds" (FormatDuration, long form) */
std::string formatDuration(int seconds);

/**
 * The parts of one car model the player owns (PartsBank, 0x30 bytes): the
 * parts bin shown in the workshop and the junkyard stock.
 */
struct PartsBank {
	int modelId = 0;
	std::vector<Part *> yard; ///< +0x08, PBANK_INYARDPART
	std::vector<Part *> bin;  ///< +0x1c, PBANK_INBINPART

	~PartsBank();
	bool load(const TLVChunk &c);
	void save(TLVWriter &w) const;
};

/**
 * The player profile (Mechanic, mechanic.cpp, 0x394 bytes in the original).
 * Loading and saving keep the original's chunk order, so a profile is
 * written back byte for byte.
 */
class Mechanic {
public:
	Mechanic();
	~Mechanic();

	/** Mechanic_init */
	void init(const std::string &name, int id, float cash, int skillIndex);

	/**
	 * Mechanic_readTLV; false leaves the mechanic as he was. @p carUnreadable tells that the save is good, but the
	 * file of a car in it cannot be read: signing in would drop its parts, and the next save lose them.
	 */
	bool load(SeekableReadStream &stream, bool *carUnreadable = nullptr);
	/**
	 * The save has a car, or a part of one, that the game has not got: load() leaves it out like the original,
	 * and the next save loses it. (Fan-made cars without their files, which the original would lose as well.)
	 * Leaves @p stream at its start, for load()
	 */
	static bool needsMissingCar(SeekableReadStream &stream);
	/** Mechanic_saveToDisk + Mechanic_writeBody, same chunk order */
	bool save(WriteStream &stream) const;
	/**
	 * Mechanic_save: write Mechanics\<id>.mek. When that fails (false; the player is told) the
	 * state stays in memory, for reloadFromDisk() and saveUnsaved()
	 */
	bool saveToDisk();
	/** Writes the state that saveToDisk() could not; true when there is none (left) */
	bool saveUnsaved();
	bool hasUnsaved() const { return _unsaved.size() != 0; }
	/** Mechanic_saveIfReal: not for dev mechanics or while a job runs */
	void saveIfReal();
	/**
	 * Mechanic_load: re-read Mechanics\<id>.mek (a job is abandoned), or the state of the last
	 * save where that did not get into the file. When it cannot be read the mechanic stays as it is
	 */
	bool reloadFromDisk();

	// Money
	/** Mechanic_canAfford */
	bool canAfford(int amount) const { return _cash >= (float)amount; }
	/** Mechanic_pay: "You don't have the cash!" if short */
	bool pay(int amount, bool sound);
	/** Mechanic_addRepairCost */
	void addRepairCost(int amount);
	void drawName() const;
	/** Mechanic_drawCash */
	void drawCash() const;

	// Cars
	/** Mechanic_addNewCar: a random car of model @p carId (dev mechanics / tests) */
	CarInstance *addNewCar(int carId);
	/** Mechanic_buyCar */
	void buyCar(CarInstance *car, float price);
	/** Mechanic_sellCurrentCar */
	void sellCurrentCar(float price);
	/** The parts bank of a model (nullptr if none) */
	PartsBank *findBank(int modelId) const;

	// Parts
	/** Mechanic_ensureBank: the bank of the car's model, created and filled once */
	void ensureBank(CarInstance *car);
	/** Mechanic_restockYard: a few parts come and go every junkyard visit */
	void restockYard();
	/** Mechanic_buyYardPart: junkyard -> parts bin for trunc(price) */
	bool buyYardPart(Part *part);
	/** JunkYard_returnPart: refund and back to the junkyard */
	void returnYardPart(Part *part);
	/** Mechanic_removePart: car -> parts bin */
	bool removePart(Part *part);
	/** Mechanic_attachPart: parts bin -> car */
	bool attachPart(Part *part);
	/**
	 * Mechanic_repairAll (SP1): pays for and repairs every part of the region (0 = all) in
	 * condition 1 or 2, as long as the money lasts (Delete + Page Down in the workshop)
	 */
	void repairAll(int region);
	/** Mechanic_repairPart: blocks while misc\repair.wav plays */
	void repairPart(Part *part);
	/** Mechanic_sellPart: scrap a bin part to the junkyard */
	void sellPart(Part *part);
	/** Mechanic_buyDecal: a pack of copies; owned decals stack */
	void buyDecal(const DecalData *d);
	/** Mechanic_useDecal: one copy used; false when the last one was (the entry is deleted) */
	bool useDecal(OwnedDecal *od);
	/** Mechanic_updateCurrentCar */
	void updateCurrentCar(int region);

	// Messages (the standard message box, Mechanic+0x80)
	void msgNoCash();
	void msgCarLotFull();
	void msgAssemblyError(const AssemblyError &err);
	void msgCarComplete();

	// Clock and skill
	/** Mechanic_update + Mechanic_tickSkillAndTime */
	void update();
	/** Mechanic_checkSkill */
	void checkSkill();
	/** Mechanic_advanceSkill */
	void advanceSkill(int level);

	// Jobs
	bool isJobCompleted(int jobId) const;
	/** Mechanic_setJobCompleted */
	void setJobCompleted(int jobId);
	/** Mechanic_countCompletedJobs */
	int countCompletedJobs() const;

	std::string _name;
	int _id;
	float _cash;
	int _skillIndex;
	int _totalCareerAutos;
	int _totalWorkTime;      ///< seconds
	int _lastAutoNum;        ///< careerNum of the current car, -1 = none
	int32 _completedJobs[kCompletedJobWords];
	bool _autoJobRequest;
	uint32 _clockTime;       ///< +0x18: game time of the last work-time update
	uint32 _skillCheckTime;  ///< g_LastSkillCheck

	std::vector<OwnedDecal *> _decals; ///< +0x344 MECH_DECAL (owned)
	std::vector<PartsBank *> _banks;  ///< +0x380 (owned)
	std::vector<CarInstance *> _cars; ///< +0x360 the car lot (owned)
	CarInstance *_car;   ///< +0x358 current car (a lot car or the job car; not owned)
	Job *_job;           ///< +0x374 current job
	PartsBank *_bank;    ///< +0x37c parts bank of the current car's model

	int numCars() const { return _cars.size(); }
	bool isDev() const { return _id >= kMechanicIdCarDev; }

private:
	void clear();
	void seedBank(CarInstance *car, PartsBank *bank);

	TLVChunk *_root;   ///< owns the raw chunks below
	MemoryWriteStream _unsaved; ///< the .mek of the last save when it failed, else empty
};

/** What the sign-in roster shows of a profile (MechSummary, MechInfo_loadHeader) */
struct MechSummary {
	std::string name;
	int id;
	std::string skill;
	std::string workTime;
	std::string cars;
	std::string cash;

	bool load(SeekableReadStream &stream);
};

} // End of namespace Gearhead

#endif // GEARHEAD_MECHANIC_H
