// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdarg>
#include <cstdio>
#include <deque>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

#include "core/config.h"
#include "core/perf.h"
#include "game/auction.h"
#include "game/base.h"
#include "game/car.h"
#include "game/catalog.h"
#include "game/console.h"
#include "game/controls.h"
#include "game/gearhead.h"
#include "game/input.h"
#include "game/jobengine.h"
#include "game/jobs.h"
#include "game/junkyard.h"
#include "game/mechanic.h"
#include "game/workshop.h"

namespace Gearhead {

void dumpLine(const char *format, ...) {
	va_list va;
	va_start(va, format);
	const std::string s = vformat(format, va);
	va_end(va);
	debug("%s", s.c_str());
}

Console::Console() {
	registerCmd("help", &Console::cmdHelp);
	registerCmd("cash", &Console::cmdCash);
	registerCmd("skill", &Console::cmdSkill);
	registerCmd("jobs", &Console::cmdJobs);
	registerCmd("job", &Console::cmdJob);
	registerCmd("completejob", &Console::cmdCompleteJob);
	registerCmd("givecar", &Console::cmdGiveCar);
	registerCmd("buypart", &Console::cmdBuyPart);
	registerCmd("mechanics", &Console::cmdMechanics);
	registerCmd("dump", &Console::cmdDump);
	registerCmd("perf", &Console::cmdPerf);
	registerCmd("version", &Console::cmdVersion);
	registerCmd("genjob", &Console::cmdGenJob);
}

bool Console::runLine(const std::string &line) {
	Tokenizer tok(line, " ");
	std::vector<std::string> words;
	while (!tok.empty())
		words.push_back(tok.nextToken());
	if (words.empty())
		return false;
	std::vector<const char *> argv;
	for (uint i = 0; i < words.size(); i++)
		argv.push_back(words[i].c_str());
	std::map<std::string, Command>::const_iterator it = _commands.find(words[0].c_str());
	if (it == _commands.end())
		return false;
	(this->*(it->second))((int)argv.size(), argv.data());
	return true;
}

namespace {
std::mutex g_termLock;
std::deque<std::string> g_termLines;
bool g_termStarted = false;
} // namespace

void Console::startTerminal() {
	if (g_termStarted)
		return;
	g_termStarted = true;
	std::thread([]() {
		std::string line;
		while (std::getline(std::cin, line)) {
			std::lock_guard<std::mutex> l(g_termLock);
			g_termLines.push_back(line);
		}
	}).detach();
	debug("Console: type commands (help lists them)");
}

void Console::pollTerminal() {
	if (!g_termStarted)
		return;
	for (;;) {
		std::string line;
		{
			std::lock_guard<std::mutex> l(g_termLock);
			if (g_termLines.empty())
				return;
			line = g_termLines.front();
			g_termLines.pop_front();
		}
		std::string cmd(line.c_str());
		trim(cmd);
		if (!cmd.empty() && !runLine(cmd))
			print("Unknown command %s (help lists them)\n", cmd.c_str());
	}
}

std::string Console::commandList() const {
	std::string s;
	for (const auto &c : _commands) {
		if (!s.empty())
			s += ' ';
		s += c.first.c_str();
	}
	return s;
}

bool Console::cmdHelp(int, const char **) {
	print("Commands: %s\n", commandList().c_str());
	return true;
}

void Console::print(const char *format, ...) {
	va_list va;
	va_start(va, format);
	std::string s = vformat(format, va);
	va_end(va);
	trim(s);
	debug("console: %s", s.c_str());
}

static Mechanic *mechanicOrComplain(Console *console) {
	if (!g_engine->_mechanic)
		console->print("No mechanic is signed in\n");
	return g_engine->_mechanic;
}

bool Console::cmdCash(int argc, const char **argv) {
	Mechanic *m = mechanicOrComplain(this);
	if (!m)
		return true;
	if (argc > 1) {
		m->_cash = (float)atof(argv[1]);
		m->drawCash();
	}
	print("Cash: $%.2f%s\n", m->_cash, m->_job ? " (the job's budget)" : "");
	return true;
}

bool Console::cmdSkill(int argc, const char **argv) {
	Mechanic *m = mechanicOrComplain(this);
	if (!m)
		return true;
	if (argc > 1)
		m->_skillIndex = clip(atoi(argv[1]), 0, 4);
	print("Skill: %d (%s)\n", m->_skillIndex, skillLevel(m->_skillIndex).name);
	return true;
}

bool Console::cmdJobs(int /*argc*/, const char **/*argv*/) {
	const Mechanic *m = g_engine->_mechanic;
	const Job *current = g_engine->_jobEngine ? g_engine->_jobEngine->current() : nullptr;
	for (uint i = 0; i < g_engine->_jobs._jobs.size(); i++) {
		const Job &j = g_engine->_jobs._jobs[i];
		const CarModel *model = g_engine->_cars.find(j.carId, false);
		print("%3d  car %2d %-24s skill %d  $%9.2f  %s\n", j.id, j.carId, model ? model->_name.c_str() : "?",
		            model ? model->_minSkill : -1, j.fee,
		            &j == current ? "running" : (m && m->isJobCompleted(j.id) ? "done" : ""));
	}
	return true;
}

bool Console::cmdJob(int argc, const char **argv) {
	if (argc < 2) {
		print("Usage: job ID (the request appears when the console is closed)\n");
		return true;
	}
	Mechanic *m = mechanicOrComplain(this);
	if (!m)
		return true;
	if (m->_id == kMechanicIdCarDev || m->_job) {
		print("Not for CarDev, and not while a job is running\n");
		return true;
	}
	const int id = atoi(argv[1]);
	if (!g_engine->_jobs.findById(id)) {
		print("No job %d\n", id);
		return true;
	}
	g_engine->requestJob(id);
	print("Job %d is offered in the workshop\n", id);
	return true;
}

bool Console::cmdCompleteJob(int /*argc*/, const char **/*argv*/) {
	if (!g_engine->_jobEngine || !g_engine->_jobEngine->current()) {
		print("No job is running\n");
		return true;
	}
	g_engine->_jobEngine->requestCompletion();
	print("The job ends as completed when the console is closed\n");
	return true;
}

bool Console::cmdVersion(int argc, const char **argv) {
	if (argc >= 2) {
		Core::config().set("game_version", argv[1]);
		g_engine->setVersionSetting(argv[1]);
	}
	print("Game version: %s (setting %s, the data: %s)\n", GearheadEngine::versionLabel(g_engine->version()),
	      Core::config().get("game_version").c_str(), GearheadEngine::versionLabel(g_engine->detectedVersion()));
	return true;
}

bool Console::cmdGenJob(int argc, const char **argv) {
	// Service Pack 1's random jobs, without offering them (the dictionary and the RNG move on); the faces
	// are loaded as by an offer, so that the face lists stay in step with the customers' texts
	Mechanic *m = mechanicOrComplain(this);
	if (!m)
		return true;
	if (g_engine->_jobEngine->current()) {
		print("A job is running\n");
		return true;
	}
	const int n = argc >= 2 ? std::max(1, atoi(argv[1])) : 1;
	for (int i = 0; i < n; i++) {
		Job *job = g_engine->_jobEngine->jobGen().generate();
		if (job)
			g_engine->_jobs.loadPhaseImages(*job, *g_engine->_res);
		if (!job) {
			print("No random job (no Data\\Jobs\\random.dat, or no car the skill allows)\n");
			return true;
		}
		const CarModel *model = g_engine->_cars.find(job->carId, false);
		std::string stats;
		for (uint k = 1; k < job->startStats.size(); k++)
			stats += format(" %d:%d", job->startStats[k].subject, job->startStats[k].condition);
		print("genjob car %d %s fee %.2f modes %d%d%d%d stats%s\n", job->carId, model ? model->_name.c_str() : "?", job->fee,
		      job->legalModes[0], job->legalModes[1], job->legalModes[2], job->legalModes[3], stats.c_str());
		for (uint k = 0; k < job->phases.size(); k++)
			print("genjob phase %d: %s\n", job->phases[k].type, job->phases[k].text.c_str());
	}
	return true;
}

bool Console::cmdGiveCar(int argc, const char **argv) {
	Mechanic *m = mechanicOrComplain(this);
	if (!m)
		return true;
	if (argc < 2 || g_engine->_input->root() != g_engine->_workShop) {
		print("Usage: givecar MODEL_ID, in the workshop (a random car of the model, into the lot)\n");
		return true;
	}
	if (m->addNewCar(atoi(argv[1])))
		g_engine->_workShop->activate();
	else
		print("No car %s, or the lot is full\n", argv[1]);
	return true;
}

bool Console::cmdBuyPart(int argc, const char **argv) {
	Mechanic *m = mechanicOrComplain(this);
	if (!m)
		return true;
	const PartDef *pd = argc > 1 && m->_car ? m->_car->model()->findPart(atoi(argv[1])) : nullptr;
	if (!pd || !m->_bank) {
		print("Usage: buypart PART_ID, with a car in the workshop (bought from the catalog, into the bin)\n");
		return true;
	}
	if (g_engine->_catalog->buyPart(pd))
		g_engine->_workShop->_bin.refill();
	return true;
}

bool Console::cmdMechanics(int /*argc*/, const char **/*argv*/) {
	for (int slot = 0; slot < kNumMechanicSlots; slot++) {
		std::string desc;
		if (g_engine->describeMechanic(slot, desc))
			dumpLine("slot %d: %s", slot, desc.c_str());
	}
	return true;
}

bool Console::cmdPerf(int argc, const char **argv) {
	// "perf reset" starts a measurement, "perf [LABEL]" prints it and starts the next one
	const std::string what = argc > 1 ? argv[1] : "";
	if (what != "reset")
		dumpLine("perf %s: %s", what.c_str(), perf().report().c_str());
	perf().reset();
	return true;
}

bool Console::cmdDump(int argc, const char **argv) {
	const std::string what = argc > 1 ? argv[1] : "";
	if (what == "yard") {
		// The parts on the shelves of the current JunkYard area
		Point p;
		std::string name;
		for (int i = 0; i < 64; i++) {
			const bool ok = g_engine->_junkYard->_yard.debugItemScreenPos(i, p, name);
			if (name.empty())
				break;
			dumpLine("dump item %d '%s' %s %d %d", i, name.c_str(), ok ? "at" : "hidden", p.x, p.y);
			name.clear();
		}
	} else if (what == "pointer") {
		const Input &in = *g_engine->_input;
		dumpLine("dump pointer %d %d buttons %u controls %s", in.mouse().x, in.mouse().y, in.buttons(),
		         in.controls() ? Controls::profileName(in.controls()->profile()) : "none");
	} else if (what == "catalog") {
		g_engine->_catalog->debugDump();
	} else if (what == "auction") {
		g_engine->_auction->debugDump();
	} else if (what == "parts" || what == "bolts" || what == "bin" || what == "spray" || what == "view") {
		g_engine->_workShop->debugDump(what);
	} else {
		print("Usage: dump parts|bolts|bin|spray|view|yard|catalog|auction|pointer\n");
	}
	return true;
}

} // End of namespace Gearhead
