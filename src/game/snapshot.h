// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_SNAPSHOT_H
#define GEARHEAD_SNAPSHOT_H

#include "game/workshop.h"

namespace Gearhead {

/**
 * The camera (CameraTool, WorkShop+0xc700): a click in the car
 * view flashes, shows the car full screen with the Mekada logo while the
 * button is held and saves the picture (SnapShots\Shots_<name>\Shot<N>).
 */
class CameraTool : public Tool {
public:
	CameraTool();
	~CameraTool() override;
	/** CameraTool_init */
	void init();
	/** CameraTool_onLDown */
	void onLeftDown(const Common::Point &p) override;

	/** Test helper: the names of the files written by the last picture */
	Common::StringArray _lastFiles;

private:
	/** Snapshot_flashWhite */
	void flashWhite();
	/** The car full screen with the logo, then the frame is presented (and returned) */
	Graphics::ManagedSurface *takePicture(const Vec3 &clearColour);
	/** Snapshot_save */
	void save(Graphics::ManagedSurface *img, bool printable);

	Sound *_sound;                  ///< +0x28 misc\camera.wav
	Graphics::ManagedSurface *_logo; ///< the logo sprite (5,5)-(69,111)
};

} // End of namespace Gearhead

#endif // GEARHEAD_SNAPSHOT_H
