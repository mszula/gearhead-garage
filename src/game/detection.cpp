// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>
#include <vector>

#include "game/detection.h"
#include "platform/data_search.h"
#include "platform/fs.h"
#include "platform/platform.h"

namespace Gearhead {

const DebugChannel kDebugChannels[] = {
	{ kDebugResources, "Resources", "Resource and archive loading" },
	{ kDebugGraphics, "Graphics", "Graphics debug level" },
	{ kDebugUI, "UI", "Widget events" },
	{ kDebugSound, "Sound", "Sound playback" },
	{ kDebugGame, "Game", "Game logic" },
	{ kDebugScript, "Script", "Automation script" },
	{ 0, nullptr, nullptr }
};

GameDataKind detectGameData(const std::string &dir) {
	if (dir.empty() || !Platform::isDirectory(dir))
		return kDataNone;
	const std::string saved = Platform::dataDir();
	Platform::setDataDir(dir);
	GameDataKind kind = kDataNone;
	if (Platform::dataExists("Data/Gfx24.dat") && Platform::dataExists("Data/Sound16.dat"))
		kind = kDataInstalled;
	else if (Platform::dataExists("data1.cab"))
		kind = kDataCD;
	Platform::setDataDir(saved);
	return kind;
}

std::string gameDataIn(const std::string &dir) {
	if (detectGameData(dir) != kDataNone)
		return dir;
	const std::string sub = Platform::joinPath(dir, "data");
	return detectGameData(sub) != kDataNone ? sub : std::string();
}

std::string findGameData(const std::string &explicitDir, const std::string &remembered) {
	if (!explicitDir.empty())
		return detectGameData(explicitDir) != kDataNone ? explicitDir : std::string();
	std::vector<std::string> candidates;
	if (const char *env = std::getenv("GHG_DATA"))
		candidates.push_back(env);
	if (!remembered.empty())
		candidates.push_back(remembered);
	candidates.push_back("data");
	const std::string base = Platform::baseDir();
	if (!base.empty()) {
		candidates.push_back(base);
		candidates.push_back(Platform::joinPath(base, "data"));
	}
	const std::string pref = Platform::prefDir();
	if (!pref.empty())
		candidates.push_back(Platform::joinPath(pref, "data"));
	for (const std::string &c : candidates)
		if (detectGameData(c) != kDataNone)
			return c;
	// Discs, drives and the folder next to a macOS app: only now, they may be slow to look at
	for (const std::string &m : Platform::mediaFolders(base)) {
		const std::string found = gameDataIn(m);
		if (!found.empty())
			return found;
	}
	return std::string();
}

} // End of namespace Gearhead
