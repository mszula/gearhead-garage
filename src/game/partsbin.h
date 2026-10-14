/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef GEARHEAD_PARTSBIN_H
#define GEARHEAD_PARTSBIN_H

#include "gearhead/math3d.h"
#include "gearhead/ui.h"

namespace Gearhead {

class CarModel;
class PartList;
class Renderer3D;
class Sound;
struct Part;
struct PartDef;

/** One cell of a part list (PartButton): a spinning 3D thumbnail and the name */
class PartButton : public Button {
public:
	PartButton();

	/** PartButton_update: hovered cells spin at 4 rad/s */
	void onHover(const Common::Point &p) override;
	/** PartButton_onClick (vslot 14): the list redraws */
	void onRefresh() override;

	/** PartButton_drawPart */
	void drawPart(Renderer3D &r3d);
	/** PartButton_drawPartData: the catalog's part, always perfect */
	void drawPartData(Renderer3D &r3d, const CarModel *model);
	/** PartButton_renderMesh */
	void renderMesh(Renderer3D &r3d, const CarModel *model, const PartDef *pd, int condition, float aspectMul);

	Part *_part;      ///< +0x48 (not owned)
	const PartDef *_def; ///< +0x4c PartData mode
	Mat4 _rotation;   ///< +0x50
	PartList *_owner; ///< +0x90
	bool _selected;   ///< +0x94
};

/**
 * Paged grid of parts (PartList, partlist.cpp): installed/bin/yard
 * parts ("Parts" mode) or the PartDatas of a model (the Catalog, "PartData" mode)
 */
class PartList : public Pane {
public:
	PartList();
	~PartList() override;

	/** PartList_layoutGrid: cell callbacks cbA (click) and cbB (press) */
	void layoutGrid(const Common::Rect &r, int cols, int rows, int gap, ButtonCallback *onClick, ButtonCallback *onPress);
	/** PartList_layoutTwoPages: right page, then the left one (whose cells come first), rows doubled */
	void layoutTwoPages(const Common::Rect &left, const Common::Rect &right, int cols, int rows, int gap, ButtonCallback *onClick,
	                    ButtonCallback *onPress);
	void clearItems() { _items.clear(); _defs.clear(); }
	void addPart(Part *p) { _items.push_back(p); }
	/** PartList_addPartData: PartData mode, the parts of @p model */
	void addPartData(const CarModel *model, const PartDef *pd) { _model = model; _defs.push_back(pd); }
	/** PartList_getPageFlags: bit 0 a next page, bit 1 a previous one */
	int pageFlags() const { return (_page < _lastPage ? 1 : 0) | (_page > 0 ? 2 : 0); }
	/** PartList_refresh */
	void refreshList();
	/** PartList_fillPage */
	void fillPage();
	/** PartList_nextPage / prevPage */
	bool nextPage();
	bool prevPage();
	/** PartList_selectByPartId */
	void selectByPartId(int id);
	void clearSelection();
	/** PartList_draw */
	void draw();

	bool listDirty() const { return isDirty(); }
	void setListDirty(bool d) { setDirty(d); }
	/** The callbacks shared by all cells (bin: press = drag; junkyard cart: click = return) */
	ButtonCallback *_onClick;
	ButtonCallback *_onPress;

	/** PartList_vslot11: the pointer is over the list */
	void onHover(const Common::Point &p) override { _hover = true; }

	bool _hover;              ///< +0x90
	bool _showPageNumber;     ///< +0x91
	TextBox _pageNumber;      ///< +0x94
	bool _dataMode;           ///< +0x70
	Vec3 _clearColour;        ///< +0x71, the cells' background

private:
	void onButtonPress(Button *b);
	void onButtonClick(Button *b);
	void drawConditionCorner(const PartButton &b);
	void drawButtonFrame(const PartButton &b);

	int itemCount() const { return _dataMode ? (int)_defs.size() : (int)_items.size(); }

	Common::Array<PartButton *> _buttons;
	Common::Array<Part *> _items;
	Common::Array<const PartDef *> _defs;
	const CarModel *_model;
	int _cols, _rows, _page, _lastPage;
};

/** The workshop's Parts Bin (PartsBin, rect (2,368)-(513,484)) */
class PartsBin : public Pane {
public:
	PartsBin();
	void init();
	/** PartsBin_refill: the bank's bin parts of the current region */
	void refill();
	void clear();
	void render() { _list.draw(); }
	void onRefresh() override { _list.setListDirty(true); }

	PartList _list;
	ImageButton _up, _down;
	Button _repair, _scrap;

private:
	/** PartsBin_onDragPart */
	void onDragPart(Button *b);
	void onScrollUp(Button *b);
	void onScrollDown(Button *b);
	void onRepairClick(Button *b);
	void onScrapClick(Button *b);
	/** Screen_dragImage: drag a screen area while the left button is held */
	Common::Point dragImage(const Common::Rect &r);

	Sound *_pageSound;
	Common::Rect _repairRect, _scrapRect;
};

} // End of namespace Gearhead

#endif // GEARHEAD_PARTSBIN_H
