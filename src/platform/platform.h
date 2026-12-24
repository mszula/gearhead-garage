// SPDX-License-Identifier: GPL-3.0-or-later
// The only interface between the game and the system (window, input, time, audio).
// Implemented with SDL2 in platform/sdl2_platform.cpp.
#ifndef PLATFORM_PLATFORM_H
#define PLATFORM_PLATFORM_H

#include <cstdint>
#include <functional>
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
	int rotate = 0;            ///< 180: the picture upside down (SDL 1.2 screens mounted that way)
	std::string title = "Gearhead Garage";
};

/** Game controller buttons and axes (SDL's standard layout: A is the bottom face button) */
enum PadButton {
	kPadA, kPadB, kPadX, kPadY, kPadBack, kPadGuide, kPadStart, kPadLeftStick, kPadRightStick,
	kPadL1, kPadR1, kPadUp, kPadDown, kPadLeft, kPadRight, kPadButtonCount
};
enum PadAxis { kAxisLeftX, kAxisLeftY, kAxisRightX, kAxisRightY, kAxisL2, kAxisR2, kPadAxisCount };

struct InputEvent {
	enum Type {
		kNone, kQuit, kMouseMove, kMouseDown, kMouseUp, kKeyDown, kKeyUp,
		kPadDown, kPadUp, kPadAxis, ///< a game controller (pad = PadButton / PadAxis)
		kTouchDown, kTouchMove, kTouchUp, ///< a finger of the touch screen
		kText, ///< a character typed on a system keyboard (also an on-screen one)
		kPauseMenu ///< the system asks for the pause menu (the browser page: leaving full screen)
	};
	Type type = kNone;
	int x = 0, y = 0;   ///< pointer position in game pixels
	int button = 0;     ///< 0 left, 1 right
	int scan = 0;       ///< PC scan code (set 1), 0 if the key has none
	int ascii = 0;      ///< the character of a key press or of kText, 0 if none
	bool repeat = false;
	int pad = 0;        ///< kPadDown / kPadUp: a PadButton; kPadAxis: a PadAxis
	float value = 0;    ///< kPadAxis: -1..1 (the triggers 0..1)
	int finger = 0;     ///< kTouch*: the same number from down to up
	float fx = 0, fy = 0; ///< kTouch*: game pixels, outside 640x480 in the black bars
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
/** Moves only the drawn pointer, not the system's (a pointer driven by a pad or touch) */
void moveCursor(int x, int y);
void setFullscreen(bool on);
bool isFullscreen();
/** @p handler runs when the player switches full screen with the keys (Alt+Enter): the settings keep it */
void setFullscreenHandler(const std::function<void(bool on)> &handler);
void setScaleMode(ScaleMode mode);
ScaleMode scaleMode();

/** Text entry: shows the system's on-screen keyboard where there is one (Android, Vita, Switch) */
void startTextInput();
void stopTextInput();
/** Game controllers connected */
int padCount();
/** False when pads are connected and none has a left stick (the pointer then goes by the d-pad) */
bool padHasStick();
/** Shows a pause sign in the black bar beside the picture (touch: a tap there opens the pause menu) */
void setPauseHint(bool on);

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
/** Whether showError() and the like may open a dialog (not in automated runs); before init() too */
void allowDialogs(bool on);
/**
 * Opens @p url in the player's web browser; false where there is none (most handhelds), when it
 * did not open, and in automated runs (allowDialogs())
 */
bool openUrl(const char *url);
/** Windows: the game is a window program; started from a console without redirection, it prints there */
void attachConsole();
/**
 * The browser version: @p handler runs when the page is hidden (its tab closed or put behind
 * another, a phone's other app), at the next moment between two frames. The game saves there
 * what closing the window saves, and the page writes the files back (docs/WEB.md). The other
 * platforms never call it.
 */
void setPageHiddenHandler(const std::function<void()> &handler);

} // namespace Platform

#endif
