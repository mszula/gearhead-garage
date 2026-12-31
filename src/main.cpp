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
#include "platform/data_search.h"
#include "platform/fs.h"
#include "platform/hello.h"
#include "platform/main.h"
#include "platform/mixer.h"
#include "platform/platform.h"
#include "platform/web_data.h"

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
	"  --read-log         print every read of the game data (offset and length)\n"
	"  --cars DIR         more cars: the .car files of a folder, for the auction and the\n"
	"                     random jobs\n"
	"  --web-data FILE    the game data from the CD's cabinet as the manifest FILE\n"
	"                     describes (the browser version's way; tools/web_manifest.py)\n"
	"  --web-cars FILE    more cars in the same way\n"
	"  --virtual-time     the clock moves only when the game waits (automation:\n"
	"                     repeatable and fast runs)\n"
	"  -d N, --debuglevel N, --debugflags A,B,...  debug output (flags: all,\n"
	"                     resources, graphics, ui, sound, game, script)\n"
	"  -CarID N, -JobID N, -Skill N, -PrintableSnaps   the original's options\n"
	"  --hello [--smoke N]  test the display and input without the game data\n"
	"  --version, --help\n"
	"In the game: Esc or F10 the pause menu (saves, settings, graphics), Alt+Enter fullscreen.\n";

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
	Platform::attachConsole();
	Core::Config &cfg = Core::config();
	Platform::Options popt;
	std::string dataDir, carsDir, saveDir, configFile, value, webData, webCars;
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
		} else if (!std::strcmp(a, "--cars")) {
			if (!takeArg(argc, argv, i, carsDir))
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
		} else if (!std::strcmp(a, "--web-data")) {
			if (!takeArg(argc, argv, i, webData))
				return 2;
		} else if (!std::strcmp(a, "--web-cars")) {
			if (!takeArg(argc, argv, i, webCars))
				return 2;
		} else if (!std::strcmp(a, "--read-log")) {
			Platform::setReadLog(true);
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
	cfg.registerDefault("screen_rotate", 0);
	popt.rotate = cfg.getInt("screen_rotate");
	if (!windowModeSet)
		popt.fullscreen = cfg.getBool("fullscreen");

	if (ghg::cxxCheck() != 0) {
		std::fprintf(stderr, "This build is broken: the C++17 check failed (%d)\n", ghg::cxxCheck());
		return 1;
	}
	// Dialogs (a folder to choose, an error) only for a player: not in automated or headless runs
	const char *driver = std::getenv("SDL_VIDEODRIVER");
	const bool headless = driver && (!std::strcmp(driver, "dummy") || !std::strcmp(driver, "offscreen"));
	const bool interactive = popt.showWindow && !popt.virtualTime && !cfg.hasKey("gearhead_script") && !headless;
	Platform::allowDialogs(interactive);
	if (hello) {
		if (!Platform::init(popt))
			return 1;
		const int rc = Platform::runHello(smoke);
		Platform::shutdown();
		return rc;
	}

	// The browser version's data: the files of an installed game, made from the CD's cabinet
	if (!webData.empty()) {
#if defined(__EMSCRIPTEN__) && defined(GHG_PLATFORM_SDL2)
		const bool mounted = Platform::mountWebData(webData, Platform::pageCabinetReader());
#else
		const bool mounted = Platform::mountWebData(webData);
#endif
		if (!mounted) {
			const std::string msg = "Cannot read the game data described by " + webData;
			std::fprintf(stderr, "%s\n", msg.c_str());
			Platform::showError(msg.c_str());
			return 1;
		}
		if (dataDir.empty())
			dataDir = Platform::kWebDataMount;
	}
	// More cars than the game's own. Without them the game plays all the same, and asks before a
	// mechanic who has one signs in
	if (!webCars.empty()) {
#if defined(__EMSCRIPTEN__) && defined(GHG_PLATFORM_SDL2)
		const bool mounted = Platform::mountWebData(webCars, Platform::pageCabinetReader(true), true);
#else
		const bool mounted = Platform::mountWebData(webCars, Platform::CabinetReader(), true);
#endif
		if (mounted)
			carsDir = Platform::kWebCarsMount;
		else
			std::fprintf(stderr, "Cannot read the cars described by %s\n", webCars.c_str());
	} else if (!carsDir.empty() && !Platform::isDirectory(carsDir)) {
		std::fprintf(stderr, "There is no folder %s with cars\n", carsDir.c_str());
	}
	Platform::setCarsDir(carsDir);

	// The game data, before the window opens: without it the player is asked for the folder,
	// which is remembered (data_dir)
	std::string found = Gearhead::findGameData(dataDir, cfg.hasKey("data_dir") ? cfg.get("data_dir") : std::string());
	while (found.empty() && dataDir.empty() && interactive) {
		const std::string picked = Platform::pickFolder("Where is Gearhead Garage? Choose the CD or the folder of the installed game");
		if (picked.empty())
			break;
		found = Gearhead::gameDataIn(picked);
		if (!found.empty()) {
			cfg.set("data_dir", found);
			cfg.save();
		} else {
			Platform::showError(("There is no Gearhead Garage in " + picked +
			                     ". Choose the CD (with data1.cab) or the folder of the installed game (with ghg.exe and Data).").c_str());
		}
	}
	if (found.empty()) {
		const std::string msg = dataDir.empty()
			? "The game data was not found. Put the CD in, or copy the CD or the installed game (the folder with ghg.exe "
			  "and Data) to a \"data\" folder next to the program, or start it with --data <folder>."
			: "No game in " + dataDir + " (it needs Data\\Gfx24.dat and Data\\Sound16.dat, or data1.cab of the CD).";
		std::fprintf(stderr, "%s\n", msg.c_str());
		Platform::showError(msg.c_str());
		return 1;
	}
	Platform::setDataDir(found);
	Platform::setSaveDir(saveDir.empty() ? Platform::joinPath(pref, "saves") : saveDir);

	if (!Platform::init(popt))
		return 1;
	Core::setErrorHandler(showFatal);
	// Alt+Enter is remembered like the pause menu's item
	Platform::setFullscreenHandler([&cfg](bool on) {
		cfg.setBool("fullscreen", on);
		cfg.save();
	});
	const std::string scaling = cfg.get("scaling");
	Platform::setScaleMode(scaling == "smooth" ? Platform::kScaleSmooth : scaling == "integer" ? Platform::kScaleInteger : Platform::kScaleSharp);
	Platform::Mixer::setVolume(Platform::Mixer::kSfx, cfg.getInt("volume"));
	Platform::Mixer::setVolume(Platform::Mixer::kMusic, cfg.getInt("volume"));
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
