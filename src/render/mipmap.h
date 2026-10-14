// SPDX-License-Identifier: GPL-3.0-or-later
// Mipmaps of the 3D views' textures for the optional texture filters (texture_filter=trilinear or
// anisotropic, docs/GRAPHICS.md). The original only asks for them where a texture's flags say so
// (bit 1, Texture_buildMipmaps: a 2x2 box filter), which no texture of the shipped data does, so
// the default sampling has none. The software rasteriser and the GPU renderer use the same levels.
#ifndef RENDER_MIPMAP_H
#define RENDER_MIPMAP_H

#include <cstdint>
#include <vector>

namespace Render {

/** Levels of a square power-of-two RGBA texture below level 0 (the texture itself) */
class MipChain {
public:
	/**
	 * Builds levels 1.. (size / 2 down to 1 texel) of @p rgba (@p size x @p size, R G B A, top row
	 * first) with a 2x2 box filter. The colours are weighted by alpha, so that transparent texels do
	 * not darken the edges of what is left; opaque textures get the plain average. Not a power of
	 * two (or 1 texel): no levels.
	 */
	void build(const std::uint8_t *rgba, int size);

	/** The number of levels including level 0 (0 when there are none) */
	int levels() const { return _levels; }
	/** Level @p k (1 <= k < levels()), (size >> k) texels square */
	const std::uint8_t *level(int k) const { return _data.data() + _offset[k]; }

private:
	int _levels = 0;
	std::vector<std::uint8_t> _data;
	std::vector<std::size_t> _offset;
};

/** One level from the one above it (2w x 2w texels to w x w), as MipChain::build does */
void downsampleLevel(const std::uint8_t *src, int srcSize, std::uint8_t *dst);

} // namespace Render

#endif
