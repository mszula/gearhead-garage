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

/**
 * The data directory: @p explicitDir when given, otherwise the first of
 * $GHG_DATA, ./data, the directory of the executable (and its data/), and
 * <user dir>/data that holds the game. Empty when there is none.
 */
std::string findGameData(const std::string &explicitDir);

} // End of namespace Gearhead

#endif // GEARHEAD_DETECTION_H
