// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>

#include "core/log.h"
#include "core/surface.h"

namespace Core {

void Surface::create(int width, int height, const PixelFormat &f) {
	// The sizes are int16: a larger one would become another size, with fewer pixels than the caller writes
	if (width != (int16)width || height != (int16)height)
		error("Surface: %d x %d is too large", width, height);
	w = (int16)width;
	h = (int16)height;
	format = f;
	pitch = w * f.bytesPerPixel;
	_pixels.assign(w > 0 && h > 0 ? (std::size_t)pitch * h : 0, 0);
}

void Surface::free() {
	_pixels.clear();
	_pixels.shrink_to_fit();
	w = h = 0;
	pitch = 0;
}

uint32 Surface::getPixel(int x, int y) const {
	const byte *p = (const byte *)getBasePtr(x, y);
	switch (format.bytesPerPixel) {
	case 1:
		return p[0];
	case 2:
		return *(const uint16 *)p;
	case 3:
		return (uint32)p[0] | (uint32)p[1] << 8 | (uint32)p[2] << 16;
	default:
		return *(const uint32 *)p;
	}
}

void Surface::setPixel(int x, int y, uint32 color) {
	byte *p = (byte *)getBasePtr(x, y);
	switch (format.bytesPerPixel) {
	case 1:
		p[0] = (byte)color;
		break;
	case 2:
		*(uint16 *)p = (uint16)color;
		break;
	case 3:
		p[0] = (byte)color;
		p[1] = (byte)(color >> 8);
		p[2] = (byte)(color >> 16);
		break;
	default:
		*(uint32 *)p = color;
		break;
	}
}

void Surface::fillRect(Rect r, uint32 color) {
	r.clip(Rect(w, h));
	if (r.isEmpty())
		return;
	for (int y = r.top; y < r.bottom; y++) {
		if (format.bytesPerPixel == 2) {
			uint16 *row = (uint16 *)getBasePtr(r.left, y);
			for (int x = 0; x < r.width(); x++)
				row[x] = (uint16)color;
		} else {
			for (int x = r.left; x < r.right; x++)
				setPixel(x, y, color);
		}
	}
}

void Surface::frameRect(const Rect &r, uint32 color) {
	fillRect(Rect(r.left, r.top, r.right, r.top + 1), color);
	fillRect(Rect(r.left, r.bottom - 1, r.right, r.bottom), color);
	fillRect(Rect(r.left, r.top, r.left + 1, r.bottom), color);
	fillRect(Rect(r.right - 1, r.top, r.right, r.bottom), color);
}

Surface Surface::convertTo(const PixelFormat &dst, const byte *palette, int paletteCount) const {
	Surface out(w, h, dst);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const uint32 c = getPixel(x, y);
			byte a = 0xFF, r, g, b;
			if (format.isCLUT8()) {
				if (palette && (int)c < paletteCount) {
					r = palette[c * 3];
					g = palette[c * 3 + 1];
					b = palette[c * 3 + 2];
				} else {
					r = g = b = 0;
				}
			} else {
				format.colorToARGB(c, a, r, g, b);
			}
			out.setPixel(x, y, dst.ARGBToColor(a, r, g, b));
		}
	}
	return out;
}

void Surface::blit(const Surface &src, Rect srcRect, Point dest, bool keyed, uint32 key) {
	srcRect.clip(Rect(src.w, src.h));
	if (dest.x < 0) {
		srcRect.left -= dest.x;
		dest.x = 0;
	}
	if (dest.y < 0) {
		srcRect.top -= dest.y;
		dest.y = 0;
	}
	const int cw = std::min<int>(srcRect.width(), w - dest.x), ch = std::min<int>(srcRect.height(), h - dest.y);
	if (cw <= 0 || ch <= 0)
		return;
	const bool same = src.format == format;
	for (int y = 0; y < ch; y++) {
		if (same && !keyed) {
			std::memcpy(getBasePtr(dest.x, dest.y + y), src.getBasePtr(srcRect.left, srcRect.top + y),
			            (size_t)cw * format.bytesPerPixel);
			continue;
		}
		for (int x = 0; x < cw; x++) {
			uint32 c = src.getPixel(srcRect.left + x, srcRect.top + y);
			if (keyed && c == key)
				continue;
			if (!same) {
				byte a, r, g, b;
				src.format.colorToARGB(c, a, r, g, b);
				c = format.ARGBToColor(a, r, g, b);
			}
			setPixel(dest.x + x, dest.y + y, c);
		}
	}
}

} // namespace Core
