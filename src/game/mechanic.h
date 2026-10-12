/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef GEARHEAD_MECHANIC_H
#define GEARHEAD_MECHANIC_H

#include "common/array.h"
#include "common/str.h"

#include "gearhead/car.h"
#include "gearhead/decals.h"

namespace Common {
class SeekableReadStream;
class WriteStream;
}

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
Common::String formatWorkTime(int seconds);
/** Seconds as "1 hour and 2 minutes and 3 seconds" (FormatDuration, long form) */
Common::String formatDuration(int seconds);

/**
 * The parts of one car model the player owns (PartsBank, 0x30 bytes): the
 * parts bin shown in the workshop and the junkyard stock.
 */
struct PartsBank {
	int modelId = 0;
	Common::Array<Part *> yard; ///< +0x08, PBANK_INYARDPART
	Common::Array<Part *> bin;  ///< +0x1c, PBANK_INBINPART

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
	void init(const Common::String &name, int id, float cash, int skillIndex);

	/** Mechanic_readTLV */
	bool load(Common::SeekableReadStream &stream);
	/** Mechanic_saveToDisk + Mechanic_writeBody, same chunk order */
	bool save(Common::WriteStream &stream) const;
	/** Mechanic_save: write Mechanics\<id>.mek */
	void saveToDisk() const;
	/** Mechanic_saveIfReal: not for dev mechanics or while a job runs */
	void saveIfReal() const;
	/** Mechanic_load: re-read Mechanics\<id>.mek (a job is abandoned) */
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

	Common::String _name;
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

	Common::Array<OwnedDecal *> _decals; ///< +0x344 MECH_DECAL (owned)
	Common::Array<PartsBank *> _banks;  ///< +0x380 (owned)
	Common::Array<CarInstance *> _cars; ///< +0x360 the car lot (owned)
	CarInstance *_car;   ///< +0x358 current car (a lot car or the job car; not owned)
	Job *_job;           ///< +0x374 current job
	PartsBank *_bank;    ///< +0x37c parts bank of the current car's model

	int numCars() const { return _cars.size(); }
	bool isDev() const { return _id >= kMechanicIdCarDev; }

private:
	void clear();
	void seedBank(CarInstance *car, PartsBank *bank);

	TLVChunk *_root;   ///< owns the raw chunks below
};

/** What the sign-in roster shows of a profile (MechSummary, MechInfo_loadHeader) */
struct MechSummary {
	Common::String name;
	int id;
	Common::String skill;
	Common::String workTime;
	Common::String cars;
	Common::String cash;

	bool load(Common::SeekableReadStream &stream);
};

} // End of namespace Gearhead

#endif // GEARHEAD_MECHANIC_H
