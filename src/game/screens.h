// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_SCREENS_H
#define GEARHEAD_SCREENS_H

#include "game/ui.h"

namespace Gearhead {

/** Name and cash shown on every game screen (Mechanic HUD, main_video §5.2) */
void drawMechanicHud();

/** Credits: full-screen image, a back button, Esc returns to the sign-in screen */
class CreditsScreen : public Pane {
public:
	CreditsScreen();
	/** Done by the first show() (the original's start-up does it) */
	void init();
	void show();
	void onKeyDown(int key) override;
	/** For the automation script (touch: Esc is this button) */
	const Widget &backButton() const { return _back; }

private:
	void onBack(Button *b);
	void back();

	Surface *_background;
	ImageButton _back;
	bool _loaded; ///< init() done
};

} // End of namespace Gearhead

#endif // GEARHEAD_SCREENS_H
