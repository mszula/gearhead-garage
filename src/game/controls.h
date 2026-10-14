// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_CONTROLS_H
#define GEARHEAD_CONTROLS_H

#include "game/base.h"
#include "game/gfx.h"
#include "platform/platform.h"

namespace Gearhead {

class Input;

/**
 * Game controllers and touch screens (not in the original, which knows the mouse
 * and the keyboard). Both become the pointer, the two mouse buttons and the keys
 * the game reads, so the game itself never sees them:
 *
 * - pad: the left stick moves the pointer (L1/R1 slowly), A and B are the left and
 *   right buttons, the d-pad and the right stick the arrow keys, Start is F10
 *   (the pause menu), Back is Esc. In the pause menu the d-pad and A/B choose.
 * - touch: a finger is the pointer with the left button down (pressed once the
 *   finger has stayed or moved a little, or at once by a tap); two fingers hold
 *   the right button and move the pointer by their centre (turning the car);
 *   three fingers, or a tap on the black bars beside the picture, are F10.
 *
 * Text entry (the mechanic's name) gets an on-screen keyboard with a pad and with
 * touch, or the system's keyboard with touch ("keyboard" setting). The profile
 * follows the device used last ("controls" setting: auto, mouse, pad, touch).
 */
class Controls : public Overlay {
public:
	enum Profile { kProfileMouse, kProfilePad, kProfileTouch };

	explicit Controls(Input &input);

	/** Reads the settings; the keyboard needs the fonts */
	void init();

	/** A pad, touch or text event */
	void handleEvent(const Platform::InputEvent &e);
	/** The real mouse moved or clicked */
	void noteMouse();
	/** Once per poll, after the events: the pad pointer, delayed presses and releases, repeats */
	void update();

	/** The pause menu is open: the pad's d-pad and buttons are its keys */
	void setMenuMode(bool on);

	Profile profile() const { return _profile; }
	static const char *profileName(Profile p);
	/** The settings "controls" (auto, mouse, pad, touch) and "keyboard" (auto, system, off), saved */
	const std::string &setting() const { return _setting; }
	void setSetting(const std::string &controls);
	const std::string &keyboardSetting() const { return _keyboard; }
	void setKeyboardSetting(const std::string &keyboard);
	/** The setting "pad_pointer": auto (the d-pad when no pad has a left stick), stick, dpad; saved */
	const std::string &padPointerSetting() const { return _padPointer; }
	void setPadPointerSetting(const std::string &pointer);
	/** The d-pad moves the pointer (pads without sticks); then X held turns it into the arrows */
	bool dpadPointer() const;
	/** The on-screen keyboard is up */
	bool keyboardShown() const;

	// Overlay: the on-screen keyboard
	bool overlayShown() const override { return keyboardShown(); }
	void drawOverlay(Gfx &gfx) override;

	// The on-screen keyboard's layout: four rows of ten characters and a row of five
	// keys two columns wide
	enum { kKeyboardCols = 10, kKeyboardRows = 5 };
	enum BottomKey { kKeyShift, kKeySpace, kKeyDelete, kKeyCancel, kKeyDone };
	/** The cell that types @p c (shift for capitals), false if the keyboard has none */
	static bool keyboardCell(int c, int &col, int &row);
	/** One step of the selection by the d-pad */
	static void keyboardMove(int &col, int &row, int dx, int dy);
	static Rect keyboardKeyRect(int col, int row);
	int keyboardCol() const { return _kbCol; }
	int keyboardRow() const { return _kbRow; }
	bool keyboardShift() const { return _kbShift; }

	// For the automation script, which drives the pad through the platform's events
	/** The pointer as the pad moves it (in fractions of a pixel) */
	void pointerPos(float &x, float &y) const;
	/** The stick deflection (0..1) that moves the pad pointer @p pixels in an update of @p ms */
	float deflectionFor(float pixels, float ms) const;
	/** Milliseconds between the last two updates */
	float stepMs() const { return _stepMs; }
	/** Full speed of the pad pointer, pixels per second */
	float padSpeed() const { return _speed; }

private:
	enum PadAction { kActNone, kActLeft, kActRight, kActKey, kActDone };
	enum TouchState { kTouchIdle, kTouchPending, kTouchLeft, kTouchRight, kTouchDone };
	struct Finger {
		int id;
		float x, y, startX, startY;
		uint32 down;
		bool keyboard; ///< on the on-screen keyboard
		bool bar;      ///< on the black bars beside the picture
	};
	struct Release {
		int scan, ascii;
		uint32 poll;
	};

	void setProfile(Profile p);
	/** Lets go of every button and key the controls hold */
	void releaseAll();

	void padButton(int b, bool down);
	void padPointer(float ms);
	void padArrows();
	/** The direction of the d-pad and the sticks for the menu and keyboard (with repeat) */
	void padNavigate(uint32 now);
	int navDirection() const;

	void touchDown(const Platform::InputEvent &e);
	void touchMove(const Platform::InputEvent &e);
	void touchUp(const Platform::InputEvent &e);
	Finger *finger(int id);
	int gameFingers() const;
	void centroid(float &x, float &y) const;

	void setPointer(float x, float y);
	void holdKey(int scan, bool down);
	/** A key pressed now and let go at the next update */
	void tapKey(int scan, int ascii);
	void typeChar(int c);
	/** The on-screen keyboard key (col, row) */
	void pressKeyboard(int col, int row);
	bool keyboardCellAt(float x, float y, int &col, int &row) const;
	bool keyboardWanted() const;

	Input &_in;
	std::string _setting;   ///< "controls"
	std::string _keyboard;  ///< "keyboard": auto (on-screen), system (touch: the system's), off
	Profile _profile;
	bool _menu;
	uint32 _poll;
	uint32 _lastUpdate;
	float _stepMs;

	// Pad
	float _speed;
	std::string _padPointer; ///< "pad_pointer"
	float _dpadHeldMs;       ///< how long the d-pad has moved the pointer (it speeds up)
	bool _pad[Platform::kPadButtonCount];
	PadAction _action[Platform::kPadButtonCount];
	int _actionKey[Platform::kPadButtonCount];
	float _axis[Platform::kPadAxisCount];
	float _px, _py;
	Point _padSet;          ///< where the pad put the pointer last
	bool _arrow[4];         ///< left, right, up, down held for the pad
	int _navDir;
	uint32 _navNext;

	// Touch
	std::vector<Finger> _fingers;
	TouchState _touch;
	uint32 _pendingSince;
	float _cx, _cy;         ///< the two fingers' centre
	bool _rightPending;     ///< two fingers: the right button goes down at the next update
	uint32 _rightPoll;
	bool _dragMove;         ///< a drag began: the pointer goes to the finger at the next update
	uint32 _dragPoll;
	float _dragX, _dragY;
	int _kbPressCol, _kbPressRow;

	// Keys
	bool _held[256];
	std::vector<Release> _release;

	// On-screen keyboard
	int _kbCol, _kbRow;
	bool _kbShift;
	bool _kbWasShown;
	bool _systemText;
};

} // End of namespace Gearhead

#endif // GEARHEAD_CONTROLS_H
