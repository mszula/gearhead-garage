// SPDX-License-Identifier: GPL-3.0-or-later
// Gearhead Garage: start-up (options, data, settings, saves) and the game
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/config.h"
#include "core/cxx_check.h"
#include "core/log.h"
#include "core/str.h"
#include "game/console.h"
#include "game/detection.h"
#include "game/gearhead.h"
#include "platform/fs.h"
#include "platform/hello.h"
#include "platform/main.h"
#include "platform/mixer.h"
#include "platform/platform.h"

namespace {

const char kUsage[] =
	"Usage: gearhead-garage [options]\n"
	"  --data DIR         the installed game (the directory with ghg.exe and Data)\n"
	"                     or the CD (the directory with data1.cab)\n"
	"  --saves DIR        mechanics and snapshots (default: <user dir>/saves)\n"
	"  --config FILE      settings file (default: <user dir>/gearhead.cfg)\n"
	"  --set KEY=VALUE    a setting for this run only (repeatable)\n"
	"  --script FILE      run an automation script\n"
	"  --load SLOT        sign in the mechanic of a slot (0-9) at start\n"
	"  --console          read console commands from the terminal\n"
	"  --fullscreen, --window, --novsync, --mute, --hidden\n"
	"  --virtual-time     the clock moves only when the game waits (automation:\n"
	"                     repeatable and fast runs)\n"
	"  -d N, --debuglevel N, --debugflags A,B,...  debug output (flags: all,\n"
	"                     resources, graphics, ui, sound, game, script)\n"
	"  -CarID N, -JobID N, -Skill N, -PrintableSnaps   the original's options\n"
	"  --hello [--smoke N]  test the display and input without the game data\n"
	"  --version, --help\n"
	"In the game: F10 the pause menu (saves, settings), Alt+Enter fullscreen.\n";

void showFatal(const char *message) {
	Platform::showError(message);
}

bool takeArg(int argc, char **argv, int &i, std::string &out) {
	if (i + 1 >= argc) {
		std::fprintf(stderr, "%s needs a value\n%s", argv[i], kUsage);
		return false;
	}
	out = argv[++i];
	return true;
}

} // namespace

int main(int argc, char **argv) {
	Core::Config &cfg = Core::config();
	Platform::Options popt;
	std::string dataDir, saveDir, configFile, value;
	bool hello = false, terminal = false, windowModeSet = false;
	int smoke = 0;
	Core::setDebugChannels(Gearhead::kDebugChannels);

	for (int i = 1; i < argc; i++) {
		const char *a = argv[i];
		if (!std::strcmp(a, "--help") || !std::strcmp(a, "-h")) {
			std::fputs(kUsage, stdout);
			return 0;
		} else if (!std::strcmp(a, "--version")) {
			std::printf("gearhead-garage %s (%s)\n", GHG_VERSION, ghg::compilerInfo());
			return 0;
		} else if (!std::strcmp(a, "--data")) {
			if (!takeArg(argc, argv, i, dataDir))
				return 2;
		} else if (!std::strcmp(a, "--saves")) {
			if (!takeArg(argc, argv, i, saveDir))
				return 2;
		} else if (!std::strcmp(a, "--config")) {
			if (!takeArg(argc, argv, i, configFile))
				return 2;
		} else if (!std::strcmp(a, "--set")) {
			if (!takeArg(argc, argv, i, value))
				return 2;
			const size_t eq = value.find('=');
			if (eq == std::string::npos) {
				std::fprintf(stderr, "--set needs KEY=VALUE\n");
				return 2;
			}
			cfg.setOverride(value.substr(0, eq), value.substr(eq + 1));
		} else if (!std::strcmp(a, "--script")) {
			if (!takeArg(argc, argv, i, value))
				return 2;
			cfg.setOverride("gearhead_script", value);
		} else if (!std::strcmp(a, "--load")) {
			if (!takeArg(argc, argv, i, value))
				return 2;
			cfg.setOverride("save_slot", value);
		} else if (!std::strcmp(a, "--console")) {
			terminal = true;
		} else if (!std::strcmp(a, "--fullscreen")) {
			popt.fullscreen = true;
			windowModeSet = true;
		} else if (!std::strcmp(a, "--window")) {
			popt.fullscreen = false;
			windowModeSet = true;
		} else if (!std::strcmp(a, "--novsync")) {
			popt.vsync = false;
		} else if (!std::strcmp(a, "--mute")) {
			popt.mute = true;
		} else if (!std::strcmp(a, "--hidden")) {
			popt.showWindow = false;
		} else if (!std::strcmp(a, "--virtual-time")) {
			popt.virtualTime = true;
		} else if (!std::strcmp(a, "-d") || !std::strcmp(a, "--debuglevel")) {
			if (!takeArg(argc, argv, i, value))
				return 2;
			Core::setDebugLevel(std::atoi(value.c_str()));
		} else if (!std::strncmp(a, "--debugflags", 12)) {
			if (a[12] == '=')
				value = a + 13;
			else if (!takeArg(argc, argv, i, value))
				return 2;
			size_t start = 0;
			while (start <= value.size()) {
				const size_t comma = value.find(',', start);
				const std::string flag = value.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
				if (!flag.empty() && !Core::enableDebugChannel(flag.c_str()))
					std::fprintf(stderr, "Unknown debug flag %s\n", flag.c_str());
				if (comma == std::string::npos)
					break;
				start = comma + 1;
			}
			if (Core::debugLevel() < 0)
				Core::setDebugLevel(1);
		} else if (!std::strcmp(a, "--hello")) {
			hello = true;
		} else if (!std::strcmp(a, "--smoke")) {
			if (!takeArg(argc, argv, i, value))
				return 2;
			smoke = std::atoi(value.c_str());
		} else if (!Core::compareIgnoreCase(a, "-CarID") || !Core::compareIgnoreCase(a, "-JobID") || !Core::compareIgnoreCase(a, "-Skill")) {
			// The original's developer starts
			if (!takeArg(argc, argv, i, value))
				return 2;
			const char *key = !Core::compareIgnoreCase(a, "-CarID") ? "gearhead_carid" : !Core::compareIgnoreCase(a, "-JobID") ? "gearhead_jobid" : "gearhead_skill";
			cfg.setOverride(key, value);
		} else if (!Core::compareIgnoreCase(a, "-PrintableSnaps")) {
			cfg.setOverride("gearhead_printablesnaps", "true");
		} else {
			std::fprintf(stderr, "Unknown option %s\n%s", a, kUsage);
			return 2;
		}
	}

	// Settings: the file first, the command line wins
	const std::string pref = Platform::prefDir();
	cfg.load(configFile.empty() ? Platform::joinPath(pref, "gearhead.cfg") : configFile);
	cfg.registerDefault("fullscreen", false);
	cfg.registerDefault("scaling", "sharp");
	cfg.registerDefault("volume", 256);
	if (!windowModeSet)
		popt.fullscreen = cfg.getBool("fullscreen");

	if (ghg::cxxCheck() != 0) {
		std::fprintf(stderr, "This build is broken: the C++17 check failed (%d)\n", ghg::cxxCheck());
		return 1;
	}
	if (!Platform::init(popt))
		return 1;
	if (hello) {
		const int rc = Platform::runHello(smoke);
		Platform::shutdown();
		return rc;
	}
	Core::setErrorHandler(showFatal);
	const std::string scaling = cfg.get("scaling");
	Platform::setScaleMode(scaling == "smooth" ? Platform::kScaleSmooth : scaling == "integer" ? Platform::kScaleInteger : Platform::kScaleSharp);
	Platform::Mixer::setVolume(Platform::Mixer::kSfx, cfg.getInt("volume"));
	Platform::Mixer::setVolume(Platform::Mixer::kMusic, cfg.getInt("volume"));
	if (dataDir.empty() && cfg.hasKey("data_dir"))
		dataDir = cfg.get("data_dir");
	const std::string found = Gearhead::findGameData(dataDir);
	if (found.empty()) {
		const std::string msg = dataDir.empty()
			? "The game data was not found. Start with --data <directory of the installed game> "
			  "(the one with ghg.exe and Data) or <the CD>, or copy the game to a \"data\" folder next to the program."
			: "No game in " + dataDir + " (it needs Data\\Gfx24.dat and Data\\Sound16.dat, or data1.cab of the CD).";
		std::fprintf(stderr, "%s\n", msg.c_str());
		Platform::showError(msg.c_str());
		Platform::shutdown();
		return 1;
	}
	Platform::setDataDir(found);
	Platform::setSaveDir(saveDir.empty() ? Platform::joinPath(pref, "saves") : saveDir);
	debug(1, "Data: %s, saves: %s", found.c_str(), Platform::saveDir().c_str());

	int rc;
	{
		Gearhead::GearheadEngine engine;
		if (terminal)
			engine.console()->startTerminal();
		rc = engine.run() ? 0 : 1;
	}
	cfg.save();
	Platform::shutdown();
	return rc;
}
