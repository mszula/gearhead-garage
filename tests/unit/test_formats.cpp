// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "formats/image.h"
#include "formats/inflate.h"
#include "test.h"
#include "zlib_vectors.h"

using Formats::Image;

/** The text of kDynamic (zlib_vectors.h) */
static std::vector<std::uint8_t> dynamicText() {
	std::vector<std::uint8_t> out;
	for (int i = 0; i < 3000; i++) {
		const int v = (i * i * 7 + i / 3) % 29;
		out.push_back((std::uint8_t)(v == 26 ? ' ' : v == 27 ? '\n' : v == 28 ? '.' : 'a' + v));
	}
	return out;
}

static std::string inflateString(const std::uint8_t *src, size_t n, size_t room, bool *ok) {
	std::vector<std::uint8_t> out(room);
	size_t len = room;
	*ok = Formats::inflateZlib(out.data(), &len, src, n);
	return std::string((const char *)out.data(), len);
}

TEST(inflate_stored_and_fixed) {
	bool ok;
	CHECK_EQ(inflateString(kStored, sizeof(kStored), 64, &ok), std::string("Gearhead Garage"));
	CHECK(ok);
	CHECK_EQ(inflateString(kFixed, sizeof(kFixed), 64, &ok), std::string("hello hello hello hello hello"));
	CHECK(ok);
}

TEST(inflate_dynamic) {
	const std::vector<std::uint8_t> want = dynamicText();
	std::vector<std::uint8_t> out(want.size());
	size_t len = out.size();
	CHECK(Formats::inflateZlib(out.data(), &len, kDynamic, sizeof(kDynamic)));
	CHECK_EQ(len, want.size());
	CHECK(out == want);
}

TEST(inflate_errors) {
	bool ok;
	// Too small an output buffer
	inflateString(kFixed, sizeof(kFixed), 10, &ok);
	CHECK(!ok);
	// A broken Adler-32
	std::vector<std::uint8_t> bad(kStored, kStored + sizeof(kStored));
	bad.back() ^= 1;
	inflateString(bad.data(), bad.size(), 64, &ok);
	CHECK(!ok);
	// Truncated
	inflateString(kDynamic, sizeof(kDynamic) / 2, 4000, &ok);
	CHECK(!ok);
}

static bool pixelIs(const Image &img, int x, int y, int r, int g, int b) {
	const std::uint8_t *p = &img.rgba[((size_t)y * img.w + x) * 4];
	return p[0] == r && p[1] == g && p[2] == b;
}

TEST(tga_truecolor_bottom_up) {
	// 2x2, 24 bits, bottom-left origin: the first row in the file is the bottom one
	std::uint8_t tga[18 + 12] = { 0, 0, 2 };
	tga[12] = 2;
	tga[14] = 2;
	tga[16] = 24;
	const std::uint8_t px[12] = { 255, 0, 0, 0, 255, 0, /* bottom: blue, green (BGR) */ 0, 0, 255, 255, 255, 255 };
	std::memcpy(tga + 18, px, 12);
	Image img;
	CHECK(Formats::decodeTGA(tga, sizeof(tga), img));
	CHECK_EQ(img.w, 2);
	CHECK(pixelIs(img, 0, 1, 0, 0, 255));   // bottom left: blue
	CHECK(pixelIs(img, 1, 1, 0, 255, 0));   // bottom right: green
	CHECK(pixelIs(img, 0, 0, 255, 0, 0));   // top left: red
	CHECK(pixelIs(img, 1, 0, 255, 255, 255));
}

TEST(tga_rle) {
	// 3x1 RLE true colour, top-left origin: a run of 2 red pixels and one raw green one
	std::uint8_t tga[] = { 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 1, 0, 24, 0x20,
		0x81, 0, 0, 255, 0x00, 0, 255, 0 };
	Image img;
	CHECK(Formats::decodeTGA(tga, sizeof(tga), img));
	CHECK(pixelIs(img, 0, 0, 255, 0, 0));
	CHECK(pixelIs(img, 1, 0, 255, 0, 0));
	CHECK(pixelIs(img, 2, 0, 0, 255, 0));
}

TEST(bmp8_roundtrip) {
	std::uint8_t palette[256 * 3] = { 0 };
	palette[3] = 10;
	palette[4] = 20;
	palette[5] = 30;
	const std::uint8_t idx[3 * 2] = { 0, 1, 0, 1, 1, 0 };
	std::vector<std::uint8_t> bmp;
	CHECK(Formats::encodeBMP8(3, 2, idx, palette, bmp));
	Image img;
	CHECK(Formats::decodeBMP(bmp.data(), bmp.size(), img));
	CHECK_EQ(img.w, 3);
	CHECK_EQ(img.h, 2);
	CHECK(pixelIs(img, 1, 0, 10, 20, 30));
	CHECK(pixelIs(img, 0, 0, 0, 0, 0));
	CHECK(pixelIs(img, 1, 1, 10, 20, 30));
	CHECK(pixelIs(img, 2, 1, 0, 0, 0));
}

TEST(jpeg_roundtrip) {
	// A smooth 32x24 picture through the encoder and back: close to the original
	const int w = 32, h = 24;
	std::vector<std::uint8_t> rgb((size_t)w * h * 3);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			std::uint8_t *p = &rgb[((size_t)y * w + x) * 3];
			p[0] = (std::uint8_t)(x * 8);
			p[1] = (std::uint8_t)(y * 10);
			p[2] = 128;
		}
	std::vector<std::uint8_t> jpg;
	CHECK(Formats::encodeJPEG(w, h, rgb.data(), 95, jpg));
	Image img;
	CHECK(Formats::decodeJPEG(jpg.data(), jpg.size(), img));
	CHECK_EQ(img.w, w);
	CHECK_EQ(img.h, h);
	int worst = 0;
	for (size_t i = 0; i < (size_t)w * h; i++)
		for (int c = 0; c < 3; c++)
			worst = std::max(worst, std::abs((int)img.rgba[i * 4 + c] - (int)rgb[i * 3 + c]));
	CHECK(worst < 24);
}

TEST(png_encode) {
	const std::uint8_t rgb[6] = { 1, 2, 3, 4, 5, 6 };
	std::vector<std::uint8_t> png;
	CHECK(Formats::encodePNG(2, 1, rgb, png));
	CHECK(png.size() > 8 && png[1] == 'P' && png[2] == 'N' && png[3] == 'G');
}
