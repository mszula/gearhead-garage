// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_CARLOT_H
#define GEARHEAD_CARLOT_H

#include "game/scene3ds.h"
#include "game/ui.h"
#include "game/walkabout.h"

namespace Gearhead {

class CarInstance;
class Sound;

enum {
	kLotSpots = 12
};

/** The 3D lot (LotPane, rect (83,97)-(548,385)) */
class LotPane : public Widget {
public:
	LotPane();
	~LotPane() override;

	/** LotPane_loadAssets */
	void init();
	/** LotPane_reset */
	void reset() { _lastSlot = -1; }
	/** LotPane_addCar: the next spot; nullptr keeps it empty */
	void addCar(CarInstance *car);
	/** LotPane_clear */
	void clear();
	/** LotPane_render */
	void render();

	CarInstance *hovered() const { return _hovered; }
	Walkabout _walk;

private:
	struct Slot {
		CarInstance *car = nullptr;
		std::vector<SceneObject> objects;          ///< car mesh clones + shadow
		std::vector<std::vector<const Material3D *> > materials;
		Mesh3D shadow;
		std::vector<const Material3D *> shadowMats;
	};
	/** LotPane_updateHover: the car nearest to the horizontal centre */
	void updateHover();

	Scene3DS _scene;
	SceneNode _spots[kLotSpots];
	int _numSpots;
	Slot _slots[kLotSpots];
	int _lastSlot;
	CarInstance *_hovered;
	int _arrowX;
	Texture3D _skyTexture;
	Material3D _skyMaterial;
	Material3D _shadowMaterial;
	Surface *_arrow;
};

/** The car lot (CarLot): pick one of up to 12 owned cars for the workshop */
class CarLotScreen : public Pane {
public:
	CarLotScreen();
	/** CarLot_loadAssets, done by the first activate() (the original's start-up does it) */
	void init();
	/** CarLot_setActive */
	void activate();

	/** CarLot_onLeftPress: take the centred car */
	void onLDown(const Point &p) override;
	/** CarLot_onKeyHeld */
	void onKeyDown(int key) override;
	/** CarLot_update */
	void onRefresh() override;

	// For the automation script (touch walks with the on-screen arrows)
	const Widget &walkButton(bool right) const { return right ? _right : _left; }
	const Walkabout &walk() const { return _lot._walk; }
	/** Draws the lot again (new graphics settings) */
	void redraw() { _lot.setDirty(true); }

private:
	void onBack(Button *b);
	void onLeftHeld(Button *b);
	void onRightHeld(Button *b);
	/** CarLot_updateAmbient */
	void updateAmbient();
	void stopSounds();
	/** CarLot_drawCarInfo */
	void drawCarInfo();

	Surface *_background;
	LotPane _lot;
	ImageButton _back, _left, _right;
	TextBox _number, _origCost, _repairTime, _repairCost;
	Sound *_field, *_crow1, *_crow2, *_depart;
	uint32 _activation;
	uint32 _lastDepart, _departDelay, _lastCrow, _crowDelay;
	int _crowCount;
	CarInstance *_lastHover; ///< g_CarLotLastHoverCar
	bool _loaded; ///< init() done
};

} // End of namespace Gearhead

#endif // GEARHEAD_CARLOT_H
