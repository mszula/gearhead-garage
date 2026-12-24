// SPDX-License-Identifier: GPL-3.0-or-later
#include <cctype>
#include <cstring>

#include "formats/image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include "third_party/stb/stb_image_write.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace Formats {

namespace {

std::uint16_t le16(const std::uint8_t *p) {
	return (std::uint16_t)(p[0] | p[1] << 8);
}

std::uint32_t le32(const std::uint8_t *p) {
	return (std::uint32_t)p[0] | (std::uint32_t)p[1] << 8 | (std::uint32_t)p[2] << 16 | (std::uint32_t)p[3] << 24;
}

/** One TGA pixel (or colour-map entry) of @p bits to RGBA */
void tgaPixel(const std::uint8_t *p, int bits, std::uint8_t *o) {
	switch (bits) {
	case 8:
		o[0] = o[1] = o[2] = p[0];
		o[3] = 255;
		break;
	case 15:
	case 16: {
		const unsigned v = le16(p);
		const unsigned r = (v >> 10) & 31, g = (v >> 5) & 31, b = v & 31;
		o[0] = (std::uint8_t)(r << 3 | r >> 2);
		o[1] = (std::uint8_t)(g << 3 | g >> 2);
		o[2] = (std::uint8_t)(b << 3 | b >> 2);
		o[3] = 255;
		break;
	}
	case 24:
		o[0] = p[2];
		o[1] = p[1];
		o[2] = p[0];
		o[3] = 255;
		break;
	default:
		o[0] = p[2];
		o[1] = p[1];
		o[2] = p[0];
		o[3] = p[3];
		break;
	}
}

void appendBytes(void *context, void *data, int size) {
	std::vector<std::uint8_t> &out = *(std::vector<std::uint8_t> *)context;
	const std::uint8_t *p = (const std::uint8_t *)data;
	out.insert(out.end(), p, p + size);
}

} // namespace

bool decodeTGA(const std::uint8_t *data, std::size_t size, Image &out) {
	if (size < 18)
		return false;
	const int idLen = data[0], cmType = data[1], type = data[2];
	const int cmFirst = le16(data + 3), cmLen = le16(data + 5), cmBits = data[7];
	const int w = le16(data + 12), h = le16(data + 14), bits = data[16], desc = data[17];
	const bool rle = type >= 9;
	const int base = rle ? type - 8 : type;
	if (base < 1 || base > 3 || w <= 0 || h <= 0 || w > kMaxImageSize || h > kMaxImageSize)
		return false;
	if (base == 1 && (cmType != 1 || bits != 8))
		return false;
	if (base != 1 && bits != 8 && bits != 15 && bits != 16 && bits != 24 && bits != 32)
		return false;

	std::size_t pos = 18 + idLen;
	std::vector<std::uint8_t> cmap;
	if (cmType == 1) {
		// (tgaPixel reads whole bytes of these depths only)
		if (cmLen && cmBits != 8 && cmBits != 15 && cmBits != 16 && cmBits != 24 && cmBits != 32)
			return false;
		const int entryBytes = (cmBits + 7) / 8;
		if (pos + (std::size_t)cmLen * entryBytes > size)
			return false;
		cmap.resize((std::size_t)(cmFirst + cmLen) * 4);
		for (int i = 0; i < cmLen; i++)
			tgaPixel(data + pos + (std::size_t)i * entryBytes, cmBits, &cmap[(std::size_t)(cmFirst + i) * 4]);
		pos += (std::size_t)cmLen * entryBytes;
	}

	const int pixBytes = (bits + 7) / 8;
	const std::size_t count = (std::size_t)w * h;
	// The least the pixels can take, before there is room for them (a packet has up to 128)
	if (pos > size || (rle ? (count + 127) / 128 * (1 + pixBytes) : count * pixBytes) > size - pos)
		return false;
	std::vector<std::uint8_t> pixels(count * 4);
	auto put = [&](std::size_t i, const std::uint8_t *p) {
		std::uint8_t *o = &pixels[i * 4];
		if (base == 1) {
			const std::size_t idx = (std::size_t)p[0] * 4;
			if (idx + 4 <= cmap.size())
				std::memcpy(o, &cmap[idx], 4);
			else
				std::memset(o, 0, 4);
		} else {
			tgaPixel(p, base == 3 ? 8 : bits, o);
		}
	};
	std::size_t i = 0;
	while (i < count) {
		if (!rle) {
			if (pos + pixBytes > size)
				return false;
			put(i++, data + pos);
			pos += pixBytes;
			continue;
		}
		if (pos >= size)
			return false;
		const int header = data[pos++];
		const int n = (header & 0x7F) + 1;
		if (header & 0x80) {
			if (pos + pixBytes > size)
				return false;
			for (int k = 0; k < n && i < count; k++)
				put(i++, data + pos);
			pos += pixBytes;
		} else {
			for (int k = 0; k < n && i < count; k++) {
				if (pos + pixBytes > size)
					return false;
				put(i++, data + pos);
				pos += pixBytes;
			}
		}
	}

	// Bottom-up unless bit 5 of the descriptor is set; bit 4 = right to left
	out.w = w;
	out.h = h;
	out.rgba.resize(count * 4);
	const bool topDown = desc & 0x20, rightToLeft = desc & 0x10;
	for (int y = 0; y < h; y++) {
		const int sy = topDown ? y : h - 1 - y;
		for (int x = 0; x < w; x++) {
			const int sx = rightToLeft ? w - 1 - x : x;
			std::memcpy(&out.rgba[((std::size_t)y * w + x) * 4], &pixels[((std::size_t)sy * w + sx) * 4], 4);
		}
	}
	return true;
}

bool decodeBMP(const std::uint8_t *data, std::size_t size, Image &out) {
	if (size < 54 || data[0] != 'B' || data[1] != 'M')
		return false;
	const std::uint32_t offset = le32(data + 10), hdr = le32(data + 14);
	const int w = (int)le32(data + 18);
	int h = (int)le32(data + 22);
	const int bits = le16(data + 28);
	const std::uint32_t comp = le32(data + 30);
	std::uint32_t colours = le32(data + 46);
	if (hdr < 40 || w <= 0 || w > kMaxImageSize || h == 0 || h < -kMaxImageSize || h > kMaxImageSize || comp != 0 ||
	    (bits != 8 && bits != 24 && bits != 32))
		return false;
	const bool topDown = h < 0;
	if (topDown)
		h = -h;
	if (bits == 8 && (colours == 0 || colours > 256))
		colours = 256;
	// (what is left is compared: the sums would wrap where size_t has 32 bits)
	if (hdr > size - 14 || (bits == 8 && colours * 4 > size - 14 - hdr))
		return false;
	const std::uint8_t *pal = data + 14 + hdr;
	const std::size_t stride = ((std::size_t)w * bits / 8 + 3) & ~(std::size_t)3;
	if (offset > size || stride * h > size - offset)
		return false;
	out.w = w;
	out.h = h;
	out.rgba.resize((std::size_t)w * h * 4);
	for (int y = 0; y < h; y++) {
		const std::uint8_t *row = data + offset + stride * (topDown ? y : h - 1 - y);
		std::uint8_t *o = &out.rgba[(std::size_t)y * w * 4];
		for (int x = 0; x < w; x++, o += 4) {
			if (bits == 8) {
				const unsigned idx = row[x];
				const std::uint8_t *c = idx < colours ? pal + idx * 4 : pal;
				o[0] = c[2];
				o[1] = c[1];
				o[2] = c[0];
			} else {
				const std::uint8_t *c = row + (std::size_t)x * (bits / 8);
				o[0] = c[2];
				o[1] = c[1];
				o[2] = c[0];
			}
			o[3] = 255;
		}
	}
	return true;
}

void resizeAlibi(Image &img, int w, int h) {
	if (w < 1 || h < 1 || img.w < 1 || img.h < 1 || (w == img.w && h == img.h))
		return;
	// Bitmap_initResampleTables: weights of the four neighbours per 4-bit sub-position
	// (row, column), and the 8-bit multiplication table
	static std::uint8_t weight[4][256];
	static std::uint8_t mul[256][256];
	static bool ready = false;
	if (!ready) {
		for (int ys = 0; ys < 16; ys++) {
			const double fy = ys * 0.0625;
			for (int xs = 0; xs < 16; xs++) {
				const double fx = xs * 0.0625;
				weight[0][ys * 16 + xs] = (std::uint8_t)(int)((1.0 - fy) * (1.0 - fx) * 255.5);
				weight[1][ys * 16 + xs] = (std::uint8_t)(int)((1.0 - fy) * fx * 255.5);
				weight[2][ys * 16 + xs] = (std::uint8_t)(int)(fy * (1.0 - fx) * 255.5);
				weight[3][ys * 16 + xs] = (std::uint8_t)(int)(fy * fx * 255.5);
			}
		}
		for (int i = 0; i < 256; i++)
			for (int j = 0; j < 256; j++)
				mul[i][j] = (std::uint8_t)((i * j) >> 8);
		ready = true;
	}
	const int sw = img.w, sh = img.h;
	const int stepX = (sw << 16) / w, stepY = (sh << 16) / h;
	std::vector<std::uint8_t> out((std::size_t)w * h * 4);
	int yacc = 0, row = 0;
	for (int y = 0; y < h; y++) {
		const std::uint8_t *line = img.rgba.data() + (std::size_t)row * sw * 4;
		const int next = yacc + stepY;
		row = next >> 16;
		const int ys = (yacc >> 12) & 0xf;
		const int below = (sh - 1 <= row) ? 0 : sw * 4;
		int xacc = 0;
		for (int x = 0; x < w; x++) {
			const int sx = xacc >> 16;
			const std::uint8_t *p = line + sx * 4;
			const int right = sx < sw - 1 ? 4 : 0;
			const int k = ys * 16 + ((xacc >> 12) & 0xf);
			std::uint8_t *d = &out[((std::size_t)y * w + x) * 4];
			for (int c = 0; c < 4; c++)
				d[c] = (std::uint8_t)(mul[weight[0][k]][p[c]] + mul[weight[1][k]][p[right + c]] +
				                      mul[weight[2][k]][p[below + c]] + mul[weight[3][k]][p[below + right + c]]);
			xacc += stepX;
		}
		yacc = next;
	}
	img.w = w;
	img.h = h;
	img.rgba.swap(out);
}

bool decodeImage(const std::uint8_t *data, std::size_t size, const char *ext, Image &out) {
	char e[8] = { 0 };
	for (int i = 0; ext[i] && i < 7; i++)
		e[i] = (char)std::tolower((unsigned char)ext[i]);
	if (!std::strcmp(e, "tga"))
		return decodeTGA(data, size, out);
	if (!std::strcmp(e, "bmp"))
		return decodeBMP(data, size, out);
	if (!std::strcmp(e, "jpg") || !std::strcmp(e, "jpeg"))
		return decodeJPEG(data, size, out);
	return false;
}

bool encodePNG(int w, int h, const std::uint8_t *rgb, std::vector<std::uint8_t> &out) {
	out.clear();
	return stbi_write_png_to_func(appendBytes, &out, w, h, 3, rgb, w * 3) != 0;
}

bool encodeJPEG(int w, int h, const std::uint8_t *rgb, int quality, std::vector<std::uint8_t> &out) {
	out.clear();
	return stbi_write_jpg_to_func(appendBytes, &out, w, h, 3, rgb, quality) != 0;
}

bool encodeBMP8(int w, int h, const std::uint8_t *indices, const std::uint8_t *palette, std::vector<std::uint8_t> &out) {
	const std::uint32_t stride = ((std::uint32_t)w + 3) & ~3u;
	const std::uint32_t offset = 14 + 40 + 256 * 4;
	const std::uint32_t fileSize = offset + stride * h;
	out.assign(fileSize, 0);
	auto put16 = [&](std::size_t at, std::uint32_t v) {
		out[at] = (std::uint8_t)v;
		out[at + 1] = (std::uint8_t)(v >> 8);
	};
	auto put32 = [&](std::size_t at, std::uint32_t v) {
		put16(at, v & 0xFFFF);
		put16(at + 2, v >> 16);
	};
	out[0] = 'B';
	out[1] = 'M';
	put32(2, fileSize);
	put32(10, offset);
	put32(14, 40);
	put32(18, (std::uint32_t)w);
	put32(22, (std::uint32_t)h);
	put16(26, 1);
	put16(28, 8);
	put32(34, stride * h);
	put32(46, 256);
	for (int i = 0; i < 256; i++) {
		out[54 + i * 4] = palette[i * 3 + 2];
		out[54 + i * 4 + 1] = palette[i * 3 + 1];
		out[54 + i * 4 + 2] = palette[i * 3];
	}
	for (int y = 0; y < h; y++)
		std::memcpy(&out[offset + stride * (h - 1 - y)], indices + (std::size_t)y * w, (std::size_t)w);
	return true;
}

} // namespace Formats
