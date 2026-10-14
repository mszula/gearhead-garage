// SPDX-License-Identifier: GPL-3.0-or-later
// Pixel formats and an owning pixel buffer with the blits of the 2D layer
#ifndef CORE_SURFACE_H
#define CORE_SURFACE_H

#include <vector>

#include "core/geometry.h"
#include "core/types.h"

namespace Core {

/** A packed pixel format; colour components are expanded to 8 bits by bit replication */
struct PixelFormat {
	byte bytesPerPixel = 1;
	byte rLoss = 8, gLoss = 8, bLoss = 8, aLoss = 8;
	byte rShift = 0, gShift = 0, bShift = 0, aShift = 0;

	PixelFormat() {}
	PixelFormat(byte bpp, byte rBits, byte gBits, byte bBits, byte aBits, byte rSh, byte gSh, byte bSh, byte aSh)
		: bytesPerPixel(bpp), rLoss(8 - rBits), gLoss(8 - gBits), bLoss(8 - bBits), aLoss(8 - aBits),
		  rShift(rBits ? rSh : 0), gShift(gBits ? gSh : 0), bShift(bBits ? bSh : 0), aShift(aBits ? aSh : 0) {}

	static PixelFormat createFormatCLUT8() { return PixelFormat(); }
	/** 3 bytes per pixel, read as a little-endian 24-bit value: B, G, R in memory */
	static PixelFormat createFormatRGB24() { return PixelFormat(3, 8, 8, 8, 0, 16, 8, 0, 0); }
	/** R, G, B, A in memory on little-endian hosts */
	static PixelFormat createFormatABGR32() { return PixelFormat(4, 8, 8, 8, 8, 0, 8, 16, 24); }
	static PixelFormat createFormatRGB565() { return PixelFormat(2, 5, 6, 5, 0, 11, 5, 0, 0); }

	bool operator==(const PixelFormat &f) const {
		return bytesPerPixel == f.bytesPerPixel && rLoss == f.rLoss && gLoss == f.gLoss && bLoss == f.bLoss &&
		       aLoss == f.aLoss && rShift == f.rShift && gShift == f.gShift && bShift == f.bShift && aShift == f.aShift;
	}
	bool operator!=(const PixelFormat &f) const { return !(*this == f); }
	bool isCLUT8() const { return bytesPerPixel == 1 && rLoss == 8 && gLoss == 8 && bLoss == 8 && aLoss == 8; }

	byte rBits() const { return 8 - rLoss; }
	byte gBits() const { return 8 - gLoss; }
	byte bBits() const { return 8 - bLoss; }
	byte aBits() const { return 8 - aLoss; }

	uint32 RGBToColor(byte r, byte g, byte b) const {
		return ((0xFFu >> aLoss) << aShift) | ((uint32)(r >> rLoss) << rShift) | ((uint32)(g >> gLoss) << gShift) |
		       ((uint32)(b >> bLoss) << bShift);
	}
	uint32 ARGBToColor(byte a, byte r, byte g, byte b) const {
		return ((uint32)(a >> aLoss) << aShift) | ((uint32)(r >> rLoss) << rShift) | ((uint32)(g >> gLoss) << gShift) |
		       ((uint32)(b >> bLoss) << bShift);
	}
	void colorToRGB(uint32 color, byte &r, byte &g, byte &b) const {
		r = expand(rBits(), color >> rShift);
		g = expand(gBits(), color >> gShift);
		b = expand(bBits(), color >> bShift);
	}
	void colorToARGB(uint32 color, byte &a, byte &r, byte &g, byte &b) const {
		a = aBits() == 0 ? 0xFF : expand(aBits(), color >> aShift);
		colorToRGB(color, r, g, b);
	}

	/** An n-bit value to 8 bits, the top bits repeated in the low ones (31 -> 255) */
	static byte expand(uint bits, uint32 value) {
		if (bits == 0)
			return 0;
		if (bits >= 8)
			return (byte)value;
		value &= (1u << bits) - 1;
		uint32 out = 0;
		int shift = 8 - (int)bits;
		while (shift > -(int)bits) {
			out |= shift >= 0 ? value << shift : value >> -shift;
			shift -= bits;
		}
		return (byte)out;
	}
};

/** A pixel buffer that owns its pixels (copies are deep), rows top to bottom without padding */
class Surface {
public:
	int16 w = 0, h = 0;
	int32 pitch = 0;
	PixelFormat format;

	Surface() {}
	Surface(int width, int height, const PixelFormat &f) { create(width, height, f); }

	void create(int width, int height, const PixelFormat &f);
	void free();
	void copyFrom(const Surface &o) { *this = o; }

	Rect getBounds() const { return Rect(w, h); }
	void *getPixels() { return _pixels.data(); }
	const void *getPixels() const { return _pixels.data(); }
	void *getBasePtr(int x, int y) { return _pixels.data() + y * pitch + x * format.bytesPerPixel; }
	const void *getBasePtr(int x, int y) const { return _pixels.data() + y * pitch + x * format.bytesPerPixel; }
	uint32 getPixel(int x, int y) const;
	void setPixel(int x, int y, uint32 color);

	void clear(uint32 color = 0) { fillRect(getBounds(), color); }
	void fillRect(Rect r, uint32 color);
	void frameRect(const Rect &r, uint32 color);

	/** Copy (converted when the formats differ), clipped to both surfaces */
	void simpleBlitFrom(const Surface &src) { blit(src, src.getBounds(), Point(0, 0), false, 0); }
	void simpleBlitFrom(const Surface &src, const Point &dest) { blit(src, src.getBounds(), dest, false, 0); }
	void simpleBlitFrom(const Surface &src, const Rect &srcRect, const Point &dest) { blit(src, srcRect, dest, false, 0); }
	void blitFrom(const Surface &src) { blit(src, src.getBounds(), Point(0, 0), false, 0); }
	/** Copy of the pixels that are not @p transColor */
	void transBlitFrom(const Surface &src, const Rect &srcRect, const Point &dest, uint32 transColor) {
		blit(src, srcRect, dest, true, transColor);
	}
	/** A copy in @p dst; a CLUT8 source is converted through @p palette (RGB triplets) */
	Surface convertTo(const PixelFormat &dst, const byte *palette = nullptr, int paletteCount = 256) const;

private:
	void blit(const Surface &src, Rect srcRect, Point dest, bool keyed, uint32 key);

	std::vector<byte> _pixels;
};

} // namespace Core

#endif
