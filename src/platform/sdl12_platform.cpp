// SPDX-License-Identifier: GPL-3.0-or-later
// SDL 1.2 implementation of platform/platform.h (GHG_PLATFORM=sdl12): for the devices whose
// system has only SDL 1.2, the Miyoo Mini first. The screen is the game's 640x480 itself (no
// scaling). With GHG_SDL12_MIYOO the keys are the Miyoo Mini's buttons (as OnionOS's SDL gives
// them) and come as a game controller without sticks.
#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include <unistd.h>

#include "platform/fs.h"
#include "platform/mixer.h"
#include "platform/platform.h"

namespace Platform {

namespace {

SDL_Surface *g_screen = nullptr;
bool g_audio = false;
std::uint32_t g_start = 0;
bool g_virtualTime = false;
std::uint32_t g_virtualNow = 0;
std::uint32_t g_lastMix = 0; ///< without an audio device the mixer follows the clock
std::deque<InputEvent> g_queue;
std::vector<std::uint16_t> g_frame(kScreenWidth * kScreenHeight);
int g_mouseX = 0, g_mouseY = 0;
bool g_fullscreen = false;
bool g_dialogs = true;
int g_rotate = 0;
ScaleMode g_scale = kScaleSharp;
std::vector<Uint32> g_lut; ///< RGB565 to the screen's pixels, when the screen is not RGB565

struct Cursor {
	std::vector<std::uint16_t> pixels;
	int w = 0, h = 0, hotX = 0, hotY = 0;
	std::uint16_t key = 0;
	bool visible = false;
} g_cursor;

void audioCallback(void *, Uint8 *stream, int len) {
	Mixer::mix((std::int16_t *)stream, len / 4);
}

void followClock() {
	if (g_audio)
		return;
	const std::uint32_t now = millis();
	const std::uint32_t ms = now - g_lastMix;
	if (ms == 0)
		return;
	g_lastMix = now;
	Mixer::mix(nullptr, (int)((std::uint64_t)ms * Mixer::outputRate() / 1000));
}

void clampMouse(int &x, int &y) {
	x = std::max(0, std::min(kScreenWidth - 1, x));
	y = std::max(0, std::min(kScreenHeight - 1, y));
}

#ifdef GHG_SDL12_MIYOO
/**
 * The Miyoo Mini's buttons as SDL 1.2 keys (OnionOS, keymap_sw.h): -1 = not a pad button.
 * Menu is F10 (the pause menu), L2/R2 the triggers, the power button nothing.
 */
int miyooButton(SDLKey k) {
	switch (k) {
	case SDLK_UP: return kPadUp;
	case SDLK_DOWN: return kPadDown;
	case SDLK_LEFT: return kPadLeft;
	case SDLK_RIGHT: return kPadRight;
	case SDLK_SPACE: return kPadA;
	case SDLK_LCTRL: return kPadB;
	case SDLK_LSHIFT: return kPadX;
	case SDLK_LALT: return kPadY;
	case SDLK_e: return kPadL1;
	case SDLK_t: return kPadR1;
	case SDLK_RCTRL: return kPadBack;  // Select
	case SDLK_RETURN: return kPadStart;
	default: return -1;
	}
}
#endif

/** SDL 1.2 keys to the PC (set 1) scan codes the game reads */
int pcScanCode(SDLKey k) {
	static const char kRows[][14] = { "1234567890-=", "qwertyuiop[]", "asdfghjkl;'`", "\\zxcvbnm,./" };
	static const int kRowStart[] = { 0x02, 0x10, 0x1E, 0x2B };
	if (k > 32 && k < 127)
		for (int r = 0; r < 4; r++)
			for (int i = 0; kRows[r][i]; i++)
				if (kRows[r][i] == (char)k)
					return kRowStart[r] + i;
	if (k >= SDLK_F1 && k <= SDLK_F10)
		return 0x3B + (k - SDLK_F1);
	switch (k) {
	case SDLK_ESCAPE: return 0x01;
	case SDLK_BACKSPACE: return 0x0E;
	case SDLK_TAB: return 0x0F;
	case SDLK_RETURN: case SDLK_KP_ENTER: return 0x1C;
	case SDLK_LCTRL: case SDLK_RCTRL: return 0x1D;
	case SDLK_LSHIFT: return 0x2A;
	case SDLK_RSHIFT: return 0x36;
	case SDLK_LALT: case SDLK_RALT: return 0x38;
	case SDLK_SPACE: return 0x39;
	case SDLK_HOME: return 0x47;
	case SDLK_UP: return 0x48;
	case SDLK_PAGEUP: return 0x49;
	case SDLK_LEFT: return 0x4B;
	case SDLK_RIGHT: return 0x4D;
	case SDLK_END: return 0x4F;
	case SDLK_DOWN: return 0x50;
	case SDLK_PAGEDOWN: return 0x51;
	case SDLK_INSERT: return 0x52;
	case SDLK_DELETE: return 0x53;
	default: return 0;
	}
}

int asciiFor(const SDL_keysym &k) {
	if (k.sym == SDLK_RETURN || k.sym == SDLK_KP_ENTER)
		return 13;
	if (k.sym == SDLK_BACKSPACE)
		return 8;
	if (k.sym == SDLK_ESCAPE)
		return 27;
	if (k.sym == SDLK_TAB)
		return 9;
	// SDL_EnableUNICODE: the character of the keyboard layout
	if (k.unicode >= 32 && k.unicode < 127)
		return k.unicode;
	return 0;
}

bool screenIs565() {
	const SDL_PixelFormat *f = g_screen->format;
	return f->BitsPerPixel == 16 && f->Rmask == 0xF800 && f->Gmask == 0x07E0 && f->Bmask == 0x001F;
}

/** The colour table of a screen that is not RGB565 (the bits replicated, as the game's own expansion) */
void buildLut() {
	g_lut.clear();
	if (screenIs565())
		return;
	g_lut.resize(65536);
	for (int c = 0; c < 65536; c++) {
		const Uint8 r = (Uint8)(((c >> 11) << 3) | (c >> 13)), g = (Uint8)((((c >> 5) & 63) << 2) | ((c >> 9) & 3)),
		            b = (Uint8)(((c & 31) << 3) | ((c >> 2) & 7));
		g_lut[c] = SDL_MapRGB(g_screen->format, r, g, b);
	}
}

/** The frame (RGB565) to the screen surface, in its format, turned by g_rotate */
void blitFrame() {
	if (SDL_MUSTLOCK(g_screen) && SDL_LockSurface(g_screen) < 0)
		return;
	const int bpp = g_screen->format->BytesPerPixel;
	const bool turn = g_rotate == 180;
	const int w = std::min(kScreenWidth, (int)g_screen->w);
	for (int y = 0; y < kScreenHeight && y < g_screen->h; y++) {
		const std::uint16_t *src = &g_frame[(turn ? kScreenHeight - 1 - y : y) * kScreenWidth];
		std::uint8_t *row = (std::uint8_t *)g_screen->pixels + y * g_screen->pitch;
		if (g_lut.empty()) {
			std::uint16_t *d = (std::uint16_t *)row;
			if (!turn) {
				std::memcpy(d, src, w * 2);
			} else {
				for (int x = 0; x < w; x++)
					d[x] = src[kScreenWidth - 1 - x];
			}
		} else if (bpp == 4) {
			std::uint32_t *d = (std::uint32_t *)row;
			for (int x = 0; x < w; x++)
				d[x] = g_lut[src[turn ? kScreenWidth - 1 - x : x]];
		} else if (bpp == 2) {
			std::uint16_t *d = (std::uint16_t *)row;
			for (int x = 0; x < w; x++)
				d[x] = (std::uint16_t)g_lut[src[turn ? kScreenWidth - 1 - x : x]];
		} else {
			for (int x = 0; x < w; x++)
				std::memcpy(row + x * bpp, &g_lut[src[turn ? kScreenWidth - 1 - x : x]], bpp); // (little endian)
		}
	}
	if (SDL_MUSTLOCK(g_screen))
		SDL_UnlockSurface(g_screen);
}

} // namespace

bool init(const Options &opt) {
	Uint32 sub = SDL_INIT_VIDEO | SDL_INIT_TIMER;
	if (SDL_Init(sub) != 0) {
		std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
		return false;
	}
	g_start = SDL_GetTicks();
	g_virtualTime = opt.virtualTime;
	g_virtualNow = 0;
	g_fullscreen = opt.fullscreen;
	g_rotate = opt.rotate;
	SDL_WM_SetCaption(opt.title.c_str(), opt.title.c_str());
	g_screen = SDL_SetVideoMode(kScreenWidth, kScreenHeight, 16, SDL_SWSURFACE | (opt.fullscreen ? SDL_FULLSCREEN : 0));
	if (!g_screen) {
		std::fprintf(stderr, "SDL_SetVideoMode: %s\n", SDL_GetError());
		return false;
	}
	SDL_ShowCursor(SDL_DISABLE);
	SDL_EnableUNICODE(1);
	buildLut();
	if (!g_lut.empty())
		std::fprintf(stderr, "The screen is %d-bit, not RGB565: the frame is converted\n", g_screen->format->BitsPerPixel);

	Mixer::setMuted(opt.mute);
	if (!g_virtualTime && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
		SDL_AudioSpec want, have;
		std::memset(&want, 0, sizeof(want));
		want.freq = 44100;
		want.format = AUDIO_S16SYS;
		want.channels = 2;
		want.samples = 1024;
		want.callback = audioCallback;
		if (SDL_OpenAudio(&want, &have) == 0 && have.format == AUDIO_S16SYS && have.channels == 2) {
			Mixer::setOutputRate(have.freq);
			SDL_PauseAudio(0);
			g_audio = true;
		} else if (SDL_GetAudioStatus() != SDL_AUDIO_STOPPED) {
			SDL_CloseAudio();
		}
	}
	if (!g_audio) {
		if (!g_virtualTime)
			std::fprintf(stderr, "No audio device (%s): sounds are timed by the clock\n", SDL_GetError());
		Mixer::setOutputRate(22050);
		g_lastMix = millis();
	}
	return true;
}

void shutdown() {
	if (g_audio) {
		SDL_CloseAudio();
		g_audio = false;
	}
	Mixer::stopAll();
	g_screen = nullptr;
	SDL_Quit();
}

std::uint32_t millis() {
	return g_virtualTime ? g_virtualNow : SDL_GetTicks() - g_start;
}

void delay(std::uint32_t ms) {
	if (g_virtualTime)
		g_virtualNow += ms;
	else
		SDL_Delay(ms);
	followClock();
}

void present(const std::uint16_t *pixels, int pitchBytes) {
	followClock();
	if (!g_screen)
		return;
	for (int y = 0; y < kScreenHeight; y++)
		std::memcpy(&g_frame[y * kScreenWidth], (const std::uint8_t *)pixels + y * pitchBytes, kScreenWidth * 2);
	if (g_cursor.visible && !g_cursor.pixels.empty()) {
		const int ox = g_mouseX - g_cursor.hotX, oy = g_mouseY - g_cursor.hotY;
		for (int y = 0; y < g_cursor.h; y++) {
			const int dy = oy + y;
			if (dy < 0 || dy >= kScreenHeight)
				continue;
			for (int x = 0; x < g_cursor.w; x++) {
				const int dx = ox + x;
				const std::uint16_t c = g_cursor.pixels[y * g_cursor.w + x];
				if (dx >= 0 && dx < kScreenWidth && c != g_cursor.key)
					g_frame[dy * kScreenWidth + dx] = c;
			}
		}
	}
	blitFrame();
	SDL_Flip(g_screen);
}

void setCursor(const std::uint16_t *pixels, int w, int h, int pitchBytes, int hotX, int hotY, std::uint16_t key) {
	g_cursor.pixels.resize((std::size_t)w * h);
	for (int y = 0; y < h; y++)
		std::memcpy(&g_cursor.pixels[(std::size_t)y * w], (const std::uint8_t *)pixels + y * pitchBytes, (std::size_t)w * 2);
	g_cursor.w = w;
	g_cursor.h = h;
	g_cursor.hotX = hotX;
	g_cursor.hotY = hotY;
	g_cursor.key = key;
}

void showCursor(bool show) {
	g_cursor.visible = show;
}

void warpMouse(int x, int y) {
	clampMouse(x, y);
	g_mouseX = x;
	g_mouseY = y;
	if (g_screen && (SDL_GetAppState() & SDL_APPINPUTFOCUS))
		SDL_WarpMouse((Uint16)x, (Uint16)y);
}

void moveCursor(int x, int y) {
	clampMouse(x, y);
	g_mouseX = x;
	g_mouseY = y;
}

void setFullscreen(bool on) {
	if (g_screen && on != g_fullscreen && SDL_WM_ToggleFullScreen(g_screen))
		g_fullscreen = on;
}

bool isFullscreen() {
	return g_fullscreen;
}

void setScaleMode(ScaleMode mode) {
	g_scale = mode; // the screen is 640x480: nothing to scale
}

ScaleMode scaleMode() {
	return g_scale;
}

void startTextInput() {
}

void stopTextInput() {
}

int padCount() {
#ifdef GHG_SDL12_MIYOO
	return 1;
#else
	return 0;
#endif
}

bool padHasStick() {
#ifdef GHG_SDL12_MIYOO
	return false;
#else
	return true;
#endif
}

void setPauseHint(bool) {
}

void pushEvent(const InputEvent &e) {
	g_queue.push_back(e);
}

bool pollEvent(InputEvent &out) {
	if (!g_queue.empty()) {
		out = g_queue.front();
		g_queue.pop_front();
		if (out.type == InputEvent::kMouseMove || out.type == InputEvent::kMouseDown || out.type == InputEvent::kMouseUp) {
			g_mouseX = out.x;
			g_mouseY = out.y;
		}
		return true;
	}
	SDL_Event e;
	while (SDL_PollEvent(&e)) {
		out = InputEvent();
		switch (e.type) {
		case SDL_QUIT:
			out.type = InputEvent::kQuit;
			return true;
		case SDL_MOUSEMOTION:
			g_mouseX = e.motion.x;
			g_mouseY = e.motion.y;
			clampMouse(g_mouseX, g_mouseY);
			out.type = InputEvent::kMouseMove;
			out.x = g_mouseX;
			out.y = g_mouseY;
			return true;
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			if (e.button.button != SDL_BUTTON_LEFT && e.button.button != SDL_BUTTON_RIGHT)
				break;
			g_mouseX = e.button.x;
			g_mouseY = e.button.y;
			clampMouse(g_mouseX, g_mouseY);
			out.type = e.type == SDL_MOUSEBUTTONDOWN ? InputEvent::kMouseDown : InputEvent::kMouseUp;
			out.button = e.button.button == SDL_BUTTON_LEFT ? 0 : 1;
			out.x = g_mouseX;
			out.y = g_mouseY;
			return true;
		case SDL_KEYDOWN:
		case SDL_KEYUP: {
			const bool down = e.type == SDL_KEYDOWN;
#ifdef GHG_SDL12_MIYOO
			const int b = miyooButton(e.key.keysym.sym);
			if (b >= 0) {
				out.type = down ? InputEvent::kPadDown : InputEvent::kPadUp;
				out.pad = b;
				return true;
			}
			if (e.key.keysym.sym == SDLK_TAB || e.key.keysym.sym == SDLK_BACKSPACE) {
				out.type = InputEvent::kPadAxis; // L2, R2
				out.pad = e.key.keysym.sym == SDLK_TAB ? kAxisL2 : kAxisR2;
				out.value = down ? 1.0f : 0.0f;
				return true;
			}
			if (e.key.keysym.sym == SDLK_ESCAPE) {
				out.type = down ? InputEvent::kKeyDown : InputEvent::kKeyUp; // Menu: the pause menu
				out.scan = 0x44;
				return true;
			}
#endif
			out.type = down ? InputEvent::kKeyDown : InputEvent::kKeyUp;
			out.scan = pcScanCode(e.key.keysym.sym);
			out.ascii = asciiFor(e.key.keysym);
			out.x = g_mouseX;
			out.y = g_mouseY;
			return true;
		}
		default:
			break;
		}
	}
	return false;
}

std::string prefDir() {
	// $XDG_DATA_HOME or ~/.local/share (the launchers of the devices pass --saves and --config)
	std::string base;
	if (const char *x = std::getenv("XDG_DATA_HOME"))
		base = x;
	else if (const char *h = std::getenv("HOME"))
		base = joinPath(h, ".local/share");
	else
		base = ".";
	const std::string dir = joinPath(base, "gearhead-garage");
	makeDirectories(dir);
	return dir + "/";
}

std::string baseDir() {
	char buf[4096];
	const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
	if (n <= 0)
		return std::string();
	std::string path(buf, (std::size_t)n);
	const std::size_t slash = path.rfind('/');
	return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

void allowDialogs(bool on) {
	g_dialogs = on;
}

bool openUrl(const char *) {
	return false; // the Miyoo Mini has no web browser
}

void setPageHiddenHandler(const std::function<void()> &) {
}

void setFullscreenHandler(const std::function<void(bool on)> &) {
}

void attachConsole() {
}

void showError(const char *) {
	// No message boxes in SDL 1.2: the message is on stderr already (error(), main())
}

} // namespace Platform
