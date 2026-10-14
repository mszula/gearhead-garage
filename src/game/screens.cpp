// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/debug.h"
#include "graphics/managed_surface.h"

#include "game/gearhead.h"
#include "game/gfx.h"
#include "game/input.h"
#include "game/mechanic.h"
#include "game/resources.h"
#include "game/screens.h"
#include "game/signin.h"
#include "game/sound.h"

namespace Gearhead {

void drawMechanicHud() {
	Mechanic *m = g_engine->_mechanic;
	if (!m)
		return;
	Gfx *gfx = g_engine->_gfx;
	g_engine->_fonts[kFontStandard].drawText(*gfx, m->_name, Common::Rect(335, 15, 454, 33),
	                                          kAlignCenter, kAlignCenter, kKeyDefault, kPageBoth);
	TextBox cash;
	cash.setRect(Common::Rect(515, 49, 635, 82));
	cash.draw(g_engine->_fonts[kFontCash], Common::String::format("$%4.2f", m->_cash),
	          kAlignEnd, kAlignCenter, kKeyDefault, kPageFront);
}

// ---------------------------------------------------------------- Credits

CreditsScreen::CreditsScreen() : _background(nullptr) {
}

void CreditsScreen::init() {
	Resources *res = g_engine->_res;
	setRect(0, 0, 640, 480);
	_background = res->getImage("CreditsUP.tga");
	_back.setFromSheets(Common::Rect(483, 445, 628, 475), *_background, *res->getImage("CreditsDN.tga"), *_background);
	_back.setOnClick(makeCallback(this, &CreditsScreen::onBack));
	addChild(&_back);
}

void CreditsScreen::show() {
	g_engine->_jukebox->playTrack(2);
	g_engine->_gfx->blit(kPageBoth, *_background, 0, 0);
	g_engine->_input->activateScreen(this);
	refresh();
}

void CreditsScreen::onKeyDown(int key) {
	if (key == kScanEsc)
		back();
}

void CreditsScreen::onBack(Button *b) {
	back();
}

void CreditsScreen::back() {
	g_engine->_signIn->activate(true);
}

} // End of namespace Gearhead
