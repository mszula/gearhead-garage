// SPDX-License-Identifier: GPL-3.0-or-later

#include <cctype>
#include <cmath>
#include <memory>

#include "core/config.h"
#include "game/autoscript.h"
#include "game/base.h"
#include "game/car.h"
#include "game/carlot.h"
#include "game/catalog.h"
#include "game/console.h"
#include "game/controls.h"
#include "game/gearhead.h"
#include "game/gfx.h"
#include "game/input.h"
#include "game/jobengine.h"
#include "game/jobs.h"
#include "game/junkyard.h"
#include "game/mechanic.h"
#include "game/paint.h"
#include "game/pausemenu.h"
#include "game/screens.h"
#include "game/ui.h"
#include "game/workshop.h"
#include "platform/fs.h"
#include "platform/platform.h"

namespace Gearhead {

bool AutoScript::load(const std::string &hostPath) {
	SeekableReadStream *s = Platform::openFile(hostPath.c_str());
	if (!s)
		return false;
	while (!s->eos() && !s->err()) {
		std::string line = s->readLine();
		trim(line);
		if (!line.empty() && line[0] != '#')
			_lines.push_back(line);
	}
	delete s;
	debugC(1, kDebugScript, "AutoScript: %d commands from %s", (int)_lines.size(), hostPath.c_str());
	Core::config().registerDefault("script_device", "mouse");
	const std::string device = Core::config().get("script_device");
	_device = device == "pad" ? kDevicePad : device == "touch" ? kDeviceTouch : kDeviceMouse;
	if (_device != kDeviceMouse)
		debug("AutoScript: the commands are played on the %s", device.c_str());
	return true;
}

static int padButtonByName(const std::string &name) {
	static const char *const kNames[Platform::kPadButtonCount] = {
		"a", "b", "x", "y", "back", "guide", "start", "l3", "r3", "l1", "r1", "up", "down", "left", "right"
	};
	for (int i = 0; i < Platform::kPadButtonCount; i++)
		if (equalsIgnoreCase(name, kNames[i]))
			return i;
	return -1;
}

static int namedKey(const std::string &name, int &ascii) {
	static const struct {
		const char *name;
		int scan;
	} keys[] = {
		{ "esc", kScanEsc }, { "enter", kScanEnter }, { "backspace", kScanBackspace }, { "tab", kScanTab },
		{ "up", kScanUp }, { "down", kScanDown }, { "left", kScanLeft }, { "right", kScanRight },
		{ "pageup", kScanPageUp }, { "pagedown", kScanPageDown }, { "insert", kScanInsert }, { "delete", kScanDelete },
		{ "home", kScanHome }, { "end", kScanEnd }, { "space", kScanSpace }, { "f4", kScanF4 }, { "f10", kScanF10 }, { "alt", kScanAlt }
	};
	ascii = 0;
	for (int i = 0; i < countOf(keys); i++) {
		if (equalsIgnoreCase(name, keys[i].name)) {
			if (keys[i].scan == kScanEnter)
				ascii = 13;
			else if (keys[i].scan == kScanEsc)
				ascii = 27;
			else if (keys[i].scan == kScanBackspace)
				ascii = 8;
			else if (keys[i].scan == kScanSpace)
				ascii = ' ';
			return keys[i].scan;
		}
	}
	if (name.size() == 1) {
		ascii = name[0];
		return Input::scanCodeForChar(name[0]);
	}
	return 0;
}

void AutoScript::pushKey(int scanCode, int ascii) {
	Action a;
	a.type = Action::kKeyDown;
	a.a = scanCode;
	a.b = ascii;
	_queue.push_back(a);
	a.type = Action::kFrames;
	a.a = 2;
	_queue.push_back(a);
	a.type = Action::kKeyUp;
	a.a = scanCode;
	a.b = ascii;
	_queue.push_back(a);
	a.type = Action::kFrames;
	a.a = 2;
	_queue.push_back(a);
}

void AutoScript::execute(const std::string &line) {
	Tokenizer tok(line, " ");
	const std::string cmd = tok.nextToken();
	Action a;
	debugC(2, kDebugScript, "AutoScript: %s", line.c_str());

	if (cmd == "device") {
		const std::string d = tok.nextToken();
		_device = d == "pad" ? kDevicePad : d == "touch" ? kDeviceTouch : kDeviceMouse;
	} else if (cmd == "pad" || cmd == "paddown" || cmd == "padup") {
		const std::string name = tok.nextToken();
		const int b = padButtonByName(name);
		if (b < 0)
			warning("AutoScript: no pad button '%s'", name.c_str());
		else
			pushPad(b, cmd == "pad" ? 0 : cmd == "paddown" ? 1 : 2);
	} else if (cmd == "stick" || cmd == "rstick") {
		const float x = (float)atof(tok.nextToken().c_str()), y = (float)atof(tok.nextToken().c_str());
		const int base = cmd == "stick" ? Platform::kAxisLeftX : Platform::kAxisRightX;
		push(Action::kPadAxis, base, 0, x);
		push(Action::kPadAxis, base + 1, 0, y);
		if (cmd == "stick") {
			_stickX = x;
			_stickY = y;
		}
	} else if (cmd == "padmove") {
		const int x = atoi(tok.nextToken().c_str());
		push(Action::kSteer, x, atoi(tok.nextToken().c_str()));
	} else if (cmd == "touch") {
		const float x = (float)atof(tok.nextToken().c_str());
		pushTap(x, (float)atof(tok.nextToken().c_str()));
	} else if (cmd == "touchdown" || cmd == "touchmove") {
		const int f = atoi(tok.nextToken().c_str());
		const float x = (float)atof(tok.nextToken().c_str());
		pushTouch(cmd == "touchdown" ? 0 : 1, f, x, (float)atof(tok.nextToken().c_str()));
	} else if (cmd == "touchup") {
		pushTouch(2, atoi(tok.nextToken().c_str()), 0, 0);
	} else if (cmd == "text") {
		const std::string text = substrOf(line, 5);
		for (uint i = 0; i < text.size(); i++) {
			push(Action::kText, (byte)text[i]);
			pushFrames(2);
		}
	} else if (_device != kDeviceMouse && (cmd == "move" || cmd == "click")) {
		const int x = atoi(tok.nextToken().c_str());
		const int y = atoi(tok.nextToken().c_str());
		if (cmd == "move")
			deviceMove(x, y);
		else
			deviceClick(x, y);
	} else if (_device != kDeviceMouse && (cmd == "down" || cmd == "up" || cmd == "rdown" || cmd == "rup")) {
		deviceButton(cmd[0] == 'r' ? 1 : 0, cmd == "down" || cmd == "rdown");
	} else if (_device != kDeviceMouse && (cmd == "key" || cmd == "keydown" || cmd == "keyup")) {
		const std::string name = tok.nextToken();
		int ascii;
		const int scan = namedKey(name, ascii);
		deviceKey(name, scan, ascii, cmd == "key" ? 0 : cmd == "keydown" ? 1 : 2);
	} else if (_device != kDeviceMouse && cmd == "type") {
		deviceType(substrOf(line, 5));
	} else if (cmd == "wait") {
		_waitUntil = Platform::millis() + atoi(tok.nextToken().c_str());
	} else if (cmd == "frames") {
		a.type = Action::kFrames;
		a.a = atoi(tok.nextToken().c_str());
		_queue.push_back(a);
	} else if (cmd == "move" || cmd == "click") {
		a.type = Action::kMove;
		a.a = atoi(tok.nextToken().c_str());
		a.b = atoi(tok.nextToken().c_str());
		_queue.push_back(a);
		if (cmd == "click") {
			Action f;
			f.type = Action::kFrames;
			f.a = 2;
			_queue.push_back(f);
			f.type = Action::kDown;
			_queue.push_back(f);
			f.type = Action::kFrames;
			f.a = 3;
			_queue.push_back(f);
			f.type = Action::kUp;
			_queue.push_back(f);
			f.type = Action::kFrames;
			f.a = 2;
			_queue.push_back(f);
		}
	} else if (cmd == "down" || cmd == "up" || cmd == "rdown" || cmd == "rup") {
		a.type = cmd == "down" ? Action::kDown : cmd == "up" ? Action::kUp : cmd == "rdown" ? Action::kRDown : Action::kRUp;
		_queue.push_back(a);
	} else if (cmd == "keydown" || cmd == "keyup") {
		int ascii;
		a.a = namedKey(tok.nextToken(), ascii);
		a.b = ascii;
		a.type = cmd == "keydown" ? Action::kKeyDown : Action::kKeyUp;
		_queue.push_back(a);
	} else if (cmd == "key") {
		int ascii;
		const int scan = namedKey(tok.nextToken(), ascii);
		pushKey(scan, ascii);
	} else if (cmd == "type") {
		const std::string text = substrOf(line, 5);
		for (uint i = 0; i < text.size(); i++)
			pushKey(Input::scanCodeForChar(text[i]), (byte)text[i]);
	} else if (cmd == "shot") {
		std::string path = substrOf(line, 4); // the rest of the line (paths may contain spaces)
		trim(path);
		if (!g_engine->_gfx->saveScreenshot(path))
			warning("AutoScript: cannot write %s", path.c_str());
	} else if (cmd == "clickpart" || cmd == "clickbolt") {
		// Test helpers: click the installed part with PD_ID n / bolt n wherever it is on screen
		const int n = atoi(tok.nextToken().c_str());
		Point p;
		const bool ok = cmd == "clickpart" ? g_engine->_workShop->debugPartScreenPos(n, p)
		                                   : g_engine->_workShop->_airRatchet.debugBoltScreenPos(n, p);
		if (!ok)
			warning("AutoScript: %s %d not found on screen", cmd.c_str(), n);
		else
			execute(format("click %d %d", p.x, p.y));
	} else if (cmd == "savemech" || cmd == "reloadmech") {
		// Test helpers: write the mechanic's .mek to a host file / save and load it back
		Mechanic *m = g_engine->_mechanic;
		if (!m) {
			warning("AutoScript: no mechanic");
		} else if (cmd == "savemech") {
			std::string path = substrOf(line, 8);
			trim(path);
			std::unique_ptr<WriteStream> f(Platform::createFile(path.c_str()));
			if (f) {
				m->save(*f);
				f->finalize();
			} else {
				warning("AutoScript: cannot write %s", path.c_str());
			}
		} else {
			m->saveToDisk();
			m->reloadFromDisk();
			g_engine->_workShop->activate();
		}
	} else if (cmd == "clickitem") {
		// Test helper for the junkyard: click the n-th part on the shelves of the current area
		Point p;
		std::string name;
		const int n = atoi(tok.nextToken().c_str());
		if (g_engine->_junkYard->_yard.debugItemScreenPos(n, p, name))
			execute(format("click %d %d", p.x, p.y));
		else
			warning("AutoScript: shelf item %d not found on screen", n);
	} else if (cmd == "movepaint") {
		// Test helper: the pointer to the centre of the n-th largest paint triangle on screen
		std::string arg = substrOf(line, 9);
		trim(arg);
		Point at;
		if (g_engine->_workShop->_sprayCan->debugPaintPos(atoi(arg.c_str()), at))
			execute(format("move %d %d", at.x, at.y));
		else
			warning("AutoScript: no paint triangle %s", arg.c_str());
	} else if (cmd == "putmech") {
		// Test helper: "putmech SLOT HOSTFILE" copies a .mek file into a mechanic slot
		std::string rest = substrOf(line, 7);
		trim(rest);
		const int slot = atoi(rest.c_str());
		const size_t space = rest.find(' ');
		std::string path = space == std::string::npos ? std::string() : substrOf(rest, space + 1);
		trim(path);
		std::unique_ptr<SeekableReadStream> in(Platform::openFile(path.c_str()));
		WriteStream *out = in ? g_engine->createMechanic(slot) : nullptr;
		if (!out) {
			warning("AutoScript: %s failed", line.c_str());
		} else {
			byte buf[4096];
			uint32 n;
			while ((n = in->read(buf, sizeof(buf))) > 0)
				out->write(buf, n);
			out->finalize();
			delete out;
		}
	} else if (cmd == "savedir") {
		// Test helper: "savedir DIR" makes a folder and saves there from now on. A folder with the name of a
		// slot's temporary file (mechanic0.mek.tmp) makes the saves of that slot fail, like a full disk
		std::string dir = substrOf(line, 8);
		trim(dir);
		Platform::setSaveDir(dir);
	} else if (cmd == "slotsave" || cmd == "slotload") {
		// Test helpers: what the pause menu does for a slot
		const int slot = atoi(tok.nextToken().c_str());
		std::string msg;
		const bool save = cmd == "slotsave";
		const bool can = save ? g_engine->canSaveGameStateCurrently(&msg) : g_engine->canLoadGameStateCurrently(&msg);
		bool ok = false;
		if (can)
			ok = save ? g_engine->saveGameState(slot) : g_engine->loadGameState(slot);
		debug("AutoScript: %s %d: allowed %d, %s%s", cmd.c_str(), slot, can, can ? (ok ? "OK" : "failed") : "",
		      can ? "" : msg.c_str());
	} else if (cmd == "pausetest") {
		// Test helper: "pausetest MS" pauses the game like the pause menu; the game time must not move
		const uint32 ms = atoi(tok.nextToken().c_str());
		g_engine->tickTimer();
		const uint32 before = g_engine->gameTimeMs();
		g_engine->setPaused(true);
		Platform::delay(ms);
		g_engine->setPaused(false);
		g_engine->tickTimer();
		debug("AutoScript: pausetest %u ms: game time %u -> %u", ms, before, g_engine->gameTimeMs());
	} else if (cmd == "campaign") {
		_campaign = true;
		_campaignNext = 0;
	} else if (cmd == "log") {
		debug("AutoScript: %s", substrOf(line, 4).c_str());
	} else if (cmd == "quit") {
		g_engine->requestQuit();
	} else if (!g_engine->console()->runLine(line)) {
		// The rest are the console's commands
		warning("AutoScript: unknown command '%s'", line.c_str());
	}
}

void AutoScript::update() {
	Input *input = g_engine->_input;
	if (_orbiting)
		orbitStep();
	// Queued low-level actions take priority; kFrames waits whole frames
	while (!_queue.empty()) {
		Action &a = _queue[0];
		const Action::Type type = a.type;
		Platform::InputEvent e;
		switch (type) {
		case Action::kFrames:
			if (a.a-- > 0)
				return;
			break;
		case Action::kPadButton:
			e.type = a.b ? Platform::InputEvent::kPadDown : Platform::InputEvent::kPadUp;
			e.pad = a.a;
			Platform::pushEvent(e);
			break;
		case Action::kPadAxis:
			e.type = Platform::InputEvent::kPadAxis;
			e.pad = a.a;
			e.value = a.x;
			Platform::pushEvent(e);
			break;
		case Action::kTouch:
			e.type = a.a == 0 ? Platform::InputEvent::kTouchDown : a.a == 1 ? Platform::InputEvent::kTouchMove
			                                                                : Platform::InputEvent::kTouchUp;
			e.finger = a.b;
			e.fx = a.x;
			e.fy = a.y;
			Platform::pushEvent(e);
			break;
		case Action::kText:
			e.type = Platform::InputEvent::kText;
			e.ascii = a.a;
			Platform::pushEvent(e);
			break;
		case Action::kSteer:
			if (!steer(a))
				return; // the next frame goes on steering
			break;
		case Action::kTouchArrow:
			touchArrow(a.a, a.b != 0);
			break;
		case Action::kPadChar:
		case Action::kTouchChar:
		case Action::kMenuTap: {
			const Action copy = a;
			removeAt(_queue, 0);
			expand(copy);
			continue;
		}
		case Action::kMove:
			input->injectMouse(Point(a.a, a.b));
			break;
		case Action::kDown:
			input->injectButton(0, true);
			break;
		case Action::kUp:
			input->injectButton(0, false);
			break;
		case Action::kRDown:
			input->injectButton(1, true);
			break;
		case Action::kRUp:
			input->injectButton(1, false);
			break;
		case Action::kKeyDown:
			input->injectKey(a.a, a.b, true);
			break;
		case Action::kKeyUp:
			input->injectKey(a.a, a.b, false);
			break;
		}
		removeAt(_queue, 0);
		if (type != Action::kFrames)
			return; // one action per frame
	}
	if (_campaign) {
		if (_inStep) {
			campaignDialogs();
			return;
		}
		_inStep = true;
		campaignStep();
		_inStep = false;
		return;
	}
	if (Platform::millis() < _waitUntil)
		return;
	while (_pc < _lines.size() && _queue.empty() && !_campaign && Platform::millis() >= _waitUntil)
		execute(_lines[_pc++]);
}

void AutoScript::pushClick(const Widget *w) {
	const Rect &r = w->rect();
	if (_device != kDeviceMouse) {
		deviceClick((r.left + r.right) / 2, (r.top + r.bottom) / 2);
		return;
	}
	Action a;
	a.type = Action::kMove;
	a.a = (r.left + r.right) / 2;
	a.b = (r.top + r.bottom) / 2;
	_queue.push_back(a);
	a.type = Action::kFrames;
	a.a = 2;
	_queue.push_back(a);
	a.type = Action::kDown;
	_queue.push_back(a);
	a.type = Action::kFrames;
	a.a = 3;
	_queue.push_back(a);
	a.type = Action::kUp;
	_queue.push_back(a);
}

// ---------------------------------------------------------------- pad and touch

void AutoScript::push(Action::Type type, int a, int b, float x, float y) {
	Action act;
	act.type = type;
	act.a = a;
	act.b = b;
	act.x = x;
	act.y = y;
	_queue.push_back(act);
}

void AutoScript::pushFrames(int n) {
	push(Action::kFrames, n);
}

void AutoScript::pushPad(int button, int how) {
	if (how != 2)
		push(Action::kPadButton, button, 1);
	if (how == 0)
		pushFrames(2);
	if (how != 1)
		push(Action::kPadButton, button, 0);
	pushFrames(2);
}

void AutoScript::pushTouch(int what, int finger, float x, float y) {
	push(Action::kTouch, what, finger, x, y);
}

void AutoScript::pushTap(float x, float y) {
	pushTouch(0, 0, x, y);
	pushFrames(3);
	pushTouch(2, 0, x, y);
	pushFrames(2);
}

void AutoScript::deviceMove(int x, int y) {
	if (_device == kDevicePad) {
		push(Action::kSteer, x, y);
		return;
	}
	// Touch: a finger down drags, two fingers move together (their centre moves the pointer);
	// without a finger there is nothing to do (a finger cannot hover)
	if (_touchFingers >= 1)
		pushTouch(1, 0, (float)x, (float)y);
	if (_touchFingers == 2)
		pushTouch(1, 1, x + 40.0f, (float)y);
	if (_touchFingers == 0)
		debugC(2, kDebugScript, "AutoScript: touch: move %d %d without a finger (no hover)", x, y);
	_touchX = (float)x;
	_touchY = (float)y;
}

void AutoScript::deviceClick(int x, int y) {
	if (_device == kDeviceTouch) {
		_touchX = (float)x;
		_touchY = (float)y;
		pushTap((float)x, (float)y);
		return;
	}
	Controls *c = g_engine->_input->controls();
	if (c && c->keyboardShown()) {
		// The pointer does not move while the on-screen keyboard is up: a dialog's first button
		// (OK) is Start, its second (Cancel) Back
		const Pane *root = dynamic_cast<const Pane *>(g_engine->_input->root());
		const std::vector<Widget *> none;
		const std::vector<Widget *> &kids = root ? root->children() : none;
		for (uint i = 0; i < kids.size() && i < 2; i++) {
			if (kids[i]->rect().contains(Point(x, y))) {
				debugC(1, kDebugScript, "AutoScript: pad: the dialog's button %u is %s", i, i ? "Back" : "Start");
				pushPad(i ? Platform::kPadBack : Platform::kPadStart, 0);
				return;
			}
		}
		warning("AutoScript: pad: click %d %d with the on-screen keyboard up", x, y);
		return;
	}
	push(Action::kSteer, x, y);
	pushFrames(2);
	push(Action::kPadButton, Platform::kPadA, 1);
	pushFrames(3);
	push(Action::kPadButton, Platform::kPadA, 0);
	pushFrames(2);
}

void AutoScript::deviceButton(int button, bool down) {
	if (_device == kDevicePad) {
		push(Action::kPadButton, button ? Platform::kPadB : Platform::kPadA, down);
		return;
	}
	if (button == 0) {
		if (down && _touchFingers == 0) {
			pushTouch(0, 0, _touchX, _touchY);
			_touchFingers = 1;
		} else if (!down && _touchFingers == 1) {
			pushTouch(2, 0, _touchX, _touchY);
			_touchFingers = 0;
		}
		return;
	}
	// The right button: two fingers
	if (down && _touchFingers < 2) {
		if (_touchFingers == 0) {
			pushTouch(0, 0, _touchX, _touchY);
			pushFrames(1);
		}
		pushTouch(0, 1, _touchX + 40.0f, _touchY);
		_touchFingers = 2;
	} else if (!down && _touchFingers == 2) {
		pushTouch(2, 1, _touchX + 40.0f, _touchY);
		pushTouch(2, 0, _touchX, _touchY);
		_touchFingers = 0;
	}
}

void AutoScript::fallbackKey(const std::string &name, int scan, int ascii, int how) {
	debug("AutoScript: fallback: %s has no way to give the key %s, sent as a key", _device == kDevicePad ? "the pad" : "touch",
	      name.c_str());
	if (how == 0) {
		pushKey(scan, ascii);
		return;
	}
	Action a;
	a.type = how == 1 ? Action::kKeyDown : Action::kKeyUp;
	a.a = scan;
	a.b = ascii;
	_queue.push_back(a);
}

void AutoScript::deviceKey(const std::string &name, int scan, int ascii, int how) {
	using namespace Platform;
	Controls *c = g_engine->_input->controls();
	const bool kb = c && c->keyboardShown();
	if (_device == kDevicePad) {
		int b = -1;
		switch (scan) {
		case kScanUp: b = kPadUp; break;
		case kScanDown: b = kPadDown; break;
		case kScanLeft: b = kPadLeft; break;
		case kScanRight: b = kPadRight; break;
		case kScanEsc: b = kPadBack; break;
		case kScanF10: b = kPadStart; break;
		case kScanEnter: b = kb ? kPadStart : kPadA; break;
		case kScanBackspace: b = kb ? kPadB : -1; break;
		case kScanSpace: b = kb ? kPadX : -1; break;
		default: break;
		}
		const bool arrow = b == kPadUp || b == kPadDown || b == kPadLeft || b == kPadRight;
		if (arrow && c && c->dpadPointer() && !kb && !(g_engine->_pauseMenu && g_engine->_pauseMenu->isOpen())) {
			// The d-pad moves the pointer: X held makes it the arrows
			if (how != 2)
				push(Action::kPadButton, kPadX, 1);
			pushPad(b, how);
			if (how != 1) {
				push(Action::kPadButton, kPadX, 0);
				pushFrames(2);
			}
		} else if (b >= 0) {
			pushPad(b, how);
		} else {
			fallbackKey(name, scan, ascii, how);
		}
		return;
	}
	// Touch
	PauseMenu *menu = g_engine->_pauseMenu;
	const bool inMenu = menu && menu->isOpen();
	if (!inMenu && (scan == kScanLeft || scan == kScanRight || scan == kScanUp || scan == kScanDown)) {
		if (how != 2)
			push(Action::kTouchArrow, scan, 1);
		if (how == 0)
			pushFrames(2);
		if (how != 1) {
			push(Action::kTouchArrow, scan, 0);
			pushFrames(2);
		}
		return;
	}
	if (scan == kScanEsc && g_engine->_credits && g_engine->_input->root() == g_engine->_credits) {
		// The credits' Esc is their Back button
		if (how != 2) {
			const Rect &r = g_engine->_credits->backButton().rect();
			pushTap((r.left + r.right) / 2.0f, (r.top + r.bottom) / 2.0f);
		}
		return;
	}
	if (scan == kScanEsc && !kb && !inMenu) {
		// Elsewhere Esc opens the pause menu: a tap on the black bar
		if (how != 2) {
			pushTouch(0, 9, -20.0f, 240.0f);
			pushFrames(3);
			pushTouch(2, 9, -20.0f, 240.0f);
			pushFrames(2);
			_menuSel = -1;
		}
		return;
	}
	const bool keyboardKey = kb && (scan == kScanEnter || scan == kScanEsc || scan == kScanBackspace || scan == kScanSpace);
	const bool menuKey = inMenu && (scan == kScanUp || scan == kScanDown || scan == kScanEnter || scan == kScanEsc);
	if (scan == kScanF10 || keyboardKey || menuKey) {
		if (how == 2)
			return; // these act when pressed
		if (scan == kScanF10) {
			// A tap on the black bar left of the picture
			pushTouch(0, 9, -20.0f, 240.0f);
			pushFrames(3);
			pushTouch(2, 9, -20.0f, 240.0f);
			pushFrames(2);
			_menuSel = -1;
		} else if (keyboardKey) {
			const int key = scan == kScanEnter ? (int)kSpecialDone : scan == kScanEsc ? (int)kSpecialCancel
			              : scan == kScanBackspace ? (int)kSpecialDelete : ' ';
			push(Action::kTouchChar, key);
		} else if (scan == kScanUp || scan == kScanDown) {
			// Choosing is the finger's aim: the tap of "enter" hits the item
			const int n = std::max(1, menu->itemCount());
			if (_menuSel < 0)
				_menuSel = menu->selected();
			_menuSel = (_menuSel + (scan == kScanUp ? n - 1 : 1)) % n;
		} else {
			push(Action::kMenuTap, scan == kScanEnter ? 0 : 1);
		}
		return;
	}
	fallbackKey(name, scan, ascii, how);
}

void AutoScript::deviceType(const std::string &text) {
	Controls *c = g_engine->_input->controls();
	if (!c || !c->keyboardShown()) {
		debug("AutoScript: fallback: no on-screen keyboard for '%s', typed as keys", text.c_str());
		for (uint i = 0; i < text.size(); i++)
			pushKey(Input::scanCodeForChar(text[i]), (byte)text[i]);
		return;
	}
	for (uint i = 0; i < text.size(); i++)
		push(_device == kDevicePad ? Action::kPadChar : Action::kTouchChar, (byte)text[i]);
}

void AutoScript::orbitGrip(bool down) {
	Platform::InputEvent e;
	for (int f = 0; f < 2; f++) {
		e.type = down ? Platform::InputEvent::kTouchDown : Platform::InputEvent::kTouchUp;
		e.finger = down ? 6 + f : 7 - f; // down: the first finger first; up: the second first
		e.fx = _orbitCentre.x + _orbitOffX + (e.finger == 7 ? 40.0f : 0.0f);
		e.fy = _orbitCentre.y + _orbitOffY;
		Platform::pushEvent(e);
	}
}

void AutoScript::orbitStep() {
	// The keys turn the car by frameDelta * 5 a frame, the drag by 0.03 a pixel
	const float px = g_engine->frameDelta() * 5.0f / 0.03f;
	_orbitOffX += _orbitDX * px;
	_orbitOffY += _orbitDY * px;
	if (std::fabs(_orbitOffX) > 120.0f || std::fabs(_orbitOffY) > 80.0f) {
		// The fingers would leave the car: lift them and put them back in the middle
		_orbitOffX -= _orbitDX * px;
		_orbitOffY -= _orbitDY * px;
		orbitGrip(false);
		_orbitOffX = _orbitOffY = 0;
		orbitGrip(true);
		return;
	}
	Platform::InputEvent e;
	e.type = Platform::InputEvent::kTouchMove;
	for (int f = 6; f < 8; f++) {
		e.finger = f;
		e.fx = _orbitCentre.x + _orbitOffX + (f == 7 ? 40.0f : 0.0f);
		e.fy = _orbitCentre.y + _orbitOffY;
		Platform::pushEvent(e);
	}
}

void AutoScript::touchArrow(int scan, bool down) {
	const int i = scan == kScanLeft ? 0 : scan == kScanRight ? 1 : scan == kScanUp ? 2 : 3;
	static const char *const kNames[4] = { "left", "right", "up", "down" };
	const Widget *root = g_engine->_input->root();
	if (!down) {
		if (_arrowMode[i] == 1) {
			// Both fingers up when no arrow turns any more
			_orbitDX -= i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f;
			_orbitDY -= i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f;
			bool other = false;
			for (int k = 0; k < 4; k++)
				other |= k != i && _arrowMode[k] == 1;
			if (_orbiting && !other) {
				orbitGrip(false);
				_orbiting = false;
				_orbitDX = _orbitDY = 0;
			}
		} else if (_arrowMode[i] == 2) {
			Platform::InputEvent e;
			e.type = Platform::InputEvent::kTouchUp;
			e.finger = 3;
			Platform::pushEvent(e);
		} else if (_arrowMode[i] == 3) {
			Action a;
			a.type = Action::kKeyUp;
			a.a = scan;
			_queue.insert(_queue.begin() + 1, a);
		}
		_arrowMode[i] = 0;
		return;
	}
	if (_arrowMode[i])
		return;
	if (root == g_engine->_workShop) {
		// Two fingers drag the car round (the right button's drag) as fast as the arrows turn it
		// (orbitStep): left turns like dragging right, up like dragging down
		_arrowMode[i] = 1;
		_orbitDX += i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f;
		_orbitDY += i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f;
		if (!_orbiting) {
			const Rect &r = g_engine->_workShop->_carView.rect();
			_orbitCentre = Point((r.left + r.right) / 2 - 20, (r.top + r.bottom) / 2);
			_orbitOffX = _orbitOffY = 0;
			_orbiting = true;
			orbitGrip(true);
		}
		return;
	}
	const bool lot = root == g_engine->_carLot, yard = root == g_engine->_junkYard;
	if (lot || yard) {
		// Walking: left and right are the on-screen arrows; forward and back go along the rail
		// too, the way of one of them
		bool right = i == 1;
		if (i >= 2) {
			const Walkabout &w = lot ? g_engine->_carLot->walk() : g_engine->_junkYard->_yard.current()->_walk;
			const Vec3 d = w._railA - w._railB;
			const bool fwdLikeLeft = (w.forward().dot(d) > 0) == ((w.right() * -1.0f).dot(d) > 0);
			right = (i == 2) != fwdLikeLeft;
		}
		const Rect &r = (lot ? g_engine->_carLot->walkButton(right) : g_engine->_junkYard->walkButton(right)).rect();
		_arrowMode[i] = 2;
		Platform::InputEvent e;
		e.type = Platform::InputEvent::kTouchDown;
		e.finger = 3;
		e.fx = (r.left + r.right) / 2.0f;
		e.fy = (r.top + r.bottom) / 2.0f;
		Platform::pushEvent(e);
		return;
	}
	debug("AutoScript: fallback: touch has no way to give the key %s here, sent as a key", kNames[i]);
	_arrowMode[i] = 3;
	Action a;
	a.type = Action::kKeyDown;
	a.a = scan;
	_queue.insert(_queue.begin() + 1, a);
}

bool AutoScript::steer(Action &a) {
	Controls *c = g_engine->_input->controls();
	if (!c)
		return true;
	if (c->profile() != Controls::kProfilePad && a.c < 4) {
		// A button that does nothing makes the pad the active device (down and up in two frames:
		// a real or virtual pad shows only the state at each update)
		Platform::InputEvent e;
		e.type = a.c % 2 == 0 ? Platform::InputEvent::kPadDown : Platform::InputEvent::kPadUp;
		e.pad = Platform::kPadGuide;
		Platform::pushEvent(e);
		a.c++;
		return false;
	}
	const bool frozen = c->keyboardShown() || (g_engine->_pauseMenu && g_engine->_pauseMenu->isOpen());
	float px, py;
	c->pointerPos(px, py);
	const float tx = clip((float)a.a, 0.0f, 624.0f), ty = clip((float)a.b, 0.0f, 464.0f);
	const float dx = tx - px, dy = ty - py, dist = std::sqrt(dx * dx + dy * dy);
	bool done = dist < 0.01f;
	if (!done && (frozen || ++a.c > 2000)) {
		warning("AutoScript: pad: the pointer cannot get to %d %d%s", a.a, a.b, frozen ? " (the keyboard or menu is up)" : "");
		done = true;
	}
	float sx = 0, sy = 0;
	if (!done) {
		// Full speed, then the deflection that lands on the point in the coming frame
		const float ms = c->stepMs() > 0 ? c->stepMs() : 10.0f;
		const float mag = dist <= c->padSpeed() * ms / 1000.0f ? c->deflectionFor(dist, ms) : 1.0f;
		sx = dx / dist * mag;
		sy = dy / dist * mag;
	}
	Platform::InputEvent e;
	e.type = Platform::InputEvent::kPadAxis;
	if (sx != _stickX) {
		e.pad = Platform::kAxisLeftX;
		e.value = sx;
		Platform::pushEvent(e);
		_stickX = sx;
	}
	if (sy != _stickY) {
		e.pad = Platform::kAxisLeftY;
		e.value = sy;
		Platform::pushEvent(e);
		_stickY = sy;
	}
	return done;
}

void AutoScript::expand(const Action &a) {
	using namespace Platform;
	std::vector<Action> saved;
	saved.swap(_queue);
	Controls *c = g_engine->_input->controls();
	if (a.type == Action::kMenuTap) {
		PauseMenu *menu = g_engine->_pauseMenu;
		if (!menu || !menu->isOpen()) {
			warning("AutoScript: touch: the pause menu is not open");
		} else {
			// "esc" is the way back: Resume on the main page, Back (the last item) on the others
			const int i = a.a == 0 ? (_menuSel >= 0 ? _menuSel : menu->selected())
			                       : (menu->onMainPage() ? 0 : menu->itemCount() - 1);
			const Rect r = menu->itemRect(i);
			debugC(1, kDebugScript, "AutoScript: touch: tap pause menu item %d of %d at %d %d", i, menu->itemCount(),
			       (r.left + r.right) / 2, (r.top + r.bottom) / 2);
			pushTap((r.left + r.right) / 2.0f, (r.top + r.bottom) / 2.0f);
		}
		_menuSel = -1;
	} else if (!c || !c->keyboardShown()) {
		debug("AutoScript: fallback: no on-screen keyboard for '%c', typed as a key", a.a > 0 ? a.a : '?');
		if (a.a > 0)
			pushKey(Input::scanCodeForChar(a.a), a.a);
	} else {
		int col = 0, row = 0;
		const int ch = a.a;
		const bool special = ch < 0;
		bool found = true;
		if (special) {
			row = 4;
			col = 2 * (ch == kSpecialDone ? Controls::kKeyDone : ch == kSpecialCancel ? Controls::kKeyCancel : Controls::kKeyDelete);
		} else {
			found = Controls::keyboardCell(ch, col, row);
		}
		const bool shiftWrong = !special && std::isalpha(ch) && (std::isupper(ch) != 0) != c->keyboardShift();
		if (!found) {
			warning("AutoScript: the on-screen keyboard has no '%c'", ch);
		} else if (a.type == Action::kTouchChar) {
			if (shiftWrong) {
				const Rect s = Controls::keyboardKeyRect(Controls::kKeyShift * 2, 4);
				pushTouch(0, 5, (s.left + s.right) / 2.0f, (s.top + s.bottom) / 2.0f);
				pushFrames(2);
				pushTouch(2, 5, (s.left + s.right) / 2.0f, (s.top + s.bottom) / 2.0f);
				pushFrames(2);
			}
			const Rect r = Controls::keyboardKeyRect(col, row);
			pushTouch(0, 5, (r.left + r.right) / 2.0f, (r.top + r.bottom) / 2.0f);
			pushFrames(2);
			pushTouch(2, 5, (r.left + r.right) / 2.0f, (r.top + r.bottom) / 2.0f);
			pushFrames(2);
		} else if (special || ch == ' ') {
			pushPad(ch == kSpecialDone ? kPadStart : ch == kSpecialCancel ? kPadBack : ch == kSpecialDelete ? kPadB : kPadX, 0);
		} else {
			if (shiftWrong)
				pushPad(kPadY, 0);
			// The d-pad to the key: rows the shorter way round, then columns in that row
			int cc = c->keyboardCol(), cr = c->keyboardRow();
			const int down = (row - cr + Controls::kKeyboardRows) % Controls::kKeyboardRows;
			for (int i = 0; i < std::min(down, Controls::kKeyboardRows - down); i++) {
				const int dy = down <= Controls::kKeyboardRows / 2 ? 1 : -1;
				Controls::keyboardMove(cc, cr, 0, dy);
				pushPad(dy > 0 ? kPadDown : kPadUp, 0);
			}
			const int right = (col - cc + Controls::kKeyboardCols) % Controls::kKeyboardCols;
			for (int i = 0; i < std::min(right, Controls::kKeyboardCols - right); i++) {
				const int dx = right <= Controls::kKeyboardCols / 2 ? 1 : -1;
				Controls::keyboardMove(cc, cr, dx, 0);
				pushPad(dx > 0 ? kPadRight : kPadLeft, 0);
			}
			pushPad(kPadA, 0);
		}
	}
	// The presses go first, then what was queued
	_queue.insert(_queue.end(), saved.begin(), saved.end());
}

// ---------------------------------------------------------------- campaign

static bool listHas(const std::vector<int> &a, int v) {
	for (uint i = 0; i < a.size(); i++)
		if (a[i] == v)
			return true;
	return false;
}

/** The part to take off first so that @p p can come off: @p p itself or one of the parts in its way */
static Part *findRemovable(CarInstance *car, Part *p, int depth) {
	AssemblyError err;
	if (car->canRemove(p, err))
		return p;
	if (depth > 20)
		return nullptr;
	for (uint i = 0; i < err.ids.size(); i++) {
		Part *b = car->findPart(err.ids[i]);
		if (!b)
			b = car->findMutexPart(err.ids[i]);
		if (b && b != p) {
			Part *r = findRemovable(car, b, depth + 1);
			if (r)
				return r;
		}
	}
	return nullptr;
}

bool AutoScript::campaignDialogs() {
	Dialog *d = nullptr;
	if (g_engine->_msgBox && g_engine->_msgBox->isOpen())
		d = g_engine->_msgBox;
	else if (g_engine->_jobEngine && g_engine->_jobEngine->isOpen())
		d = g_engine->_jobEngine;
	if (!d)
		return false;
	const std::string key = d->title() + "|" + d->text();
	if (key != _lastDialog) {
		_lastDialog = key;
		debug("campaign: dialog '%s' %s", d->title().c_str(), d->text().c_str());
		if (d->title() == "No More Jobs.") {
			_noMoreJobs = true;
			_noMoreSkill = g_engine->_mechanic ? g_engine->_mechanic->_skillIndex : -1;
		}
	}
	const uint32 now = Platform::millis();
	if (now < _campaignNext)
		return true;
	// OK is the first button (the left one of a question)
	if (!d->children().empty())
		pushClick(d->children()[0]);
	_campaignNext = now + 500;
	return true;
}

void AutoScript::campaignStep() {
	const uint32 now = Platform::millis();
	if (now < _campaignNext)
		return;
	if (campaignDialogs())
		return;
	_lastDialog.clear();
	Mechanic *m = g_engine->_mechanic;
	WorkShopScreen *ws = g_engine->_workShop;
	if (!m || !ws || g_engine->_input->root() != ws)
		return;
	if (m->_job) {
		_idleSince = 0;
		Job &job = *m->_job;
		if (job.id != _campaignJob) {
			_campaignJob = job.id;
			_campaignOps = 0;
			_completeSince = 0;
			debug("campaign: job %d, car %d '%s', fee $%.2f, skill %d, %d jobs done", job.id, job.carId,
			      m->_car ? m->_car->model()->_name.c_str() : "?", job.fee, m->_skillIndex, m->countCompletedJobs());
		}
		if (job.isComplete()) {
			if (!_completeSince) {
				_completeSince = now;
				debug("campaign: job %d complete after %d operations, $%.2f of the budget left", job.id, _campaignOps, m->_cash);
			} else if (now - _completeSince > 15000) {
				campaignEnd("the job engine does not end the complete job");
			}
			return;
		}
		if (!solveStep(job)) {
			campaignEnd("stuck");
			return;
		}
		_campaignOps++;
		m->updateCurrentCar(ws->_region);
		ws->_bin.refill();
		ws->_carView.setDirty(true);
		_campaignNext = now + 100;
		return;
	}
	int done = 0;
	for (uint i = 0; i < g_engine->_jobs._jobs.size(); i++)
		if (m->isJobCompleted(g_engine->_jobs._jobs[i].id))
			done++;
	if (done == (int)g_engine->_jobs._jobs.size()) {
		campaignEnd("all jobs done");
		return;
	}
	if (!_idleSince) {
		_idleSince = now;
		debug("campaign: cash $%.2f, skill %d", m->_cash, m->_skillIndex);
	}
	// Until the ninth job the job engine offers the next one by itself
	if (m->_autoJobRequest)
		return;
	// Give the skill check (every 2 s, on the cash between jobs) the time to promote
	if (now - _idleSince < 3000)
		return;
	if (_noMoreJobs) {
		if (m->_skillIndex == _noMoreSkill) {
			campaignEnd("no more jobs for this skill");
			return;
		}
		_noMoreJobs = false;
	}
	pushClick(&ws->_actions._getJob);
	_campaignNext = now + 1500;
}

bool AutoScript::buyPart(Job &job, const PartDef *pd) {
	Mechanic *m = g_engine->_mechanic;
	if (pd->region < 1 || pd->region > 3) {
		debug("campaign:   %d '%s' is not in the catalog (region %d)", pd->id, pd->name.c_str(), pd->region);
		return false;
	}
	if (!job.isPartAllowed(pd)) {
		debug("campaign:   %d '%s' is a custom part, not allowed in this job", pd->id, pd->name.c_str());
		return false;
	}
	if (!m->canAfford((int)pd->costMax)) {
		debug("campaign:   cannot afford %d '%s' ($%d, cash $%.2f)", pd->id, pd->name.c_str(), (int)pd->costMax, m->_cash);
		return false;
	}
	if (!g_engine->_catalog->buyPart(pd))
		return false;
	debug("campaign:   buy %d '%s' $%d", pd->id, pd->name.c_str(), (int)pd->costMax);
	return true;
}

bool AutoScript::solveStep(Job &job) {
	Mechanic *m = g_engine->_mechanic;
	CarInstance *car = m->_car;
	PartsBank *bank = m->_bank;
	if (!car || !bank)
		return false;
	const CarModel *model = car->model();
	// The parts the job wants installed, with their attach dependencies
	std::vector<int> need;
	for (uint i = 0; i < job.completeStats.size(); i++)
		if (job.completeStats[i].type == 0 && job.completeStats[i].condition >= 0)
			need.push_back(job.completeStats[i].subject);
	for (uint i = 0; i < need.size(); i++) {
		const PartDef *pd = model->findPart(need[i]);
		if (!pd)
			continue;
		for (uint k = 0; k < pd->attachDep.size() && k < 16; k++) {
			const int dep = pd->attachDep[k];
			if (dep < 0)
				break;
			if (!listHas(need, dep) && !(pd->amea && car->findMutexPart(dep)))
				need.push_back(dep);
		}
	}
	auto legal = [&job](const PartDef *pd) {
		return pd->region >= 1 && pd->region <= 3 && job.legalModes[pd->region];
	};
	// A part whose place is taken by a needed (or installed) part of its mutex group
	auto displaced = [&](const PartDef *pd) {
		if (!pd->mutexSet || listHas(need, pd->id))
			return false;
		for (uint i = 0; i < need.size(); i++) {
			const PartDef *n = model->findPart(need[i]);
			if (n && n != pd && (n->mutexSet & pd->mutexSet))
				return true;
		}
		const Part *inst = car->findMutexPart(pd->id);
		return inst && inst->def != pd;
	};
	// A part from the bin that should go (back) onto the car
	auto wanted = [&](const Part *p) {
		if (car->isInstalled(p->def->id))
			return false;
		if (listHas(need, p->def->id))
			return true;
		if (displaced(p->def))
			return false;
		return !p->def->custom || p->condition == 3;
	};

	// 1. Take off the damaged parts and the parts a needed part replaces, the parts in their way first
	std::vector<Part *> goals;
	for (uint i = 0; i < car->_parts.size(); i++)
		if (car->_parts[i]->condition < 3)
			goals.push_back(car->_parts[i]);
	for (uint i = 0; i < need.size(); i++) {
		if (car->isInstalled(need[i]))
			continue;
		Part *c = car->findMutexPart(need[i]);
		if (c && !listHas(need, c->def->id))
			goals.push_back(c);
	}
	for (uint i = 0; i < goals.size(); i++) {
		Part *r = findRemovable(car, goals[i], 0);
		if (!r) {
			debug("campaign:   cannot take off %d '%s'", goals[i]->def->id, goals[i]->def->name.c_str());
			return false;
		}
		if (!legal(r->def)) {
			debug("campaign:   %d '%s' (region %d) is in a region the job locks", r->def->id, r->def->name.c_str(), r->def->region);
			return false;
		}
		if (!m->removePart(r))
			return false;
		debug("campaign:   remove %d '%s' (condition %d)%s", r->def->id, r->def->name.c_str(), r->condition,
		      r == goals[i] ? "" : " in the way");
		return true;
	}
	// 2. Repair what goes back; a scrapped part is bought new
	for (uint i = 0; i < bank->bin.size(); i++) {
		Part *p = bank->bin[i];
		if (p->condition == 3 || !wanted(p))
			continue;
		if (p->condition > 0) {
			const int cost = (int)p->repairCost();
			if (!m->canAfford(cost)) {
				debug("campaign:   cannot afford to repair %d '%s' ($%d, cash $%.2f)", p->def->id, p->def->name.c_str(), cost, m->_cash);
				return false;
			}
			m->pay(cost, false);
			m->repairPart(p);
			debug("campaign:   repair %d '%s' $%d", p->def->id, p->def->name.c_str(), cost);
			return true;
		}
		bool spare = false;
		for (uint k = 0; k < bank->bin.size(); k++)
			if (k != i && bank->bin[k]->def == p->def && bank->bin[k]->condition > 0)
				spare = true;
		if (!spare)
			return buyPart(job, p->def);
	}
	// 3. Buy the needed parts that are neither on the car nor in the bin
	for (uint i = 0; i < need.size(); i++) {
		if (car->isInstalled(need[i]))
			continue;
		bool have = false;
		for (uint k = 0; k < bank->bin.size(); k++)
			if (bank->bin[k]->def->id == need[i] && bank->bin[k]->condition == 3)
				have = true;
		if (have)
			continue;
		const PartDef *pd = model->findPart(need[i]);
		if (!pd) {
			debug("campaign:   the car has no part %d", need[i]);
			return false;
		}
		return buyPart(job, pd);
	}
	// 4. Put the parts on
	for (uint i = 0; i < bank->bin.size(); i++) {
		Part *p = bank->bin[i];
		if (p->condition != 3 || !wanted(p) || !legal(p->def))
			continue;
		AssemblyError err;
		if (car->canInstall(p, err) && m->attachPart(p)) {
			debug("campaign:   attach %d '%s'", p->def->id, p->def->name.c_str());
			return true;
		}
	}
	// 5. Complete the car
	for (uint i = 0; i < model->_parts.size(); i++) {
		const PartDef *pd = model->_parts[i];
		if (pd->custom || car->isInstalled(pd->id) || !car->canAttachId(pd->id, nullptr))
			continue;
		for (uint k = 0; k < bank->bin.size(); k++) {
			if (bank->bin[k]->def == pd && bank->bin[k]->condition == 3) {
				debug("campaign:   %d '%s' (region %d) cannot be attached", pd->id, pd->name.c_str(), pd->region);
				return false;
			}
		}
		return buyPart(job, pd);
	}
	debug("campaign:   nothing left to do, but the job is not complete");
	for (uint i = 0; i < job.completeStats.size(); i++) {
		const JobStat &st = job.completeStats[i];
		const Part *p = st.type == 0 ? car->findPart(st.subject) : nullptr;
		debug("campaign:   stat type %d subject %d condition %d: %s", st.type, st.subject, st.condition,
		      st.type == 0 ? (p ? format("installed, condition %d", p->condition).c_str() : "missing")
		                   : format("complete %d, min condition %d", car->isComplete(st.subject), car->minCondition(st.subject)).c_str());
	}
	return false;
}

void AutoScript::campaignEnd(const char *why) {
	_campaign = false;
	Mechanic *m = g_engine->_mechanic;
	debug("campaign: end (%s): %d jobs done, cash $%.2f, skill %d, %d cars", why, m ? m->countCompletedJobs() : 0,
	      m ? m->_cash : 0.0f, m ? m->_skillIndex : 0, m ? m->numCars() : 0);
	if (!m)
		return;
	for (uint i = 0; i < g_engine->_jobs._jobs.size(); i++) {
		const Job &j = g_engine->_jobs._jobs[i];
		if (m->isJobCompleted(j.id))
			continue;
		const CarModel *cm = g_engine->_cars.find(j.carId, false);
		debug("campaign: left: job %d, car %d (skill %d), fee $%.2f", j.id, j.carId, cm ? cm->_minSkill : -1, j.fee);
	}
}

} // End of namespace Gearhead
