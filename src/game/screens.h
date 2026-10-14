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
	void init();
	void show();
	void onKeyDown(int key) override;

private:
	void onBack(Button *b);
	void back();

	Graphics::ManagedSurface *_background;
	ImageButton _back;
};

} // End of namespace Gearhead

#endif // GEARHEAD_SCREENS_H
