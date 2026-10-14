// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_FONT_H
#define GEARHEAD_FONT_H

#include "common/rect.h"
#include "common/str.h"

namespace Graphics {
class ManagedSurface;
}

namespace Gearhead {

class Gfx;
class Resources;

enum TextAlign {
	kAlignStart = 0, ///< left / top
	kAlignEnd = 1,   ///< right / bottom
	kAlignCenter = 2
};

enum TextKeyMode {
	kKeyDefault = 0, ///< font default
	kKeyOpaque = 1,  ///< copy the whole glyph box
	kKeyColor = 2    ///< pixel value 0 is transparent
};

/**
 * Proportional bitmap font cut out of a strip image (BlitFont, blitfont.cpp).
 * Glyphs are found by scanning columns for brightness >= threshold; every
 * glyph gets one guard column on each side, there is no kerning.
 */
class BlitFont {
public:
	BlitFont();
	~BlitFont();

	bool load(Resources &res, const Common::String &path, const Common::String &charset,
	          int spaceWidth, bool invert, bool keyedByDefault, float threshold);

	int lineHeight() const { return _lineH; }
	int averageWidth() const { return _avgW; }
	int textWidth(const Common::String &text) const;

	/** BlitFont_drawText, including the word-wrap quirks of the original */
	void drawText(Gfx &gfx, const Common::String &text, const Common::Rect &r,
	              int hAlign, int vAlign, int keyMode, int pages) const;

private:
	int charWidth(byte c) const;

	Graphics::ManagedSurface *_glyphs[256];
	int _avgW;
	int _lineH;
	int _spaceW;
	bool _keyedByDefault;
};

/** The fonts of Fonts_initBlitFonts */
enum FontId {
	kFontStandard = 0,
	kFontDialog,
	kFontDialogTitle,
	kFontCash,
	kFontSignIn,
	kFontTinyWhite,
	kFontTinyBlack,
	kFontCount
};

bool loadGameFonts(Resources &res, BlitFont *fonts);

} // End of namespace Gearhead

#endif // GEARHEAD_FONT_H
