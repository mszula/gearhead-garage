// SPDX-License-Identifier: GPL-3.0-or-later
// The only interface between the game and the system (window, input, time, audio).
// Implemented with SDL2 in platform/sdl2_platform.cpp.
#ifndef PLATFORM_PLATFORM_H
#define PLATFORM_PLATFORM_H

#include <cstdint>
#include <string>

namespace Platform {

constexpr int kScreenWidth = 640;
constexpr int kScreenHeight = 480;

/** How the 640x480 frame fills the window (always 4:3, with black bars) */
enum ScaleMode {
	kScaleSharp,   ///< nearest neighbour, as large as fits
	kScaleInteger, ///< nearest neighbour, whole multiples only (1x, 2x, ...)
	kScaleSmooth   ///< bilinear
};

struct Options {
	bool fullscreen = false;
	bool vsync = true;
	bool mute = false;
	bool showWindow = true;
	/**
	 * Virtual time (automation): millis() moves only by what delay() is asked
	 * to wait and nothing sleeps, so a run is the same every time and as fast as
	 * the CPU allows. Sounds are timed by this clock (no audio device).
	 */
	bool virtualTime = false;
	std::string title = "Gearhead Garage";
};

struct InputEvent {
	enum Type { kNone, kQuit, kMouseMove, kMouseDown, kMouseUp, kKeyDown, kKeyUp };
	Type type = kNone;
	int x = 0, y = 0;   ///< pointer position in game pixels
	int button = 0;     ///< 0 left, 1 right
	int scan = 0;       ///< PC scan code (set 1), 0 if the key has none
	int ascii = 0;      ///< the character of a key press, 0 if none
	bool repeat = false;
};

bool init(const Options &opt);
void shutdown();

/** Milliseconds since init() (virtual with Options::virtualTime) */
std::uint32_t millis();
void delay(std::uint32_t ms);

/** Shows a 640x480 RGB565 frame, with the cursor drawn over it */
void present(const std::uint16_t *pixels, int pitchBytes);
/** A software cursor drawn by present(): RGB565 pixels, @p key is transparent */
void setCursor(const std::uint16_t *pixels, int w, int h, int pitchBytes, int hotX, int hotY, std::uint16_t key);
void showCursor(bool show);
/** Moves the pointer (game pixels) */
void warpMouse(int x, int y);
void setFullscreen(bool on);
bool isFullscreen();
void setScaleMode(ScaleMode mode);
ScaleMode scaleMode();

/** The next pending event; false when there is none */
bool pollEvent(InputEvent &e);
/** Queues an event as if it came from the devices (automation) */
void pushEvent(const InputEvent &e);

/** Directory for configuration and saves (created), with a trailing separator */
std::string prefDir();
/** Directory of the executable, with a trailing separator ("" if unknown) */
std::string baseDir();

/** Shows a fatal error to the player (message box where there is a window system) */
void showError(const char *message);

} // namespace Platform

#endif
