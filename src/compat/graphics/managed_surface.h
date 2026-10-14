// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_GRAPHICS_MANAGED_SURFACE_H
#define COMPAT_GRAPHICS_MANAGED_SURFACE_H

#include "graphics/surface.h"

namespace Graphics {

/** A surface that owns its pixels (deep copies), with ScummVM's ManagedSurface blits */
class ManagedSurface {
public:
	int16 &w, &h;
	int32 &pitch;
	PixelFormat &format;

	ManagedSurface() : w(_s.w), h(_s.h), pitch(_s.pitch), format(_s.format) {}
	ManagedSurface(int width, int height, const PixelFormat &f) : ManagedSurface() { create(width, height, f); }
	ManagedSurface(const ManagedSurface &o) : ManagedSurface() { copyFrom(o); }
	ManagedSurface &operator=(const ManagedSurface &o) {
		if (this != &o)
			copyFrom(o);
		return *this;
	}
	~ManagedSurface() { _s.free(); }

	void create(int width, int height, const PixelFormat &f) { _s.create((int16)width, (int16)height, f); }
	void free() { _s.free(); }
	void copyFrom(const ManagedSurface &o) { _s.copyFrom(o._s); }
	void copyFrom(const Surface &o) { _s.copyFrom(o); }

	const Surface &rawSurface() const { return _s; }
	Surface &rawSurface() { return _s; }
	Surface *surfacePtr() { return &_s; }
	Common::Rect getBounds() const { return Common::Rect(_s.w, _s.h); }

	void *getPixels() { return _s.pixels; }
	const void *getPixels() const { return _s.pixels; }
	void *getBasePtr(int x, int y) { return _s.getBasePtr(x, y); }
	const void *getBasePtr(int x, int y) const { return _s.getBasePtr(x, y); }
	uint32 getPixel(int x, int y) const { return _s.getPixel(x, y); }
	void setPixel(int x, int y, uint32 color) { _s.setPixel(x, y, color); }

	void clear(uint32 color = 0) { _s.fillRect(getBounds(), color); }
	void fillRect(const Common::Rect &r, uint32 color) { _s.fillRect(r, color); }
	void frameRect(const Common::Rect &r, uint32 color) { _s.frameRect(r, color); }

	/** Copy without conversion (same pixel format), clipped to both surfaces */
	void simpleBlitFrom(const ManagedSurface &src) { simpleBlitFrom(src, src.getBounds(), Common::Point(0, 0)); }
	void simpleBlitFrom(const ManagedSurface &src, const Common::Point &dest) { simpleBlitFrom(src, src.getBounds(), dest); }
	void simpleBlitFrom(const ManagedSurface &src, const Common::Rect &srcRect, const Common::Point &dest) {
		blit(src._s, srcRect, dest, false, 0);
	}
	void blitFrom(const ManagedSurface &src) { blit(src._s, src.getBounds(), Common::Point(0, 0), false, 0); }
	void blitFrom(const ManagedSurface &src, const Common::Rect &srcRect, const Common::Point &dest) {
		blit(src._s, srcRect, dest, false, 0);
	}
	/** Copy of the pixels that are not @p transColor */
	void transBlitFrom(const ManagedSurface &src, const Common::Rect &srcRect, const Common::Point &dest, uint32 transColor) {
		blit(src._s, srcRect, dest, true, transColor);
	}

private:
	void blit(const Surface &src, Common::Rect srcRect, Common::Point dest, bool keyed, uint32 key);

	Surface _s;
};

inline void ManagedSurface::blit(const Surface &src, Common::Rect srcRect, Common::Point dest, bool keyed, uint32 key) {
	srcRect.clip(Common::Rect(src.w, src.h));
	if (dest.x < 0) {
		srcRect.left -= dest.x;
		dest.x = 0;
	}
	if (dest.y < 0) {
		srcRect.top -= dest.y;
		dest.y = 0;
	}
	const int cw = MIN<int>(srcRect.width(), _s.w - dest.x), ch = MIN<int>(srcRect.height(), _s.h - dest.y);
	if (cw <= 0 || ch <= 0)
		return;
	const bool same = src.format == _s.format;
	for (int y = 0; y < ch; y++) {
		if (same && !keyed) {
			std::memcpy(_s.getBasePtr(dest.x, dest.y + y), src.getBasePtr(srcRect.left, srcRect.top + y),
			            (size_t)cw * _s.format.bytesPerPixel);
			continue;
		}
		for (int x = 0; x < cw; x++) {
			uint32 c = src.getPixel(srcRect.left + x, srcRect.top + y);
			if (keyed && c == key)
				continue;
			if (!same) {
				byte a, r, g, b;
				src.format.colorToARGB(c, a, r, g, b);
				c = _s.format.ARGBToColor(a, r, g, b);
			}
			_s.setPixel(dest.x + x, dest.y + y, c);
		}
	}
}

} // namespace Graphics

#endif
