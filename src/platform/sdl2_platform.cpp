// SPDX-License-Identifier: GPL-3.0-or-later
// SDL2 implementation of platform/platform.h
#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>

#include "platform/mixer.h"
#include "platform/platform.h"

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

} // namespace

bool init(const Options &opt) {
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_TIMER) != 0) {
		std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
		return false;
	}
	g_start = SDL_GetTicks();
	g_virtualTime = opt.virtualTime;
	g_virtualNow = 0;
	Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
	if (opt.fullscreen)
		flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
	if (!opt.showWindow)
		flags |= SDL_WINDOW_HIDDEN;
	g_window = SDL_CreateWindow(opt.title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kScreenWidth,
	                            kScreenHeight, flags);
	if (!g_window) {
		std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
		return false;
	}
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

void setFullscreen(bool on) {
	if (g_window)
		SDL_SetWindowFullscreen(g_window, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

bool isFullscreen() {
	return g_window && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
}

void setScaleMode(ScaleMode mode) {
	g_scale = mode;
	applyScaleMode();
}

ScaleMode scaleMode() {
	return g_scale;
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
		case SDL_KEYUP:
			// Alt+Enter toggles fullscreen and does not reach the game
			if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)) {
				if (!e.key.repeat)
					setFullscreen(!isFullscreen());
				break;
			}
			out.type = e.type == SDL_KEYDOWN ? InputEvent::kKeyDown : InputEvent::kKeyUp;
			out.scan = pcScanCode(e.key.keysym.scancode);
			out.ascii = asciiFor(e.key.keysym);
			out.repeat = e.key.repeat != 0;
			out.x = g_mouseX;
			out.y = g_mouseY;
			return true;
		default:
			break;
		}
	}
	return false;
}

std::string prefDir() {
	char *p = SDL_GetPrefPath("", "gearhead-garage");
	std::string s = p ? p : "";
	SDL_free(p);
	return s;
}

std::string baseDir() {
	char *p = SDL_GetBasePath();
	std::string s = p ? p : "";
	SDL_free(p);
	return s;
}

void showError(const char *message) {
	// No dialog without a visible window (automation, headless runs): it would wait for a click
	const char *driver = SDL_GetCurrentVideoDriver();
	if (!g_window || (SDL_GetWindowFlags(g_window) & SDL_WINDOW_HIDDEN) || !driver || !SDL_strcmp(driver, "dummy") ||
	    !SDL_strcmp(driver, "offscreen"))
		return;
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Gearhead Garage", message, g_window);
}

} // namespace Platform
