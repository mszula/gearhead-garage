// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_JOBS_H
#define GEARHEAD_JOBS_H

#include "game/base.h"
#include "game/math3d.h"

namespace Gearhead {

class CarInstance;
class CarList;
class Mechanic;
class MsvcRandom;
class Resources;
struct PartDef;

struct JobStat {
	int type = 0;        ///< 0 = one part (subject = PD_ID), 1 = region (0 all, 1 engine, 2 body, 3 running gear)
	int subject = 0;
	int condition = -1;  ///< 0 Scrap .. 3 Perfect, -1 = absent
};

struct JobPhase {
	int type = 0;        ///< 0 request, 1 hint/update, 2 thank-you
	std::string text;
	int imageIndex = 0;
	Surface *image = nullptr; ///< portrait, loaded by Job_loadPhaseImages (pool of JobList)
};

/** Job (0x70 bytes, job file record JOBDATA) */
struct Job {
	int id = 0;
	int carId = 0;
	int fileIndex = 0;
	float fee = 0.0f;
	Vec3 carColor;
	bool legalModes[4] = { true, true, true, true };
	bool allowCustomParts = true;
	std::vector<JobPhase> phases;
	std::vector<JobStat> startStats;
	std::vector<JobStat> completeStats;

	int phaseCursor = 0;          ///< +0x30
	CarInstance *car = nullptr;   ///< +0x0c, owned while the job runs

	/** Job_createAuto: a new car painted JOB_CARCOLOR, then the start stats */
	void createCar(CarList &cars, MsvcRandom &rnd);
	/** Job_destroyAuto */
	void destroyCar();
	/** Job_nextPhase: cycles through the phases of one type */
	JobPhase *nextPhase(int type);
	/** Job_isComplete: every JOB_COMPLETESTAT met */
	bool isComplete() const;
	/** Job_isPartAllowed */
	bool isPartAllowed(const PartDef *pd) const;
};

class JobList {
public:
	~JobList();
	/** Jobs_loadAll: every JOBDATA of Data\Jobs\*.jpk */
	void loadAll(Resources &res, MsvcRandom &rnd);
	/** Jobs_pickNext: cheapest uncompleted job whose car the skill allows (later one wins ties) */
	Job *pickNext(const Mechanic &mech, CarList &cars);
	Job *findById(int id);
	/**
	 * Job_loadPhaseImages: portraits from the job's .jpk into the shared pool; a generated
	 * job (file index -1, Service Pack 1) gets the customer's faces from the job generator
	 */
	void loadPhaseImages(Job &job, Resources &res);
	/** Slot @p i of the portrait pool (created when missing; the slots are reused by later jobs) */
	Surface *phaseImageSlot(uint i);

	std::vector<Job> _jobs;
	std::vector<std::string> _fileNames;

private:
	std::vector<Surface *> _phaseImages; ///< g_JobPhaseImages, slot = phase number
};

/** Mechanic::hasCompletedJob (bit test of MECH_COMPLETEDJOBS) */
bool hasCompletedJob(const Mechanic &mech, int jobId);

} // End of namespace Gearhead

#endif // GEARHEAD_JOBS_H
