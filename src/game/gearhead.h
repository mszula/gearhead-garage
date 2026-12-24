// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_H
#define GEARHEAD_H

#include "game/base.h"
#include "game/cardata.h"
#include "game/decals.h"
#include "game/detection.h"
#include "game/font.h"
#include "game/jobs.h"
#include "game/random.h"

/**
 * This is the namespace of the Gearhead Garage engine, a reimplementation of
 * the VMech engine of "Snap-on Gearhead Garage" (Ratloop / Mekada, 1999).
 *
 * Status: the whole game: the workshop with the jobs and its tools, the Car Lot,
 * the JunkYard, the Auction and the Catalog.
 *
 * Games using this engine:
 * - Snap-on Gearhead Garage
 */
namespace Gearhead {

class AutoScript;
class AuctionScreen;
class Console;
class Controls;
class CarLotScreen;
class CatalogScreen;
class CreditsScreen;
class Gfx;
class Input;
class JobEngine;
class JukeBox;
class JunkYardScreen;
class Mechanic;
class PauseMenu;
class PreFabDialog;
class Renderer3D;
class Resources;
class SignInScreen;
class SoundManager;
class SupportNote;
class WorkShopScreen;

/**
 * The build of the original that the engine follows (setting game_version, "auto" = the ghg.exe of the
 * game data). docs/PLAYING.md lists what each one changed.
 */
enum GameVersion {
	kVersion10,  ///< 1.0, the CD (1999-10-26)
	kVersionSP1, ///< Service Pack 1 (1999-11-23): random jobs, part prices, junkyard, auction bonuses
	kVersionCF1, ///< Crash Fix 1 (1999-12-01): 5 % fee when players outbid everyone on their own car
	kVersion2002 ///< Video Driver Fix (2002-04-22): "an" before upper-case vowels
};

class GearheadEngine {
public:
	GearheadEngine();
	~GearheadEngine();

	/** Runs the game until it quits; false when it cannot start */
	bool run();

	/**
	 * The save slots (of the pause menu) are the ten sign-in slots: loading signs
	 * in the mechanic of the slot, saving writes the current mechanic to the slot
	 * (a copy when it is another slot). Only in the workshop with no job running
	 * (loading also on the sign-in screen); there is no autosave slot.
	 */
	bool canLoadGameStateCurrently(std::string *msg = nullptr);
	bool canSaveGameStateCurrently(std::string *msg = nullptr);
	bool loadGameState(int slot);
	bool saveGameState(int slot);
	/** "Name (Skill, $cash)" of the mechanic in @p slot; false when the slot is empty */
	bool describeMechanic(int slot, std::string &desc);
	/** Another number after the game wrote or deleted a mechanic: describeMechanic() may say something else */
	uint32 mechanicsRevision() const { return _mechanicsRevision; }

	/**
	 * After the workshop's Exit, until the next sign-in: the original keeps the mechanic in memory, but he
	 * is saved already, and his slot may have been deleted or given to another since
	 */
	bool signedOut() const { return _signedOut; }
	void setSignedOut(bool out) { _signedOut = out; }
	/** A save of mechanic @p name failed: the player is told at the end of a frame */
	void tellNotSaved(const std::string &name) { _notSaved = name; }
	/** The same before something that would lose the mechanic: true = @p leave ("Quit without saving") was chosen */
	bool askNotSaved(const std::string &leave);
	/** The clock stops while the game is paused (pause menu, window in the background) */
	void setPaused(bool pause);
	bool shouldQuit() const { return _quitRequested; }
	Console *console() { return _console; }

	/** The build whose rules apply (setting game_version) */
	GameVersion version() const { return _version; }
	bool versionAtLeast(GameVersion v) const { return _version >= v; }
	/** The build of the game data's ghg.exe (what "auto" uses) */
	GameVersion detectedVersion() const { return _detectedVersion; }
	/** Setting game_version: auto, 1.0, sp1, cf1, 2002 (unknown values mean auto) */
	void setVersionSetting(const std::string &setting);
	static const char *versionLabel(GameVersion v);

	/** Option "fix_original_bugs": off = behave exactly like the original */
	bool fixOriginalBugs() const { return _fixOriginalBugs; }
	void setFixOriginalBugs(bool fix) { _fixOriginalBugs = fix; }

	/**
	 * One pass of the main loop: pump input (and the automation script),
	 * dispatch the frame's events, tick the root pane and present the screen.
	 * Returns false when the engine should stop.
	 */
	bool runFrame();
	/** Busy-wait like the original splash/modal loops, but keep the window alive */
	void waitMs(uint32 ms, bool skippable = false);
	/**
	 * EventMgr_poll alone: advance the clock and read the devices
	 * without dispatching events, used by the loops that wait for a sound.
	 */
	bool pollOnly();

	/** Game time in ms (g_GameTimeMs), advanced once per frame by Timer_tick */
	uint32 gameTimeMs() const { return _gameTime; }
	/** g_PrevTimeMs: the game time of the previous frame */
	uint32 prevGameTimeMs() const { return _prevGameTime; }
	/** Smoothed frame time in seconds (g_FrameDelta, Timer_update) */
	float frameDelta() const { return _frameDelta; }

	/** Timer_tick: advance the game time and the smoothed frame time */
	void tickTimer();

	/** Console: offer job @p id in the workshop at the next frame */
	void requestJob(int id) { _pendingJob = id; }

	/** The 3D views are drawn again at their next frame (new graphics settings) */
	void redrawViews();

	/** Ask the main loop to end without saving (the sign-in screen's Exit / quit flag) */
	void requestQuit() { _quitRequested = true; }
	/** End the game; with @p save like Alt+F4 (the mechanic is saved when no job is running) */
	void quitGame(bool save) {
		_saveOnQuit = save;
		_quitRequested = true;
	}

	// Mechanic profiles, one per sign-in slot (originals: Data\Mechanics\<id>.mek)
	std::string mechanicSaveName(int id) const;
	SeekableReadStream *openMechanic(int id);
	WriteStream *createMechanic(int id);
	/** Writes a mechanic's file; false (and a warning) when it is not on the disk, the old file is then still there */
	bool writeMechanic(int id, const MemoryWriteStream &mek);
	void deleteMechanic(int id);
	bool mechanicExists(int id);

	Resources *_res;
	Gfx *_gfx;
	Input *_input;
	Controls *_controls;     ///< pads and touch (not in the original)
	SoundManager *_snd;
	JukeBox *_jukebox;
	AutoScript *_script;
	BlitFont _fonts[kFontCount];
	Renderer3D *_renderer3d;
	CarList _cars;
	ConditionMaterials _conditionMaterials;
	Vec3 _paintColors[kNumPaintColors]; ///< Data\Gfx24\PaintColors.tga
	/** The walk bob of the 3D scenes, shared by every walkabout (g_WalkBobPhase, g_WalkBobPrev) */
	float _walkBobPhase, _walkBobPrev;
	DecalLibrary _decals;
	JobList _jobs;
	MsvcRandom _rnd;

	Surface *_pointer;
	Mechanic *_mechanic;
	PreFabDialog *_msgBox;   ///< the standard OK/Cancel message box (Mechanic+0x80)
	PauseMenu *_pauseMenu;   ///< F10 (not in the original)
	SupportNote *_supportNote; ///< when the port asks for a tip (not in the original)
	JobEngine *_jobEngine;
	/** Command line options of the original, as config keys gearhead_carid / gearhead_skill / gearhead_jobid */
	int _cmdCarId, _cmdSkill, _cmdJobId;

	SignInScreen *_signIn;
	WorkShopScreen *_workShop;
	AuctionScreen *_auction;
	CarLotScreen *_carLot;
	CatalogScreen *_catalog;
	JunkYardScreen *_junkYard;
	CreditsScreen *_credits;

private:
	void importOriginalSaves();
	void runStartup();
	/** CmdLine_startGame: the dev starts -CarID / -JobID, else the sign-in screen */
	void startGame();
	/** A load from the menu, done at the start of a frame (it is requested from inside the event polling) */
	void loadPendingSlot();
	/** Closing the window, or Alt+F4: the game ends when the frame does, with a save */
	void closeWindow();
	/** What closing the window saves: the mechanic, unless a job is under way or he has signed out; false when that failed */
	bool saveAsOnClose();
	/** Tells the player of a save that failed (tellNotSaved()) */
	void showNotSaved();

	/** Counts the play and, when it is time, asks for a tip: in the workshop between two jobs only */
	void updateSupportNote();

	/** Which build ghg.exe is (PE time stamp); no ghg.exe: SP1 when random.dat is there, else 1.0 */
	GameVersion detectVersion();

	Console *_console;
	GameVersion _version, _detectedVersion;
	bool _fixOriginalBugs;
	bool _quitRequested;
	bool _saveOnQuit;   ///< Alt+F4 (and closing the window) saves the mechanic
	uint32 _startTime;
	uint32 _realTime;
	uint32 _gameTime;
	uint32 _prevGameTime;
	float _frameDelta;
	uint32 _pauseStart;
	bool _paused;
	int _pendingLoad;   ///< slot to sign in at the next frame, -1 = none
	int _pendingJob;    ///< job the console offers at the next frame, -1 = none
	bool _signedOut;
	std::string _notSaved; ///< who could not be saved, until the player is told
	uint32 _mechanicsRevision;
	bool _f10Held, _escHeld; ///< the keys of the pause menu, down at the last frame
	uint32 _playClock;       ///< Platform::millis() of the last frame, for the support note
};

/** The save file of a mechanic: mechanic<id>.mek */
std::string mechanicFileName(int id);

extern GearheadEngine *g_engine;

} // End of namespace Gearhead

#endif // GEARHEAD_H
