// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_JOBGEN_H
#define GEARHEAD_JOBGEN_H

#include "game/base.h"
#include "game/comments.h"

namespace Gearhead {

class CarInstance;
class JobList;
struct Job;
struct Part;
struct PartDef;

/** JOB_ID of every generated job (Job_ctor's default in SP1): bit 2047, which the promotions never count */
const int kRandomJobId = 2047;

/**
 * The random job generator of Service Pack 1 (jobgen.cpp, JobGen 0x8c bytes at JobEngine+0x290).
 * When no file job is left, "Get A Job" asks it for a new one: a random car the skill allows, clusters
 * of neighbouring parts damaged or removed, a fee from the repair prices, and the customer's texts from
 * random.dat's Comments.txt. docs/re/logic/jobgen.md; Crash Fix 1 changes: docs/re/logic/cf1_2002_changes.md 1.2.
 */
class JobGen {
public:
	JobGen();
	~JobGen();

	/** JobGen_generate (SP1, CF1): nullptr without random.dat or an allowed car */
	Job *generate();
	/** Job_loadPhaseImages (SP1) for a generated job: Face/Sad for the request and hints, Face/Happy for the thanks */
	void loadFaces(Job &job, JobList &jobs);
	/** The job of the last generate() (owned; replaced by the next one) */
	Job *last() const { return _job; }

private:
	/** Comments_load: false when Data\Jobs\random\Comments.txt cannot be read */
	bool loadDictionary();
	/** JobGen_makeDamage: regions, clusters, conditions, start stats and the fee */
	void makeDamage(CarInstance &car);
	/** JobGen_pickParts */
	void pickParts(CarInstance &car, int region, int clusters, int size);
	/** JobGen_sortByDistance: every other part, nearest to @p seed first */
	std::vector<Part *> sortByDistance(const CarInstance &car, const Part *seed) const;
	/** JobGen_removePart */
	void removePart(CarInstance &car, Part *part);
	/** JobGen_describe: the problem text */
	std::string describe(CarInstance &car);
	/** JobGen_makePhases: request, hint and thank-you */
	void makePhases(CarInstance &car);
	/** JobGen_chooseOption: the option of a %variable */
	int chooseOption(const std::string &type, int count);
	void expand(std::string &text);

	Comments _dict;
	bool _loaded;      ///< +0x88 the dictionary is read
	bool _failed;      ///< CF1 +0x58: it could not be read, no more random jobs
	Job *_job;         ///< +0x84
	int _partCount[4]; ///< +0x2c parts of the temporary car per region ([0] all)
	int _damaged[4];   ///< +0x3c damaged and missing parts per region ([0] the sum)
	float _frac;       ///< +0x4c PercRange input: damaged / all parts of the region
	float _cond;       ///< +0x50 CondRange input (not 0..1 in the original)
	int _region;       ///< +0x54 RegionName input: the damaged region, 0 if several
	std::vector<Part *> _selected;          ///< +0x58 (removed parts become nullptr)
	std::vector<const PartDef *> _missing;  ///< +0x6c
};

} // End of namespace Gearhead

#endif // GEARHEAD_JOBGEN_H
