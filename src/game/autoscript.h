// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_AUTOSCRIPT_H
#define GEARHEAD_AUTOSCRIPT_H

#include "game/base.h"

namespace Gearhead {

struct Job;
struct Part;
struct PartDef;
class Widget;

/**
 * Development aid: drives the engine from a text file given in the
 * "gearhead_script" configuration key, so that runs can be compared with
 * the original game under Wine (re/tools/wine/ghg.sh). One command per line:
 *   wait MS | frames N | move X Y | click X Y | down | up | rdown | rup |
 *   key NAME | keydown NAME | keyup NAME | type TEXT | shot HOSTPATH.png |
 *   log TEXT | quit
 * "campaign" plays every job of a new mechanic: it answers the dialogs with
 * their first button, takes the offered jobs and does the work on the car
 * with the same operations as the workshop (remove, repair, buy, attach).
 *
 * The pad and the touch screen go through the platform's events, like real ones:
 *   pad BUTTON | paddown BUTTON | padup BUTTON | stick X Y | rstick X Y |
 *   padmove X Y | touch X Y | touchdown F X Y | touchmove F X Y | touchup F |
 *   text TEXT (a system keyboard) | device mouse|pad|touch
 * With "device pad" or "device touch" (or the setting script_device) the
 * mouse and key commands are played on that device the way a player would:
 * the pad steers the pointer with the stick and types on the on-screen
 * keyboard; touch taps, drags, uses two fingers for the right button, taps
 * the pause menu's items and the black bars for F10. A key the device has no
 * way to give is sent as a key, with an "AutoScript: fallback:" line.
 */
class AutoScript {
public:
	bool load(const std::string &hostPath);
	/** Called once per frame before the events are dispatched */
	void update();
	bool finished() const { return _pc >= _lines.size() && _queue.empty(); }

private:
	enum Device { kDeviceMouse, kDevicePad, kDeviceTouch };
	struct Action {
		enum Type {
			kMove, kDown, kUp, kRDown, kRUp, kKeyDown, kKeyUp, kFrames,
			kPadButton, ///< a: button, b: down
			kPadAxis,   ///< a: axis, x: value
			kTouch,     ///< a: 0 down, 1 move, 2 up; b: finger; x, y
			kText,      ///< a: character
			kSteer,     ///< the pad pointer to (a, b); c counts the frames
			kPadChar,   ///< a: character (or a kSpecial*) typed with the pad on the on-screen keyboard
			kTouchChar, ///< the same by touch
			kMenuTap,   ///< touch: a 0 taps the pause menu's chosen item, 1 its way back
			kTouchArrow ///< touch: arrow key a held (b 1) or let go (b 0), the way the screen allows
		};
		Type type;
		int a = 0, b = 0, c = 0;
		float x = 0, y = 0;
	};
	enum { kSpecialDone = -1, kSpecialCancel = -2, kSpecialDelete = -3 };

	void execute(const std::string &line);
	void pushKey(int scanCode, int ascii);
	void pushClick(const Widget *w);

	// The pad and touch
	void push(Action::Type type, int a = 0, int b = 0, float x = 0, float y = 0);
	void pushFrames(int n);
	/** A pad button pressed (@p how 0) and let go, held (1) or let go (2) */
	void pushPad(int button, int how);
	void pushTouch(int what, int finger, float x, float y);
	void pushTap(float x, float y);
	/** The mouse commands on the current device */
	void deviceMove(int x, int y);
	void deviceClick(int x, int y);
	void deviceButton(int button, bool down);
	/** A key (@p how as for pushPad) on the current device, else as a key */
	void deviceKey(const std::string &name, int scan, int ascii, int how);
	void deviceType(const std::string &text);
	void fallbackKey(const std::string &name, int scan, int ascii, int how);
	/** One frame of steering the pad pointer; true when it is there */
	bool steer(Action &a);
	/** Replaces a kPadChar / kTouchChar / kMenuTap by its presses, now that the state is known */
	void expand(const Action &a);
	/** An arrow key by touch: two fingers turn the car, a finger on the on-screen arrows walks */
	void touchArrow(int scan, bool down);
	void orbitStep();
	void orbitGrip(bool down);

	Device _device = kDeviceMouse;
	int _touchFingers = 0;     ///< fingers the commands hold down
	float _touchX = 0, _touchY = 0;
	int _menuSel = -1;         ///< touch: the pause menu item "key up/down" chose
	float _stickX = 0, _stickY = 0;
	int _arrowMode[4] = { 0, 0, 0, 0 }; ///< touch, per arrow: 0 nothing, 1 turning, 2 walking, 3 sent as a key
	float _orbitDX = 0, _orbitDY = 0;  ///< pixels per frame of the turning fingers
	float _orbitOffX = 0, _orbitOffY = 0;
	Point _orbitCentre;
	bool _orbiting = false;

	void campaignStep();
	/** Clicks the first button of an open message box or job dialog */
	bool campaignDialogs();
	/** One operation on the car of the current job; false when the job cannot be finished */
	bool solveStep(Job &job);
	bool buyPart(Job &job, const PartDef *pd);
	void campaignEnd(const char *why);

	std::vector<std::string> _lines;
	uint _pc = 0;
	uint32 _waitUntil = 0;
	std::vector<Action> _queue;

	bool _campaign = false;
	bool _inStep = false;       ///< a campaign step runs (a modal loop inside it only gets the dialogs answered)
	bool _noMoreJobs = false;
	int _noMoreSkill = -1;
	uint32 _idleSince = 0;      ///< no job since then (the skill check runs every 2 s)
	uint32 _campaignNext = 0;
	uint32 _completeSince = 0;
	int _campaignJob = -1;
	int _campaignOps = 0;
	std::string _lastDialog;
};

} // End of namespace Gearhead

#endif // GEARHEAD_AUTOSCRIPT_H
