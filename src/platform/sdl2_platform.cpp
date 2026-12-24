// SPDX-License-Identifier: GPL-3.0-or-later
// SDL2 implementation of platform/platform.h
#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>

#include "platform/mixer.h"
#include "platform/platform.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

// The game has ended: a tab cannot be closed, so the page takes over again (web/index.html)
EM_JS(void, ghgExitToPage, (), {
	if (Module.ghgExit)
		Module.ghgExit();
});

// An error of the game, shown by the page instead of the browser's alert box
EM_JS(void, ghgShowError, (const char *message), {
	if (Module.ghgError)
		Module.ghgError(UTF8ToString(message));
	else
		alert(UTF8ToString(message));
});

// A new tab. The browser allows it for a moment after a click or a key, and the game asks within a
// frame; 0 when it was blocked all the same (SDL_OpenURL would not tell)
EM_JS(int, ghgOpenUrl, (const char *url), {
	const tab = window.open(UTF8ToString(url), '_blank');
	if (!tab)
		return 0;
	tab.opener = null;
	return 1;
});

// Full screen is the whole page's: SDL's own request would wait for the next click or key. The
// browser allows it for a moment after a click or a key, and the game asks within a frame. In the
// home page's Workshop view (a frame of the same origin), its button may put the frame full screen
// instead, which counts the same.
EM_JS(void, ghgSetFullscreen, (int on), {
	let host = null;
	try {
		if (window.frameElement && parent.document.fullscreenElement === window.frameElement)
			host = parent.document;
	} catch (e) {
		// (a frame of another origin)
	}
	if (on && !document.fullscreenElement && !host && document.documentElement.requestFullscreen)
		document.documentElement.requestFullscreen().catch(() => {});
	else if (!on && document.fullscreenElement)
		document.exitFullscreen().catch(() => {});
	else if (!on && host)
		host.exitFullscreen().catch(() => {});
});

EM_JS(int, ghgIsFullscreen, (), {
	if (document.fullscreenElement)
		return 1;
	try {
		return window.frameElement && parent.document.fullscreenElement === window.frameElement ? 1 : 0;
	} catch (e) {
		return 0;
	}
});

// The browser's next display frame (requestAnimationFrame), which shows the frame just drawn. A
// page without display frames (hidden, or in a view that is not shown) gets 25 a second from the
// timer, or as few as the browser lets it have
EM_ASYNC_JS(void, ghgNextFrame, (), {
	await new Promise(resolve => {
		let done = false;
		const go = () => {
			if (!done) {
				done = true;
				resolve();
			}
		};
		requestAnimationFrame(go);
		setTimeout(go, 40);
	});
});
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Platform {

namespace {

SDL_Window *g_window = nullptr;
SDL_Renderer *g_renderer = nullptr;
SDL_Texture *g_texture = nullptr;
SDL_AudioDeviceID g_audio = 0;
std::uint32_t g_start = 0;
bool g_virtualTime = false;
std::uint32_t g_virtualNow = 0;
std::uint32_t g_lastMix = 0; ///< without an audio device the mixer follows the clock
std::deque<InputEvent> g_queue;
std::vector<std::uint16_t> g_frame(kScreenWidth * kScreenHeight);
int g_mouseX = 0, g_mouseY = 0;
std::vector<SDL_GameController *> g_pads;
std::function<void()> g_pageHidden;
std::function<void(bool)> g_fullscreenSwitched;
#ifdef __EMSCRIPTEN__
bool g_inDelay = false;       ///< waiting between two frames: the game is at rest
bool g_hiddenPending = false; ///< the page was hidden in the middle of a frame
#endif
bool g_textInput = false;
bool g_keyRepeat = false; ///< the last key down was a repeat: so is the text it typed
bool g_pauseHint = false;
bool g_dialogs = true;
// Tests: GHG_VIRTUAL_PAD=1 makes a virtual game controller that the pad events of pushEvent()
// drive, so they come back through SDL's controller events like a real pad's; GHG_VIRTUAL_TOUCH=1
// turns the touch events of pushEvent() into SDL finger events on the window (=wide: a 1280x720
// window, with black bars beside the picture)
SDL_Joystick *g_virtualPad = nullptr;
bool g_virtualTouch = false;
const SDL_TouchID kVirtualTouch = 0x7E57;
ScaleMode g_scale = kScaleSharp;

/** Applies g_scale to the renderer and the frame texture */
void applyScaleMode() {
	if (!g_renderer || !g_texture)
		return;
	SDL_RenderSetIntegerScale(g_renderer, g_scale == kScaleInteger ? SDL_TRUE : SDL_FALSE);
#if SDL_VERSION_ATLEAST(2, 0, 12)
	SDL_SetTextureScaleMode(g_texture, g_scale == kScaleSmooth ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
#else
	// Older SDL: the filter is chosen when the texture is created
	SDL_DestroyTexture(g_texture);
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, g_scale == kScaleSmooth ? "linear" : "nearest");
	g_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, kScreenWidth,
	                              kScreenHeight);
#endif
}

struct Cursor {
	std::vector<std::uint16_t> pixels;
	int w = 0, h = 0, hotX = 0, hotY = 0;
	std::uint16_t key = 0;
	bool visible = false;
} g_cursor;

void audioCallback(void *, Uint8 *stream, int len) {
	Mixer::mix((std::int16_t *)stream, len / 4);
}

/** SDL scan codes to the PC (set 1) scan codes the game reads */
int pcScanCode(SDL_Scancode s) {
	switch (s) {
	case SDL_SCANCODE_ESCAPE: return 0x01;
	case SDL_SCANCODE_1: return 0x02;
	case SDL_SCANCODE_2: return 0x03;
	case SDL_SCANCODE_3: return 0x04;
	case SDL_SCANCODE_4: return 0x05;
	case SDL_SCANCODE_5: return 0x06;
	case SDL_SCANCODE_6: return 0x07;
	case SDL_SCANCODE_7: return 0x08;
	case SDL_SCANCODE_8: return 0x09;
	case SDL_SCANCODE_9: return 0x0A;
	case SDL_SCANCODE_0: return 0x0B;
	case SDL_SCANCODE_MINUS: return 0x0C;
	case SDL_SCANCODE_EQUALS: return 0x0D;
	case SDL_SCANCODE_BACKSPACE: return 0x0E;
	case SDL_SCANCODE_TAB: return 0x0F;
	case SDL_SCANCODE_Q: return 0x10;
	case SDL_SCANCODE_W: return 0x11;
	case SDL_SCANCODE_E: return 0x12;
	case SDL_SCANCODE_R: return 0x13;
	case SDL_SCANCODE_T: return 0x14;
	case SDL_SCANCODE_Y: return 0x15;
	case SDL_SCANCODE_U: return 0x16;
	case SDL_SCANCODE_I: return 0x17;
	case SDL_SCANCODE_O: return 0x18;
	case SDL_SCANCODE_P: return 0x19;
	case SDL_SCANCODE_LEFTBRACKET: return 0x1A;
	case SDL_SCANCODE_RIGHTBRACKET: return 0x1B;
	case SDL_SCANCODE_RETURN: return 0x1C;
	case SDL_SCANCODE_KP_ENTER: return 0x1C;
	case SDL_SCANCODE_LCTRL: return 0x1D;
	case SDL_SCANCODE_RCTRL: return 0x1D;
	case SDL_SCANCODE_A: return 0x1E;
	case SDL_SCANCODE_S: return 0x1F;
	case SDL_SCANCODE_D: return 0x20;
	case SDL_SCANCODE_F: return 0x21;
	case SDL_SCANCODE_G: return 0x22;
	case SDL_SCANCODE_H: return 0x23;
	case SDL_SCANCODE_J: return 0x24;
	case SDL_SCANCODE_K: return 0x25;
	case SDL_SCANCODE_L: return 0x26;
	case SDL_SCANCODE_SEMICOLON: return 0x27;
	case SDL_SCANCODE_APOSTROPHE: return 0x28;
	case SDL_SCANCODE_GRAVE: return 0x29;
	case SDL_SCANCODE_LSHIFT: return 0x2A;
	case SDL_SCANCODE_BACKSLASH: return 0x2B;
	case SDL_SCANCODE_Z: return 0x2C;
	case SDL_SCANCODE_X: return 0x2D;
	case SDL_SCANCODE_C: return 0x2E;
	case SDL_SCANCODE_V: return 0x2F;
	case SDL_SCANCODE_B: return 0x30;
	case SDL_SCANCODE_N: return 0x31;
	case SDL_SCANCODE_M: return 0x32;
	case SDL_SCANCODE_COMMA: return 0x33;
	case SDL_SCANCODE_PERIOD: return 0x34;
	case SDL_SCANCODE_SLASH: return 0x35;
	case SDL_SCANCODE_RSHIFT: return 0x36;
	case SDL_SCANCODE_KP_MULTIPLY: return 0x37;
	case SDL_SCANCODE_LALT: return 0x38;
	case SDL_SCANCODE_RALT: return 0x38;
	case SDL_SCANCODE_SPACE: return 0x39;
	case SDL_SCANCODE_F1: return 0x3B;
	case SDL_SCANCODE_F2: return 0x3C;
	case SDL_SCANCODE_F3: return 0x3D;
	case SDL_SCANCODE_F4: return 0x3E;
	case SDL_SCANCODE_F5: return 0x3F;
	case SDL_SCANCODE_F6: return 0x40;
	case SDL_SCANCODE_F7: return 0x41;
	case SDL_SCANCODE_F8: return 0x42;
	case SDL_SCANCODE_F9: return 0x43;
	case SDL_SCANCODE_F10: return 0x44;
	case SDL_SCANCODE_AC_BACK: return 0x44; // Android's back: the pause menu (F10)
	case SDL_SCANCODE_HOME: return 0x47;
	case SDL_SCANCODE_UP: return 0x48;
	case SDL_SCANCODE_PAGEUP: return 0x49;
	case SDL_SCANCODE_LEFT: return 0x4B;
	case SDL_SCANCODE_RIGHT: return 0x4D;
	case SDL_SCANCODE_END: return 0x4F;
	case SDL_SCANCODE_DOWN: return 0x50;
	case SDL_SCANCODE_PAGEDOWN: return 0x51;
	case SDL_SCANCODE_INSERT: return 0x52;
	case SDL_SCANCODE_DELETE: return 0x53;
	default: return 0;
	}
}

/** The character of a key press on a US layout (what WM_CHAR gave the original) */
int asciiFor(const SDL_Keysym &k) {
	const bool shift = (k.mod & KMOD_SHIFT) != 0;
	const bool caps = (k.mod & KMOD_CAPS) != 0;
	const SDL_Keycode c = k.sym;
	if (c == SDLK_RETURN || c == SDLK_KP_ENTER)
		return 13;
	if (c == SDLK_BACKSPACE)
		return 8;
	if (c == SDLK_ESCAPE)
		return 27;
	if (c == SDLK_TAB)
		return 9;
	if (c >= SDLK_a && c <= SDLK_z)
		return (shift != caps) ? (int)(c - 32) : (int)c;
	if (c < 32 || c > 126)
		return 0;
	if (!shift)
		return (int)c;
	static const char kPlain[] = "1234567890-=[];'`\\,./";
	static const char kShifted[] = "!@#$%^&*()_+{}:\"~|<>?";
	for (int i = 0; kPlain[i]; i++)
		if (kPlain[i] == (char)c)
			return kShifted[i];
	return (int)c;
}

void clampMouse(int &x, int &y) {
	x = std::max(0, std::min(kScreenWidth - 1, x));
	y = std::max(0, std::min(kScreenHeight - 1, y));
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

void openPad(int index) {
	if (!SDL_IsGameController(index))
		return;
	// Pads present at the start come again as SDL_CONTROLLERDEVICEADDED
	const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);
	for (SDL_GameController *c : g_pads)
		if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) == id)
			return;
	SDL_GameController *c = SDL_GameControllerOpen(index);
	if (c)
		g_pads.push_back(c);
}

void closePad(SDL_JoystickID id) {
	for (std::size_t i = 0; i < g_pads.size(); i++) {
		if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pads[i])) == id) {
			SDL_GameControllerClose(g_pads[i]);
			g_pads.erase(g_pads.begin() + (long)i);
			return;
		}
	}
}

/** A touch position (0..1 of the window) in game pixels, through the letterbox (and its scaling) */
void touchToGame(float nx, float ny, float &x, float &y) {
	int ww, wh;
	SDL_GetWindowSize(g_window, &ww, &wh);
#if SDL_VERSION_ATLEAST(2, 0, 18)
	SDL_RenderWindowToLogical(g_renderer, (int)(nx * ww), (int)(ny * wh), &x, &y);
#else
	const float scale = std::min(ww / (float)kScreenWidth, wh / (float)kScreenHeight);
	x = (nx * ww - (ww - kScreenWidth * scale) / 2) / scale;
	y = (ny * wh - (wh - kScreenHeight * scale) / 2) / scale;
#endif
}

/**
 * SDL's renderer maps the finger positions of the events into the picture (with a logical size)
 * and clamps them to it, which loses the taps on the black bars. This watch, added before the
 * renderer's, sees them as they come and puts the position in game pixels into the pressure,
 * which nothing else uses (two int16).
 */
int SDLCALL fingerWatch(void *, SDL_Event *e) {
	if (e->type != SDL_FINGERDOWN && e->type != SDL_FINGERMOTION && e->type != SDL_FINGERUP)
		return 1;
	float x = 0, y = 0;
	if (g_renderer)
		touchToGame(e->tfinger.x, e->tfinger.y, x, y);
	const std::int16_t p[2] = { (std::int16_t)std::max(-32768L, std::min(32767L, std::lround(x))),
	                            (std::int16_t)std::max(-32768L, std::min(32767L, std::lround(y))) };
	std::memcpy(&e->tfinger.pressure, p, sizeof(p));
	return 1;
}

/** The other way: game pixels to 0..1 of the window (the virtual touch of the tests) */
void gameToTouch(float x, float y, float &nx, float &ny) {
	int ww, wh;
	SDL_GetWindowSize(g_window, &ww, &wh);
#if SDL_VERSION_ATLEAST(2, 0, 18)
	int wx, wy;
	SDL_RenderLogicalToWindow(g_renderer, x, y, &wx, &wy);
	nx = (wx + 0.5f) / ww;
	ny = (wy + 0.5f) / wh;
#else
	const float scale = std::min(ww / (float)kScreenWidth, wh / (float)kScreenHeight);
	nx = (x * scale + (ww - kScreenWidth * scale) / 2 + 0.5f) / ww;
	ny = (y * scale + (wh - kScreenHeight * scale) / 2 + 0.5f) / wh;
#endif
}

/** A pause sign in the left black bar, when there is room */
void drawPauseHint() {
	SDL_Rect vp;
	float sx, sy;
	SDL_RenderGetViewport(g_renderer, &vp);
	SDL_RenderGetScale(g_renderer, &sx, &sy);
	const int bar = (int)(vp.x * sx);
	if (bar < 24)
		return;
	// Drawn in output pixels: the logical size (and its clip to the picture) is off meanwhile
	int lw, lh;
	SDL_RenderGetLogicalSize(g_renderer, &lw, &lh);
	SDL_RenderSetLogicalSize(g_renderer, 0, 0);
	SDL_RenderSetScale(g_renderer, 1.0f, 1.0f);
	const int s = std::min(48, bar * 3 / 5);
	const int x = (bar - s) / 2, y = s / 2;
	SDL_SetRenderDrawColor(g_renderer, 90, 90, 90, 255);
	const SDL_Rect left = { x + s / 8, y, s / 4, s }, right = { x + s * 5 / 8, y, s / 4, s };
	SDL_RenderFillRect(g_renderer, &left);
	SDL_RenderFillRect(g_renderer, &right);
	SDL_RenderSetLogicalSize(g_renderer, lw, lh);
	applyScaleMode();
}

} // namespace

bool init(const Options &opt) {
#ifdef __EMSCRIPTEN__
	// No sleep of SDL's own after each frame (it waits ~4 ms for nothing): delay() gives the browser
	// its turn, once a frame
	SDL_SetHint(SDL_HINT_EMSCRIPTEN_ASYNCIFY, "0");
#endif
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_TIMER) != 0) {
		std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
		return false;
	}
	g_start = SDL_GetTicks();
	g_virtualTime = opt.virtualTime;
	g_virtualNow = 0;
	Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
#ifdef __EMSCRIPTEN__
	if (opt.fullscreen)
		ghgSetFullscreen(1); // (Play was clicked a moment ago)
#else
	if (opt.fullscreen)
		flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
#endif
	if (!opt.showWindow)
		flags |= SDL_WINDOW_HIDDEN;
	const char *virtualTouch = SDL_getenv("GHG_VIRTUAL_TOUCH");
	g_virtualTouch = virtualTouch && (*virtualTouch == '1' || SDL_strcmp(virtualTouch, "wide") == 0);
	const bool wide = g_virtualTouch && *virtualTouch == 'w';
	g_window = SDL_CreateWindow(opt.title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, wide ? 1280 : kScreenWidth,
	                            wide ? 720 : kScreenHeight, flags);
	if (!g_window) {
		std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
		return false;
	}
	SDL_AddEventWatch(fingerWatch, nullptr); // before the renderer's (fingerWatch)
	g_renderer = SDL_CreateRenderer(g_window, -1, opt.vsync ? SDL_RENDERER_PRESENTVSYNC : 0);
	if (!g_renderer)
		g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_SOFTWARE);
	if (!g_renderer) {
		std::fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
		return false;
	}
	SDL_RenderSetLogicalSize(g_renderer, kScreenWidth, kScreenHeight);
	g_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, kScreenWidth,
	                              kScreenHeight);
	if (!g_texture) {
		std::fprintf(stderr, "SDL_CreateTexture: %s\n", SDL_GetError());
		return false;
	}
	SDL_ShowCursor(SDL_DISABLE);
	applyScaleMode();
	// Touch arrives as touch; SDL's mouse events made from it would come twice
	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
	SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
	SDL_StopTextInput();
#ifdef SDL_HINT_ANDROID_TRAP_BACK_BUTTON
	// Android's back button comes as a key (the pause menu) instead of leaving the game
	SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#endif
	const char *virtualPad = SDL_getenv("GHG_VIRTUAL_PAD");
	if (virtualPad && *virtualPad == '1')
		SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); // (a hidden window has no focus)
	if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0) {
		for (int i = 0; i < SDL_NumJoysticks(); i++)
			openPad(i);
#if SDL_VERSION_ATLEAST(2, 24, 0)
		if (virtualPad && *virtualPad == '1') {
			SDL_VirtualJoystickDesc d;
			SDL_zero(d);
			d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
			d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
			d.naxes = kPadAxisCount;
			d.nbuttons = kPadButtonCount;
			// Our buttons and axes are SDL's controller ones in its order
			d.button_mask = (1u << kPadButtonCount) - 1;
			d.axis_mask = (1u << kPadAxisCount) - 1;
			d.name = "Gearhead Garage virtual pad";
			const int index = SDL_JoystickAttachVirtualEx(&d);
			g_virtualPad = index >= 0 ? SDL_JoystickOpen(index) : nullptr;
			if (!g_virtualPad)
				std::fprintf(stderr, "No virtual pad: %s\n", SDL_GetError());
			else
				openPad(index);
		}
#endif
	}

	Mixer::setMuted(opt.mute);
	if (!g_virtualTime && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
		SDL_AudioSpec want, have;
		SDL_zero(want);
		want.freq = 44100;
		want.format = AUDIO_S16SYS;
		want.channels = 2;
		want.samples = 1024;
		want.callback = audioCallback;
		g_audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
		if (g_audio) {
			Mixer::setOutputRate(have.freq);
			SDL_PauseAudioDevice(g_audio, 0);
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
	for (SDL_GameController *c : g_pads)
		SDL_GameControllerClose(c);
	g_pads.clear();
	if (g_virtualPad) {
		SDL_JoystickClose(g_virtualPad);
		g_virtualPad = nullptr;
	}
	if (g_audio) {
		SDL_CloseAudioDevice(g_audio);
		g_audio = 0;
	}
	Mixer::stopAll();
	if (g_texture)
		SDL_DestroyTexture(g_texture);
	if (g_renderer)
		SDL_DestroyRenderer(g_renderer);
	if (g_window)
		SDL_DestroyWindow(g_window);
	g_texture = nullptr;
	g_renderer = nullptr;
	g_window = nullptr;
	SDL_DelEventWatch(fingerWatch, nullptr);
	SDL_Quit();
#ifdef __EMSCRIPTEN__
	ghgExitToPage();
#endif
}

std::uint32_t millis() {
	return g_virtualTime ? g_virtualNow : SDL_GetTicks() - g_start;
}

void delay(std::uint32_t ms) {
	if (g_virtualTime) {
		g_virtualNow += ms;
	} else {
#ifdef __EMSCRIPTEN__
		// Hidden while a frame waited for its data: the game saves now, at rest
		if (g_hiddenPending) {
			g_hiddenPending = false;
			if (g_pageHidden)
				g_pageHidden();
		}
		// The main loop's wait (10 ms) is one display frame, so the frames follow the display; a
		// longer wait takes as many as it needs
		const std::uint32_t end = SDL_GetTicks() + ms;
		g_inDelay = true;
		do {
			ghgNextFrame();
		} while (ms > 20 && !SDL_TICKS_PASSED(SDL_GetTicks(), end));
		g_inDelay = false;
#else
		SDL_Delay(ms);
#endif
	}
	followClock();
}

void present(const std::uint16_t *pixels, int pitchBytes) {
	followClock();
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
	SDL_UpdateTexture(g_texture, nullptr, g_frame.data(), kScreenWidth * 2);
	SDL_SetRenderDrawColor(g_renderer, 0, 0, 0, 255);
	SDL_RenderClear(g_renderer);
	SDL_RenderCopy(g_renderer, g_texture, nullptr, nullptr);
	if (g_pauseHint)
		drawPauseHint();
	SDL_RenderPresent(g_renderer);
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
	if (!g_window || !(SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS))
		return;
	// Game pixels to window coordinates through the letterbox
	SDL_Rect vp;
	float sx, sy;
	SDL_RenderGetViewport(g_renderer, &vp);
	SDL_RenderGetScale(g_renderer, &sx, &sy);
	SDL_WarpMouseInWindow(g_window, (int)((x + vp.x) * sx), (int)((y + vp.y) * sy));
}

void moveCursor(int x, int y) {
	clampMouse(x, y);
	g_mouseX = x;
	g_mouseY = y;
}

void setFullscreen(bool on) {
#ifdef __EMSCRIPTEN__
	ghgSetFullscreen(on);
#else
	if (g_window)
		SDL_SetWindowFullscreen(g_window, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
#endif
}

bool isFullscreen() {
#ifdef __EMSCRIPTEN__
	return ghgIsFullscreen() != 0;
#else
	return g_window && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
#endif
}

void setFullscreenHandler(const std::function<void(bool on)> &handler) {
	g_fullscreenSwitched = handler;
}

void setScaleMode(ScaleMode mode) {
	g_scale = mode;
	applyScaleMode();
}

ScaleMode scaleMode() {
	return g_scale;
}

void startTextInput() {
	if (!g_textInput)
		SDL_StartTextInput();
	g_textInput = true;
}

void stopTextInput() {
	if (g_textInput)
		SDL_StopTextInput();
	g_textInput = false;
}

int padCount() {
	return (int)g_pads.size();
}

bool padHasStick() {
	if (g_pads.empty())
		return true;
#if SDL_VERSION_ATLEAST(2, 0, 14)
	for (SDL_GameController *c : g_pads)
		if (SDL_GameControllerHasAxis(c, SDL_CONTROLLER_AXIS_LEFTX))
			return true;
	return false;
#else
	return true;
#endif
}

void setPauseHint(bool on) {
	g_pauseHint = on;
}

void pushEvent(const InputEvent &e) {
#if SDL_VERSION_ATLEAST(2, 24, 0)
	if (g_virtualPad && (e.type == InputEvent::kPadDown || e.type == InputEvent::kPadUp)) {
		SDL_JoystickSetVirtualButton(g_virtualPad, e.pad, e.type == InputEvent::kPadDown ? SDL_PRESSED : SDL_RELEASED);
		return;
	}
	if (g_virtualPad && e.type == InputEvent::kPadAxis) {
		SDL_JoystickSetVirtualAxis(g_virtualPad, e.pad, (Sint16)std::lround(std::max(-1.0f, std::min(1.0f, e.value)) * 32767.0f));
		return;
	}
#endif
	if (g_virtualTouch && (e.type == InputEvent::kTouchDown || e.type == InputEvent::kTouchMove || e.type == InputEvent::kTouchUp)) {
		SDL_Event s;
		SDL_zero(s);
		s.type = e.type == InputEvent::kTouchDown ? SDL_FINGERDOWN : e.type == InputEvent::kTouchUp ? SDL_FINGERUP : SDL_FINGERMOTION;
		s.tfinger.touchId = kVirtualTouch;
		s.tfinger.fingerId = e.finger;
		s.tfinger.timestamp = SDL_GetTicks();
		gameToTouch(e.fx, e.fy, s.tfinger.x, s.tfinger.y);
		SDL_PushEvent(&s);
		return;
	}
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
		case SDL_WINDOWEVENT:
			// The close button. SDL makes it SDL_QUIT only for the last of its windows, and the GPU
			// renderer's hidden one (gl_context_sdl2.cpp) is another. Where both come, they come
			// together: the game reads them in one go and quits once.
			if (e.window.event != SDL_WINDOWEVENT_CLOSE || e.window.windowID != SDL_GetWindowID(g_window))
				break;
			out.type = InputEvent::kQuit;
			return true;
		case SDL_MOUSEMOTION:
			if (e.motion.which == SDL_TOUCH_MOUSEID)
				break;
			g_mouseX = e.motion.x;
			g_mouseY = e.motion.y;
			clampMouse(g_mouseX, g_mouseY);
			out.type = InputEvent::kMouseMove;
			out.x = g_mouseX;
			out.y = g_mouseY;
			return true;
		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
			if (e.button.which == SDL_TOUCH_MOUSEID || (e.button.button != SDL_BUTTON_LEFT && e.button.button != SDL_BUTTON_RIGHT))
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
		case SDL_KEYUP:
			// Alt+Enter toggles fullscreen and does not reach the game
			if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)) {
				if (!e.key.repeat) {
					const bool on = !isFullscreen();
					setFullscreen(on);
					if (g_fullscreenSwitched)
						g_fullscreenSwitched(on); // (a browser switches a little later: not isFullscreen())
				}
				break;
			}
			out.type = e.type == SDL_KEYDOWN ? InputEvent::kKeyDown : InputEvent::kKeyUp;
			out.scan = pcScanCode(e.key.keysym.scancode);
			out.ascii = asciiFor(e.key.keysym);
			out.repeat = e.key.repeat != 0;
			g_keyRepeat = e.type == SDL_KEYDOWN && out.repeat;
			// With text entry on, the characters come as text events (an on-screen keyboard may
			// type them without keys): the key events keep only keys that are not characters
			if (g_textInput && out.ascii >= 32 && out.ascii < 127)
				out.ascii = 0;
			out.x = g_mouseX;
			out.y = g_mouseY;
			return true;
		case SDL_TEXTINPUT:
			// One event per ASCII character; others are not in the game's fonts
			for (const char *c = e.text.text; *c; c++) {
				if (*c < 32 || *c > 126)
					continue;
				InputEvent t;
				t.type = InputEvent::kText;
				t.ascii = *c;
				t.repeat = g_keyRepeat;
				g_queue.push_back(t);
			}
			if (!g_queue.empty()) {
				out = g_queue.front();
				g_queue.pop_front();
				return true;
			}
			break;
		case SDL_CONTROLLERDEVICEADDED:
			openPad(e.cdevice.which);
			break;
		case SDL_CONTROLLERDEVICEREMOVED:
			closePad(e.cdevice.which);
			break;
		case SDL_CONTROLLERBUTTONDOWN:
		case SDL_CONTROLLERBUTTONUP:
			if (e.cbutton.button >= kPadButtonCount)
				break;
			out.type = e.type == SDL_CONTROLLERBUTTONDOWN ? InputEvent::kPadDown : InputEvent::kPadUp;
			out.pad = e.cbutton.button;
			return true;
		case SDL_CONTROLLERAXISMOTION:
			if (e.caxis.axis >= kPadAxisCount)
				break;
			out.type = InputEvent::kPadAxis;
			out.pad = e.caxis.axis;
			out.value = std::max(-1.0f, e.caxis.value / 32767.0f);
			return true;
		case SDL_FINGERDOWN:
		case SDL_FINGERMOTION:
		case SDL_FINGERUP:
			// Only direct touch (a screen), not the relative touch of a trackpad
			if (!(g_virtualTouch && e.tfinger.touchId == kVirtualTouch) &&
			    (e.tfinger.touchId == SDL_MOUSE_TOUCHID || SDL_GetTouchDeviceType(e.tfinger.touchId) != SDL_TOUCH_DEVICE_DIRECT))
				break;
			out.type = e.type == SDL_FINGERDOWN ? InputEvent::kTouchDown
			         : e.type == SDL_FINGERUP ? InputEvent::kTouchUp : InputEvent::kTouchMove;
			out.finger = (int)(e.tfinger.fingerId & 0x7FFFFFFF);
			{
				std::int16_t p[2];
				std::memcpy(p, &e.tfinger.pressure, sizeof(p)); // fingerWatch
				out.fx = p[0];
				out.fy = p[1];
			}
			return true;
		default:
			break;
		}
	}
	return false;
}

std::string prefDir() {
#ifdef __EMSCRIPTEN__
	// The page keeps this folder in IndexedDB (IDBFS) and writes it back after every change
	return "/persist/";
#else
	char *p = SDL_GetPrefPath("", "gearhead-garage");
	std::string s = p ? p : "";
	SDL_free(p);
	return s;
#endif
}

std::string baseDir() {
	char *p = SDL_GetBasePath();
	std::string s = p ? p : "";
	SDL_free(p);
	return s;
}

void allowDialogs(bool on) {
	g_dialogs = on;
}

bool openUrl(const char *url) {
	if (!g_dialogs)
		return false;
#ifdef __EMSCRIPTEN__
	return ghgOpenUrl(url) != 0;
#elif SDL_VERSION_ATLEAST(2, 0, 14)
	return SDL_OpenURL(url) == 0;
#else
	(void)url;
	return false;
#endif
}

void setPageHiddenHandler(const std::function<void()> &handler) {
	g_pageHidden = handler;
}

void attachConsole() {
#ifdef _WIN32
	// Redirected output (a file, a pipe) is there already; else the console of the parent, if any
	if (!GetStdHandle(STD_ERROR_HANDLE) && AttachConsole(ATTACH_PARENT_PROCESS)) {
		std::freopen("CONOUT$", "w", stdout);
		std::freopen("CONOUT$", "w", stderr);
	}
#endif
}

void showError(const char *message) {
	// No dialog in automated and headless runs: it would wait for a click. Before init() there
	// is no window yet (the game data is looked for first): the box stands alone.
	if (!g_dialogs)
		return;
#ifdef __EMSCRIPTEN__
	ghgShowError(message);
#else
	const char *driver = g_window ? SDL_GetCurrentVideoDriver() : SDL_getenv("SDL_VIDEODRIVER");
	if ((g_window && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_HIDDEN)) || (g_window && !driver) ||
	    (driver && (!SDL_strcmp(driver, "dummy") || !SDL_strcmp(driver, "offscreen"))))
		return;
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Gearhead Garage", message, g_window);
#endif
}

} // namespace Platform

#ifdef __EMSCRIPTEN__
/**
 * The page calls it when it is hidden: 1 when the game saved at once (between two frames), 0
 * when it will at its next delay() (in the middle of a frame, waiting for data)
 */
extern "C" EMSCRIPTEN_KEEPALIVE int ghg_page_hidden() {
	if (!Platform::g_pageHidden)
		return 0;
	if (!Platform::g_inDelay) {
		Platform::g_hiddenPending = true;
		return 0;
	}
	Platform::g_pageHidden();
	return 1;
}

/** The page asks for the pause menu (it left full screen, where the browser takes Esc for itself) */
extern "C" EMSCRIPTEN_KEEPALIVE void ghg_pause_menu() {
	Platform::InputEvent e;
	e.type = Platform::InputEvent::kPauseMenu;
	Platform::pushEvent(e);
}
#endif
