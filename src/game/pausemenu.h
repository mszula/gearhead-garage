// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_PAUSEMENU_H
#define GEARHEAD_PAUSEMENU_H

#include "game/base.h"

namespace Gearhead {

/**
 * The pause menu (F10; not in the original): the mechanic save slots, display
 * and sound settings, "Fix original bugs" and quitting. It runs as a modal loop
 * over the current screen while the game clock stands still, drawn in the
 * style of the game's dialogs. Input comes through Input, so the automation
 * script can drive it too.
 */
class PauseMenu {
public:
	PauseMenu();
	~PauseMenu();

	void init();
	/** Opens the menu and returns when it is closed */
	void run() { run(kPageMain); }
	/** The port's request for a tip (SupportNote), in the same window */
	void runSupportNote() { run(kPageSupport); }
	/**
	 * The port's word on a save that failed (GearheadEngine::askNotSaved()), in the same window: @p text and
	 * "OK"; or, with @p leave ("Quit without saving"), that answer or to stay. True when @p leave was chosen
	 */
	bool runNotSaved(const std::string &text, const std::string &leave = std::string());
	bool isOpen() const { return _open; }

	// For the automation script (touch: it taps the items)
	int selected() const { return _selected; }
	int itemCount() const { return (int)_items.size(); }
	bool onMainPage() const { return _page == kPageMain; }
	Rect itemRect(int index) const;

private:
	enum Page { kPageMain, kPageSave, kPageLoad, kPageGraphics, kPageSupport, kPageThanks, kPageQuitJob, kPageNotSaved };
	struct Item {
		std::string label;
		bool enabled;
		std::string why; ///< shown when a disabled item is chosen
		std::function<void()> action;
	};

	void run(Page page);
	void build();
	void buildGraphics();
	void buildSupport();
	/** Reads what the Save and Load pages show of the ten slots (files, so not every frame) */
	void readSlots();
	/** Height of the text above the items */
	int textHeight() const;
	void draw();
	void drawPanel(const Rect &r);
	void activate(int index);

	Surface *_frame;
	Surface _saved;
	Page _page;
	std::vector<Item> _items;
	int _selected;
	std::string _title, _status;
	std::vector<std::pair<std::string, int>> _text; ///< paragraphs above the items and the lines each may take
	Rect _panel;
	bool _open, _close;
	bool _graphicsChanged; ///< the 3D views are drawn again when the menu closes
	int _graphicsItem;     ///< "Graphics..." on the main page
	int _quitItem;         ///< "Quit game" there
	std::vector<std::string> _slots; ///< the mechanics on the Save and Load pages, "" = an empty slot
	uint32 _slotsRevision; ///< GearheadEngine::mechanicsRevision() when they were read
	std::string _notSaved, _leave; ///< runNotSaved()
	bool _left;
};

} // End of namespace Gearhead

#endif // GEARHEAD_PAUSEMENU_H
