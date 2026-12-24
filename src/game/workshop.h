// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_WORKSHOP_H
#define GEARHEAD_WORKSHOP_H

#include "game/cardata.h"
#include "game/carview.h"
#include "game/partsbin.h"
#include "game/ui.h"

namespace Gearhead {

class CameraTool;
class DecalBrowser;
class PaintPane;
class Renderer3D;
class Sound;
class SprayCan;
struct Part;

/** Workshop tool (Tool): the car view forwards its mouse events to the current tool */
class Tool {
public:
	Tool() : _cursor(nullptr) {}
	virtual ~Tool() {}
	virtual void onHover(const Point &/*p*/) {}
	virtual void onLeftDown(const Point &/*p*/) {}
	virtual void onLeftUp(const Point &/*p*/) {}
	virtual void onLeftHeld(const Point &/*p*/) {}
	/** Widget::onLCancel */
	virtual void onLeftCancel() {}
	virtual void onRightDown(const Point &/*p*/) {}

	/** Tool_setCursor */
	void setCursor(const std::string &image);
	Surface *_cursor;
};

class AirRatchet;

/** "Air Ratchet Tool" (AirRatchetDialog): Frame.tga at (390,95) with a Cancel button */
class AirRatchetDialog : public Dialog {
public:
	AirRatchetDialog(AirRatchet *owner);
	/** AirRatchetDialog_init */
	void init();

	ImageButton _cancel;

private:
	void onCancel(Button *b);
	AirRatchet *_owner;
};

/**
 * The Air Ratchet (AirRatchet, WorkShop+0xc558): pick a part,
 * click every bolt to take it off, or drag a part from the bin onto the car
 * and click every bolt to put it on.
 */
class AirRatchet : public Tool {
public:
	enum Mode {
		kModeIdle = 0,
		kModeRemoving = 1,
		kModeAttaching = 2
	};

	AirRatchet();
	~AirRatchet() override;

	/** AirRatchet_init */
	void init();

	void onHover(const Point &p) override;
	void onLeftDown(const Point &p) override;
	void onLeftUp(const Point &p) override;

	/** AirRatchet_beginRemove */
	void beginRemove(Part *part);
	/** AirRatchet_beginAttach */
	void beginAttach(Part *part);
	/** AirRatchetDialog_onCancel */
	void cancel();
	/** AirRatchet_clearHover: the car is going away */
	void clearHover() { _hovered = _prevHovered = nullptr; }

	/** Bolt cubes and arrows, drawn with the car */
	void render3D(Renderer3D &r3d) const;
	/** Nearest visible bolt cube hit by the ray (exact cube), -1 if none */
	int pickBoltCube(const Vec3 &origin, const Vec3 &dir, float &t) const;
	/** Test helper: the screen positions of the clickable bolts */
	void debugDumpBolts() const;
	bool debugBoltScreenPos(int i, Point &out) const;

	AirRatchetDialog _dialog;
	int _mode;

private:
	struct Bolt {
		Vec3 pos;
		bool visible = false;
		float arrowSize = 0.0f;
		Material3D material;
	};

	Part *pickPart(const Point &p) const;
	/** AirRatchet_pickBoltObject */
	int pickBolt(const Point &p) const;
	/** AirRatchet_findBoltUnderCursor */
	int findBoltUnderCursor(const Point &p) const;
	/** AirRatchet_setupBolts */
	void setupBolts(const Part *part);
	/** AirRatchet_hideBolts */
	void hideBolts();
	/** AirRatchet_onHoverOverview */
	void onHoverOverview(const Point &p);
	/** AirRatchet_afterPartChange */
	void afterPartChange();

	Part *_hovered;      ///< +0x15c
	Part *_prevHovered;  ///< +0x160
	int _remaining;      ///< +0x158
	Bolt _bolts[16];
	int _arrowCount;
	Mesh3D _cube;
	Texture3D _arrowTexture;
	Material3D _arrowMaterial;
	Sound *_tighten, *_loosen, *_attachStart, *_removeStart, *_miss;
};

/** g_WorkShopBackdrop: full-screen; its hover and tick keep the workshop drawn under modal panes */
class WorkShopBackdrop : public Widget {
public:
	WorkShopBackdrop() { setRect(0, 0, 640, 480); }
	void onHover(const Point &/*p*/) override { onRefresh(); }
	void onRefresh() override;
};

/** COMPLETE / ENGINE / BODY / RUNNING GEAR (ModeTabs): a radio group */
class RegionTabs : public Pane {
public:
	RegionTabs();
	void init();
	/** ModeTabs_updateStates */
	void updateStates();

	ImageButton _tabs[4];
	Sound *_sounds[4];

private:
	void onTab(Button *b);
};

/** Show Condition, Put Car In Lot, Get A Job, Auction Car, Catalog (CarActionsPane) */
class CarActionsPane : public Pane {
public:
	CarActionsPane();
	void init();
	/** CarActionsPane_updateStates */
	void updateStates();

	ImageButton _showCondition, _putInLot, _catalog, _auctionCar, _getJob;

private:
	void onShowConditionPress(Button *b);
	void onShowConditionRelease(Button *b);
	void onPutInLot(Button *b);
	void onGetJob(Button *b);
	void onAuctionCar(Button *b);
	void onCatalog(Button *b);
};

/** Go To Car Lot / JunkYard / Auction, Exit (NavPane) */
class NavPane : public Pane {
public:
	NavPane();
	void init();
	/** NavPane_updateStates */
	void updateStates();

	ImageButton _auction, _carLot, _junkYard, _exit;

private:
	void onAuction(Button *b);
	void onCarLot(Button *b);
	void onJunkYard(Button *b);
	void onExit(Button *b);
};

/** The running engine (EnginePane, WorkShop+0x1264): a modal root while the start sound plays */
class EnginePane : public Pane {
public:
	EnginePane();
	/** EnginePane_initChildren */
	void initChildren();
	/** EnginePane_start */
	void start();
	/** EnginePane_onButtonRelease */
	void onButtonRelease();
	/** EnginePane_end */
	void end();
	/** EnginePane_onRefresh */
	void onRefresh() override;

private:
	Widget *_savedRoot;
	uint32 _startTime;
	uint32 _lastUpdate;
	uint32 _holdMs;
	bool _active;
};

/** Air Ratchet / Body Paint / Camera / Model in Photo / Start Engine (ToolPalette) */
class ToolPalette : public Pane {
public:
	ToolPalette();
	~ToolPalette() override;
	void init();
	/** ToolPalette_refresh: rebuilds the visible buttons on every refresh */
	void onRefresh() override;

	ImageButton _airRatchet, _bodyPaint, _camera, _modelInPhoto, _startEngine;
	EnginePane _engine;
	PaintPane *_paintPane; ///< +0x34 of the palette (WorkShop+0xf98), owned

private:
	void onAirRatchet(Button *b);
	void onBodyPaint(Button *b);
	void onCameraTool(Button *b);
	void onModelInPhoto(Button *b);
	void onEngineDown(Button *b);
	void onEngineUp(Button *b);

	Surface *_background;
	Surface *_modelInPhotoUp; ///< WorkShop+0x11a4: the button's own up image
};

/**
 * The workshop (WorkShop, workshop.cpp): the car view, the
 * parts bin, the region tabs, the tools and the menus.
 */
class WorkShopScreen : public Pane {
public:
	WorkShopScreen();
	~WorkShopScreen() override;
	/** WorkShop_init, done by the first activate() (the original's start-up does it) */
	void init();
	/** WorkShop_setActive */
	void activate();
	/** WorkShop_setMode: false if the job forbids the region (or there is no car) */
	bool setMode(int region, bool redrawTools);
	/** WorkShop_render */
	void render();
	/** WorkShop_setTool */
	void setTool(Tool *tool);
	Tool *tool() const { return _tool; }
	/** The cursor shows the tool while the pointer is over the view */
	void showToolCursor(bool show);
	/** The tool cursor for the pointer position (the Spray Can's decal ghost follows the pointer) */
	void updateToolCursor(const Point &mouse);
	/** The current car is about to be destroyed */
	void forgetCar();
	/** The mechanic is about to be destroyed or read again, with its cars, parts and decals */
	void forgetMechanic();
	/** g_PartInfoBox: name of the hovered part */
	void drawPartInfo(const std::string &text);
	void clearPartInfo();
	/** Test helper (autoscript "dump parts|bolts|bin"): screen positions in the log */
	void debugDump(const std::string &what);
	/** Test helper: a screen point whose pick ray hits the installed part @p id */
	bool debugPartScreenPos(int id, Point &out);

	/** WorkShop_onKeyHeld */
	void onKeyDown(int key) override;
	/** WorkShop_onTick, also run by the refresh event */
	void onRefresh() override;

	CarView _carView;
	PartsBin _bin;
	RegionTabs _tabs;
	CarActionsPane _actions;
	NavPane _nav;
	ToolPalette _toolPalette;
	WorkShopBackdrop _backdrop;
	AirRatchet _airRatchet;
	SprayCan *_sprayCan;          ///< +0x18f0 (owned)
	CameraTool *_cameraTool;      ///< +0xc700 (owned)
	DecalBrowser *_decalBrowser;  ///< +0x12a8 (owned)
	int _region;          ///< +0x18dc: 0 COMPLETE, 1 ENGINE, 2 BODY, 3 RUNNING GEAR
	bool _modelInPhoto;   ///< +0xc72c

private:
	Surface *_background;
	Tool *_tool;
	TextBox _partInfo;
	uint32 _lastJobTick;  ///< g_WorkShopLastJobTick
	bool _toolCursor;
	bool _loaded;         ///< init() done
};

} // End of namespace Gearhead

#endif // GEARHEAD_WORKSHOP_H
