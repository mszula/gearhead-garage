// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_RANDOM_H
#define GEARHEAD_RANDOM_H

#include "game/base.h"

namespace Gearhead {

/**
 * The game uses the MSVC C runtime rand() (seeded with GetTickCount at
 * start-up). Reproducing the generator exactly keeps the economy and the
 * auction AI comparable with the original running under Wine.
 */
class MsvcRandom {
public:
	MsvcRandom(uint32 seed = 1) : _seed(seed) {}

	void setSeed(uint32 seed) { _seed = seed; }

	/** rand(): 0..32767 */
	int next() {
		_seed = _seed * 214013 + 2531011;
		return (_seed >> 16) & 0x7FFF;
	}

	/** Rand_float: rand() / 32767.0 * max, inclusive of max */
	float frand(float max) {
		return (float)((double)next() / 32767.0 * (double)max);
	}

	/**
	 * Rand_float's value before it is stored as a float: the original keeps it on the x87 stack when
	 * it adds to it or compares it (the code added in Service Pack 1 uses this)
	 */
	double frandRaw(float max) {
		return (double)next() / 32767.0 * (double)max;
	}

private:
	uint32 _seed;
};

} // End of namespace Gearhead

#endif // GEARHEAD_RANDOM_H
