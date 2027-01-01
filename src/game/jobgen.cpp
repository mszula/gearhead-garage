// SPDX-License-Identifier: GPL-3.0-or-later

#include <cmath>

#include "formats/image.h"
#include "game/base.h"
#include "game/car.h"
#include "game/gearhead.h"
#include "game/gfx.h"
#include "game/jobgen.h"
#include "game/jobs.h"
#include "game/mechanic.h"
#include "game/random.h"
#include "game/resources.h"

namespace Gearhead {

namespace {

const char *const kCommentsPath = "Data\\Jobs\\random\\Comments.txt";

/** MSVC __ftol: truncation through a 64-bit integer, of which the low half is kept */
int ftol(double v) {
	if (!(v > -9.2e18 && v < 9.2e18))
		return 0;
	return (int)(uint32)(uint64)(int64)v;
}

bool contains(const std::vector<Part *> &list, const Part *p) {
	for (uint i = 0; i < list.size(); i++)
		if (list[i] == p)
			return true;
	return false;
}

bool equalsNoCase(const std::string &a, const char *b) {
	return equalsIgnoreCase(a.c_str(), b);
}

int regionOf(const PartDef *pd) {
	return clip(pd->region, 0, 3);
}

/** Part+0x10 -> Mesh+0x58: the part's mesh position (MESH_LOC) */
Vec3 meshPos(const CarInstance &car, const Part *p) {
	const CarModel *model = car.model();
	const int idx = p->def->meshIndex;
	if (idx < 0 || idx >= (int)model->_meshes.size() || !model->_meshes[idx])
		return Vec3(0.0f, 0.0f, 0.0f);
	return model->_meshes[idx]->local.row(3);
}

/** Vec3f_distance on the x87 stack */
double distance(const Vec3 &a, const Vec3 &b) {
	const double dx = (double)(a.x - b.x), dy = (double)(a.y - b.y), dz = (double)(a.z - b.z);
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

} // End of anonymous namespace

JobGen::JobGen() : _loaded(false), _failed(false), _job(nullptr), _frac(0.0f), _cond(0.0f), _region(0) {
	// +0x4c/+0x50 are not set by the constructor in the original (heap garbage until the first
	// region-based text); 0 here
	for (int i = 0; i < 4; i++)
		_partCount[i] = _damaged[i] = 0;
}

JobGen::~JobGen() {
	delete _job;
}

bool JobGen::loadDictionary() {
	SeekableReadStream *s = g_engine->_res->open(kCommentsPath);
	if (!s)
		return false;
	std::string text((size_t)s->size(), '\0');
	if (!text.empty())
		s->read(&text[0], (uint32)text.size());
	delete s;
	_dict.parse(text);
	debugC(1, kDebugGame, "Random jobs: %d variables in %s", (int)_dict.vars().size(), kCommentsPath);
	return true;
}

Job *JobGen::generate() {
	GearheadEngine *e = g_engine;
	MsvcRandom &rnd = e->_rnd;
	Mechanic *m = e->_mechanic;
	// Not in the original: without random.dat (forced version on older data) there are no random jobs
	if (!m || (!_loaded && !e->_res->exists(kCommentsPath)))
		return nullptr;
	if (e->versionAtLeast(kVersionCF1)) {
		// Crash Fix 1 reads the dictionary first; when it cannot, never again
		if (_failed)
			return nullptr;
		if (!_loaded) {
			if (!loadDictionary()) {
				_failed = true;
				return nullptr;
			}
			_dict.advanceAll((int)rnd.frandRaw(20.0f));
			_loaded = true;
		}
	}
	delete _job;
	_job = new Job();
	Job &job = *_job;
	// Job_ctor (SP1): id 2047, no job file, a random colour
	job.id = kRandomJobId;
	job.fileIndex = -1;
	job.carColor = paintColor((int)rnd.frandRaw(26.01f));

	// A random model the skill allows (no exception for the dev mechanics), at most 1000 tries
	e->_cars.unloadUnused();
	const std::vector<CarModel *> *models = &e->_cars.randomPool(rnd, m->_skillIndex);
	CarModel *model = nullptr;
	for (int t = 0; t < 1000 && !models->empty(); t++) {
		const int id = (*models)[ftol(rnd.frand((float)models->size() - 0.001f))]->_id; // AutoDataList_randomId
		CarModel *cd = e->_cars.find(id, false);
		if (cd && cd->_minSkill <= m->_skillIndex) {
			// (an extra car whose file does not come, in a browser without a connection: one of the game's)
			if (cd->_extra && e->_cars.isUnreadable(id)) {
				models = &e->_cars.ownModels();
				continue;
			}
			model = cd;
			break;
		}
	}
	if (!model)
		return nullptr;
	model = e->_cars.find(model->_id, true);
	if (!model)
		return nullptr;

	// A temporary car (whole, Perfect) to pick the damage on
	CarInstance car(model, rnd);
	job.carId = model->_id;
	job.carColor = model->newPaint(job.carColor);
	JobStat whole;
	whole.type = 1;
	whole.subject = 0;
	whole.condition = 3;
	job.completeStats.push_back(whole);
	car.applyStartStat(whole.type, whole.subject, whole.condition);
	for (int i = 0; i < 4; i++)
		_partCount[i] = 0;
	for (uint i = 0; i < car._parts.size(); i++) {
		_partCount[regionOf(car._parts[i]->def)]++;
		_partCount[0]++;
	}
	makeDamage(car);
	makePhases(car);
	debugC(1, kDebugGame, "Random job: car %d, fee %.2f, %d start stats, %d damaged", job.carId, job.fee,
	       (int)job.startStats.size(), _damaged[0]);
	return _job;
}

void JobGen::makeDamage(CarInstance &car) {
	MsvcRandom &rnd = g_engine->_rnd;
	Job &job = *_job;
	if (!job.startStats.empty())
		return;
	for (int r = 1; r < 4; r++)
		job.legalModes[r] = false;
	JobStat whole;
	whole.type = 1;
	whole.subject = 0;
	whole.condition = 3;
	job.startStats.push_back(whole);
	for (int r = 0; r < 4; r++)
		_damaged[r] = 0;
	_missing.clear();
	_selected.clear();

	// Regions, drawn in this order: whole car (20 %), body, engine, running gear (50 % each)
	bool sel[4];
	sel[0] = rnd.frandRaw(1.0f) > 0.8;
	sel[2] = rnd.frandRaw(1.0f) > 0.5;
	sel[1] = rnd.frandRaw(1.0f) > 0.5;
	sel[3] = rnd.frandRaw(1.0f) > 0.5;
	if (!sel[0] && !sel[1] && !sel[2] && !sel[3])
		sel[0] = true;
	for (int r = 0; r < 4; r++) {
		if (!sel[r])
			continue;
		int clusters = (int)(rnd.frandRaw(2.999f) + 1.0);
		int size = (int)(rnd.frandRaw(4.999f) + 1.0);
		if (r == 0) {
			clusters *= 3;
			size *= 3;
		}
		pickParts(car, r, clusters, size);
		if (r == 0)
			break;
	}

	// The condition of every picked part: -1 (gone) 15 %, 0 22 %, 1 32 %, 2 32 %
	for (uint i = 0; i < _selected.size(); i++) {
		Part *part = _selected[i];
		if (!part)
			continue;
		int c = (int)(rnd.frandRaw(4.999f) + -1.999);
		if (c < 0 && rnd.frandRaw(1.0f) > 0.75)
			c = (int)(rnd.frandRaw(2.999f) + 1.0 + (double)(float)c);
		if (c == 0 && rnd.frandRaw(1.0f) > 0.5)
			c = (int)(rnd.frandRaw(1.999f) + 1.0 + (double)(float)c);
		// One scrapped part per region: any later part of that region becomes 1
		const uint stats = job.startStats.size();
		for (uint k = 0; k < stats; k++) {
			const JobStat &s = job.startStats[k];
			if (s.condition != 0 || s.type != 0)
				continue;
			const PartDef *pd = car.model()->findPart(s.subject);
			if (pd && pd->region == part->def->region)
				c = 1;
		}
		JobStat st;
		st.type = 0;
		st.subject = part->def->id;
		st.condition = c;
		job.startStats.push_back(st);
		if (c < 0) {
			removePart(car, part);
		} else {
			part->condition = c;
			if (c == 0)
				job.fee = job.fee + part->def->costMax;
			else
				job.fee = (float)((double)part->repairCost() + (double)job.fee);
			_damaged[regionOf(part->def)]++;
			job.legalModes[regionOf(part->def)] = true;
		}
	}
	job.fee = (float)((double)job.fee * 1.25);
	for (int r = 1; r < 4; r++)
		_damaged[0] += _damaged[r];
}

void JobGen::pickParts(CarInstance &car, int region, int clusters, int size) {
	MsvcRandom &rnd = g_engine->_rnd;
	for (int k = 0; k < clusters; k++) {
		// A random seed part of the region that is not picked yet; it stays undamaged itself
		Part *seed = nullptr;
		for (int t = 0; t < 1000 && !car._parts.empty(); t++) {
			const int idx = clip((int)rnd.frandRaw((float)((double)car._parts.size() - 0.01)), 0, (int)car._parts.size() - 1);
			Part *p = car._parts[idx];
			if ((region == 0 || p->def->region == region) && !contains(_selected, p)) {
				seed = p;
				break;
			}
		}
		if (!seed)
			break;
		const std::vector<Part *> near = sortByDistance(car, seed);
		int count = size;
		if ((int)near.size() <= size)
			count = (int)near.size() - 1;
		for (uint i = 0; i < near.size(); i++) {
			Part *p = near[i];
			if ((region == 0 || p->def->region == region) && !contains(_selected, p)) {
				_selected.push_back(p);
				if (--count < 1)
					break;
			}
		}
	}
	for (uint i = 0; i < _selected.size(); i++)
		debugC(2, kDebugGame, " %s", _selected[i]->def->name.c_str());
}

std::vector<Part *> JobGen::sortByDistance(const CarInstance &car, const Part *seed) const {
	const Vec3 base = meshPos(car, seed);
	std::vector<Part *> out;
	for (uint i = 0; i < car._parts.size(); i++) {
		Part *p = car._parts[i];
		if (p == seed)
			continue;
		const float d = (float)distance(base, meshPos(car, p));
		uint j = 0;
		while (j < out.size() && !((double)d <= distance(base, meshPos(car, out[j]))))
			j++;
		out.insert(out.begin() + j, p);
	}
	return out;
}

void JobGen::removePart(CarInstance &car, Part *part) {
	Job &job = *_job;
	// Every part that is gone afterwards (the part and what had to come off first) is missing
	std::vector<uintptr_t> before;
	std::vector<int> ids;
	for (uint i = 0; i < car._parts.size(); i++) {
		before.push_back((uintptr_t)car._parts[i]);
		ids.push_back(car._parts[i]->def->id);
	}
	car.removePartRecursive(part->def->id);
	for (uint i = 0; i < before.size(); i++) {
		bool still = false;
		for (uint k = 0; k < car._parts.size() && !still; k++)
			still = (uintptr_t)car._parts[k] == before[i];
		if (still)
			continue;
		for (uint k = 0; k < _selected.size(); k++)
			if ((uintptr_t)_selected[k] == before[i])
				_selected[k] = nullptr;
		const PartDef *pd = car.model()->findPart(ids[i]);
		if (!pd)
			continue;
		_missing.push_back(pd);
		_damaged[regionOf(pd)]++;
		job.fee = job.fee + pd->costMax;
		job.legalModes[regionOf(pd)] = true;
	}
}

std::string JobGen::describe(CarInstance &car) {
	const bool fix = g_engine->fixOriginalBugs();
	std::string text;
	int regions = 0;
	_region = 0;
	for (int r = 1; r < 4; r++) {
		if (_damaged[r]) {
			regions++;
			_region = r;
		}
	}
	if (regions > 1)
		_region = 0;

	if (_damaged[0] < 3) {
		// Part by part: "PartDam" for every damaged part, "PartGone" for every missing one
		int n = 0;
		for (uint i = 0; i < car._parts.size(); i++) {
			const Part *p = car._parts[i];
			if (p->condition == 3)
				continue;
			if (n++ > 0)
				text += "%And ";
			if (fix) {
				// The original leaves +0x4c/+0x50 as the previous job set them
				_cond = (float)(3 - p->condition) / 3.0f;
				_frac = (float)_damaged[0] / (float)std::max(1, _partCount[0]);
			}
			text += _dict.lookup("PartDam");
			Comments::replaceAll(text, "%PartName", p->def->name);
			expand(text);
		}
		n = 0;
		for (uint i = 0; i < _missing.size(); i++) {
			// Quirk: "%And " before the first missing part even when nothing came before
			if (i == 0 && !(fix && text.empty()))
				text += "%And ";
			if (n++ > 0)
				text += "%And ";
			text += _dict.lookup("PartGone");
			Comments::replaceAll(text, "%PartName", _missing[i]->name);
			expand(text);
		}
		return text;
	}

	if (regions == 1) {
		_frac = (float)_damaged[_region] / (float)_partCount[_region];
		// Quirk: CondRange gets the minimum condition itself (0..3, the direction reversed)
		const int minCond = car.minCondition(_region);
		_cond = fix ? (float)(3 - minCond) / 3.0f : (float)minCond;
		text = _dict.lookup("RegionPerc");
		expand(text);
		return text;
	}

	const char *first, *fallback;
	if (g_engine->_rnd.frandRaw(1.0f) <= 0.5) {
		first = "Cause";
		fallback = "Symptom";
	} else {
		first = "Symptom";
		fallback = "Cause";
	}
	static const char *const kRegionKeys[4] = { "Complete", "Engine", "Body", "RGear" };
	if (regions == 3) {
		text = _dict.lookup(first, kRegionKeys[0]);
		if (text.empty())
			text = _dict.lookup(fallback, kRegionKeys[0]);
		expand(text);
		return text;
	}
	int n = 0;
	for (int r = 1; r < 4; r++) {
		if (!_damaged[r])
			continue;
		if (n++ > 0)
			text += "%And ";
		_frac = (float)_damaged[r] / (float)_partCount[r];
		// Quirk: not divided by 3, so any damage gives the strongest word
		const int minCond = car.minCondition(r);
		_cond = fix ? (float)(3 - minCond) / 3.0f : (float)(3 - minCond);
		std::string s = _dict.lookup(first, kRegionKeys[r]);
		if (s.empty())
			s = _dict.lookup(fallback, kRegionKeys[r]);
		expand(s);
		text += s;
	}
	expand(text);
	return text;
}

void JobGen::makePhases(CarInstance &car) {
	MsvcRandom &rnd = g_engine->_rnd;
	Job &job = *_job;
	if (!_loaded) {
		// Service Pack 1 reads the dictionary here, after the car (Crash Fix 1: in generate())
		loadDictionary();
		_dict.advanceAll((int)rnd.frandRaw(20.0f));
		_loaded = true;
	}
	const std::string problem = describe(car);
	JobPhase request;
	request.type = 0;
	const std::string pre = _dict.lookup("PreReq");
	if (rnd.frandRaw(1.0f) > 0.5)
		request.text = pre;
	request.text += problem;
	const std::string post = _dict.lookup("PostReq");
	if (rnd.frandRaw(1.0f) > 0.5)
		request.text += post;
	expand(request.text);
	job.phases.push_back(request);
	JobPhase hint;
	hint.type = 1;
	hint.text = problem;
	job.phases.push_back(hint);
	JobPhase thanks;
	thanks.type = 2;
	thanks.text = _dict.lookup("Thank");
	expand(thanks.text);
	job.phases.push_back(thanks);
}

int JobGen::chooseOption(const std::string &type, int count) {
	if (equalsNoCase(type, "Random"))
		return (int)g_engine->_rnd.frandRaw((float)count);
	if (equalsNoCase(type, "CondRange"))
		return (int)((double)(float)count * (double)_cond);
	if (equalsNoCase(type, "PercRange"))
		return (int)((double)(float)count * (double)_frac);
	if (equalsNoCase(type, "RegionName"))
		return (int)((double)_region / 4.0 * (double)count);
	return 0;
}

void JobGen::expand(std::string &text) {
	_dict.expand(text, [this](const std::string &type, int count) { return chooseOption(type, count); });
}

void JobGen::loadFaces(Job &job, JobList &jobs) {
	// Both names first (the face lists move in step with the customers' texts), then the pictures
	const std::string names[2] = { _dict.lookup("Face", "Sad"), _dict.lookup("Face", "Happy") };
	const PixelFormat &fmt = g_engine->_gfx->format();
	for (int slot = 0; slot < 2; slot++) {
		Surface *dst = jobs.phaseImageSlot(slot);
		SeekableReadStream *s = g_engine->_res->open("Data\\Jobs\\random\\" + names[slot]);
		if (!s)
			continue;
		std::vector<byte> data((size_t)s->size());
		if (!data.empty())
			s->read(data.data(), (uint32)data.size());
		delete s;
		const size_t dot = names[slot].rfind('.');
		Formats::Image img;
		if (dot == std::string::npos || !Formats::decodeImage(data.data(), data.size(), names[slot].c_str() + dot + 1, img))
			continue;
		Formats::resizeAlibi(img, 75, 75);
		Surface face(img.w, img.h, fmt);
		const byte *p = img.rgba.data();
		for (int y = 0; y < img.h; y++)
			for (int x = 0; x < img.w; x++, p += 4)
				face.setPixel(x, y, fmt.ARGBToColor(p[3], p[0], p[1], p[2]));
		dst->copyFrom(face);
	}
	for (uint i = 0; i < job.phases.size(); i++)
		job.phases[i].image = jobs.phaseImageSlot(job.phases[i].type == 2 ? 1 : 0);
}

} // End of namespace Gearhead
