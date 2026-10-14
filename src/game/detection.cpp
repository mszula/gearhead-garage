// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdlib>

#include "game/detection.h"
#include "platform/fs.h"
#include "platform/platform.h"

namespace Gearhead {

const Common::DebugChannelDef kDebugChannels[] = {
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
	else if (Platform::dataExists("data1.cab") && Platform::dataExists("data1.hdr"))
		kind = kDataCD;
	Platform::setDataDir(saved);
	return kind;
}

std::string findGameData(const std::string &explicitDir) {
	if (!explicitDir.empty())
		return detectGameData(explicitDir) != kDataNone ? explicitDir : std::string();
	std::string candidates[6];
	int n = 0;
	if (const char *env = std::getenv("GHG_DATA"))
		candidates[n++] = env;
	candidates[n++] = "data";
	const std::string base = Platform::baseDir();
	if (!base.empty()) {
		candidates[n++] = base;
		candidates[n++] = Platform::joinPath(base, "data");
	}
	const std::string pref = Platform::prefDir();
	if (!pref.empty())
		candidates[n++] = Platform::joinPath(pref, "data");
	for (int i = 0; i < n; i++)
		if (detectGameData(candidates[i]) != kDataNone)
			return candidates[i];
	return std::string();
}

} // End of namespace Gearhead
