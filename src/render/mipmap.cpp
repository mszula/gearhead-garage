// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/mipmap.h"

namespace Render {

void downsampleLevel(const std::uint8_t *src, int srcSize, std::uint8_t *dst) {
	const int n = srcSize / 2;
	const std::size_t row = (std::size_t)srcSize * 4;
	for (int y = 0; y < n; y++) {
		const std::uint8_t *a = src + (std::size_t)(2 * y) * row;
		const std::uint8_t *b = a + row;
		std::uint8_t *o = dst + (std::size_t)y * n * 4;
		for (int x = 0; x < n; x++, a += 8, b += 8, o += 4) {
			const unsigned wa = a[3], wb = a[7], wc = b[3], wd = b[7];
			const unsigned alpha = wa + wb + wc + wd;
			for (int c = 0; c < 3; c++) {
				if (alpha == 1020u || alpha == 0u) {
					// Opaque (or all transparent): the plain average, rounded
					o[c] = (std::uint8_t)((a[c] + a[4 + c] + b[c] + b[4 + c] + 2u) >> 2);
				} else {
					const unsigned s = a[c] * wa + a[4 + c] * wb + b[c] * wc + b[4 + c] * wd;
					o[c] = (std::uint8_t)((s + alpha / 2) / alpha);
				}
			}
			o[3] = (std::uint8_t)((alpha + 2u) >> 2);
		}
	}
}

void MipChain::build(const std::uint8_t *rgba, int size) {
	_levels = 0;
	_data.clear();
	_offset.clear();
	if (size < 2 || (size & (size - 1)) != 0 || !rgba)
		return;
	std::size_t total = 0;
	int levels = 1;
	for (int s = size / 2; s >= 1; s /= 2, levels++)
		total += (std::size_t)s * s * 4;
	_data.resize(total);
	_offset.assign(levels, 0);
	std::size_t at = 0;
	const std::uint8_t *prev = rgba;
	int k = 1;
	for (int s = size / 2; s >= 1; s /= 2, k++) {
		_offset[k] = at;
		downsampleLevel(prev, s * 2, &_data[at]);
		prev = &_data[at];
		at += (std::size_t)s * s * 4;
	}
	_levels = levels;
}

} // namespace Render
