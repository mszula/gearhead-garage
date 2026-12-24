// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_CARVIEW_H
#define GEARHEAD_CARVIEW_H

#include "game/math3d.h"
#include "game/ui.h"

namespace Render {
struct RtScene;
}

namespace Gearhead {

class CarInstance;
class Renderer3D;
struct Mesh3D;
struct Part;

/** One triangle hit of a pick ray */
struct PickHit {
	int mesh = -1;      ///< car mesh index, or -1
	int extra = -1;     ///< index of an extra object (bolt cube), or -1
	float t = 0.0f;     ///< ray parameter
};

/**
 * The workshop's 3D car view (CarView, rect (5,85)-(385,342)):
 * an orbit camera that eases towards its desired position (75 % per redraw)
 * and frames the whole car automatically (CarView_autoFrame).
 * Mouse events are passed on to the current workshop tool.
 */
class CarView : public Pane {
public:
	CarView();

	/** The car shown (the mechanic's current car); not owned, nullptr = empty workshop */
	void setCar(CarInstance *car) { _car = car; }
	CarInstance *car() const { return _car; }

	/** CarView_autoFrame, also refreshes the ASSEMBLED light */
	void autoFrame();
	/** CarView_onKey, called every frame while an arrow key is held */
	void onArrowKey(int scanCode, float frameDelta);
	/** CarView_focusPart: zoom onto a part (bolt work) */
	void focusPart(const Part *part);
	void clearFocus() { _focus = -1; }
	/** CarView_updateCamera */
	void updateCamera();
	void setGoalPitch(float pitch) { _anglesD.x = pitch; }

	/** CarView_draw */
	void draw();
	/**
	 * CarView_clearRect + CarView_render3D: the car (and its gloss
	 * pass) in @p viewport with the current camera; the caller ends the frame
	 */
	void renderScene(const Rect &viewport, const Vec3 &clearColour);
	/**
	 * photo=raytraced: what renderScene() draws (the meshes shown, their materials, the camera and
	 * its light) in world space for the ray tracer (render/raytracer.h), the gloss layer as the
	 * shine of the surfaces under it, and a floor under the car
	 */
	void buildRayScene(Render::RtScene &scene, const Rect &viewport, const Vec3 &clearColour) const;

	/** Ray through a screen point (Ray_fromScreen), in car space */
	void pickRay(const Point &p, Vec3 &origin, Vec3 &dir) const;
	/** Nearest visible car mesh (and extra object) hit by the ray */
	PickHit pick(const Vec3 &origin, const Vec3 &dir, bool withExtras) const;
	const Mat4 &cameraWorld() const { return _cameraWorld; }
	/** Screen position of a car-space point with the current camera (false if behind) */
	bool project(const Vec3 &p, Point &out) const;
	/** The eased camera state (CarView+0x742 angles, +0x750 distance) */
	const Vec3 &angles() const { return _angles; }
	float dist() const { return _dist; }
	const Vec3 &target() const { return _target; }
	/** Camera zoom = 1 / tan(pi / 8) */
	static const float kZoom;

	void onHover(const Point &p) override;
	void onLDown(const Point &p) override;
	void onLUp(const Point &p) override;
	void onLHeld(const Point &p) override;
	void onLCancel() override;
	void onRDown(const Point &p) override;
	void onRHeld(const Point &p) override;
	void onRefresh() override { setDirty(true); }

	bool _mouseOver;     ///< +0x734
	bool _inputDisabled; ///< +0x735 (job-completion spin)

private:
	void render();
	void drawOverlays();
	void updateAssemblyLight();
	void clampPitch();

	CarInstance *_car;
	Vec3 _target, _targetD;
	Vec3 _angles, _anglesD;    ///< x = pitch (from +Y), y = yaw
	float _dist, _distD;
	Mat4 _cameraWorld;
	int _focus;                ///< +0x794 focused mesh, -1 = automatic framing
	bool _assembled;           ///< +0x784
	int _assembledColour;      ///< 0 R, 1 Y, 2 G
	Surface *_useKeys;
	Surface *_assem[3];
};

} // End of namespace Gearhead

#endif // GEARHEAD_CARVIEW_H
