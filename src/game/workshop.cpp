// SPDX-License-Identifier: GPL-3.0-or-later

#include "game/auction.h"
#include "game/base.h"
#include "game/car.h"
#include "game/carlot.h"
#include "game/catalog.h"
#include "game/console.h"
#include "game/gearhead.h"
#include "game/gfx.h"
#include "game/input.h"
#include "game/jobengine.h"
#include "game/jobs.h"
#include "game/junkyard.h"
#include "game/mechanic.h"
#include "game/paint.h"
#include "game/resources.h"
#include "game/signin.h"
#include "game/snapshot.h"
#include "game/sound.h"
#include "game/workshop.h"

namespace Gearhead {

/** Button_initFromScreens with the three workshop sheets */
static void initFromWorkshopSheets(ImageButton &b, const Rect &r) {
	Resources *res = g_engine->_res;
	b.setFromSheets(r, *res->getImage("WorkShopUP.tga"), *res->getImage("WorkShopDN.tga"), *res->getImage("WorkShop.tga"));
}

// ---------------------------------------------------------------- Tool

void Tool::setCursor(const std::string &image) {
	_cursor = g_engine->_res->getImage(image);
}

// ---------------------------------------------------------------- WorkShopBackdrop

void WorkShopBackdrop::onRefresh() {
	// WorkShopBackdrop_onTick: the clock and the 3D view keep going
	g_engine->_mechanic->update();
	g_engine->_workShop->render();
}

// ---------------------------------------------------------------- RegionTabs

RegionTabs::RegionTabs() {
	setRect(2, 44, 508, 92);
	for (int i = 0; i < 4; i++) {
		_tabs[i]._tag = i;
		_tabs[i].setRadio(this, 1, makeCallback(this, &RegionTabs::onTab));
		_sounds[i] = nullptr;
	}
	// ModeTabs_ctor: child order BODY, RUNNING GEAR, ENGINE, COMPLETE
	addChild(&_tabs[2]);
	addChild(&_tabs[3]);
	addChild(&_tabs[1]);
	addChild(&_tabs[0]);
}

void RegionTabs::init() {
	static const Rect kRects[4] = {
		Rect(3, 46, 124, 76), Rect(139, 46, 229, 76), Rect(244, 46, 315, 76), Rect(330, 46, 504, 76)
	};
	static const char *const kSounds[4] = { "lock\\lock10.wav", "klunk\\klunk14.wav", "button\\button3.wav", "klunk\\klunk13.wav" };
	for (int i = 0; i < 4; i++) {
		initFromWorkshopSheets(_tabs[i], kRects[i]);
		_sounds[i] = g_engine->_snd->get(kSounds[i]);
		_tabs[i].setPressSound(_sounds[i]);
	}
}

void RegionTabs::updateStates() {
	const int region = g_engine->_workShop->_region;
	for (int i = 0; i < 4; i++)
		_tabs[i].setStateSilently(region == i ? Button::kStateDown : Button::kStateUp);
	const Job *job = g_engine->_mechanic->_job;
	if (job) {
		for (int i = 1; i < 4; i++)
			if (!job->legalModes[i])
				_tabs[i].setStateSilently(Button::kStateDisabled);
	}
}

void RegionTabs::onTab(Button *b) {
	g_engine->_workShop->setMode(b->_tag, true);
}

// ---------------------------------------------------------------- CarActionsPane

CarActionsPane::CarActionsPane() {
	setRect(518, 99, 638, 316);
	_showCondition.setOnPress(makeCallback(this, &CarActionsPane::onShowConditionPress));
	_showCondition.setOnRelease(makeCallback(this, &CarActionsPane::onShowConditionRelease));
	_putInLot.setOnClick(makeCallback(this, &CarActionsPane::onPutInLot));
	_catalog.setOnClick(makeCallback(this, &CarActionsPane::onCatalog));
	_auctionCar.setOnClick(makeCallback(this, &CarActionsPane::onAuctionCar));
	_getJob.setOnClick(makeCallback(this, &CarActionsPane::onGetJob));
	addChild(&_showCondition);
	addChild(&_catalog);
	addChild(&_auctionCar);
	addChild(&_putInLot);
	addChild(&_getJob);
}

void CarActionsPane::init() {
	initFromWorkshopSheets(_showCondition, Rect(522, 103, 640, 133));
	initFromWorkshopSheets(_putInLot, Rect(522, 147, 640, 177));
	initFromWorkshopSheets(_auctionCar, Rect(522, 235, 640, 265));
	initFromWorkshopSheets(_catalog, Rect(522, 279, 640, 309));
	initFromWorkshopSheets(_getJob, Rect(522, 191, 640, 221));
	SoundManager *snd = g_engine->_snd;
	_catalog.setSounds(snd->get("catalog\\catalog13.wav"), snd->get("button\\button10.wav"), nullptr);
	_showCondition.setSounds(nullptr, snd->get("misc\\condition1.wav"), snd->get("misc\\condition2.wav"));
}

void CarActionsPane::updateStates() {
	Mechanic *m = g_engine->_mechanic;
	_showCondition.setStateSilently(Button::kStateUp);
	_auctionCar.setStateSilently(Button::kStateUp);
	_catalog.setStateSilently(Button::kStateUp);
	_putInLot.setStateSilently(Button::kStateUp);
	_getJob.setStateSilently(Button::kStateUp);
	if (m->_id == kMechanicIdCarDev)
		_getJob.setStateSilently(Button::kStateDisabled);
	if (!m->_car) {
		_showCondition.setStateSilently(Button::kStateDisabled);
		_auctionCar.setStateSilently(Button::kStateDisabled);
		_catalog.setStateSilently(Button::kStateDisabled);
		_putInLot.setStateSilently(Button::kStateDisabled);
	} else if (m->_job) {
		_catalog.setStateSilently(Button::kStateUp);
		_auctionCar.setStateSilently(Button::kStateDisabled);
		_putInLot.setStateSilently(Button::kStateDisabled);
		_getJob.setStateSilently(Button::kStateDisabled);
	}
}

void CarActionsPane::onShowConditionPress(Button */*b*/) {
	// CarActions_showConditionPress
	Mechanic *m = g_engine->_mechanic;
	CarInstance *car = m->_car;
	if (!car)
		return;
	for (uint i = 0; i < car->_parts.size(); i++) {
		const Part *p = car->_parts[i];
		const int mi = p->def->meshIndex;
		if (!m->_job || m->_job->legalModes[clip(p->def->region, 0, 3)])
			car->setPartMaterial(p, conditionHighlight(p->condition));
		else if (mi >= 0 && mi < (int)car->_meshVisible.size())
			car->_meshVisible[mi] = false;
	}
	const std::vector<Mesh3D *> &meshes = car->model()->_meshes;
	for (uint i = 0; i < meshes.size(); i++) {
		if (meshes[i] && meshes[i]->isShell())
			car->_meshVisible[i] = false;
		if (i < car->_specVisible.size())
			car->_specVisible[i] = false;
	}
	WorkShopScreen *ws = g_engine->_workShop;
	ws->_carView.autoFrame();
	ws->_carView.setDirty(true);
}

void CarActionsPane::onShowConditionRelease(Button */*b*/) {
	// CarActions_showConditionRelease
	CarInstance *car = g_engine->_mechanic->_car;
	if (!car)
		return;
	WorkShopScreen *ws = g_engine->_workShop;
	for (uint i = 0; i < car->_parts.size(); i++)
		car->applyPartMaterials(car->_parts[i]);
	car->showRegion(ws->_region, true);
	ws->_carView.autoFrame();
	ws->_carView.setDirty(true);
}

void CarActionsPane::onPutInLot(Button */*b*/) {
	// CarActions_onPutCarInLot: the car stays in the lot list
	Mechanic *m = g_engine->_mechanic;
	if (!m->_car)
		return;
	g_engine->_workShop->forgetCar();
	m->_car = nullptr;
	g_engine->_carLot->activate();
}

void CarActionsPane::onGetJob(Button */*b*/) {
	// CarActions_onGetJob
	if (!g_engine->_mechanic->_job)
		g_engine->_jobEngine->offerJob();
}

void CarActionsPane::onAuctionCar(Button */*b*/) {
	// CarActions_onAuctionCar
	Mechanic *m = g_engine->_mechanic;
	if (!m->_car)
		return;
	if (g_engine->_msgBox->ask("Auction Car", "You are about to auction your car. Once it's on the block, the only way to get it back "
	                           "is to bid on it. Do you want to continue?", kDlgButtonOk, kDlgButtonCancel))
		g_engine->_auction->activate(AuctionScreen::kModeSell);
}

void CarActionsPane::onCatalog(Button */*b*/) {
	// CarActions_onCatalog
	g_engine->_catalog->activate();
}

// ---------------------------------------------------------------- NavPane

NavPane::NavPane() {
	setRect(0, 0, 640, 480);
	_auction.setOnClick(makeCallback(this, &NavPane::onAuction));
	_carLot.setOnClick(makeCallback(this, &NavPane::onCarLot));
	_junkYard.setOnClick(makeCallback(this, &NavPane::onJunkYard));
	_exit.setOnClick(makeCallback(this, &NavPane::onExit));
	addChild(&_auction);
	addChild(&_carLot);
	addChild(&_junkYard);
	addChild(&_exit);
}

void NavPane::init() {
	initFromWorkshopSheets(_carLot, Rect(522, 328, 640, 358));
	initFromWorkshopSheets(_junkYard, Rect(522, 372, 640, 402));
	initFromWorkshopSheets(_auction, Rect(522, 416, 640, 446));
	initFromWorkshopSheets(_exit, Rect(591, 456, 640, 477));
}

void NavPane::updateStates() {
	Mechanic *m = g_engine->_mechanic;
	_carLot.setStateSilently(Button::kStateUp);
	_junkYard.setStateSilently(Button::kStateUp);
	_auction.setStateSilently(Button::kStateUp);
	if (!m->_car)
		_junkYard.setStateSilently(Button::kStateDisabled);
	if (m->_job) {
		_carLot.setStateSilently(Button::kStateDisabled);
		_auction.setStateSilently(Button::kStateDisabled);
	}
}

void NavPane::onAuction(Button */*b*/) {
	// Nav_onAuction
	Mechanic *m = g_engine->_mechanic;
	if (m->_job)
		return;
	if (m->numCars() >= kMaxLotCars) {
		m->msgCarLotFull();
		return;
	}
	g_engine->_auction->activate(AuctionScreen::kModeBuy);
}

void NavPane::onCarLot(Button */*b*/) {
	if (!g_engine->_mechanic->_job)
		g_engine->_carLot->activate();
}

void NavPane::onJunkYard(Button */*b*/) {
	g_engine->_junkYard->activate();
}

void NavPane::onExit(Button */*b*/) {
	// Nav_onExit
	bool save = true;
	if (g_engine->_mechanic->_job) {
		if (!g_engine->_msgBox->ask("Job Active", "If you leave now, you'll have to restart this job when you return!",
		                            kDlgButtonOk, kDlgButtonCancel))
			return;
		save = false;
		g_engine->_jobEngine->endJob(false, true);
	}
	g_engine->_signIn->activate(save);
}

// ---------------------------------------------------------------- EnginePane

EnginePane::EnginePane() : _savedRoot(nullptr), _startTime(0), _lastUpdate(0), _holdMs(500), _active(false) {
	setRect(0, 0, 640, 480);
}

void EnginePane::initChildren() {
	WorkShopScreen *ws = g_engine->_workShop;
	addChild(&ws->_backdrop);
	addChild(&ws->_carView);
	addChild(&ws->_toolPalette);
	addChild(&ws->_tabs);
	addChild(&ws->_actions._showCondition);
}

void EnginePane::start() {
	CarInstance *car = g_engine->_mechanic->_car;
	if (!car || car->isFalseStarting() || car->isRunning())
		return;
	Input *in = g_engine->_input;
	_savedRoot = in->root();
	in->setRoot(this);
	_active = true;
	car->tryStart();
	if (!car->isFalseStarting() && !car->isRunning())
		end();
	_startTime = g_engine->gameTimeMs();
}

void EnginePane::onButtonRelease() {
	if (_active && g_engine->gameTimeMs() <= _startTime + _holdMs)
		end();
}

void EnginePane::end() {
	if (!_active)
		return;
	_active = false;
	Input *in = g_engine->_input;
	in->setRoot(_savedRoot);
	in->releaseCapture();
	if (g_engine->_mechanic->_car)
		g_engine->_mechanic->_car->stopEngine();
}

void EnginePane::onRefresh() {
	WorkShopScreen *ws = g_engine->_workShop;
	const uint32 now = g_engine->gameTimeMs();
	if (_lastUpdate + 10 < now) {
		_lastUpdate = now;
		CarInstance *car = g_engine->_mechanic->_car;
		if (!car || !car->updateEngine())
			end();
		ws->_carView.setDirty(true);
	}
	ws->_backdrop.onRefresh();
}

// ---------------------------------------------------------------- ToolPalette

ToolPalette::ToolPalette() : _paintPane(new PaintPane()), _background(nullptr), _modelInPhotoUp(nullptr) {
	setRect(385, 81, 508, 361);
	_airRatchet.setRadio(this, 1, makeCallback(this, &ToolPalette::onAirRatchet));
	_bodyPaint.setRadio(this, 1, makeCallback(this, &ToolPalette::onBodyPaint));
	_camera.setRadio(this, 1, makeCallback(this, &ToolPalette::onCameraTool));
	_modelInPhoto.setOnPress(makeCallback(this, &ToolPalette::onModelInPhoto));
	_startEngine.setOnPress(makeCallback(this, &ToolPalette::onEngineDown));
	_startEngine.setOnRelease(makeCallback(this, &ToolPalette::onEngineUp));
}

ToolPalette::~ToolPalette() {
	// The button owns its images: the up image may be the down one while Model in Photo is on
	if (_modelInPhotoUp)
		_modelInPhoto.setImage(0, _modelInPhotoUp);
	delete _paintPane;
	delete _background;
}

void ToolPalette::init() {
	Resources *res = g_engine->_res;
	initFromWorkshopSheets(_airRatchet, Rect(401, 97, 490, 161));
	initFromWorkshopSheets(_bodyPaint, Rect(401, 165, 490, 229));
	initFromWorkshopSheets(_startEngine, Rect(401, 290, 490, 354));
	_camera.setImages(res->getImage("Overlays\\CameraUP.tga"), res->getImage("Overlays\\CameraDN.tga"),
	                  res->getImage("Overlays\\CameraUP.tga"));
	_camera.setPos(401, 165);
	initFromWorkshopSheets(_modelInPhoto, Rect(400, 236, 496, 273));
	_modelInPhotoUp = _modelInPhoto.image(0);
	const Surface *ws = res->getImage("WorkShop.tga");
	_background = new Surface(_rect.width(), _rect.height(), ws->format);
	_background->simpleBlitFrom(*ws, _rect, Point(0, 0));
	_startEngine.setPressSound(nullptr);
	Sound *cond2 = g_engine->_snd->get("misc\\condition2.wav");
	_airRatchet.setPressSound(cond2);
	_camera.setPressSound(cond2);
	_bodyPaint.setPressSound(cond2);
	_engine.initChildren();
	_paintPane->init();
}

static bool hasModelMesh(const CarModel *model) {
	for (uint i = 0; i < model->_meshes.size(); i++)
		if (model->_meshes[i] && equalsIgnoreCase(model->_meshes[i]->name, "model"))
			return true;
	return false;
}

void ToolPalette::onRefresh() {
	WorkShopScreen *ws = g_engine->_workShop;
	Mechanic *m = g_engine->_mechanic;
	g_engine->_gfx->blit(kPageBoth, *_background, _rect.left, _rect.top);
	const bool sprayCan = ws->tool() == ws->_sprayCan;
	const bool camera = ws->tool() == ws->_cameraTool;
	clearChildren();
	_airRatchet.setStateSilently(Button::kStateUp);
	if (!m->_car)
		return;
	if (!m->_job) {
		switch (ws->_region) {
		case 0:
			addChild(&_airRatchet);
			addChild(&_camera);
			if (hasModelMesh(m->_car->model())) {
				addChild(&_modelInPhoto);
				_modelInPhoto.setStateSilently(ws->_modelInPhoto ? Button::kStateDown : Button::kStateUp);
			}
			addChild(&_startEngine);
			if (!camera) {
				ws->setTool(&ws->_airRatchet);
				_airRatchet.setStateSilently(Button::kStateDown);
				_camera.setStateSilently(Button::kStateUp);
				_modelInPhoto.setStateSilently(Button::kStateDisabled);
			}
			break;
		case 1:
			addChild(&_airRatchet);
			addChild(&_startEngine);
			ws->setTool(&ws->_airRatchet);
			_airRatchet.setStateSilently(Button::kStateDown);
			break;
		case 2:
			addChild(&_bodyPaint);
			addChild(&_airRatchet);
			if (sprayCan)
				addChild(_paintPane);
			if (!sprayCan) {
				ws->setTool(&ws->_airRatchet);
				_airRatchet.setStateSilently(Button::kStateDown);
				_bodyPaint.setStateSilently(Button::kStateUp);
			}
			break;
		case 3:
			addChild(&_airRatchet);
			ws->setTool(&ws->_airRatchet);
			_airRatchet.setStateSilently(Button::kStateDown);
			break;
		default:
			break;
		}
	} else {
		addChild(&_airRatchet);
		ws->setTool(&ws->_airRatchet);
		_airRatchet.setStateSilently(Button::kStateDown);
		if (ws->_region == 0 || ws->_region == 1)
			addChild(&_startEngine);
	}
}

void ToolPalette::onAirRatchet(Button */*b*/) {
	WorkShopScreen *ws = g_engine->_workShop;
	if (!g_engine->_mechanic->_car)
		return;
	ws->setTool(&ws->_airRatchet);
	if (ws->_region == 2) {
		// ToolPalette_onAirRatchet: the paint pane goes away
		_paintPane->disable();
		_paintPane->refresh();
		removeChild(_paintPane);
	} else if (ws->_region == 0) {
		_modelInPhoto.setState(Button::kStateDisabled);
	}
}

void ToolPalette::onBodyPaint(Button */*b*/) {
	// ToolPalette_onBodyPaint
	WorkShopScreen *ws = g_engine->_workShop;
	if (!g_engine->_mechanic->_car)
		return;
	ws->setTool(ws->_sprayCan);
	_paintPane->enable();
	_paintPane->refresh();
	removeChild(_paintPane);
	addChild(_paintPane);
}

void ToolPalette::onCameraTool(Button */*b*/) {
	// ToolPalette_onCamera: Model in Photo is enabled when the model has one
	WorkShopScreen *ws = g_engine->_workShop;
	Mechanic *m = g_engine->_mechanic;
	if (!m->_car)
		return;
	ws->setTool(ws->_cameraTool);
	if (hasModelMesh(m->_car->model()))
		_modelInPhoto.setState(Button::kStateUp);
}

void ToolPalette::onModelInPhoto(Button */*b*/) {
	// ToolPalette_onModelInPhoto: while on, the button shows its down image when up
	WorkShopScreen *ws = g_engine->_workShop;
	ws->_modelInPhoto = !ws->_modelInPhoto;
	_modelInPhoto.setImage(0, ws->_modelInPhoto ? _modelInPhoto.image(1) : _modelInPhotoUp);
}

void ToolPalette::onEngineDown(Button */*b*/) {
	if (g_engine->_mechanic->_car)
		_engine.start();
}

void ToolPalette::onEngineUp(Button */*b*/) {
	if (g_engine->_mechanic->_car)
		_engine.onButtonRelease();
}

// ---------------------------------------------------------------- WorkShopScreen

WorkShopScreen::WorkShopScreen() : _sprayCan(new SprayCan()), _cameraTool(new CameraTool()),
	_decalBrowser(new DecalBrowser()), _region(0), _modelInPhoto(false),
	_background(nullptr), _tool(nullptr), _lastJobTick(0), _toolCursor(false), _loaded(false) {
	setRect(0, 0, 640, 480);
	_partInfo.setRect(Rect(85, 345, 385, 369));
	// WorkShop_ctor: child order
	addChild(&_bin);
	addChild(&_carView);
	addChild(&_tabs);
	addChild(&_actions);
	addChild(&_nav);
	addChild(&_toolPalette);
}

WorkShopScreen::~WorkShopScreen() {
	delete _decalBrowser;
	delete _cameraTool;
	delete _sprayCan;
}

void WorkShopScreen::init() {
	if (_loaded)
		return;
	_loaded = true;
	_background = g_engine->_res->getImage("WorkShop.tga");
	_bin.init();
	_tabs.init();
	_actions.init();
	_nav.init();
	_toolPalette.init();
	_airRatchet.init();
	_sprayCan->init();
	_cameraTool->init();
	// (the Decal Browser runs its init() when it is first opened)
}

void WorkShopScreen::setTool(Tool *tool) {
	_tool = tool;
	updateToolCursor(g_engine->_input->mouse());
}

void WorkShopScreen::showToolCursor(bool show) {
	if (show == _toolCursor)
		return;
	_toolCursor = show;
	if (show) {
		updateToolCursor(g_engine->_input->mouse());
		return;
	}
	g_engine->_gfx->setCursor(g_engine->_pointer, 0, 0);
}

void WorkShopScreen::updateToolCursor(const Point &mouse) {
	if (!_toolCursor)
		return;
	// A decal picked in the Decal Browser is dragged with the pointer whatever the tool (Pointer_startDrag)
	Surface *img;
	Point hot;
	if (_sprayCan->ghostCursor(mouse, img, hot)) {
		g_engine->_gfx->setCursor(img, hot.x, hot.y);
		return;
	}
	g_engine->_gfx->setCursor(_tool && _tool->_cursor ? _tool->_cursor : g_engine->_pointer, 0, 0);
}

void WorkShopScreen::forgetCar() {
	_airRatchet.clearHover();
	_carView.setCar(nullptr);
	_carView.clearFocus();
	_bin.clear();
	_sprayCan->forgetGrid();
}

void WorkShopScreen::forgetMechanic() {
	if (!_loaded)
		return;
	forgetCar();
	// The decal held by the pointer and the browser's "Last Used" are the mechanic's own copies
	_sprayCan->clearDecal();
	_decalBrowser->forgetDecals();
	updateToolCursor(g_engine->_input->mouse());
}

void WorkShopScreen::drawPartInfo(const std::string &text) {
	_partInfo.draw(g_engine->_fonts[kFontStandard], text, kAlignStart, kAlignStart, kKeyDefault, kPageFront);
}

void WorkShopScreen::clearPartInfo() {
	g_engine->_gfx->restoreFromBack(_partInfo.rect());
}

void WorkShopScreen::activate() {
	init();
	debugC(1, kDebugGame, "Setting WorkShop Active..");
	g_engine->_jukebox->stopTrack(); // the workshop has no music
	Mechanic *m = g_engine->_mechanic;
	Gfx *gfx = g_engine->_gfx;
	gfx->blit(kPageBoth, *_background, 0, 0);
	m->drawName();
	m->drawCash();
	g_engine->_input->activateScreen(this);
	showToolCursor(false);
	// Another car than the one left here (the Car Lot, an auction): the part under the pointer was the old one's
	if (_carView.car() != m->_car)
		_airRatchet.clearHover();
	_carView.setCar(m->_car);
	if (!m->_car)
		_bin.clear();
	setMode(_region, false);
	_actions.updateStates();
	_nav.updateStates();
	refresh();
	debugC(1, kDebugGame, "..WorkShop Set Active.");
}

bool WorkShopScreen::setMode(int region, bool redrawTools) {
	Mechanic *m = g_engine->_mechanic;
	// Service Pack 1 checks the job's modes for COMPLETE only (the tabs of the others stay hidden,
	// but dragging a part, the impact wrench and coming back to the workshop may switch to them)
	const bool checked = region == 0 || !g_engine->versionAtLeast(kVersionSP1);
	if (m->_job && checked && !m->_job->legalModes[clip(region, 0, 3)])
		return false;
	_region = region;
	if (!m->_car)
		return false;
	m->updateCurrentCar(region);
	_bin.refill();
	_carView.autoFrame();
	_tabs.updateStates();
	_tabs.refresh();
	if (region >= 1 && region <= 3 && !_tabs._sounds[region]->isPlaying())
		_tabs._sounds[region]->play();
	if (redrawTools)
		_toolPalette.refresh();
	return true;
}

void WorkShopScreen::render() {
	const Point &mouse = g_engine->_input->mouse();
	if (_carView.isDirty() || _bin._list.listDirty()) {
		_carView.setDirty(false);
		if (_bin._list.listDirty()) {
			_bin._list.setListDirty(false);
			_bin.render();
		}
		_carView.draw();
	}
	// The pointer left the view: one more hover and a button release so the tool unhighlights
	if (_carView._mouseOver && !_carView.contains(mouse)) {
		_carView.setDirty(true);
		_carView.onHover(mouse);
		_carView.onLUp(mouse);
		_carView._mouseOver = false;
		showToolCursor(false);
	}
	if (_bin._list._hover && !_bin._list.contains(mouse)) {
		_bin._list._hover = false;
		_bin._list.setListDirty(true);
	}
}

void WorkShopScreen::onKeyDown(int key) {
	_carView.onArrowKey(key, g_engine->frameDelta());
	_carView.setDirty(true);
}

void WorkShopScreen::onRefresh() {
	Mechanic *m = g_engine->_mechanic;
	m->update();
	render();
	const uint32 now = g_engine->gameTimeMs();
	if (m->_id != kMechanicIdCarDev && now > 2000 && now - _lastJobTick > 1000) {
		_lastJobTick = now;
		// Service Pack 1: 'S' + 'Q' repair what can be repaired in the current mode; the key table is
		// indexed by scan code, so the keys are Delete (Num .) and Page Down (Num 3)
		Input *in = g_engine->_input;
		if (g_engine->versionAtLeast(kVersionSP1) && in->isKeyDown(kScanDelete) && in->isKeyDown(kScanPageDown)) {
			m->repairAll(_region);
			_carView.setDirty(true);
		}
		g_engine->_jobEngine->update();
	}
}

// ---------------------------------------------------------------- test helper

void WorkShopScreen::debugDump(const std::string &what) {
	CarInstance *car = g_engine->_mechanic ? g_engine->_mechanic->_car : nullptr;
	if (what == "bin") {
		for (uint i = 0; i < _bin._list.children().size(); i++) {
			const PartButton *b = (const PartButton *)_bin._list.children()[i];
			if (b->_part)
				dumpLine("dump bin %d: %s cond %d at %d %d", i, b->_part->def->name.c_str(), b->_part->condition,
				      (b->rect().left + b->rect().right) / 2, (b->rect().top + b->rect().bottom) / 2);
		}
		return;
	}
	if (what == "view") {
		const Vec3 &a = _carView.angles();
		dumpLine("dump view angles %.3f %.3f %.3f dist %.2f", a.x, a.y, a.z, _carView.dist());
		return;
	}
	if (what == "spray") {
		_sprayCan->debugDump();
		return;
	}
	if (!car)
		return;
	if (what == "bolts") {
		_airRatchet.debugDumpBolts();
		return;
	}
	for (uint i = 0; i < car->_parts.size(); i++) {
		const Part *p = car->_parts[i];
		Point sp;
		if (debugPartScreenPos(p->def->id, sp))
			dumpLine("dump part %d '%s' region %d cond %d at %d %d", p->def->id, p->def->name.c_str(), p->def->region,
			      p->condition, sp.x, sp.y);
		else if (p->def->meshIndex >= 0 && car->_meshVisible[p->def->meshIndex])
			dumpLine("dump part %d '%s' region %d cond %d not clickable", p->def->id, p->def->name.c_str(), p->def->region, p->condition);
	}
}

bool WorkShopScreen::debugPartScreenPos(int id, Point &out) {
	CarInstance *car = g_engine->_mechanic ? g_engine->_mechanic->_car : nullptr;
	const Part *p = car ? car->findPart(id) : nullptr;
	if (!p)
		return false;
	const std::vector<Mesh3D *> &meshes = car->model()->_meshes;
	const int mi = p->def->meshIndex;
	if (mi < 0 || mi >= (int)meshes.size() || !meshes[mi] || !car->_meshVisible[mi])
		return false;
	const Mesh3D *m = meshes[mi];
	for (uint k = 0; k < m->polys.size(); k++) {
		const MeshPoly &poly = m->polys[k];
		const Vec3 c = (m->local.transformPoint(m->vertices[poly.v[0]].pos) + m->local.transformPoint(m->vertices[poly.v[1]].pos) +
		                m->local.transformPoint(m->vertices[poly.v[2]].pos)) * (1.0f / 3.0f);
		Point sp;
		if (!_carView.project(c, sp) || !_carView.contains(sp))
			continue;
		Vec3 o, d;
		_carView.pickRay(sp, o, d);
		if (_carView.pick(o, d, false).mesh == mi) {
			out = sp;
			return true;
		}
	}
	return false;
}

} // End of namespace Gearhead
