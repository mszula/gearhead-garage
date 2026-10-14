// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#include "graphics/surface.h"

namespace Graphics {

void Surface::create(int16 width, int16 height, const PixelFormat &f) {
	free();
	w = width;
	h = height;
	format = f;
	pitch = w * f.bytesPerPixel;
	if (w > 0 && h > 0)
		pixels = std::calloc((size_t)pitch * h, 1);
}

void Surface::free() {
	std::free(pixels);
	pixels = nullptr;
	w = h = 0;
	pitch = 0;
}

void Surface::copyFrom(const Surface &src) {
	create(src.w, src.h, src.format);
	for (int y = 0; y < h; y++)
		std::memcpy(getBasePtr(0, y), src.getBasePtr(0, y), (size_t)w * format.bytesPerPixel);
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

void Surface::fillRect(Common::Rect r, uint32 color) {
	r.clip(Common::Rect(w, h));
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

void Surface::frameRect(const Common::Rect &r, uint32 color) {
	fillRect(Common::Rect(r.left, r.top, r.right, r.top + 1), color);
	fillRect(Common::Rect(r.left, r.bottom - 1, r.right, r.bottom), color);
	fillRect(Common::Rect(r.left, r.top, r.left + 1, r.bottom), color);
	fillRect(Common::Rect(r.right - 1, r.top, r.right, r.bottom), color);
}

Surface *Surface::convertTo(const PixelFormat &dst, const byte *palette, int paletteCount) const {
	Surface *out = new Surface();
	out->create(w, h, dst);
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
			out->setPixel(x, y, dst.ARGBToColor(a, r, g, b));
		}
	}
	return out;
}

} // namespace Graphics
