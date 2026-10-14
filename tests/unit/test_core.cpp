// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <memory>

#include "core/config.h"
#include "core/geometry.h"
#include "core/str.h"
#include "core/stream.h"
#include "core/surface.h"
#include "platform/data_search.h"
#include "platform/fs.h"
#include "test.h"

using namespace Core;

TEST(str_format) {
	CHECK_EQ(format("%d-%s-%.2f", 42, "x", 1.5), std::string("42-x-1.50"));
	// Longer than the stack buffer
	const std::string big = format("%300s", "end");
	CHECK_EQ(big.size(), (size_t)300);
	CHECK_EQ(big.substr(297), std::string("end"));
}

TEST(str_case) {
	CHECK(equalsIgnoreCase("Data\\GFX24.dat", "data\\gfx24.DAT"));
	CHECK(!equalsIgnoreCase("abc", "abcd"));
	CHECK(compareIgnoreCase("abc", "ABD") < 0);
	CHECK(startsWith("Shot12p.bmp", "Shot"));
	CHECK(endsWith("Shot12p.bmp", "p.bmp"));
	CHECK(!endsWith("bmp", "p.bmp"));
	CHECK(startsWithIgnoreCase("PaintOnTex12", "paintontex"));
	std::string s = "MiXeD 1";
	toLower(s);
	CHECK_EQ(s, std::string("mixed 1"));
	toUpper(s);
	CHECK_EQ(s, std::string("MIXED 1"));
	CHECK(IgnoreCaseHash()("ABC") == IgnoreCaseHash()("abc"));
}

TEST(str_trim_substr) {
	std::string s = " \t padded \r\n";
	trim(s);
	CHECK_EQ(s, std::string("padded"));
	std::string e = "   ";
	trim(e);
	CHECK(e.empty());
	CHECK_EQ(substrOf("type", 5), std::string());
	CHECK_EQ(substrOf("type Tester", 5), std::string("Tester"));
	CHECK_EQ(lastChar(""), '\0');
	std::string d = "ab";
	deleteLastChar(d);
	deleteLastChar(d);
	deleteLastChar(d);
	CHECK(d.empty());
}

TEST(str_tokenizer) {
	Tokenizer t("  click 104   171 ");
	CHECK_EQ(t.nextToken(), std::string("click"));
	CHECK_EQ(t.nextToken(), std::string("104"));
	CHECK(!t.empty());
	CHECK_EQ(t.nextToken(), std::string("171"));
	CHECK(t.empty());
	CHECK_EQ(t.nextToken(), std::string());
}

TEST(geometry_rect) {
	Rect r(10, 10, 50, 30);
	CHECK_EQ(r.width(), 40);
	CHECK_EQ(r.height(), 20);
	CHECK(r.contains(10, 10));
	CHECK(!r.contains(50, 10)); // right and bottom are exclusive
	Rect c = r;
	c.clip(Rect(0, 0, 640, 20));
	CHECK(c == Rect(10, 10, 50, 20));
	Rect outside(700, 500, 710, 510);
	outside.clip(Rect(640, 480));
	CHECK(outside.isEmpty());
	CHECK(r.intersects(Rect(49, 29, 60, 40)));
	CHECK(!r.intersects(Rect(50, 10, 60, 40)));
	r.translate(5, -5);
	CHECK(r == Rect(15, 5, 55, 25));
}

TEST(stream_memory) {
	const byte data[] = { 0x01, 0x02, 0x03, 0x04, 0x00, 0x00, 0x80, 0x3f, 'a', '\r', '\n', 'b' };
	MemoryReadStream s(data, sizeof(data));
	CHECK_EQ(s.readUint32LE(), 0x04030201u);
	CHECK_EQ(s.readFloatLE(), 1.0f);
	CHECK_EQ(s.readLine(), std::string("a"));
	CHECK_EQ(s.readLine(), std::string("b"));
	CHECK(s.eos() || s.pos() == s.size());
	MemoryWriteStream w;
	w.writeUint32LE(0xDEADBEEF);
	w.writeString("xy");
	CHECK_EQ(w.size(), 6u);
	CHECK_EQ(readLE32(w.getData()), 0xDEADBEEFu);
}

TEST(surface_formats) {
	const PixelFormat rgb565 = PixelFormat::createFormatRGB565();
	byte r, g, b;
	rgb565.colorToRGB(rgb565.RGBToColor(255, 128, 8), r, g, b);
	CHECK_EQ((int)r, 255); // 5 bits replicated: 31 -> 255
	CHECK_EQ((int)g, 130); // 32 -> 128 | 2
	CHECK_EQ((int)b, 8);
	Surface s(4, 3, rgb565);
	s.fillRect(Rect(1, 1, 3, 2), 0x1234);
	CHECK_EQ(s.getPixel(1, 1), 0x1234u);
	CHECK_EQ(s.getPixel(0, 0), 0u);
	Surface d(4, 3, rgb565);
	d.transBlitFrom(s, Rect(4, 3), Point(1, 0), 0);
	CHECK_EQ(d.getPixel(2, 1), 0x1234u);
	CHECK_EQ(d.getPixel(3, 1), 0x1234u);
	CHECK_EQ(d.getPixel(1, 1), 0u);
	const Surface c = s.convertTo(PixelFormat::createFormatRGB24());
	CHECK_EQ(c.format.bytesPerPixel, 3);
}

TEST(fs_pattern) {
	CHECK(Platform::matchPattern("Mustang.CAR", "*.car"));
	CHECK(Platform::matchPattern("mechanic3.mek", "mechanic?.mek"));
	CHECK(!Platform::matchPattern("mechanic10.mek", "mechanic?.mek"));
	CHECK(Platform::matchPattern("a", "*"));
	CHECK(!Platform::matchPattern("abc", "*d"));
}

TEST(app_bundle_folder) {
	CHECK_EQ(Platform::appBundleFolder("/Applications/Gearhead Garage.app/Contents/Resources/"), std::string("/Applications"));
	CHECK_EQ(Platform::appBundleFolder("/Users/a/Games/Gearhead Garage.app/Contents/MacOS"), std::string("/Users/a/Games"));
	CHECK_EQ(Platform::appBundleFolder("/Game.app/"), std::string("/"));
	CHECK(Platform::appBundleFolder("/usr/local/bin/").empty());
	CHECK(Platform::appBundleFolder("").empty());
	CHECK(Platform::appBundleFolder("/x/.app/y").empty()); // a bare ".app" is no bundle
}

TEST(config_roundtrip) {
	const std::string path = "gearhead-tests.cfg";
	{
		Config c;
		c.load(path);
		c.registerDefault("volume", 192);
		c.registerDefault("scaling", "sharp"); // a string literal, not a bool
		CHECK_EQ(c.get("scaling"), std::string("sharp"));
		c.set("fix_original_bugs", "true");
		c.setInt("save_slot", 3);
		c.setOverride("save_slot", "5");
		CHECK_EQ(c.getInt("volume"), 192);
		CHECK(!c.hasKey("volume"));
		CHECK_EQ(c.getInt("save_slot"), 5);
		CHECK(c.save());
	}
	Config c;
	CHECK(c.load(path));
	CHECK(c.getBool("fix_original_bugs"));
	CHECK_EQ(c.getInt("save_slot"), 3); // the override is not saved
	std::remove(path.c_str());
}
