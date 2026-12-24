// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>

#include "core/config.h"
#include "core/perf.h"
#include "formats/installshield.h"
#include "game/auction.h"
#include "game/autoscript.h"
#include "game/base.h"
#include "game/carlot.h"
#include "game/catalog.h"
#include "game/console.h"
#include "game/controls.h"
#include "game/gearhead.h"
#include "game/gfx.h"
#include "game/input.h"
#include "game/jobengine.h"
#include "game/junkyard.h"
#include "game/mechanic.h"
#include "game/pausemenu.h"
#include "game/renderer3d.h"
#include "game/resources.h"
#include "game/screens.h"
#include "game/signin.h"
#include "game/sound.h"
#include "game/supportnote.h"
#include "game/ui.h"
#include "game/workshop.h"
#include "platform/fs.h"
#include "platform/platform.h"

namespace Gearhead {

GearheadEngine *g_engine;

GearheadEngine::GearheadEngine() : _res(nullptr), _gfx(nullptr), _input(nullptr), _controls(nullptr), _snd(nullptr), _jukebox(nullptr),
	_script(nullptr), _renderer3d(nullptr), _walkBobPhase(0.0f), _walkBobPrev(0.0f), _pointer(nullptr), _mechanic(nullptr),
	_msgBox(nullptr), _pauseMenu(nullptr), _supportNote(nullptr), _jobEngine(nullptr), _cmdCarId(-1), _cmdSkill(0), _cmdJobId(-1), _signIn(nullptr), _workShop(nullptr),
	_auction(nullptr), _carLot(nullptr), _catalog(nullptr), _junkYard(nullptr), _credits(nullptr),
	_console(nullptr), _version(kVersion10), _detectedVersion(kVersion10), _fixOriginalBugs(false), _quitRequested(false), _saveOnQuit(false), _startTime(0), _realTime(0), _gameTime(0),
	_prevGameTime(0), _frameDelta(0.1f), _pauseStart(0), _paused(false), _pendingLoad(-1), _pendingJob(-1),
	_signedOut(false), _mechanicsRevision(0),
	_f10Held(false), _escHeld(false), _playClock(0) {
	g_engine = this;
	_console = new Console();
}

GearheadEngine::~GearheadEngine() {
	delete _jobEngine;
	delete _signIn;
	delete _auction;
	delete _carLot;
	delete _catalog;
	delete _junkYard;
	delete _workShop;
	_workShop = nullptr; // (the mechanic tells it when it goes: Mechanic::clear)
	delete _credits;
	delete _mechanic;
	delete _msgBox;
	delete _pauseMenu;
	delete _supportNote;
	delete _script;
	delete _renderer3d;
	// The textures of the car models are destroyed after the renderer
	_renderer3d = nullptr;
	delete _jukebox;
	delete _snd;
	if (_gfx)
		_gfx->setOverlay(nullptr);
	if (_input)
		_input->setControls(nullptr);
	delete _controls;
	delete _input;
	delete _gfx;
	delete _res;
	delete _console;
	g_engine = nullptr;
}

// ---------------------------------------------------------------- profiles

std::string mechanicFileName(int id) {
	return format("mechanic%d.mek", id);
}

std::string GearheadEngine::mechanicSaveName(int id) const {
	return mechanicFileName(id);
}

// ---------------------------------------------------------------- save slots

bool GearheadEngine::canLoadGameStateCurrently(std::string *msg) {
	// A dialog open makes the dialog the root; a job is ended by the workshop's Exit only
	const Widget *root = _input ? _input->root() : nullptr;
	if (_pendingLoad < 0 && ((root == _workShop && _mechanic && !_mechanic->_job) || (root && root == _signIn)))
		return true;
	if (msg)
		*msg = "Mechanics can be loaded in the workshop when no job is running, or on the sign-in screen.";
	return false;
}

bool GearheadEngine::canSaveGameStateCurrently(std::string *msg) {
	const Widget *root = _input ? _input->root() : nullptr;
	if (_pendingLoad < 0 && root == _workShop && _mechanic && !_mechanic->_job && !_mechanic->isDev())
		return true;
	if (msg)
		*msg = _mechanic && _mechanic->isDev() ? "The developer mechanics are not saved."
		                                      : "Mechanics can be saved in the workshop when no job is running.";
	return false;
}

bool GearheadEngine::loadGameState(int slot) {
	if (slot < 0 || slot >= kNumMechanicSlots || !mechanicExists(slot))
		return false;
	_pendingLoad = slot;
	return true;
}

void GearheadEngine::loadPendingSlot() {
	const int slot = _pendingLoad;
	_pendingLoad = -1;
	// Signing out like the workshop's Exit saves the mechanic; loading his own slot goes back to its file
	if (_mechanic && !_signedOut && !_mechanic->isDev() && !_mechanic->_job && slot != _mechanic->_id &&
	    !_mechanic->saveToDisk() && !askNotSaved("Load without saving"))
		return;
	if (!_signIn->signInSlot(slot))
		warning("Cannot sign in the mechanic of slot %d", slot);
}

bool GearheadEngine::saveGameState(int slot) {
	if (slot < 0 || slot >= kNumMechanicSlots || !_mechanic)
		return false;
	const int id = _mechanic->_id;
	if (slot == id) {
		const bool ok = _mechanic->saveToDisk();
		_notSaved.clear(); // (the menu says it)
		return ok;
	}
	// In another slot the copy becomes the mechanic of that slot
	MemoryWriteStream copy;
	_mechanic->_id = slot;
	_mechanic->save(copy);
	_mechanic->_id = id;
	return writeMechanic(slot, copy);
}

bool GearheadEngine::describeMechanic(int slot, std::string &desc) {
	std::unique_ptr<SeekableReadStream> s(openMechanic(slot));
	MechSummary summary;
	if (!s || !summary.load(*s))
		return false;
	std::string cash = summary.cash;
	trim(cash);
	desc = format("%s (%s, $%s)", summary.name.c_str(), summary.skill.c_str(), cash.c_str());
	return true;
}

void GearheadEngine::setPaused(bool pause) {
	if (pause == _paused)
		return;
	_paused = pause;
	// The game clock stands still while paused
	if (pause)
		_pauseStart = Platform::millis();
	else
		_startTime += Platform::millis() - _pauseStart;
}

SeekableReadStream *GearheadEngine::openMechanic(int id) {
	return Platform::openSave(mechanicSaveName(id).c_str());
}

WriteStream *GearheadEngine::createMechanic(int id) {
	debugC(1, kDebugGame, "Saving Mechanic %d to %s", id, mechanicSaveName(id).c_str());
	_mechanicsRevision++;
	return Platform::createSave(mechanicSaveName(id).c_str());
}

bool GearheadEngine::writeMechanic(int id, const MemoryWriteStream &mek) {
	std::unique_ptr<WriteStream> ws(createMechanic(id));
	bool ok = ws && ws->write(mek.getData(), mek.size()) == mek.size();
	if (ws) {
		ws->finalize();
		ok = ok && !ws->err();
	}
	if (!ok)
		warning("Cannot save mechanic %d to %s", id, Platform::joinPath(Platform::saveDir(), mechanicSaveName(id)).c_str());
	return ok;
}

void GearheadEngine::deleteMechanic(int id) {
	_mechanicsRevision++;
	Platform::removeSave(mechanicSaveName(id).c_str());
}

bool GearheadEngine::mechanicExists(int id) {
	SeekableReadStream *s = openMechanic(id);
	delete s;
	return s != nullptr;
}

void GearheadEngine::importOriginalSaves() {
	// Profiles of an installed original (Data\Mechanics\<id>.mek) are copied once
	if (Core::config().getBool("gearhead_saves_imported"))
		return;
	bool saved = true;
	for (int id = 0; id < kNumMechanicSlots; id++) {
		if (mechanicExists(id))
			continue;
		SeekableReadStream *in = _res->open(format("Data\\Mechanics\\%d.mek", id));
		if (!in)
			continue;
		MemoryWriteStream mek;
		byte buf[4096];
		while (const uint32 n = in->read(buf, sizeof(buf)))
			mek.write(buf, n);
		const bool whole = !in->err() && mek.size() == in->size();
		delete in;
		if (!whole) {
			warning("Cannot read the original mechanic profile %d", id);
		} else if (writeMechanic(id, mek)) {
			debug("Imported original mechanic profile %d", id);
		} else {
			saved = false;
			tellNotSaved("A mechanic of the installed game");
		}
	}
	if (!saved)
		return; // the next start tries again
	Core::config().setBool("gearhead_saves_imported", true);
	Core::config().save();
}

// ---------------------------------------------------------------- main loop

bool GearheadEngine::runFrame() {
	if (_quitRequested)
		return false;
	const Stopwatch frameClock;
	if (_pendingJob >= 0 && _input->root() == _workShop && _mechanic && !_mechanic->_job) {
		Job *job = _jobs.findById(_pendingJob);
		_pendingJob = -1;
		if (job)
			_jobEngine->offer(job);
	}
	// (typing a name: its Esc cancels the name, also when that ends the typing in this poll)
	const bool typing = _input->keyHook() != nullptr;
	if (!_input->poll()) {
		closeWindow();
		return false;
	}
	if (_script)
		_script->update();
	_console->pollTerminal();
	// F10, or Esc where the game does not read it itself (the credits, typing a name): the pause
	// menu, while which the clock stands still. (macOS keeps F10 for Mission Control.)
	// A press of either (a held Esc that the credits took stays theirs on the next screen)
	const bool f10 = _input->isKeyDown(kScanF10), esc = _input->isKeyDown(kScanEsc);
	const bool open = (f10 && !_f10Held) || (esc && !_escHeld && !typing && _input->root() != (Widget *)_credits);
	_f10Held = f10;
	_escHeld = esc;
	if (open && _pauseMenu) {
		_pauseMenu->run(); // (it forgets the keys held: they count again when pressed again)
		_f10Held = _escHeld = false;
		if (_quitRequested)
			return false;
	}
	// In the frame that asked for it (the pause menu, a script): a dialog that opens in the same frame
	// (a job, a new skill) would run on while the mechanic it belongs to goes
	if (_pendingLoad >= 0)
		loadPendingSlot();
	updateSupportNote();
	if (_quitRequested)
		return false;
	if (_input->isKeyDown(kScanAlt) && _input->isKeyDown(kScanF4)) {
		closeWindow();
		return false;
	}
	tickTimer();
	_input->dispatchFrame();
	_gfx->present();
	showNotSaved();
	perf().frame.add(frameClock.ms());
	Platform::delay(10);
	return !_quitRequested;
}

void GearheadEngine::closeWindow() {
	// The original's Alt+F4 saves whoever is in memory when no job is active, also a mechanic who signed out
	// before: with the budget of a job he gave up as his cash, a deleted one, or over a new one in his row.
	// (Closing the window is the port's own; Alt+F4 may come as that, while the keys are down.)
	if (_mechanic && _signedOut && !_fixOriginalBugs && _input->isKeyDown(kScanAlt) && _input->isKeyDown(kScanF4))
		_mechanic->saveToDisk();
	quitGame(true);
}

bool GearheadEngine::askNotSaved(const std::string &leave) {
	_notSaved.clear(); // (the question says it)
	const bool go = _pauseMenu->runNotSaved(_mechanic->_name + " could not be saved. Is the disk full or write-protected? If you "
	                                        "leave now, everything since the last save is lost.", leave);
	_f10Held = _escHeld = false; // (as after the pause menu)
	return go;
}

void GearheadEngine::showNotSaved() {
	// Not while something is held with the mouse, nor over a name being typed
	if (_notSaved.empty() || _quitRequested || _input->buttons() || _input->keyHook())
		return;
	std::string text = _notSaved + " could not be saved. Is the disk full or write-protected?";
	if (_mechanic && !_signedOut && _mechanic->hasUnsaved())
		text += " You can go on: the next save tries again, and the game asks before anything is lost.";
	_notSaved.clear();
	_pauseMenu->runNotSaved(text);
	_f10Held = _escHeld = false;
}

void GearheadEngine::updateSupportNote() {
	const uint32 now = Platform::millis();
	_supportNote->played(now - _playClock);
	_playClock = now;
	// Never over a job, a dialog or something held with the mouse
	if (!_supportNote->due() || _input->root() != _workShop || !_mechanic || _mechanic->_job || _input->buttons() || _input->keyHook())
		return;
	_pauseMenu->runSupportNote();
	_f10Held = _escHeld = false; // (as after the pause menu)
	_playClock = Platform::millis();
}

void GearheadEngine::redrawViews() {
	if (_workShop)
		_workShop->_carView.setDirty(true);
	if (_junkYard)
		_junkYard->_yard.setDirty(true);
	if (_carLot)
		_carLot->redraw();
}

void GearheadEngine::tickTimer() {
	// Timer_tick: game time and the smoothed frame time
	const uint32 prevReal = _realTime;
	_realTime = Platform::millis() - _startTime;
	_frameDelta = (float)((_realTime - prevReal) / 1000.0 * 0.15 + _frameDelta * 0.85);
	_prevGameTime = _gameTime;
	_gameTime += _realTime - prevReal;
}

bool GearheadEngine::pollOnly() {
	if (_quitRequested)
		return false;
	if (!_input->poll()) {
		_saveOnQuit = true;
		_quitRequested = true;
		return false;
	}
	if (_script)
		_script->update();
	tickTimer();
	_gfx->present();
	Platform::delay(10);
	return true;
}

void GearheadEngine::waitMs(uint32 ms, bool skippable) {
	const uint32 end = Platform::millis() + ms;
	while (Platform::millis() < end && !shouldQuit()) {
		const uint before = _input->buttons();
		if (!_input->poll()) {
			_saveOnQuit = true;
			_quitRequested = true;
			break;
		}
		if (_script)
			_script->update();
		if (skippable && _input->buttons() && !before)
			break;
		_gfx->present();
		Platform::delay(10);
	}
}

void GearheadEngine::runStartup() {
	// 1. Black screen with the Mekada logo, centred at (320, 240), shown by the pitch detector
	_gfx->clear(kPageBoth);
	Surface *logo = _res->getImage("Splash\\Mekada.tga");
	_gfx->blit(kPageFront, *logo, 320 - logo->w / 2, 240 - logo->h / 2);
	_res->release(logo);
	_gfx->present();
	waitMs(1500, true);

	// 2. Loading screen, start-up sound, music track 1
	Surface *loading1 = _res->getImage("Splash\\Loading1.tga");
	_gfx->blit(kPageBoth, *loading1, 0, 0);
	_res->release(loading1);
	_snd->play("misc\\gamego.wav");
	_jukebox->playTrack(1);
	_gfx->present();

	// 3. 13-step progress bar revealing Splash\Loading2.tga in (71,303)-(268,425)
	const Rect barRect(71, 303, 268, 425);
	Surface *loading2 = _res->getImage("Splash\\Loading2.tga");
	Surface bar(barRect.width(), barRect.height(), loading2->format);
	bar.simpleBlitFrom(*loading2, barRect, Point(0, 0));
	_res->release(loading2);

	const int kSteps = 13;
	int step = 0;
	auto progress = [&]() {
		step++;
		// ProgressBar_draw: columns 0..trunc((w-1)*cur/max), only while cur < 12
		if (step < 12) {
			const int cols = (int)((double)(bar.w - 1) * step / kSteps) + 1;
			_gfx->blitRect(kPageFront, bar, Rect(cols, bar.h), barRect.left, barRect.top);
		}
		_input->poll();
		_gfx->present();
	};

	// Paint colours, blit fonts, pointer
	loadPaintColors(*_res);
	if (!loadGameFonts(*_res, _fonts))
		error("Failed to load fonts");
	_msgBox = createMessageBox();
	_pauseMenu = new PauseMenu();
	_pauseMenu->init();
	_controls->init();
	_gfx->setOverlay(_controls);
	_pointer = _res->getImage("Pointers\\Glove.tga");
	_gfx->setCursor(_pointer, 0, 0);
	_gfx->showCursor(true);
	progress(); // FixFonts (never drawn by the original)
	progress(); // global materials
	_cars.loadAll(*_res);
	progress(); // Cars (headers; full models load on demand)
	_decals.loadAll(*_res);
	progress(); // Decals
	_jobs.loadAll(*_res, _rnd);
	progress(); // Jobs

	// The original loads every screen's pictures, sounds and scenes here; the screens load theirs
	// when first shown (init() at their first activation), so the game starts with less (a
	// browser fetches them in the background meanwhile). The progress bar takes the same steps.
	_workShop = new WorkShopScreen();
	progress();
	_catalog = new CatalogScreen();
	progress(); // Catalog
	_auction = new AuctionScreen();
	_auction->init(); // the bidders (random numbers: at the same moment as in the original)
	progress(); // Auction
	_carLot = new CarLotScreen();
	progress(); // CarLot
	_junkYard = new JunkYardScreen();
	progress(); // JunkYard
	_signIn = new SignInScreen();
	_signIn->init();
	progress();
	_credits = new CreditsScreen();
	progress();
	_jobEngine = new JobEngine();
	_jobEngine->init();
	progress(); // JobEngine

	_res->purge();
	debugC(1, kDebugGame, "Entering main loop..");
	startGame();
}

GameVersion GearheadEngine::detectVersion() {
	// The PE time stamps of ghg.exe: 1.0 0x38162486, SP1 0x383ac93d, CF1 0x38453e2b, 2002 0x3cc411e1
	SeekableReadStream *s = _res->open("ghg.exe");
	if (!s)
		return _res->exists("Data\\Jobs\\random.dat") ? kVersionSP1 : kVersion10;
	uint32 stamp = 0;
	if (s->size() > 0x40 && s->seek(0x3c)) {
		const uint32 pe = s->readUint32LE();
		if (s->seek(pe + 8))
			stamp = s->readUint32LE();
	}
	delete s;
	if (stamp >= 0x3cc411e1)
		return kVersion2002;
	if (stamp >= 0x38453e2b)
		return kVersionCF1;
	if (stamp >= 0x383ac93d)
		return kVersionSP1;
	return kVersion10;
}

void GearheadEngine::setVersionSetting(const std::string &setting) {
	if (setting == "1.0")
		_version = kVersion10;
	else if (setting == "sp1")
		_version = kVersionSP1;
	else if (setting == "cf1")
		_version = kVersionCF1;
	else if (setting == "2002")
		_version = kVersion2002;
	else
		_version = _detectedVersion;
	debugC(1, kDebugGame, "Game version: %s (setting %s, data %s)", versionLabel(_version), setting.c_str(),
	       versionLabel(_detectedVersion));
}

const char *GearheadEngine::versionLabel(GameVersion v) {
	switch (v) {
	case kVersionSP1:
		return "Service Pack 1";
	case kVersionCF1:
		return "Crash Fix 1";
	case kVersion2002:
		return "2002";
	default:
		return "1.0";
	}
}

void GearheadEngine::startGame() {
	if (_cmdCarId >= 0) {
		// "CarDev": $50000, the chosen skill, one random car of the model, no jobs
		_mechanic = new Mechanic();
		_mechanic->init("CarDev", kMechanicIdCarDev, 50000.0f, clip(_cmdSkill, 0, 4));
		_mechanic->addNewCar(_cmdCarId);
		_mechanic->_car = _mechanic->_cars.empty() ? nullptr : _mechanic->_cars[0];
		_mechanic->_autoJobRequest = false;
		_mechanic->_clockTime = gameTimeMs();
		_workShop->activate();
	} else if (_cmdJobId >= 0) {
		// "JobDev": $100 and job n offered at once (0 = the normal choice)
		_mechanic = new Mechanic();
		_mechanic->init("JobDev", kMechanicIdJobDev, 100.0f, clip(_cmdSkill, 0, 4));
		_mechanic->_clockTime = gameTimeMs();
		_workShop->activate();
		_jobEngine->offerJob();
	} else if (Core::config().getInt("save_slot") >= 0 && _signIn->signInSlot(Core::config().getInt("save_slot"))) {
		// --load SLOT: that mechanic signs in
	} else {
		_signIn->activate(true);
	}
}

bool GearheadEngine::run() {
	const PixelFormat format = PixelFormat::createFormatRGB565();
	Core::Config &cfg = Core::config();
	cfg.registerDefault("fix_original_bugs", false);
	cfg.registerDefault("gearhead_saves_imported", false);
	// -PrintableSnaps: the camera also saves a picture on white
	cfg.registerDefault("gearhead_printablesnaps", false);
	cfg.registerDefault("save_slot", -1);
	_fixOriginalBugs = cfg.getBool("fix_original_bugs");
	if (cfg.hasKey("gearhead_carid"))
		_cmdCarId = cfg.getInt("gearhead_carid");
	if (cfg.hasKey("gearhead_skill"))
		_cmdSkill = cfg.getInt("gearhead_skill");
	if (cfg.hasKey("gearhead_jobid"))
		_cmdJobId = cfg.getInt("gearhead_jobid");

	_supportNote = new SupportNote(cfg);
	_startTime = _playClock = Platform::millis();
	// srand(GetTickCount()); a fixed seed can be set for reproducible runs
	_rnd.setSeed(cfg.hasKey("gearhead_seed") ? (uint32)cfg.getInt("gearhead_seed") : Platform::millis());

	_gfx = new Gfx();
	_gfx->init(format);
	_renderer3d = new Renderer3D();
	if (!_renderer3d->init(format))
		error("The 3D renderer needs an RGB565 screen");
	cfg.registerDefault("render_threads", 0);
	_renderer3d->setThreads(cfg.getInt("render_threads"));
	// From the CD: everything is in the InstallShield cabinet
	Formats::InstallShieldCabinet *cabinet = nullptr;
	if (detectGameData(Platform::dataDir()) == kDataCD) {
		cabinet = new Formats::InstallShieldCabinet();
		if (!cabinet->open([](const std::string &name) { return Platform::openData(name); }))
			error("Cannot read the file list of data1.cab");
		debugC(1, kDebugResources, "Running from the CD: %d files in data1.cab", (int)cabinet->fileCount());
	}
	_res = new Resources();
	_res->init(format, cabinet);
	_detectedVersion = detectVersion();
	cfg.registerDefault("game_version", "auto");
	setVersionSetting(cfg.get("game_version"));
	_input = new Input();
	cfg.registerDefault("wasd", true);
	_input->setWasd(cfg.getBool("wasd"));
	_controls = new Controls(*_input);
	_input->setControls(_controls);
	_snd = new SoundManager(*_res);
	_jukebox = new JukeBox(*_snd);

	if (cfg.hasKey("gearhead_script")) {
		_script = new AutoScript();
		if (!_script->load(cfg.get("gearhead_script").c_str())) {
			warning("Cannot read automation script %s", cfg.get("gearhead_script").c_str());
			delete _script;
			_script = nullptr;
		}
	}

	importOriginalSaves();
	// A hidden browser page may be closed or killed at any moment: it saves as closing the window does
	Platform::setPageHiddenHandler([this]() {
		saveAsOnClose();
		Core::config().save();
	});
	runStartup();

	for (;;) {
		while (runFrame()) {
		}
		if (!_saveOnQuit || saveAsOnClose())
			break;
		// The player may stay; closing the window again while the question is open leaves
		_quitRequested = _saveOnQuit = false;
		if (askNotSaved("Quit without saving") || _quitRequested)
			break;
	}

	Platform::setPageHiddenHandler(nullptr);
	return true;
}

bool GearheadEngine::saveAsOnClose() {
	// Alt+F4 saves the current mechanic when no job is active. The original
	// does not check for the dev mechanics (CarDev/JobDev); the Exit button
	// of the sign-in screen and a normal shutdown save nothing.
	// A mechanic who has signed out is never saved here (for Alt+F4 see closeWindow()).
	if (!_mechanic || _signedOut || (_fixOriginalBugs && _mechanic->isDev()))
		return true;
	// During a job the file has the state before it, unless that save failed
	return _mechanic->_job ? _mechanic->saveUnsaved() : _mechanic->saveToDisk();
}

} // End of namespace Gearhead
