// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_GRAPHICS_SURFACE_H
#define COMPAT_GRAPHICS_SURFACE_H

#include "common/rect.h"
#include "common/scummsys.h"
#include "graphics/pixelformat.h"

namespace Graphics {

/** A plain pixel buffer; create() allocates, free() releases, copies are shallow (as in ScummVM) */
struct Surface {
	int16 w = 0, h = 0;
	int32 pitch = 0;
	void *pixels = nullptr;
	PixelFormat format;

	void create(int16 width, int16 height, const PixelFormat &f);
	void free();
	void copyFrom(const Surface &src);

	void *getPixels() { return pixels; }
	const void *getPixels() const { return pixels; }
	void *getBasePtr(int x, int y) { return (byte *)pixels + y * pitch + x * format.bytesPerPixel; }
	const void *getBasePtr(int x, int y) const { return (const byte *)pixels + y * pitch + x * format.bytesPerPixel; }

	uint32 getPixel(int x, int y) const;
	void setPixel(int x, int y, uint32 color);
	void fillRect(Common::Rect r, uint32 color);
	void frameRect(const Common::Rect &r, uint32 color);
	/**
	 * A new surface (owned by the caller, free() + delete) in @p dst; a CLUT8
	 * source is converted through @p palette (RGB triplets)
	 */
	Surface *convertTo(const PixelFormat &dst, const byte *palette = nullptr, int paletteCount = 256) const;
};

} // namespace Graphics

#endif
