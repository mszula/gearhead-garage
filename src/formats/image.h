// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FORMATS_IMAGE_H
#define FORMATS_IMAGE_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Formats {

/** A decoded picture: R, G, B, A bytes per pixel, top row first */
struct Image {
	int w = 0, h = 0;
	std::vector<std::uint8_t> rgba;
};

/** TGA: colour-mapped, true-colour or grey, plain or RLE, 8/15/16/24/32 bits */
bool decodeTGA(const std::uint8_t *data, std::size_t size, Image &out);
/** BMP: uncompressed 8, 24 or 32 bits with a BITMAPINFOHEADER (or larger) */
bool decodeBMP(const std::uint8_t *data, std::size_t size, Image &out);
/** JPEG: baseline and extended sequential Huffman, grey or YCbCr, decoded like libjpeg's defaults */
bool decodeJPEG(const std::uint8_t *data, std::size_t size, Image &out);
/** By the extension (tga, bmp, jpg, jpeg; case-insensitive) */
bool decodeImage(const std::uint8_t *data, std::size_t size, const char *ext, Image &out);

/** PNG of RGB rows (3 bytes per pixel, top row first) */
bool encodePNG(int w, int h, const std::uint8_t *rgb, std::vector<std::uint8_t> &out);
/** Baseline JPEG of RGB rows, quality 1..100 */
bool encodeJPEG(int w, int h, const std::uint8_t *rgb, int quality, std::vector<std::uint8_t> &out);
/** 8-bit BMP: @p indices one byte per pixel (top row first), @p palette 256 RGB triplets */
bool encodeBMP8(int w, int h, const std::uint8_t *indices, const std::uint8_t *palette, std::vector<std::uint8_t> &out);

} // namespace Formats

#endif
