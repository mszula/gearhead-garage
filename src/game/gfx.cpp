// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <vector>

#include "core/perf.h"
#include "formats/image.h"
#include "game/base.h"
#include "game/gfx.h"
#include "platform/fs.h"
#include "platform/platform.h"

namespace Gearhead {

Gfx::Gfx() : _overlay(nullptr) {
}

Gfx::~Gfx() {
	for (int i = 0; i < 2; i++)
		_pages[i].free();
}

void Gfx::init(const PixelFormat &format) {
	_format = format;
	for (int i = 0; i < 2; i++) {
		_pages[i].create(kScreenWidth, kScreenHeight, format);
		_pages[i].clear(0);
	}
}

static bool clipBlit(const Surface &dst, const Surface &src, Rect &srcRect, int &x, int &y) {
	srcRect.clip(Rect(src.w, src.h));
	if (x < 0) {
		srcRect.left -= x;
		x = 0;
	}
	if (y < 0) {
		srcRect.top -= y;
		y = 0;
	}
	if (x + srcRect.width() > dst.w)
		srcRect.right = srcRect.left + dst.w - x;
	if (y + srcRect.height() > dst.h)
		srcRect.bottom = srcRect.top + dst.h - y;
	return srcRect.isValidRect() && !srcRect.isEmpty();
}

void Gfx::blit(int pages, const Surface &src, int x, int y) {
	blitRect(pages, src, Rect(src.w, src.h), x, y);
}

void Gfx::blitRect(int pages, const Surface &src, const Rect &srcRect, int x, int y) {
	for (int i = 0; i < 2; i++) {
		if (!(pages & (1 << i)))
			continue;
		Rect r = srcRect;
		int dx = x, dy = y;
		if (clipBlit(_pages[i], src, r, dx, dy))
			_pages[i].simpleBlitFrom(src, r, Point(dx, dy));
	}
}

void Gfx::blitKeyed(int pages, const Surface &src, const Rect &srcRect, int x, int y) {
	for (int i = 0; i < 2; i++) {
		if (!(pages & (1 << i)))
			continue;
		Rect r = srcRect;
		int dx = x, dy = y;
		if (clipBlit(_pages[i], src, r, dx, dy))
			_pages[i].transBlitFrom(src, r, Point(dx, dy), 0);
	}
}

void Gfx::blitAdditive(int pages, const Surface &src, int x, int y) {
	for (int i = 0; i < 2; i++) {
		if (!(pages & (1 << i)))
			continue;
		Rect r(src.w, src.h);
		int dx = x, dy = y;
		if (!clipBlit(_pages[i], src, r, dx, dy))
			continue;
		for (int yy = 0; yy < r.height(); yy++) {
			for (int xx = 0; xx < r.width(); xx++) {
				byte sr, sg, sb, dr, dg, db;
				src.format.colorToRGB(src.getPixel(r.left + xx, r.top + yy), sr, sg, sb);
				if (!(sr | sg | sb))
					continue;
				_pages[i].format.colorToRGB(_pages[i].getPixel(dx + xx, dy + yy), dr, dg, db);
				_pages[i].setPixel(dx + xx, dy + yy, _pages[i].format.RGBToColor(std::min(255, sr + dr), std::min(255, sg + dg), std::min(255, sb + db)));
			}
		}
	}
}

void Gfx::fill(int pages, const Rect &r, uint32 color) {
	for (int i = 0; i < 2; i++) {
		if (!(pages & (1 << i)))
			continue;
		Rect c = r;
		c.clip(Rect(kScreenWidth, kScreenHeight));
		if (c.isValidRect() && !c.isEmpty())
			_pages[i].fillRect(c, color);
	}
}

void Gfx::clear(int pages) {
	fill(pages, Rect(kScreenWidth, kScreenHeight), 0);
}

void Gfx::restoreFromBack(const Rect &r) {
	Rect c = r;
	c.clip(Rect(kScreenWidth, kScreenHeight));
	if (c.isValidRect() && !c.isEmpty())
		_pages[1].simpleBlitFrom(_pages[0], c, Point(c.left, c.top));
}

uint32 Gfx::rgb(float r, float g, float b) const {
	return _format.RGBToColor((byte)clip<int>((int)(r * 255.0f), 0, 255),
	                          (byte)clip<int>((int)(g * 255.0f), 0, 255),
	                          (byte)clip<int>((int)(b * 255.0f), 0, 255));
}

void Gfx::setCursor(const Surface *image, int hotspotX, int hotspotY) {
	// Pointer images are screen-format surfaces; black (0) is transparent
	if (image && image->format.bytesPerPixel == 2)
		Platform::setCursor((const uint16 *)image->getPixels(), image->w, image->h, image->pitch, hotspotX, hotspotY, 0);
}

void Gfx::showCursor(bool show) {
	Platform::showCursor(show);
}

template<typename Fn>
void Gfx::withOverlay(Fn fn) {
	if (!_overlay || !_overlay->overlayShown()) {
		fn();
		return;
	}
	_under.copyFrom(_pages[1]);
	_overlay->drawOverlay(*this);
	fn();
	_pages[1].copyFrom(_under);
}

void Gfx::present() {
	const Stopwatch clock;
	withOverlay([this]() { Platform::present((const uint16 *)_pages[1].getPixels(), _pages[1].pitch); });
	perf().present.add(clock.ms());
}

bool Gfx::saveScreenshot(const std::string &hostPath) {
	// The front page as PNG, as it is shown (with the overlay)
	std::vector<uint8> rgb((size_t)kScreenWidth * kScreenHeight * 3);
	withOverlay([this, &rgb]() {
		for (int y = 0; y < kScreenHeight; y++)
			for (int x = 0; x < kScreenWidth; x++)
				_format.colorToRGB(_pages[1].getPixel(x, y), rgb[(y * kScreenWidth + x) * 3], rgb[(y * kScreenWidth + x) * 3 + 1],
				                   rgb[(y * kScreenWidth + x) * 3 + 2]);
	});
	std::vector<uint8> png;
	if (!Formats::encodePNG(kScreenWidth, kScreenHeight, rgb.data(), png))
		return false;
	std::unique_ptr<WriteStream> f(Platform::createFile(hostPath.c_str()));
	if (!f)
		return false;
	f->write(png.data(), (uint32)png.size());
	f->finalize();
	return !f->err();
}

} // End of namespace Gearhead
