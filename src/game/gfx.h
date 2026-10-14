// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_GFX_H
#define GEARHEAD_GFX_H

#include "game/base.h"

namespace Gearhead {

enum {
	kScreenWidth = 640,
	kScreenHeight = 480
};

/**
 * Like the original video system the screen has two pages: page 1 is the
 * visible surface, page 0 keeps a clean copy of the static 2D UI (buttons and
 * backgrounds are always pasted to both), used to restore areas.
 */
enum PageMask {
	kPageBack = 1,
	kPageFront = 2,
	kPageBoth = kPageBack | kPageFront
};

class Gfx;

/** Drawn over the front page when it is shown or saved, without changing the page (the on-screen keyboard) */
class Overlay {
public:
	virtual ~Overlay() {}
	virtual bool overlayShown() const = 0;
	/** Draws on the front page, which is restored afterwards */
	virtual void drawOverlay(Gfx &gfx) = 0;
};

class Gfx {
public:
	Gfx();
	~Gfx();

	void init(const PixelFormat &format);
	const PixelFormat &format() const { return _format; }

	Surface &front() { return _pages[1]; }
	Surface &back() { return _pages[0]; }

	/** Opaque copy (Screen_blit: no colour key, no alpha) */
	void blit(int pages, const Surface &src, int x, int y);
	void blitRect(int pages, const Surface &src, const Rect &srcRect, int x, int y);
	/** Colour-keyed copy: pixel value 0 (black in RGB565) is transparent */
	void blitKeyed(int pages, const Surface &src, const Rect &srcRect, int x, int y);
	/** Additive blend (screen sprites with blend ONE/ONE: black is transparent) */
	void blitAdditive(int pages, const Surface &src, int x, int y);
	void fill(int pages, const Rect &r, uint32 color);
	void clear(int pages);
	/** Copy a rect of the back page to the front page */
	void restoreFromBack(const Rect &r);

	/** Colour from 0..1 floats, like the original's Vec3 colours */
	uint32 rgb(float r, float g, float b) const;

	void setCursor(const Surface *image, int hotspotX, int hotspotY);
	void showCursor(bool show);

	void setOverlay(Overlay *overlay) { _overlay = overlay; }
	void present();
	bool saveScreenshot(const std::string &hostPath);

private:
	/** Runs @p fn with the overlay drawn on the front page */
	template<typename Fn>
	void withOverlay(Fn fn);

	PixelFormat _format;
	Surface _pages[2];
	Overlay *_overlay;
	Surface _under; ///< the front page under the overlay
};

} // End of namespace Gearhead

#endif // GEARHEAD_GFX_H
