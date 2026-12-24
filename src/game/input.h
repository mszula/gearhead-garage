// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_INPUT_H
#define GEARHEAD_INPUT_H

#include "game/base.h"

namespace Gearhead {

class Controls;
class Widget;
struct Event;

/** Scan codes (PC set 1, as delivered by the original keyboard hook) */
enum ScanCode {
	kScanEsc = 0x01,
	kScanBackspace = 0x0E,
	kScanTab = 0x0F,
	kScanP = 0x19,
	kScanEnter = 0x1C,
	kScanCtrl = 0x1D,
	kScanLShift = 0x2A,
	kScanRShift = 0x36,
	kScanAlt = 0x38,
	kScanSpace = 0x39,
	kScanF4 = 0x3E,
	kScanF10 = 0x44,
	kScanHome = 0x47,
	kScanUp = 0x48,
	kScanPageUp = 0x49,
	kScanLeft = 0x4B,
	kScanRight = 0x4D,
	kScanEnd = 0x4F,
	kScanDown = 0x50,
	kScanPageDown = 0x51,
	kScanInsert = 0x52,
	kScanDelete = 0x53
};

/** Text-entry hook (ALIBI KeyState callback): called for every key event as it arrives */
class KeyHook {
public:
	virtual ~KeyHook() {}
	virtual void onKeyHook(int scanCode, bool released, int ascii) = 0;
};

/**
 * The original input layer: keeps the mouse and keyboard state and, once
 * per frame, turns it into widget events in a fixed order, then ticks the
 * root pane (slot 14).
 */
class Input {
public:
	Input();

	/** Pump the platform's event queue. Returns false if the engine should quit. */
	bool poll();
	/** Generate this frame's events and tick the root */
	void dispatchFrame();

	/**
	 * Activating a screen sets the tick root, the mouse target and the key
	 * target to it (g_Input +0x68, +4, +8).
	 */
	void activateScreen(Widget *w) { _root = w; _keyTarget = w; _capture = nullptr; }
	/** The tick root (g_ModalHandler = g_Input+0x68): the active screen, or the open modal dialog */
	void setRoot(Widget *w) { _root = w; }
	Widget *root() const { return _root; }
	/** Input_setMouseTarget (g_Input+4) for a pressed button; release = EventMgr_resetModal (back to the root) */
	void setCapture(Widget *w) { _capture = w; }
	void releaseCapture() { _capture = nullptr; }
	Widget *capture() const { return _capture; }
	Widget *mouseTarget() const { return _capture ? _capture : _root; }
	void setKeyTarget(Widget *w) { _keyTarget = w; }
	Widget *keyTarget() const { return _keyTarget; }
	void setKeyHook(KeyHook *hook) { _hook = hook; }
	KeyHook *keyHook() const { return _hook; }
	/** The pad and touch controls (not in the original), which get their events from poll() */
	void setControls(Controls *c) { _controls = c; }
	/** W A S D also as the arrows, but not while a name is typed (not in the original; setting wasd) */
	void setWasd(bool on) { _wasd = on; }
	Controls *controls() const { return _controls; }

	const Point &mouse() const { return _mouse; }
	/** g_MousePrev: the position at the end of the previous frame */
	const Point &prevMouse() const { return _prevMouse; }
	/** bit 0 = left, bit 1 = right */
	uint buttons() const { return _buttons; }
	bool isKeyDown(int scanCode) const { return scanCode >= 0 && scanCode < 256 && _keys[scanCode]; }

	// Injection (automation scripts)
	void injectMouse(const Point &p);
	/** The pointer of a pad or a finger: moves the drawn pointer, not the system's */
	void movePointer(const Point &p);
	void injectButton(int button, bool down);
	/** The left button comes up, but what it held is given up instead of released (Widget::onLCancel) */
	void injectLeftCancel();
	void injectKey(int scanCode, int ascii, bool down);
	/** Takes the left button away from what it holds now; resetState() has to follow */
	void cancelLeft();
	/** Forgets the keys and buttons held (after a modal loop that read them itself, e.g. the pause menu) */
	void resetState();

	/** The scan code of the key that types @p c on a US keyboard (automation), 0 if none */
	static int scanCodeForChar(int c);

private:
	void handleKey(int scanCode, int ascii, bool down);
	void send(Widget *target, const Event &ev);

	struct ButtonChange {
		int button;
		bool down;
		bool cancel; ///< left, up: a kEvLCancel instead of a kEvLUp
	};

	Widget *_root;
	Widget *_capture;
	Widget *_keyTarget;
	KeyHook *_hook;
	Controls *_controls;
	Point _mouse, _prevMouse;
	uint _buttons, _prevButtons;
	std::vector<ButtonChange> _pending;
	bool _leftCancelled; ///< the last change of the left button was a cancel
	bool _keys[256];
	int _prevKeys[8];  ///< keys reported down last frame (g_Input+0x64)
	bool _wasd;
	bool _arrowKey[4], _arrowLetter[4]; ///< up, left, down, right held as the arrow, as its letter
};

} // End of namespace Gearhead

#endif // GEARHEAD_INPUT_H
