// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_WALKABOUT_H
#define GEARHEAD_WALKABOUT_H

#include "common/rect.h"

#include "game/scene3ds.h"

namespace Gearhead {

class Renderer3D;
class Sound;
class Widget;

/**
 * First-person rail camera of the car lot and the junkyard (Walkabout,
 * 0x48 bytes, main_video §3.8): the camera slides between the nodes play_01
 * and play_02 at 500 units/s, bobs while walking and plays a footstep.
 */
class Walkabout {
public:
	Walkabout();

	/** Walkabout_init + Walkabout_loadAssets */
	void init(Scene3DS *scene, Widget *listener);
	/** Walkabout_onKey */
	void onKey(int scanCode);
	/** Walkabout_move */
	void move(const Vec3 &dir);
	/** Walkabout_updateBob, every frame */
	void updateBob();
	/**
	 * Walkabout_render: the scene's meshes plus @p extra objects,
	 * lit by the sun and the scene ambient. The viewport must already be set up.
	 */
	void render(Renderer3D &r3d, const Common::Array<SceneObject> *extra = nullptr);
	/** A pick ray through a point of the viewport @p view */
	void pickRay(const Common::Rect &view, const Common::Point &p, Vec3 &origin, Vec3 &dir) const;
	/** Screen position of a world point in the viewport @p view (false when behind) */
	bool project(const Common::Rect &view, const Vec3 &p, Common::Point &out) const;

	Vec3 right() const { return _camera.row(0); }
	Vec3 forward() const { return _camera.row(2); }

	Scene3DS *_scene;
	Mat4 _camera;        ///< camera world matrix (rows right, up, forward, position)
	float _zoom;
	float _far;
	float _eyeHeight;    ///< +0x10 (100)
	float _bob;          ///< +0x14 (8)
	bool _moving;        ///< +0x18
	Widget *_listener;   ///< +0x1c, told when the view must be redrawn
	Vec3 _floor;         ///< +0x20
	Vec3 _railA, _railB; ///< +0x2c / +0x38
	Vec3 _ambient;       ///< scene ambient (0.6)

private:
	Vec3 cameraPos() const { return _camera.row(3); }
	void setCameraPos(const Vec3 &p) { _camera.setRow(3, p, 1.0f); }
	Sound *_footstep;
};

} // End of namespace Gearhead

#endif // GEARHEAD_WALKABOUT_H
