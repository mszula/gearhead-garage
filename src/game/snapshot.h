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
	void onLeftDown(const Point &p) override;

	/** Test helper: the names of the files written by the last picture */
	std::vector<std::string> _lastFiles;

private:
	/** Snapshot_flashWhite */
	void flashWhite();
	/** The car full screen with the logo, then the frame is presented (and returned) */
	Surface *takePicture(const Vec3 &clearColour);
	/**
	 * photo=raytraced (docs/GRAPHICS.md): the same picture ray traced, shown as it gets better
	 * (1, 2, 4 ... samples a pixel); returned in 24 bits
	 */
	Surface *rayTracePicture(const Vec3 &clearColour);
	/** A ray-traced picture (0..1 RGB) into the front page, dithered to its 16 bits, with the logo */
	void showPicture(const std::vector<float> &rgb);
	/** Snapshot_save */
	void save(Surface *img, bool printable);

	Sound *_sound;                  ///< +0x28 misc\camera.wav
	Surface *_logo; ///< the logo sprite (5,5)-(69,111)
};

} // End of namespace Gearhead

#endif // GEARHEAD_SNAPSHOT_H
