// SPDX-License-Identifier: GPL-3.0-or-later

#include "game/controls.h"
#include "game/input.h"
#include "game/ui.h"
#include "platform/platform.h"

namespace Gearhead {

// The original clamps the pointer to x 0..624, y 0..464 (Pointer_update)
static Point clampPointer(const Point &p) {
	return Point(clip<int16>(p.x, 0, 624), clip<int16>(p.y, 0, 464));
}

Input::Input() : _root(nullptr), _capture(nullptr), _keyTarget(nullptr), _hook(nullptr), _controls(nullptr),
	_buttons(0), _prevButtons(0), _leftCancelled(false), _wasd(true) {
	for (int i = 0; i < 256; i++)
		_keys[i] = false;
	for (int i = 0; i < 8; i++)
		_prevKeys[i] = 0;
	for (int i = 0; i < 4; i++)
		_arrowKey[i] = _arrowLetter[i] = false;
}

int Input::scanCodeForChar(int c) {
	static const char kRows[][14] = {
		"1234567890-=", "qwertyuiop[]", "asdfghjkl;'`", "\\zxcvbnm,./"
	};
	static const int kRowStart[] = { 0x02, 0x10, 0x1E, 0x2B };
	static const char kShifted[] = "!@#$%^&*()_+{}:\"~|<>?";
	static const char kPlain[] = "1234567890-=[];'`\\,./";
	if (c >= 'A' && c <= 'Z')
		c += 32;
	for (int i = 0; kShifted[i]; i++)
		if (kShifted[i] == c)
			c = kPlain[i];
	if (c == ' ')
		return kScanSpace;
	if (c == 13 || c == 10)
		return kScanEnter;
	if (c == 8)
		return kScanBackspace;
	if (c == 27)
		return kScanEsc;
	for (int r = 0; r < 4; r++)
		for (int i = 0; kRows[r][i]; i++)
			if (kRows[r][i] == c)
				return kRowStart[r] + i;
	return 0;
}

void Input::handleKey(int scanCode, int ascii, bool down) {
	if (_hook)
		_hook->onKeyHook(scanCode, !down, ascii);
	if (scanCode <= 0 || scanCode >= 256)
		return;
	_keys[scanCode] = down;
	// W A S D as the arrows (not in the original): they turn the car, walk the yards and move in the
	// pause menu as the arrows do; while a name is typed they are letters. An arrow is held while
	// its key or its letter is (a letter let go, typing or not, lets go of its arrow).
	static const int kArrows[4] = { kScanUp, kScanLeft, kScanDown, kScanRight };
	static const int kLetters[4] = { 0x11, 0x1E, 0x1F, 0x20 }; // W A S D, wherever they are on the layout
	for (int i = 0; i < 4; i++) {
		if (scanCode == kArrows[i])
			_arrowKey[i] = down;
		else if (scanCode == kLetters[i])
			_arrowLetter[i] = down && _wasd && !_hook;
		else
			continue;
		_keys[kArrows[i]] = _arrowKey[i] || _arrowLetter[i];
	}
}

void Input::injectMouse(const Point &p) {
	_mouse = clampPointer(p);
	Platform::warpMouse(_mouse.x, _mouse.y);
}

void Input::movePointer(const Point &p) {
	_mouse = clampPointer(p);
	Platform::moveCursor(_mouse.x, _mouse.y);
}

void Input::injectButton(int button, bool down) {
	ButtonChange c;
	c.button = button;
	c.down = down;
	c.cancel = false;
	_pending.push_back(c);
}

void Input::injectLeftCancel() {
	injectButton(0, false);
	_pending.back().cancel = true;
}

void Input::cancelLeft() {
	// (also a button that came up in this very frame: nobody was told yet)
	if ((_buttons | _prevButtons) & 1)
		send(mouseTarget(), Event(kEvLCancel, _mouse));
}

void Input::injectKey(int scanCode, int ascii, bool down) {
	handleKey(scanCode, ascii, down);
}

void Input::resetState() {
	for (int i = 0; i < 256; i++)
		_keys[i] = false;
	for (int i = 0; i < 8; i++)
		_prevKeys[i] = 0;
	for (int i = 0; i < 4; i++)
		_arrowKey[i] = _arrowLetter[i] = false;
	_buttons = _prevButtons = 0;
	_pending.clear();
	_leftCancelled = false;
	_prevMouse = _mouse;
}

bool Input::poll() {
	Platform::InputEvent e;
	bool keepRunning = true;
	while (Platform::pollEvent(e)) {
		switch (e.type) {
		case Platform::InputEvent::kMouseMove: {
			// The echo of a warp (the script) is no move of the mouse
			const Point p = clampPointer(Point(e.x, e.y));
			if (_controls && p != _mouse)
				_controls->noteMouse();
			_mouse = p;
			break;
		}
		case Platform::InputEvent::kMouseDown:
		case Platform::InputEvent::kMouseUp:
			if (_controls)
				_controls->noteMouse();
			_mouse = clampPointer(Point(e.x, e.y));
			injectButton(e.button, e.type == Platform::InputEvent::kMouseDown);
			break;
		case Platform::InputEvent::kKeyDown:
			if (!e.repeat)
				handleKey(e.scan, e.ascii, true);
			break;
		case Platform::InputEvent::kKeyUp:
			handleKey(e.scan, e.ascii, false);
			break;
		case Platform::InputEvent::kQuit:
			keepRunning = false;
			break;
		default:
			if (_controls)
				_controls->handleEvent(e);
			break;
		}
	}
	if (_controls)
		_controls->update();

	// The original samples the button state once per frame; apply at most one
	// change per button so that a quick click still yields down + up frames.
	for (int b = 0; b < 2; b++) {
		for (uint i = 0; i < _pending.size(); i++) {
			if (_pending[i].button != b)
				continue;
			if (_pending[i].down)
				_buttons |= (1 << b);
			else
				_buttons &= ~(1 << b);
			if (b == 0)
				_leftCancelled = _pending[i].cancel;
			removeAt(_pending, i);
			break;
		}
	}
	return keepRunning;
}

void Input::send(Widget *target, const Event &ev) {
	if (target)
		target->handleEvent(ev);
}

void Input::dispatchFrame() {
	const bool lNow = _buttons & 1, lPrev = _prevButtons & 1;
	const bool rNow = _buttons & 2, rPrev = _prevButtons & 2;

#define MOUSE_TARGET mouseTarget()
	if (rNow)
		send(MOUSE_TARGET, Event(kEvRHeld, _mouse));
	if (rNow && !rPrev)
		send(MOUSE_TARGET, Event(kEvRDown, _mouse));
	send(MOUSE_TARGET, Event(kEvHover, _mouse));
	if (_mouse != _prevMouse)
		send(MOUSE_TARGET, Event(kEvMouseMove, _mouse));
	if (!lNow && lPrev)
		send(MOUSE_TARGET, Event(_leftCancelled ? kEvLCancel : kEvLUp, _mouse));
	if (lNow)
		send(MOUSE_TARGET, Event(kEvLHeld, _mouse));
	if (lNow && !lPrev)
		send(MOUSE_TARGET, Event(kEvLDown, _mouse));
#undef MOUSE_TARGET

	// EventMgr_pump: the first 8 keys down in scan-code order get a key-held
	// event; keys of last frame's list that are gone get a key-up
	if (_keyTarget) {
		int down[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
		int n = 0;
		for (int k = 0; k < 0x80 && n < 8; k++)
			if (_keys[k])
				down[n++] = k;
		for (int i = 0; i < n; i++)
			send(_keyTarget, Event(kEvKeyDown, _mouse, down[i]));
		for (int i = 0; i < 8 && _prevKeys[i] != 0; i++) {
			bool gone = true;
			for (int j = 0; j < 8; j++)
				if (_prevKeys[i] == down[j])
					gone = false;
			if (gone)
				send(_keyTarget, Event(kEvKeyUp, _mouse, _prevKeys[i]));
		}
		for (int i = 0; i < 8; i++)
			_prevKeys[i] = down[i];
	}

	_prevMouse = _mouse;
	_prevButtons = _buttons;

	if (_root)
		_root->onRefresh();
}

} // End of namespace Gearhead
