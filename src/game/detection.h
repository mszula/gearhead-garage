// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_DETECTION_H
#define GEARHEAD_DETECTION_H

#include <string>

#include "game/base.h"

namespace Gearhead {

enum GearheadDebugChannels {
	kDebugResources = 1,
	kDebugGraphics,
	kDebugUI,
	kDebugSound,
	kDebugGame,
	kDebugScript
};

/** The channels of --debugflags */
extern const DebugChannel kDebugChannels[];

enum GameDataKind {
	kDataNone,
	kDataInstalled, ///< an installed game: ghg.exe and Data\ (Gfx24.dat, Sound16.dat, Cars\ ...)
	kDataCD         ///< the CD: everything in the InstallShield cabinet data1.cab
};

/** What @p dir holds: the installed game by Data\Gfx24.dat and Data\Sound16.dat, the CD by data1.cab */
GameDataKind detectGameData(const std::string &dir);

/** @p dir when it holds the game, else its "data" subfolder when that does; empty otherwise */
std::string gameDataIn(const std::string &dir);

/**
 * The data directory: @p explicitDir (--data) when given, otherwise the first that holds
 * the game of $GHG_DATA, @p remembered (the setting data_dir: a folder the player chose),
 * ./data, the directory of the executable (and its data/), <user dir>/data, and the folders
 * of Platform::mediaFolders(): next to a macOS app, the original's install folders, the
 * mounted discs and drives (each also with data/). Empty when there is none.
 */
std::string findGameData(const std::string &explicitDir, const std::string &remembered);

} // End of namespace Gearhead

#endif // GEARHEAD_DETECTION_H
