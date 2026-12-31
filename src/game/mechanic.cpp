// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>

#include "game/base.h"
#include "game/gearhead.h"
#include "game/gfx.h"
#include "game/mechanic.h"
#include "game/sound.h"
#include "game/tlv.h"
#include "game/ui.h"
#include "game/workshop.h"

namespace Gearhead {

static const SkillLevel kSkillTable[5] = {
	{ 0, "Learning", { 3.0f, 3.0f }, { 0.0f, 0.0f }, { 0.95f, 1.00f } },
	{ 1, "Novice", { 2.0f, 3.0f }, { 1.0f, 2.0f }, { 0.85f, 0.90f } },
	{ 2, "Handy", { 0.0f, 3.0f }, { 0.0f, 2.0f }, { 0.75f, 0.85f } },
	{ 3, "Expert", { 0.0f, 2.0f }, { 0.0f, 1.0f }, { 0.30f, 0.60f } },
	{ 4, "God-like", { 0.0f, 1.0f }, { 0.0f, 1.0f }, { 0.05f, 0.30f } }
};

const SkillLevel &skillLevel(int index) {
	return kSkillTable[clip(index, 0, 4)];
}

const char *skillName(int index) {
	// Service Pack 1 renamed the top level
	if (skillLevel(index).index == 4 && g_engine && g_engine->versionAtLeast(kVersionSP1))
		return "Mekada";
	return skillLevel(index).name;
}

std::string formatWorkTime(int seconds) {
	const int h = seconds / 3600;
	const int m = (seconds - 3600 * h) / 60;
	const int s = seconds - 3600 * h - 60 * m;
	return format("%02i:%02i:%02i", h, m, s);
}

std::string formatDuration(int seconds) {
	const int h = seconds / 3600;
	const int m = (seconds - 3600 * h) / 60;
	const int s = seconds - 3600 * h - 60 * m;
	std::string r;
	if (h != 0)
		r += format("%i", h) + (h < 2 ? " hour and " : " hours and ");
	if (m != 0)
		r += format("%i", m) + (m < 2 ? " minute and " : " minutes and ");
	r += format("%i", s) + (s < 2 ? " second" : " seconds");
	return r;
}

// ---------------------------------------------------------------- PartsBank

PartsBank::~PartsBank() {
	for (uint i = 0; i < yard.size(); i++)
		delete yard[i];
	for (uint i = 0; i < bin.size(); i++)
		delete bin[i];
}

bool PartsBank::load(const TLVChunk &c) {
	// PartsBank_load
	for (uint i = 0; i < c.children().size(); i++) {
		const TLVChunk *ch = c.children()[i];
		switch (ch->id()) {
		case kTag_PBANK_AUTOID:
			modelId = ch->asInt();
			break;
		case kTag_PBANK_INBINPART:
		case kTag_PBANK_INYARDPART: {
			Part *p = loadPart(*ch);
			if (p)
				(ch->id() == kTag_PBANK_INBINPART ? bin : yard).push_back(p);
			break;
		}
		default:
			break;
		}
	}
	// Only parts of the bank's model fit the cars that are repaired from it
	for (std::vector<Part *> *list : { &bin, &yard })
		for (uint i = list->size(); i-- > 0;)
			if ((*list)[i]->modelId != modelId) {
				warning("Part %d of car %d cannot be in the parts of car %d", (*list)[i]->def->id, (*list)[i]->modelId, modelId);
				delete (*list)[i];
				removeAt(*list, i);
			}
	return true;
}

void PartsBank::save(TLVWriter &w) const {
	// PartsBank_save
	w.begin(kTag_MECH_PARTSBANK);
	w.writeInt(kTag_PBANK_AUTOID, modelId);
	for (uint i = 0; i < bin.size(); i++)
		savePart(w, kTag_PBANK_INBINPART, *bin[i]);
	for (uint i = 0; i < yard.size(); i++)
		savePart(w, kTag_PBANK_INYARDPART, *yard[i]);
	w.end();
}

static void removeFrom(std::vector<Part *> &list, Part *p) {
	for (uint i = 0; i < list.size(); i++) {
		if (list[i] == p) {
			removeAt(list, i);
			return;
		}
	}
}

// ---------------------------------------------------------------- Mechanic

Mechanic::Mechanic() : _car(nullptr), _job(nullptr), _bank(nullptr), _root(nullptr) {
	init("Mechanic", 0, 0.0f, 0);
}

Mechanic::~Mechanic() {
	clear();
}

void Mechanic::clear() {
	// Every way that replaces or reloads the mechanic comes through here (signing in, loading a slot,
	// giving up a job): the workshop must not keep pointers to the cars, parts and decals that go
	if (g_engine && g_engine->_mechanic == this && g_engine->_workShop)
		g_engine->_workShop->forgetMechanic();
	for (uint i = 0; i < _banks.size(); i++)
		delete _banks[i];
	_banks.clear();
	_bank = nullptr;
	for (uint i = 0; i < _cars.size(); i++)
		delete _cars[i];
	_cars.clear();
	for (uint i = 0; i < _decals.size(); i++)
		delete _decals[i];
	_decals.clear();
	delete _root;
	_root = nullptr;
}

void Mechanic::init(const std::string &name, int id, float cash, int skillIndex) {
	clear();
	_name = name;
	_id = id;
	_cash = cash;
	_skillIndex = skillIndex;
	_totalCareerAutos = 0;
	_totalWorkTime = 0;
	_lastAutoNum = -1;
	for (int i = 0; i < kCompletedJobWords; i++)
		_completedJobs[i] = 0;
	_autoJobRequest = true;
	_clockTime = 0;
	_skillCheckTime = 0;
	_car = nullptr;
	_job = nullptr;
}

/** Extra car models a save's parts may load before those that no car uses are unloaded again */
static const uint kModelsKept = 8;

/** The car models that the cars and the parts in the save are of */
static std::vector<int> neededModels(const TLVChunk &body) {
	std::vector<int> ids;
	auto add = [&ids](int id) {
		if (std::find(ids.begin(), ids.end(), id) == ids.end())
			ids.push_back(id);
	};
	for (const TLVChunk *c : body.children()) {
		if (c->id() == kTag_MECH_AUTO)
			add(c->getInt(kTag_CAR_ID, -1));
		if (c->id() == kTag_MECH_AUTO || c->id() == kTag_MECH_PARTSBANK)
			for (const TLVChunk *p : c->children())
				if (p->id() == kTag_CAR_PART || p->id() == kTag_PBANK_INBINPART || p->id() == kTag_PBANK_INYARDPART)
					add(p->getInt(kTag_PART_AUTOID, 0));
	}
	return ids;
}

/** Whether a car or a part in the save needs a car file that is there but cannot be read */
static bool hasUnreadableCar(const TLVChunk &body) {
	for (int id : neededModels(body)) {
		if (g_engine->_cars.isUnreadable(id))
			return true;
		g_engine->_cars.unloadUnused(kModelsKept);
	}
	return false;
}

bool Mechanic::needsMissingCar(SeekableReadStream &stream) {
	std::unique_ptr<TLVChunk> root(TLVReader::parseFile(stream, kTag_MECHANICFILE));
	stream.seek(0); // (for load())
	const TLVChunk *body = root ? root->find(kTag_MECHANIC) : nullptr;
	if (!body || !body->isList())
		return false;
	// (with a file that does not say which car it is, any may be that one: load() refuses the save then)
	for (int id : neededModels(*body))
		if (!g_engine->_cars.find(id, false) && !g_engine->_cars.isUnreadable(id))
			return true;
	return false;
}

bool Mechanic::load(SeekableReadStream &stream, bool *carUnreadable) {
	TLVChunk *root = TLVReader::parseFile(stream, kTag_MECHANICFILE);
	if (!root)
		return false;
	const TLVChunk *body = root->find(kTag_MECHANIC);
	if (!body || !body->isList()) {
		delete root;
		return false;
	}
	if (hasUnreadableCar(*body)) {
		delete root;
		if (carUnreadable)
			*carUnreadable = true;
		return false;
	}

	init("Mechanic", 0, 0.0f, 0);
	_root = root;
	for (uint i = 0; i < body->children().size(); i++) {
		const TLVChunk *c = body->children()[i];
		switch (c->id()) {
		case kTag_MECH_NAME:
			_name = c->asString();
			break;
		case kTag_MECH_ID:
			_id = c->asInt();
			break;
		case kTag_MECH_CASH:
			_cash = c->asFloat();
			break;
		case kTag_MECH_SKILLINDEX:
			_skillIndex = c->asInt();
			break;
		case kTag_MECH_TOTALCAREERAUTOS:
			_totalCareerAutos = c->asInt();
			break;
		case kTag_MECH_TOTALWORKTIME:
			_totalWorkTime = c->asInt();
			break;
		case kTag_MECH_LASTAUTONUM:
			_lastAutoNum = c->asInt();
			break;
		case kTag_MECH_PARTSBANK: {
			PartsBank *b = new PartsBank();
			b->load(*c);
			_banks.push_back(b);
			g_engine->_cars.unloadUnused(kModelsKept);
			break;
		}
		case kTag_MECH_AUTO: {
			// Auto_load: the model comes from CAR_ID (looked up first)
			CarModel *model = g_engine->_cars.find(c->getInt(kTag_CAR_ID, -1), true);
			if (!model) {
				warning("Couldn't find Auto with ModelNumber == %d", c->getInt(kTag_CAR_ID, -1));
				break;
			}
			CarInstance *car = new CarInstance(model, g_engine->_rnd);
			car->load(*c);
			_cars.push_back(car);
			break;
		}
		case kTag_MECH_DECAL: {
			// OwnedDecal_load: OwnedDecal_init(id) gives numPerBuy copies, then DECAL_COPIES
			OwnedDecal *od = new OwnedDecal();
			od->id = c->getInt(kTag_DECAL_ID);
			od->data = g_engine->_decals.find(od->id);
			od->copies = c->find(kTag_DECAL_COPIES) ? c->getInt(kTag_DECAL_COPIES) : (od->data ? od->data->numPerBuy : 0);
			_decals.push_back(od);
			break;
		}
		case kTag_MECH_COMPLETEDJOBS: {
			const std::vector<int32> words = c->asIntArray();
			for (uint w = 0; w < words.size() && w < kCompletedJobWords; w++)
				_completedJobs[w] = words[w];
			break;
		}
		case kTag_MECH_AUTOJOBREQUEST:
			// read as a byte by the original
			_autoJobRequest = c->data().size() > 0 && c->data()[0] != 0;
			break;
		default:
			// MECH_NUMCURAUTOS is ignored on read; unknown tags are skipped
			break;
		}
	}
	// The current car is the one with careerNum == MECH_LASTAUTONUM, the bank that of its model
	if (_lastAutoNum >= 0) {
		for (uint i = 0; i < _cars.size(); i++) {
			if (_cars[i]->_careerNum == _lastAutoNum) {
				_car = _cars[i];
				_bank = findBank(_car->model()->_id);
				break;
			}
		}
	}
	return true;
}

bool Mechanic::save(WriteStream &stream) const {
	TLVWriter w;
	w.open(kTag_MECHANICFILE);
	w.begin(kTag_MECHANIC);
	w.writeString(kTag_MECH_NAME, _name);
	w.writeInt(kTag_MECH_ID, _id);
	w.writeFloat(kTag_MECH_CASH, _cash);
	w.writeInt(kTag_MECH_SKILLINDEX, _skillIndex);
	w.writeInt(kTag_MECH_NUMCURAUTOS, numCars());
	w.writeInt(kTag_MECH_TOTALCAREERAUTOS, _totalCareerAutos);
	w.writeInt(kTag_MECH_TOTALWORKTIME, _totalWorkTime);
	// Only written with a current car and no active job
	if (_car && !_job)
		w.writeInt(kTag_MECH_LASTAUTONUM, _car->_careerNum);
	for (uint i = 0; i < _banks.size(); i++)
		_banks[i]->save(w);
	for (uint i = 0; i < _cars.size(); i++)
		_cars[i]->save(w);
	for (uint i = 0; i < _decals.size(); i++) {
		// OwnedDecal_save
		w.begin(kTag_MECH_DECAL);
		w.writeInt(kTag_DECAL_ID, _decals[i]->id);
		w.writeInt(kTag_DECAL_COPIES, _decals[i]->copies);
		w.end();
	}
	w.begin(kTag_MECH_COMPLETEDJOBS);
	for (int i = 0; i < kCompletedJobWords; i++)
		w.appendInt(_completedJobs[i]);
	w.end();
	w.writeInt(kTag_MECH_AUTOJOBREQUEST, _autoJobRequest ? 1 : 0);
	w.end();
	return w.close(stream);
}

bool Mechanic::saveToDisk() {
	const bool told = hasUnsaved();
	_unsaved = MemoryWriteStream();
	save(_unsaved);
	if (saveUnsaved())
		return true;
	if (!told)
		g_engine->tellNotSaved(_name);
	return false;
}

bool Mechanic::saveUnsaved() {
	if (!hasUnsaved())
		return true;
	if (!g_engine->writeMechanic(_id, _unsaved))
		return false;
	_unsaved = MemoryWriteStream();
	return true;
}

void Mechanic::saveIfReal() {
	if (_id < kMechanicIdCarDev && !_job)
		saveToDisk();
}

bool Mechanic::reloadFromDisk() {
	debugC(1, kDebugGame, "Loading Mechanic from Disk: %d", _id);
	const int id = _id;
	const uint32 clock = _clockTime, skill = _skillCheckTime;
	SeekableReadStream *s = hasUnsaved() ? new MemoryReadStream(_unsaved.getData(), _unsaved.size()) : g_engine->openMechanic(id);
	const bool ok = s && load(*s);
	delete s;
	if (!ok)
		warning("Cannot read mechanic %d back", id);
	_clockTime = clock;
	_skillCheckTime = skill;
	return ok;
}

// ---------------------------------------------------------------- money

bool Mechanic::pay(int amount, bool sound) {
	if (!canAfford(amount)) {
		msgNoCash();
		return false;
	}
	_cash -= (float)amount;
	addRepairCost(amount);
	drawCash();
	if (sound)
		g_engine->_snd->play("misc\\cashreg.wav");
	return true;
}

void Mechanic::addRepairCost(int amount) {
	if (_car && !_car->_isTop)
		_car->_repairCost = (float)amount + _car->_repairCost;
}

void Mechanic::drawName() const {
	// Mechanic_drawName
	g_engine->_fonts[kFontStandard].drawText(*g_engine->_gfx, _name, Rect(335, 15, 454, 33),
	                                          kAlignCenter, kAlignCenter, kKeyDefault, kPageBoth);
}

void Mechanic::drawCash() const {
	TextBox cash;
	cash.setRect(Rect(515, 49, 635, 82));
	cash.draw(g_engine->_fonts[kFontCash], "$" + format("%4.2f", _cash),
	          kAlignEnd, kAlignCenter, kKeyDefault, kPageFront);
}

// ---------------------------------------------------------------- cars

void randomizeForSkill(CarInstance *car, int skillIndex, MsvcRandom &rnd) {
	const SkillLevel &s = skillLevel(skillIndex);
	const float fraction = s.partFraction[0] + rnd.frand(s.partFraction[1] - s.partFraction[0]);
	const float spread = s.condSpread[0] + rnd.frand(s.condSpread[1] - s.condSpread[0]);
	const float centre = s.condCentre[0] + rnd.frand(s.condCentre[1] - s.condCentre[0]);
	car->randomize(centre, spread, fraction);
}

CarInstance *Mechanic::addNewCar(int carId) {
	CarModel *model = g_engine->_cars.find(carId, true);
	if (!model)
		return nullptr;
	MsvcRandom &rnd = g_engine->_rnd;
	CarInstance *car = new CarInstance(model, rnd);
	_cars.push_back(car);
	_car = car;
	randomizeForSkill(car, _skillIndex, rnd);
	ensureBank(car);
	car->_careerNum = _totalCareerAutos++;
	return car;
}

void Mechanic::buyCar(CarInstance *car, float price) {
	_car = car;
	_cash -= price;
	_cars.push_back(car);
	ensureBank(car);
	car->_careerNum = _totalCareerAutos;
	car->_purchaseCost = price;
	_totalCareerAutos++;
	g_engine->_snd->play("misc\\cashreg.wav");
}

void Mechanic::sellCurrentCar(float price) {
	for (uint i = 0; i < _cars.size(); i++) {
		if (_cars[i] == _car) {
			removeAt(_cars, i);
			break;
		}
	}
	// The sold car object goes to the auction; it is not deleted here
	_car = nullptr;
	_cash = price + _cash;
	g_engine->_snd->play("misc\\cashreg.wav");
}

PartsBank *Mechanic::findBank(int modelId) const {
	for (uint i = 0; i < _banks.size(); i++)
		if (_banks[i]->modelId == modelId)
			return _banks[i];
	return nullptr;
}

// ---------------------------------------------------------------- parts

void Mechanic::ensureBank(CarInstance *car) {
	const int modelId = car->model()->_id;
	if (findBank(modelId)) {
		_bank = findBank(modelId);
		return;
	}
	PartsBank *b = new PartsBank();
	b->modelId = modelId;
	_banks.push_back(b);
	_bank = b;
	seedBank(car, b);
}

void Mechanic::seedBank(CarInstance *car, PartsBank *bank) {
	// Mechanic_seedBank: the junkyard gets every part the car is
	// missing, then 0..7 random extra parts, all in random condition
	MsvcRandom &rnd = g_engine->_rnd;
	const CarModel *model = car->model();
	const std::vector<PartDef *> &defs = model->_parts;
	for (uint i = 0; i < defs.size(); i++) {
		if (car->findPart(defs[i]->id) || defs[i]->special == 4)
			continue;
		const int cond = (int)rnd.frand(3.999f);
		bank->yard.push_back(createPart(model, defs[i], cond, rnd));
	}
	const int extra = (int)rnd.frand(7.0f);
	for (int i = 0; i < extra && !defs.empty(); i++) {
		// Rand_float includes its upper bound: index == count reads past the
		// end of the list in the original (1 in 32768); clamped here
		const int idx = std::min<int>((int)rnd.frand((float)defs.size()), defs.size() - 1);
		if (defs[idx]->special == 4)
			continue;
		const int cond = (int)rnd.frand(3.999f);
		bank->yard.push_back(createPart(model, defs[idx], cond, rnd));
	}
}

void Mechanic::restockYard() {
	if (!_bank || !_car)
		return;
	// Service Pack 1: the junkyard fixes destroyed parts up to broken before they go on the shelves
	if (g_engine->versionAtLeast(kVersionSP1))
		for (uint i = 0; i < _bank->yard.size(); i++)
			if (_bank->yard[i]->condition == 0)
				_bank->yard[i]->condition = 1;
	MsvcRandom &rnd = g_engine->_rnd;
	const CarModel *model = _car->model();
	const int n = (int)rnd.frand(4.0f);
	for (int i = 0; i < n; i++) {
		int coin = (int)rnd.frand(1.999f);
		if (_bank->yard.empty())
			coin = 1;
		if (coin == 0) {
			const int idx = (int)rnd.frand((float)_bank->yard.size() - 0.01f);
			delete _bank->yard[idx];
			removeAt(_bank->yard, idx);
		} else {
			for (int t = 0; t < 100; t++) {
				const int idx = (int)rnd.frand((float)model->_parts.size() - 0.01f);
				const PartDef *pd = model->_parts[idx];
				if (pd->special == 4)
					continue;
				const int cond = (int)rnd.frand(3.999f);
				_bank->yard.push_back(createPart(model, pd, cond, rnd));
				break;
			}
		}
	}
}

bool Mechanic::buyYardPart(Part *part) {
	if (!_bank)
		return false;
	bool inYard = false;
	for (uint i = 0; i < _bank->yard.size(); i++)
		if (_bank->yard[i] == part)
			inYard = true;
	if (!inYard || !pay((int)part->junkPrice(), false))
		return false;
	removeFrom(_bank->yard, part);
	_bank->bin.push_back(part);
	return true;
}

void Mechanic::returnYardPart(Part *part) {
	// Mechanic_pay with a negative amount always succeeds: cash up, repair cost down
	pay(-(int)part->junkPrice(), false);
	if (_bank) {
		removeFrom(_bank->bin, part);
		_bank->yard.push_back(part);
	}
}

bool Mechanic::removePart(Part *part) {
	AssemblyError err;
	if (!_car || !_bank || !_car->canRemove(part, err))
		return false;
	g_engine->_snd->play("rattle\\rattle12.wav");
	removeFrom(_car->_parts, part);
	_bank->bin.push_back(part);
	return true;
}

bool Mechanic::attachPart(Part *part) {
	AssemblyError err;
	if (!_car || !_bank || !_car->canInstall(part, err))
		return false;
	removeFrom(_bank->bin, part);
	_car->_parts.push_back(part);
	return true;
}

void Mechanic::repairAll(int region) {
	if (!_car)
		return;
	for (uint i = 0; i < _car->_parts.size(); i++) {
		Part *p = _car->_parts[i];
		if ((region == 0 || p->def->region == region) && p->condition != 3 && p->condition != 0 &&
		    pay((int)p->repairCost(), false))
			p->condition = 3;
	}
	updateCurrentCar(region);
}

void Mechanic::repairPart(Part *part) {
	if (part->condition == 0)
		return;
	Sound *s = g_engine->_snd->get("misc\\repair.wav");
	s->play();
	while (s->isPlaying() && g_engine->pollOnly()) {
	}
	part->condition = 3;
}

void Mechanic::sellPart(Part *part) {
	_cash = part->junkPrice() + _cash;
	// Original bug: the money received is added to the car's repair cost
	if (!g_engine->fixOriginalBugs())
		addRepairCost((int)part->junkPrice());
	Sound *s = g_engine->_snd->get("misc\\toilet2.wav");
	s->play();
	while (s->isPlaying() && g_engine->pollOnly()) {
	}
	drawCash();
	if (_bank) {
		removeFrom(_bank->bin, part);
		_bank->yard.push_back(part);
	}
}

void Mechanic::buyDecal(const DecalData *d) {
	if (!d || !pay((int)d->cost, true))
		return;
	for (uint i = 0; i < _decals.size(); i++) {
		if (_decals[i]->id == d->id) {
			_decals[i]->copies += d->numPerBuy;
			return;
		}
	}
	OwnedDecal *od = new OwnedDecal();
	od->id = d->id;
	od->data = g_engine->_decals.find(d->id);
	od->copies = od->data ? od->data->numPerBuy : 0;
	_decals.push_back(od);
}

bool Mechanic::useDecal(OwnedDecal *od) {
	// The copy is used even when nothing was hit
	od->copies--;
	if (od->copies != 0)
		return true;
	for (uint i = 0; i < _decals.size(); i++) {
		if (_decals[i] == od) {
			removeAt(_decals, i);
			delete od;
			break;
		}
	}
	return false;
}

void Mechanic::updateCurrentCar(int region) {
	// Auto_showForWorkshop
	if (_car)
		_car->showRegion(region, true);
}

// ---------------------------------------------------------------- messages

void Mechanic::msgNoCash() {
	g_engine->_msgBox->message("* Bummer *", "You don't have the cash!", kDlgButtonOk);
}

void Mechanic::msgCarLotFull() {
	g_engine->_msgBox->message("* Car Lot Full *", "Your Car Lot is full. Auction some of your cars to make room.", kDlgButtonOk);
}

void Mechanic::msgAssemblyError(const AssemblyError &err) {
	// Mechanic_msgAssemblyError: only the first listed part is named
	if (!_car || err.ids.empty())
		return;
	const PartDef *pd = _car->model()->findPart(err.ids[0]);
	const std::string name = pd ? pd->name : std::string();
	const bool plural = !name.empty() && (lastChar(name) == 's' || lastChar(name) == 'S');
	const char *verb = plural ? " are " : " is ";
	std::string text;
	switch (err.code) {
	case AssemblyError::kAlreadyInstalled:
		if (!plural) {
			text = "There's already a";
			// Char_isVowel knows lower-case vowels only, and part names start with a
			// capital ("a Air Filter"); the 2002 build checks "aeiouAEIOU"
			const char c = name.empty() ? 0 : name[0];
			const char *vowels = g_engine->versionAtLeast(kVersion2002) ? "aeiouAEIOU" : "aeiou";
			if (c && strchr(vowels, c))
				text += "n";
			text += " " + name + " on the car. Remove that first.";
		} else {
			text = "There's already some " + name + " on the car. Remove those first.";
		}
		break;
	case AssemblyError::kMissingDeps:
		text = "You can't attach that part until the " + name + verb + "attached.";
		break;
	case AssemblyError::kBlocked:
		text = "You can't remove that part until the " + name + verb + "taken off.";
		break;
	case AssemblyError::kBroken:
		text = "That part's too messed up. It won't last ten minutes. You'll have to scrap it.";
		break;
	case AssemblyError::kReplaces:
		text = "That part replaces the " + name + ", which" + verb + "already attached.";
		break;
	default:
		break;
	}
	g_engine->_msgBox->message("Assembly Error!", text, kDlgButtonOk);
}

void Mechanic::msgCarComplete() {
	if (!_car || _id >= kMechanicIdCarDev || _job)
		return;
	g_engine->_jukebox->playJingle();
	const std::string text = "Congratulations! You've fixed this baby up to Top Condition. And it only took you " +
	                            formatDuration(_car->_repairTimeMs / 1000) + ". You spent a total of $" +
	                            format("%4.2f", _car->_repairCost) + ".";
	g_engine->_msgBox->message("Car Complete", text, kDlgButtonOk);
}

// ---------------------------------------------------------------- clock and skill

void Mechanic::update() {
	const uint32 now = g_engine->gameTimeMs();
	if (_clockTime + 1000 < now) {
		// The fraction is dropped every update, so the clock runs a little slow
		_totalWorkTime = (int)(_totalWorkTime + (now - _clockTime) / 1000.0);
		_clockTime = now;
	}
	// Mechanic_tickSkillAndTime
	if (_skillCheckTime + 2000 < now) {
		_skillCheckTime = now;
		checkSkill();
	}
	if (_car && !_car->_isTop)
		_car->_repairTimeMs += now - g_engine->prevGameTimeMs();
}

void Mechanic::checkSkill() {
	const int n = countCompletedJobs();
	if (n == 9)
		advanceSkill(1);
	if (n == 20)
		advanceSkill(2);
	if (_cash >= 15000.0f)
		advanceSkill(2);
	if (numCars() > 4)
		advanceSkill(2);
	if (_cash >= 35000.0f)
		advanceSkill(3);
	if (numCars() > 10)
		advanceSkill(3);
	if (_cash >= 120000.0f)
		advanceSkill(4);
}

void Mechanic::advanceSkill(int level) {
	if (level <= _skillIndex || level > _skillIndex + 1)
		return;
	const std::string oldName = skillName(_skillIndex);
	_skillIndex = std::min(_skillIndex + 1, 4);
	g_engine->_msgBox->message("Skill Advance", "Congratulations! You just moved up from " + oldName +
	                           " skill to the " + skillName(_skillIndex) + " skill level!", kDlgButtonOk);
	if (_skillIndex != 1)
		g_engine->_msgBox->message("Available Cars", "You'll have access to more cars in the Auction, and there may be new jobs to complete.", kDlgButtonOk);
}

bool Mechanic::isJobCompleted(int jobId) const {
	if (jobId < 0 || jobId >= kCompletedJobWords * 32)
		return false;
	return (_completedJobs[jobId / 32] >> (jobId % 32)) & 1;
}

void Mechanic::setJobCompleted(int jobId) {
	if (jobId >= 0 && jobId < kCompletedJobWords * 32)
		_completedJobs[jobId / 32] |= (int32)(1u << (jobId % 32));
	if (!_autoJobRequest)
		return;
	const int n = countCompletedJobs();
	if (n == 1) {
		g_engine->_msgBox->message("Congratulations", "Way to go. You've just completed your first job as a Virtual Mechanic.", kDlgButtonOk);
		g_engine->_msgBox->message("The Future", "With any luck, more jobs will roll in until you can afford to buy your own cars.", kDlgButtonOk);
	}
	if (n > 8)
		_autoJobRequest = false;
}

int Mechanic::countCompletedJobs() const {
	// Original quirk: only bits 0..15 of every word are counted
	const int bits = g_engine->fixOriginalBugs() ? 32 : 16;
	int n = 0;
	for (int w = 0; w < kCompletedJobWords; w++)
		for (int b = 0; b < bits; b++)
			if ((_completedJobs[w] >> b) & 1)
				n++;
	return n;
}

// ---------------------------------------------------------------- MechSummary

bool MechSummary::load(SeekableReadStream &stream) {
	TLVChunk *root = TLVReader::parseFile(stream, kTag_MECHANICFILE);
	if (!root)
		return false;
	const TLVChunk *body = root->find(kTag_MECHANIC);
	if (!body) {
		delete root;
		return false;
	}
	name = body->getString(kTag_MECH_NAME);
	id = body->getInt(kTag_MECH_ID);
	skill = skillName(body->getInt(kTag_MECH_SKILLINDEX));
	workTime = formatWorkTime(body->getInt(kTag_MECH_TOTALWORKTIME));
	cars = format("%i", body->getInt(kTag_MECH_NUMCURAUTOS));
	cash = format("%6.2f", body->getFloat(kTag_MECH_CASH));
	delete root;
	return true;
}

} // End of namespace Gearhead
