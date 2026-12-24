// SPDX-License-Identifier: GPL-3.0-or-later

#include <cctype>
#include <cmath>

#include "core/config.h"
#include "game/controls.h"
#include "game/font.h"
#include "game/gearhead.h"
#include "game/input.h"

namespace Gearhead {

using Platform::InputEvent;

namespace {

const float kDeadZone = 0.2f;     ///< of the sticks, radial
const float kStickDirection = 0.5f; ///< a stick this far is a direction (arrows, menus)
const float kPrecision = 0.3f;    ///< the pointer's speed with L1 or R1 held
const uint32 kHoldMs = 80;        ///< a finger held this long presses the left button
const float kDragPixels = 8.0f;   ///< ... or moved this far
const uint32 kBarTapMs = 500;     ///< the longest tap on the black bars
const uint32 kRepeatDelay = 400, kRepeatRate = 120; ///< d-pad repeat in menus and the keyboard
const float kDpadDelay = 150.0f;  ///< the d-pad pointer: a press shorter than this moves one pixel

// The pointer is clamped like the original's (Pointer_update)
const float kPointerMaxX = 624.0f, kPointerMaxY = 464.0f;

// The on-screen keyboard: below the name dialog of the sign-in screen (which ends at y 290)
const char *const kKeyboardChars[4] = { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm,.!" };
const char *const kBottomLabels[5] = { "Shift", "Space", "Del", "Cancel", "Done" };
const Rect kKeyboardPanel(84, 290, 556, 476);
const int kKeysLeft = 92, kKeysTop = 312;
const int kKeyW = 42, kKeyH = 28, kKeyPitchX = 46, kKeyPitchY = 32;

int asciiOf(int scan) {
	switch (scan) {
	case kScanEsc: return 27;
	case kScanEnter: return 13;
	case kScanBackspace: return 8;
	case kScanSpace: return ' ';
	default: return 0;
	}
}

} // namespace

Controls::Controls(Input &input) : _in(input), _setting("auto"), _keyboard("auto"), _profile(kProfileMouse), _menu(false),
	_poll(0), _lastUpdate(0), _stepMs(0), _speed(700.0f), _padPointer("auto"), _dpadHeldMs(0), _px(0), _py(0), _navDir(0), _navNext(0), _touch(kTouchIdle),
	_pendingSince(0), _cx(0), _cy(0), _rightPending(false), _rightPoll(0), _dragMove(false), _dragPoll(0), _dragX(0), _dragY(0), _kbPressCol(-1), _kbPressRow(-1), _kbCol(0), _kbRow(1), _kbShift(true),
	_kbWasShown(false), _systemText(false) {
	for (int i = 0; i < Platform::kPadButtonCount; i++) {
		_pad[i] = false;
		_action[i] = kActNone;
		_actionKey[i] = 0;
	}
	for (int i = 0; i < Platform::kPadAxisCount; i++)
		_axis[i] = 0;
	for (int i = 0; i < 4; i++)
		_arrow[i] = false;
	for (int i = 0; i < 256; i++)
		_held[i] = false;
}

void Controls::init() {
	Core::Config &cfg = Core::config();
	cfg.registerDefault("controls", "auto");
	cfg.registerDefault("keyboard", "auto");
	cfg.registerDefault("pad_speed", 700);
	cfg.registerDefault("pad_pointer", "auto");
	_padPointer = cfg.get("pad_pointer");
	_setting = cfg.get("controls");
	_keyboard = cfg.get("keyboard");
	_speed = (float)clip(cfg.getInt("pad_speed"), 100, 5000);
	if (_setting == "pad")
		_profile = kProfilePad;
	else if (_setting == "touch")
		_profile = kProfileTouch;
	else if (_setting != "mouse" && _setting != "auto") {
		warning("Unknown controls setting '%s' (auto, mouse, pad, touch): auto is used", _setting.c_str());
		_setting = "auto";
	}
	if (_padPointer != "auto" && _padPointer != "stick" && _padPointer != "dpad") {
		warning("Unknown pad_pointer setting '%s' (auto, stick, dpad): auto is used", _padPointer.c_str());
		_padPointer = "auto";
	}
	Platform::setPauseHint(_profile == kProfileTouch);
	debugC(1, kDebugGame, "Controls: %s (setting %s, %d pads), keyboard %s", profileName(_profile), _setting.c_str(),
	       Platform::padCount(), _keyboard.c_str());
}

void Controls::setSetting(const std::string &controls) {
	Core::config().set("controls", controls);
	_setting = "auto"; // lets setProfile() change it
	setProfile(controls == "pad" ? kProfilePad : controls == "touch" ? kProfileTouch : controls == "mouse" ? kProfileMouse : _profile);
	_setting = controls;
}

void Controls::setPadPointerSetting(const std::string &pointer) {
	Core::config().set("pad_pointer", pointer);
	_padPointer = pointer;
	_dpadHeldMs = 0;
}

bool Controls::dpadPointer() const {
	return _padPointer == "dpad" || (_padPointer == "auto" && !Platform::padHasStick());
}

void Controls::setKeyboardSetting(const std::string &keyboard) {
	Core::config().set("keyboard", keyboard);
	_keyboard = keyboard;
}

const char *Controls::profileName(Profile p) {
	static const char *const kNames[] = { "mouse", "pad", "touch" };
	return kNames[p];
}

void Controls::setProfile(Profile p) {
	if (p == _profile || _setting != "auto")
		return;
	releaseAll();
	_profile = p;
	Platform::setPauseHint(p == kProfileTouch);
	debugC(1, kDebugGame, "Controls: %s", profileName(p));
}

void Controls::releaseAll() {
	for (int b = 0; b < Platform::kPadButtonCount; b++) {
		if (_action[b] == kActLeft)
			_in.injectButton(0, false);
		else if (_action[b] == kActRight)
			_in.injectButton(1, false);
		else if (_action[b] == kActKey)
			holdKey(_actionKey[b], false);
		// A button still held does nothing more until it is let go
		_action[b] = _pad[b] ? kActDone : kActNone;
	}
	for (int i = 0; i < 4; i++) {
		static const int kArrows[4] = { kScanLeft, kScanRight, kScanUp, kScanDown };
		if (_arrow[i])
			holdKey(kArrows[i], false);
		_arrow[i] = false;
	}
	if (_touch == kTouchLeft)
		_in.injectButton(0, false);
	else if (_touch == kTouchRight && !_rightPending)
		_in.injectButton(1, false);
	_touch = kTouchIdle;
	_rightPending = false;
	_fingers.clear();
	_dragMove = false;
	_kbPressCol = _kbPressRow = -1;
	_navDir = 0;
}

void Controls::setMenuMode(bool on) {
	if (on == _menu)
		return;
	releaseAll();
	_menu = on;
}

void Controls::noteMouse() {
	setProfile(kProfileMouse);
}

void Controls::handleEvent(const InputEvent &e) {
	debugC(3, kDebugGame, "Controls: event %d pad %d value %.4f finger %d at %.1f %.1f", (int)e.type, e.pad, e.value, e.finger, e.fx, e.fy);
	switch (e.type) {
	case InputEvent::kPadDown:
		if (e.pad < 0 || e.pad >= Platform::kPadButtonCount)
			break;
		setProfile(kProfilePad);
		// With another profile set the pad still opens the pause menu and works in it, so that
		// the setting can always be changed back
		if (_profile == kProfilePad || _menu || e.pad == Platform::kPadStart)
			padButton(e.pad, true);
		break;
	case InputEvent::kPadUp:
		if (e.pad >= 0 && e.pad < Platform::kPadButtonCount)
			padButton(e.pad, false);
		break;
	case InputEvent::kPadAxis:
		if (e.pad < 0 || e.pad >= Platform::kPadAxisCount)
			break;
		_axis[e.pad] = e.value;
		if (std::fabs(e.value) > kStickDirection)
			setProfile(kProfilePad);
		break;
	case InputEvent::kTouchDown:
		touchDown(e);
		break;
	case InputEvent::kTouchMove:
		touchMove(e);
		break;
	case InputEvent::kTouchUp:
		touchUp(e);
		break;
	case InputEvent::kText:
		if (!e.repeat)
			typeChar(e.ascii);
		break;
	case InputEvent::kPauseMenu:
		// F10 opens the menu; when it is open already (the Esc that left full screen reached the
		// game too) it would close it
		if (!_menu)
			tapKey(kScanF10, 0);
		break;
	default:
		break;
	}
}

void Controls::update() {
	const uint32 now = Platform::millis();
	_stepMs = _lastUpdate ? (float)(now - _lastUpdate) : 0.0f;
	_lastUpdate = now;
	// Keys tapped at an earlier poll are let go: the game saw them down for a frame
	for (uint i = 0; i < _release.size();) {
		if (_release[i].poll < _poll) {
			if (!_held[_release[i].scan & 0xFF])
				_in.injectKey(_release[i].scan, _release[i].ascii, false);
			removeAt(_release, i);
		} else {
			i++;
		}
	}
	const bool kb = keyboardShown();
	if (kb && !_kbWasShown) {
		_kbCol = 0;
		_kbRow = 1;
		_kbShift = true;
	}
	_kbWasShown = kb;
	const bool system = _in.keyHook() && !_menu && _profile == kProfileTouch && _keyboard == "system";
	if (system != _systemText) {
		if (system)
			Platform::startTextInput();
		else
			Platform::stopTextInput();
		_systemText = system;
	}
	if (_profile == kProfilePad || _menu) {
		padPointer(std::min(_stepMs, 100.0f));
		padArrows();
		padNavigate(now);
	}
	if (_touch == kTouchPending && now - _pendingSince >= kHoldMs) {
		_in.injectButton(0, true);
		_touch = kTouchLeft;
	}
	if (_rightPending && _poll > _rightPoll) {
		_rightPending = false;
		if (_touch == kTouchRight)
			_in.injectButton(1, true);
	}
	if (_dragMove && _poll > _dragPoll) {
		_dragMove = false;
		if (_touch == kTouchLeft)
			setPointer(_dragX, _dragY);
	}
	_poll++;
}

// ---------------------------------------------------------------- keys

void Controls::holdKey(int scan, bool down) {
	if (scan <= 0 || scan >= 256 || _held[scan] == down)
		return;
	_held[scan] = down;
	_in.injectKey(scan, asciiOf(scan), down);
}

void Controls::tapKey(int scan, int ascii) {
	_in.injectKey(scan, ascii, true);
	_release.push_back(Release{ scan, ascii, _poll });
}

void Controls::typeChar(int c) {
	if (c < 32 || c > 126)
		return;
	// A character goes to the text hook at once, down and up (it ignores a key still down)
	const int scan = Input::scanCodeForChar(c);
	_in.injectKey(scan, c, true);
	_in.injectKey(scan, c, false);
}

void Controls::pointerPos(float &x, float &y) const {
	if (_in.mouse() != _padSet) {
		x = _in.mouse().x;
		y = _in.mouse().y;
	} else {
		x = _px;
		y = _py;
	}
}

void Controls::setPointer(float x, float y) {
	_px = clip(x, 0.0f, kPointerMaxX);
	_py = clip(y, 0.0f, kPointerMaxY);
	_in.movePointer(Point((int16)std::lround(_px), (int16)std::lround(_py)));
	_padSet = _in.mouse();
}

// ---------------------------------------------------------------- pad

void Controls::padButton(int b, bool down) {
	using namespace Platform;
	if (!down) {
		if (!_pad[b])
			return;
		_pad[b] = false;
		if (_action[b] == kActLeft)
			_in.injectButton(0, false);
		else if (_action[b] == kActRight)
			_in.injectButton(1, false);
		else if (_action[b] == kActKey)
			holdKey(_actionKey[b], false);
		_action[b] = kActNone;
		return;
	}
	if (_pad[b])
		return;
	_pad[b] = true;
	_action[b] = kActDone;
	if (keyboardShown()) {
		switch (b) {
		case kPadA: pressKeyboard(_kbCol, _kbRow); break;
		case kPadB: tapKey(kScanBackspace, 8); break;
		case kPadX: typeChar(' '); break;
		case kPadY: _kbShift = !_kbShift; break;
		case kPadStart: tapKey(kScanEnter, 13); break;
		case kPadBack: tapKey(kScanEsc, 27); break;
		default: break;
		}
		return;
	}
	if (_menu) {
		switch (b) {
		case kPadA: tapKey(kScanEnter, 13); break;
		case kPadB:
		case kPadBack: tapKey(kScanEsc, 27); break;
		case kPadStart: tapKey(kScanF10, 0); break;
		default: break;
		}
		return;
	}
	switch (b) {
	case kPadA:
		_in.injectButton(0, true);
		_action[b] = kActLeft;
		break;
	case kPadB:
		_in.injectButton(1, true);
		_action[b] = kActRight;
		break;
	case kPadStart:
	case kPadBack:
		_actionKey[b] = b == kPadStart ? kScanF10 : kScanEsc;
		holdKey(_actionKey[b], true);
		_action[b] = kActKey;
		break;
	default:
		break; // the d-pad: padArrows(); L1/R1: padPointer()
	}
}

float Controls::deflectionFor(float pixels, float ms) const {
	if (pixels <= 0.0f || ms <= 0.0f)
		return 0.0f;
	const float k = std::sqrt(pixels * 1000.0f / ms / _speed);
	return k >= 1.0f ? 1.0f : kDeadZone + k * (1.0f - kDeadZone);
}

void Controls::padPointer(float ms) {
	if (keyboardShown() || _menu)
		return;
	// Something else (the mouse, a finger, the script) moved the pointer: go on from there
	if (_in.mouse() != _padSet) {
		_px = _in.mouse().x;
		_py = _in.mouse().y;
		_padSet = _in.mouse();
	}
	float x = _axis[Platform::kAxisLeftX], y = _axis[Platform::kAxisLeftY];
	float mag = std::sqrt(x * x + y * y);
	if (mag <= kDeadZone && dpadPointer() && !_pad[Platform::kPadX] && ms > 0.0f) {
		// Pads without sticks: the d-pad. A press moves one pixel; held for longer than a tap
		// (kDpadDelay) the pointer runs, from 150 pixels a second to full speed in 0.6 s
		using namespace Platform;
		const float dx = (float)(_pad[kPadRight] - _pad[kPadLeft]), dy = (float)(_pad[kPadDown] - _pad[kPadUp]);
		if (dx == 0.0f && dy == 0.0f) {
			_dpadHeldMs = 0;
			return;
		}
		const float len = std::sqrt(dx * dx + dy * dy);
		const float run = _dpadHeldMs - kDpadDelay;
		float speed = 150.0f + (_speed - 150.0f) * std::min(1.0f, std::max(0.0f, run) / 600.0f);
		if (_pad[kPadL1] || _pad[kPadR1])
			speed *= kPrecision;
		const float step = _dpadHeldMs == 0 ? 1.0f : run < 0 ? 0.0f : speed * ms / 1000.0f;
		_dpadHeldMs += ms;
		setPointer(_px + dx / len * step, _py + dy / len * step);
		return;
	}
	if (mag <= kDeadZone || ms <= 0.0f)
		return;
	// Radial dead zone, then a square curve: fine moves near the centre, full speed at the edge
	const float k = std::min(1.0f, (mag - kDeadZone) / (1.0f - kDeadZone));
	float speed = _speed * k * k;
	if (_pad[Platform::kPadL1] || _pad[Platform::kPadR1])
		speed *= kPrecision;
	const float step = speed * ms / 1000.0f;
	setPointer(_px + x / mag * step, _py + y / mag * step);
}

void Controls::padArrows() {
	using namespace Platform;
	static const int kArrows[4] = { kScanLeft, kScanRight, kScanUp, kScanDown };
	// The d-pad is the arrows, unless it moves the pointer (then with X held it is)
	const bool dpad = !dpadPointer() || _pad[kPadX];
	bool want[4] = {
		(dpad && _pad[kPadLeft]) || _axis[kAxisRightX] < -kStickDirection,
		(dpad && _pad[kPadRight]) || _axis[kAxisRightX] > kStickDirection,
		(dpad && _pad[kPadUp]) || _axis[kAxisRightY] < -kStickDirection,
		(dpad && _pad[kPadDown]) || _axis[kAxisRightY] > kStickDirection
	};
	if (keyboardShown() || _menu)
		want[0] = want[1] = want[2] = want[3] = false;
	for (int i = 0; i < 4; i++) {
		if (want[i] != _arrow[i])
			holdKey(kArrows[i], want[i]);
		_arrow[i] = want[i];
	}
}

int Controls::navDirection() const {
	using namespace Platform;
	if (_pad[kPadLeft])
		return 1;
	if (_pad[kPadRight])
		return 2;
	if (_pad[kPadUp])
		return 3;
	if (_pad[kPadDown])
		return 4;
	for (int s = 0; s < 2; s++) {
		const float x = _axis[s ? kAxisRightX : kAxisLeftX], y = _axis[s ? kAxisRightY : kAxisLeftY];
		if (std::max(std::fabs(x), std::fabs(y)) <= kStickDirection)
			continue;
		if (std::fabs(x) > std::fabs(y))
			return x < 0 ? 1 : 2;
		return y < 0 ? 3 : 4;
	}
	return 0;
}

void Controls::padNavigate(uint32 now) {
	const bool kb = keyboardShown();
	if (!kb && !_menu) {
		_navDir = 0;
		return;
	}
	const int dir = navDirection();
	bool step = false;
	if (dir != _navDir) {
		_navDir = dir;
		step = dir != 0;
		_navNext = now + kRepeatDelay;
	} else if (dir && now >= _navNext) {
		step = true;
		_navNext = now + kRepeatRate;
	}
	if (!step)
		return;
	static const int kDx[5] = { 0, -1, 1, 0, 0 }, kDy[5] = { 0, 0, 0, -1, 1 };
	if (kb)
		keyboardMove(_kbCol, _kbRow, kDx[dir], kDy[dir]);
	else if (dir == 3 || dir == 4)
		tapKey(dir == 3 ? kScanUp : kScanDown, 0);
}

// ---------------------------------------------------------------- touch

Controls::Finger *Controls::finger(int id) {
	for (uint i = 0; i < _fingers.size(); i++)
		if (_fingers[i].id == id)
			return &_fingers[i];
	return nullptr;
}

int Controls::gameFingers() const {
	int n = 0;
	for (uint i = 0; i < _fingers.size(); i++)
		n += !_fingers[i].keyboard && !_fingers[i].bar;
	return n;
}

void Controls::centroid(float &x, float &y) const {
	x = y = 0;
	int n = 0;
	for (uint i = 0; i < _fingers.size() && n < 2; i++) {
		if (_fingers[i].keyboard || _fingers[i].bar)
			continue;
		x += _fingers[i].x;
		y += _fingers[i].y;
		n++;
	}
	if (n) {
		x /= (float)n;
		y /= (float)n;
	}
}

void Controls::touchDown(const InputEvent &e) {
	setProfile(kProfileTouch);
	// With another profile set, touch still opens the pause menu (the bars) and works in it
	const bool outside = e.fx < 0 || e.fy < 0 || e.fx >= kScreenWidth || e.fy >= kScreenHeight;
	if ((_profile != kProfileTouch && !_menu && !(outside && gameFingers() == 0)) || finger(e.finger))
		return;
	Finger f = { e.finger, e.fx, e.fy, e.fx, e.fy, Platform::millis(), false, false };
	if (keyboardShown() && kKeyboardPanel.contains((int16)e.fx, (int16)e.fy) && e.fx >= 0 && e.fy >= 0) {
		f.keyboard = true;
		_fingers.push_back(f);
		if (!keyboardCellAt(e.fx, e.fy, _kbPressCol, _kbPressRow))
			_kbPressCol = _kbPressRow = -1;
		return;
	}
	const int n = gameFingers();
	if (n == 0) {
		if (outside) {
			f.bar = true;
			_fingers.push_back(f);
			return;
		}
		_fingers.push_back(f);
		if (_in.mouse() != _padSet) {
			_px = _in.mouse().x;
			_py = _in.mouse().y;
		}
		setPointer(e.fx, e.fy);
		_touch = kTouchPending;
		_pendingSince = f.down;
		return;
	}
	_fingers.push_back(f);
	if (_touch == kTouchPending || _touch == kTouchLeft) {
		// Two fingers: the right button, the pointer moved by their centre. The button goes down
		// at the next update: the pointer may have jumped to the first finger in this frame, which
		// the game would take for a drag with the button held. What the first finger dragged is given up,
		// not dropped: a third may follow, for the pause menu.
		if (_touch == kTouchLeft)
			_in.injectLeftCancel();
		_rightPending = true;
		_rightPoll = _poll;
		_touch = kTouchRight;
		centroid(_cx, _cy);
	} else if (_touch == kTouchRight) {
		// Three: the pause menu
		if (!_rightPending)
			_in.injectButton(1, false);
		_rightPending = false;
		tapKey(kScanF10, 0);
		_touch = kTouchDone;
	}
}

void Controls::touchMove(const InputEvent &e) {
	Finger *f = finger(e.finger);
	if (!f)
		return;
	f->x = e.fx;
	f->y = e.fy;
	if (f->keyboard) {
		int col, row;
		if (_kbPressCol >= 0 && (!keyboardCellAt(e.fx, e.fy, col, row) || col != _kbPressCol || row != _kbPressRow))
			_kbPressCol = _kbPressRow = -1; // slid off the key: nothing is typed
		return;
	}
	if (f->bar)
		return;
	switch (_touch) {
	case kTouchPending:
		// The pointer stays where the finger came down (a tap hits what it was aimed at); a drag
		// presses there, and the pointer follows from the next frame on
		if (std::hypot(f->x - f->startX, f->y - f->startY) >= kDragPixels) {
			_in.injectButton(0, true);
			_touch = kTouchLeft;
			_dragMove = true;
			_dragPoll = _poll;
			_dragX = f->x;
			_dragY = f->y;
		}
		break;
	case kTouchLeft:
		_dragX = f->x;
		_dragY = f->y;
		if (!_dragMove)
			setPointer(f->x, f->y);
		break;
	case kTouchRight: {
		float x, y;
		centroid(x, y);
		setPointer(_px + x - _cx, _py + y - _cy);
		_cx = x;
		_cy = y;
		break;
	}
	default:
		break;
	}
}

void Controls::touchUp(const InputEvent &e) {
	Finger *pf = finger(e.finger);
	if (!pf)
		return;
	// The finger's last place decides (where it went up is about the same)
	const Finger f = *pf;
	_fingers.erase(_fingers.begin() + (pf - &_fingers[0]));
	const uint32 now = Platform::millis();
	if (f.keyboard) {
		int col, row;
		if (_kbPressCol >= 0 && keyboardCellAt(f.x, f.y, col, row) && col == _kbPressCol && row == _kbPressRow)
			pressKeyboard(col, row);
		_kbPressCol = _kbPressRow = -1;
		return;
	}
	if (f.bar) {
		if (now - f.down < kBarTapMs && std::hypot(f.x - f.startX, f.y - f.startY) < kDragPixels * 2)
			tapKey(kScanF10, 0);
		return;
	}
	switch (_touch) {
	case kTouchPending:
		// A tap: the button goes down and up in the next two frames where the finger came down
		_in.injectButton(0, true);
		_in.injectButton(0, false);
		_touch = kTouchIdle;
		break;
	case kTouchLeft:
		_in.injectButton(0, false);
		_touch = kTouchIdle;
		break;
	case kTouchRight:
		// (a press still to come is a right click: down and up)
		if (_rightPending)
			_in.injectButton(1, true);
		_rightPending = false;
		_in.injectButton(1, false);
		_touch = kTouchDone;
		break;
	default:
		break;
	}
	if (gameFingers() == 0)
		_touch = kTouchIdle;
}

// ---------------------------------------------------------------- on-screen keyboard

bool Controls::keyboardWanted() const {
	if (!_in.keyHook() || _menu || _keyboard == "off")
		return false;
	return _profile == kProfilePad || (_profile == kProfileTouch && _keyboard != "system");
}

bool Controls::keyboardShown() const {
	return keyboardWanted();
}

bool Controls::keyboardCell(int c, int &col, int &row) {
	if (c == ' ') {
		col = kKeySpace * 2;
		row = 4;
		return true;
	}
	const int lower = std::tolower(c);
	for (int r = 0; r < 4; r++)
		for (int i = 0; kKeyboardChars[r][i]; i++)
			if (kKeyboardChars[r][i] == lower) {
				col = i;
				row = r;
				return true;
			}
	return false;
}

void Controls::keyboardMove(int &col, int &row, int dx, int dy) {
	if (dy) {
		row = (row + dy + kKeyboardRows) % kKeyboardRows;
		if (row == 4)
			col = col / 2 * 2;
	}
	if (dx) {
		if (row == 4)
			col = (col / 2 + dx + 5) % 5 * 2;
		else
			col = (col + dx + kKeyboardCols) % kKeyboardCols;
	}
}

Rect Controls::keyboardKeyRect(int col, int row) {
	const int top = kKeysTop + row * kKeyPitchY;
	if (row == 4) {
		const int left = kKeysLeft + col / 2 * kKeyPitchX * 2;
		return Rect(left, top, left + kKeyPitchX + kKeyW, top + kKeyH);
	}
	const int left = kKeysLeft + col * kKeyPitchX;
	return Rect(left, top, left + kKeyW, top + kKeyH);
}

bool Controls::keyboardCellAt(float x, float y, int &col, int &row) const {
	for (int r = 0; r < kKeyboardRows; r++)
		for (int c = 0; c < kKeyboardCols; c += r == 4 ? 2 : 1)
			if (keyboardKeyRect(c, r).contains((int16)x, (int16)y)) {
				col = c;
				row = r;
				return true;
			}
	return false;
}

void Controls::pressKeyboard(int col, int row) {
	_kbCol = col;
	_kbRow = row;
	if (row < 4) {
		int c = kKeyboardChars[row][col];
		if (std::isalpha(c) && _kbShift) {
			c = std::toupper(c);
			_kbShift = false; // one capital, like a phone's keyboard
		}
		typeChar(c);
		return;
	}
	switch (col / 2) {
	case kKeyShift: _kbShift = !_kbShift; break;
	case kKeySpace: typeChar(' '); break;
	case kKeyDelete: tapKey(kScanBackspace, 8); break;
	case kKeyCancel: tapKey(kScanEsc, 27); break;
	case kKeyDone: tapKey(kScanEnter, 13); break;
	default: break;
	}
}

void Controls::drawOverlay(Gfx &gfx) {
	Surface &s = gfx.front();
	const Rect &p = kKeyboardPanel;
	// The game shows through, darkened
	for (int y = p.top; y < p.bottom; y++) {
		uint16 *row = (uint16 *)s.getBasePtr(p.left, y);
		for (int x = 0; x < p.width(); x++)
			row[x] = (uint16)((row[x] >> 1) & 0x7BEF);
	}
	// The keys look like the game's buttons: black, yellow letters (the dialog title font)
	const uint32 yellow = gfx.rgb(0.85f, 0.64f, 0.12f), grey = gfx.rgb(0.45f, 0.45f, 0.45f);
	const uint32 black = gfx.rgb(0.04f, 0.04f, 0.04f), lit = gfx.rgb(0.3f, 0.24f, 0.08f);
	s.frameRect(p, yellow);
	const bool pad = _profile == kProfilePad;
	g_engine->_fonts[kFontTinyWhite].drawText(gfx,
		pad ? "A: type   B: delete   X: space   Y: shift   Start: done   Back: cancel" : "Tap the keys",
		Rect(p.left + 8, p.top + 4, p.right - 8, kKeysTop - 4), kAlignCenter, kAlignCenter, kKeyColor, kPageFront);
	const BlitFont &font = g_engine->_fonts[kFontDialogTitle];
	for (int row = 0; row < kKeyboardRows; row++) {
		for (int col = 0; col < kKeyboardCols; col += row == 4 ? 2 : 1) {
			const Rect r = keyboardKeyRect(col, row);
			const bool selected = pad ? (row == _kbRow && (row == 4 ? col == _kbCol / 2 * 2 : col == _kbCol))
			                          : (row == _kbPressRow && col == _kbPressCol);
			const bool on = row == 4 && col / 2 == kKeyShift && _kbShift;
			s.fillRect(r, selected || on ? lit : black);
			s.frameRect(r, selected ? yellow : grey);
			if (selected)
				s.frameRect(Rect(r.left + 1, r.top + 1, r.right - 1, r.bottom - 1), yellow);
			std::string label;
			if (row < 4) {
				const char c = kKeyboardChars[row][col];
				if (c == '-') {
					// The title font's '-' is cut wrongly (its strip yields '=' there): a bar
					const int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
					s.fillRect(Rect(cx - 5, cy - 1, cx + 5, cy + 2), yellow);
					continue;
				}
				label = std::string(1, _kbShift && std::isalpha((byte)c) ? (char)std::toupper(c) : c);
			} else {
				label = kBottomLabels[col / 2];
			}
			font.drawText(gfx, label, r, kAlignCenter, kAlignCenter, kKeyColor, kPageFront);
		}
	}
}

} // End of namespace Gearhead
