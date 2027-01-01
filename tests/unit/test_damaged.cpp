// SPDX-License-Identifier: GPL-3.0-or-later
// Damaged and crafted files: every reader refuses them or reads what makes sense, without reading or writing out
// of bounds, without an endless loop and without asking for gigabytes. Several of the cases need a size_t of 32
// bits to go wrong (the browser version, armhf): tools/web_tests.sh runs them in WebAssembly.
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <set>

#include "formats/image.h"
#include "formats/inflate.h"
#include "game/archive.h"
#include "game/car.h"
#include "game/comments.h"
#include "game/gearhead.h"
#include "game/mechanic.h"
#include "game/resources.h"
#include "game/scene3ds.h"
#include "game/tlv.h"
#include "platform/fs.h"
#include "platform/mixer.h"
#include "render/rasterizer.h"
#include "test.h"
#include "zlib_vectors.h"

using namespace Gearhead;

namespace {

typedef std::vector<byte> Bytes;

void put16(Bytes &v, uint32 x) {
	v.push_back((byte)x);
	v.push_back((byte)(x >> 8));
}

void put32(Bytes &v, uint32 x) {
	put16(v, x & 0xFFFF);
	put16(v, x >> 16);
}

void putFloat(Bytes &v, float f) {
	uint32 x;
	std::memcpy(&x, &f, 4);
	put32(v, x);
}

void put(Bytes &v, const Bytes &b) {
	v.insert(v.end(), b.begin(), b.end());
}

Bytes finish(TLVWriter &w) {
	MemoryWriteStream out;
	w.close(out);
	return Bytes(out.getData(), out.getData() + out.size());
}

/** A data folder in memory: Data\Cars\*.car and Data\*.3ds, or a folder of more cars and folders in it */
class MemoryFiles : public Platform::VirtualFiles {
public:
	std::map<std::string, Bytes> files; ///< by path
	bool isDirectory(const std::string &rel) const override {
		const std::map<std::string, Bytes>::const_iterator f = files.lower_bound(rel + "/");
		return rel.empty() || rel == "Data" || rel == "Data/Cars" || (f != files.end() && f->first.compare(0, rel.size() + 1, rel + "/") == 0);
	}
	bool isFile(const std::string &rel) const override { return files.count(rel) != 0; }
	std::vector<std::string> list(const std::string &rel) const override {
		const std::string folder = rel.empty() ? rel : rel + "/";
		std::set<std::string> names;
		if (rel.empty())
			names.insert("Data");
		if (rel == "Data")
			names.insert("Cars");
		for (const auto &f : files)
			if (f.first.compare(0, folder.size(), folder) == 0)
				names.insert(f.first.substr(folder.size(), f.first.find('/', folder.size()) - folder.size()));
		return std::vector<std::string>(names.begin(), names.end());
	}
	SeekableReadStream *open(const std::string &rel) override {
		const std::map<std::string, Bytes>::const_iterator f = files.find(rel);
		return f == files.end() ? nullptr : new MemoryReadStream(f->second.data(), (uint32)f->second.size());
	}
};

/** An engine that has read @p files, without a screen */
struct Game {
	MemoryFiles *files = new MemoryFiles(), *extraFiles = nullptr;
	std::string oldData = Platform::dataDir();
	GearheadEngine *engine = nullptr;

	/** @p extra: the files of a folder of more cars */
	explicit Game(const std::map<std::string, Bytes> &f, const std::map<std::string, Bytes> &extra = {}) {
		files->files = f;
		Platform::mountVirtualFiles("/damaged", files);
		Platform::setDataDir("/damaged");
		if (!extra.empty()) {
			extraFiles = new MemoryFiles();
			extraFiles->files = extra;
			Platform::mountVirtualFiles("/extra", extraFiles);
			Platform::setCarsDir("/extra");
		}
		engine = new GearheadEngine();
		engine->_res = new Resources();
		engine->_res->init(PixelFormat::createFormatRGB565());
		engine->_cars.loadAll(*engine->_res);
	}
	~Game() {
		delete engine;
		Platform::setDataDir(oldData);
		Platform::mountVirtualFiles("/damaged", nullptr);
		Platform::mountVirtualFiles("/extra", nullptr);
		Platform::setCarsDir(std::string());
	}
};

struct CarSpec {
	int id = 1;
	int skill = 0;
	int meshIndex = 0;
	bool vertices = true;
	bool parts = true;
	std::vector<int> attachDep, removeDep; ///< of part 10 (part 11 needs part 10 when there are any)
	std::vector<float> factoryColour;
};

/** A car of two parts and one triangle */
Bytes makeCar(const CarSpec &spec) {
	TLVWriter w;
	w.open(kTag_CARFILE);
	w.begin(kTag_CARDATA);
	w.writeInt(kTag_CD_ID, spec.id);
	w.writeString(kTag_CD_NAME, "Test");
	w.writeInt(kTag_CD_MINSKILL, spec.skill);
	if (!spec.factoryColour.empty()) {
		w.begin(kTag_CD_FACTORYCOLOR);
		for (float f : spec.factoryColour)
			w.appendFloat(f);
		w.end();
	}
	for (int id = 10; id < 12 && spec.parts; id++) {
		w.begin(kTag_CD_PARTDATA);
		w.writeInt(kTag_PD_ID, id);
		w.writeInt(kTag_PD_REGION, 1);
		w.writeString(kTag_PD_NAME, "Part");
		w.writeString(kTag_PD_MESHNAME, id == 10 ? "#part" : "#other");
		w.writeFloat(kTag_PD_COSTMAX, 100.0f);
		const std::vector<int> *deps[2] = { &spec.attachDep, &spec.removeDep };
		for (int k = 0; k < 2; k++) {
			if (deps[k]->empty())
				continue;
			w.begin(k ? kTag_PD_REMOVEDEP : kTag_PD_ATTACHDEP);
			for (int d : id == 10 ? *deps[k] : std::vector<int>{ 10 })
				w.appendInt(d);
			w.end();
		}
		w.end();
	}
	w.begin(kTag_CD_AUTOMESH);
	w.writeString(kTag_MESH_NAME, "#part");
	w.writeInt(kTag_MESH_INDEX, spec.meshIndex);
	for (int i = 0; i < 3 && spec.vertices; i++) {
		w.begin(kTag_MESH_VERT);
		w.begin(kTag_VERT_LOC);
		w.appendFloat(i == 1 ? 1.0f : 0.0f);
		w.appendFloat(i == 2 ? 1.0f : 0.0f);
		w.appendFloat(0.0f);
		w.end();
		w.end();
	}
	w.begin(kTag_MESH_POLY);
	w.writeInt(kTag_POLY_VERTINDEX1, 0);
	w.writeInt(kTag_POLY_VERTINDEX2, 1);
	w.writeInt(kTag_POLY_VERTINDEX3, 2);
	w.end();
	w.end();
	w.end();
	return finish(w);
}

/** A mechanic with car @p carId, a part 10 of @p partModel on it and one in the parts bin */
Bytes makeMechanic(int carId, int partModel) {
	TLVWriter w;
	w.open(kTag_MECHANICFILE);
	w.begin(kTag_MECHANIC);
	w.writeString(kTag_MECH_NAME, "Tester");
	w.writeInt(kTag_MECH_ID, 3);
	w.writeFloat(kTag_MECH_CASH, 1234.0f);
	w.writeInt(kTag_MECH_LASTAUTONUM, 0);
	w.begin(kTag_MECH_PARTSBANK);
	w.writeInt(kTag_PBANK_AUTOID, carId);
	w.begin(kTag_PBANK_INBINPART);
	w.writeInt(kTag_PART_ID, 10);
	w.writeInt(kTag_PART_AUTOID, partModel);
	w.end();
	w.end();
	w.begin(kTag_MECH_AUTO);
	w.writeInt(kTag_CAR_ID, carId);
	w.writeInt(kTag_CAR_CAREERNUM, 0);
	w.begin(kTag_CAR_PART);
	w.writeInt(kTag_PART_ID, 10);
	w.writeInt(kTag_PART_AUTOID, partModel);
	w.writeInt(kTag_PART_CONDITION, 3);
	w.end();
	w.end();
	return finish(w);
}

bool loadMechanic(Mechanic &m, const Bytes &mek, bool *carUnreadable = nullptr) {
	MemoryReadStream s(mek.data(), (uint32)mek.size());
	return m.load(s, carUnreadable);
}

/** A bitmap chunk of @p dataSize bytes with the sizes it claims */
TLVChunk *makeBitmap(int w, int h, int format, uint32 dataSize) {
	TLVWriter t;
	t.open(kTag_CARFILE);
	t.begin(kTag_TEX_BITMAP);
	t.writeInt(kTag_BITMAP_WIDTH, w);
	t.writeInt(kTag_BITMAP_HEIGHT, h);
	t.writeInt(kTag_BITMAP_FORMAT, format);
	const Bytes data(dataSize, 0xFF);
	t.writeBlob(kTag_BITMAP_DATA, data.data(), dataSize);
	const Bytes file = finish(t);
	MemoryReadStream s(file.data(), (uint32)file.size());
	return TLVReader::parseFile(s, kTag_CARFILE);
}

Bytes makeTGA(int type, int w, int h, int bits, uint32 dataSize) {
	Bytes d(12, 0);
	d[2] = (byte)type;
	put16(d, w);
	put16(d, h);
	d.push_back((byte)bits);
	d.push_back(0x20);
	d.resize(18 + dataSize, 0x41);
	return d;
}

Bytes makeBMP(uint32 w, uint32 h, int bits, uint32 dataSize) {
	Bytes d = { 'B', 'M' };
	put32(d, 0);
	put32(d, 0);
	put32(d, 54);
	put32(d, 40);
	put32(d, w);
	put32(d, h);
	put16(d, 1);
	put16(d, bits);
	d.resize(54 + dataSize, 0);
	return d;
}

/**
 * A grey JPEG one block wide with its own tables: the DC differences have 15 bits (all ones: 32767), the other
 * coefficients are zero, and @p quant multiplies them
 */
Bytes makeJPEG(int blocks, byte dcSymbol, byte quant, int scans) {
	Bytes d = { 0xFF, 0xD8, 0xFF, 0xDB, 0, 67, 0 };
	d.insert(d.end(), 64, quant);
	put(d, { 0xFF, 0xC0, 0, 11, 8, (byte)(blocks * 8 >> 8), (byte)(blocks * 8), 0, 8, 1, 1, 0x11, 0 });
	for (int tc = 0; tc < 2; tc++) {
		// One code, a single 0 bit
		put(d, { 0xFF, 0xC4, 0, 20, (byte)(tc << 4), 1 });
		d.insert(d.end(), 15, 0);
		d.push_back(tc ? 0 : dcSymbol);
	}
	for (int s = 0; s < scans; s++) {
		put(d, { 0xFF, 0xDA, 0, 8, 1, 1, 0, 0, 63, 0 });
		uint32 bits = 0, count = 0;
		auto bit = [&](int b) {
			bits = bits << 1 | b;
			if (++count % 8)
				return;
			d.push_back((byte)bits);
			if ((byte)bits == 0xFF)
				d.push_back(0);
		};
		for (int i = 0; i < blocks; i++) {
			bit(0);
			for (int k = 0; k < 15; k++)
				bit(1);
			bit(0);
		}
		while (count % 8)
			bit(1);
	}
	put(d, { 0xFF, 0xD9 });
	return d;
}

Bytes chunk3DS(uint16 id, const Bytes &body) {
	Bytes v;
	put16(v, id);
	put32(v, (uint32)body.size() + 6);
	put(v, body);
	return v;
}

/** A 3DS file with one object "a" of @p mesh chunks */
Bytes make3DS(const Bytes &mesh) {
	Bytes object = { 'a', 0 };
	put(object, chunk3DS(0x4100, mesh));
	return chunk3DS(0x4D4D, chunk3DS(0x3D3D, chunk3DS(0x4000, object)));
}

Bytes faces3DS(int claimed, int count) {
	Bytes b;
	put16(b, claimed);
	for (int i = 0; i < count; i++)
		for (int k = 0; k < 4; k++)
			put16(b, k % 3);
	return chunk3DS(0x4120, b);
}

/** A data archive of one member */
Bytes makeArchive(const Bytes &stored, uint32 flags, uint32 offset, uint32 storedSize, uint32 size, uint32 next) {
	const CLibArchive key;
	Bytes d = { 'x', 0 };
	const char magic[9] = "cLib!317";
	for (int i = 0; i < 16; i++)
		d.push_back(i < 8 ? (byte)magic[i] : 0);
	Bytes entry(0x13C, 0);
	const uint32 fields[5] = { flags, offset, storedSize, size, next };
	for (int i = 0; i < 5; i++)
		writeLE32(&entry[i * 4], fields[i]);
	std::memcpy(&entry[0x1C], "a.txt", 5);
	key.xorKeyStream(entry.data(), (uint32)entry.size());
	put(d, entry);
	Bytes body = stored;
	key.xorKeyStream(body.data(), (uint32)body.size());
	put(d, body);
	return d;
}

std::string readMember(const Bytes &file) {
	CLibArchive a;
	if (!a.open(new MemoryReadStream(file.data(), (uint32)file.size()), "test.dat"))
		return "<no archive>";
	std::unique_ptr<SeekableReadStream> s(a.createReadStreamForMember("A.TXT"));
	return s ? s->readString() : "<null>";
}

} // namespace

TEST(damaged_tlv_sizes) {
	// A child whose size wraps the position back to itself (an endless loop, also for the list of the
	// mechanics), and one that claims the whole address space
	const uint32 kChildren[3][2] = { { 0x80000066, 0xFFFFFFF8 }, { 0x00000066, 0xFFFFFFF0 }, { 0x20000003, 0xFFFFFFFF } };
	for (const uint32 *child : kChildren) {
		Bytes d;
		put32(d, 0x80000000 | kTag_MECHANICFILE);
		put32(d, 8);
		put32(d, child[0]);
		put32(d, child[1]);
		MemoryReadStream s(d.data(), (uint32)d.size());
		CHECK(TLVReader::parse(s) == nullptr);
		MemoryReadStream s2(d.data(), (uint32)d.size());
		CHECK(TLVReader::parseHeader(s2, kTag_MECHANICFILE, kTag_MECHANIC, { kTag_MECH_NAME }) == nullptr);
		MechSummary summary;
		MemoryReadStream s3(d.data(), (uint32)d.size());
		CHECK(!summary.load(s3));
	}
	// Lists in lists without an end
	Bytes nested;
	for (uint32 i = 0; i < 1000; i++) {
		put32(nested, 0x80000001);
		put32(nested, (1000 - i - 1) * 8);
	}
	MemoryReadStream s(nested.data(), (uint32)nested.size());
	CHECK(TLVReader::parse(s) == nullptr);
}

TEST(damaged_bitmap_sizes) {
	// w * h * 4 wraps to 16 bytes or to nothing, does not fit an int, is wider than a Surface, or is much for a small file
	const int kSizes[6][2] = { { 0x40000004, 1 }, { 65536, 65536 }, { 46341, 46341 }, { 65537, 1 }, { 4096, 4096 }, { -5, 3 } };
	for (const int *size : kSizes) {
		std::unique_ptr<TLVChunk> file(makeBitmap(size[0], size[1], 24, 300));
		const TLVChunk &bm = *file->find(kTag_TEX_BITMAP);
		int w, h;
		Bytes rgba;
		CHECK(!decodeBitmapPixels(bm, w, h, rgba));
		CHECK(decodeBitmapSurface(bm, PixelFormat::createFormatRGB565()) == nullptr);
		Texture3D tex;
		decodeTextureBitmap(bm, tex);
		CHECK_EQ(tex.size, 1);
	}
	// Up to the limit they are read; pixels that are missing at the end stay black
	std::unique_ptr<TLVChunk> file(makeBitmap(Formats::kMaxImageSize, 2, 24, Formats::kMaxImageSize * 6 - 3));
	std::unique_ptr<Surface> s(decodeBitmapSurface(*file->find(kTag_TEX_BITMAP), PixelFormat::createFormatRGB565()));
	CHECK(s && s->w == Formats::kMaxImageSize && s->h == 2);
	if (s) {
		CHECK_EQ(s->getPixel(s->w - 2, 1), 0xFFFFu);
		CHECK_EQ(s->getPixel(s->w - 1, 1), 0u);
	}
}

TEST(damaged_pictures) {
	Formats::Image img;
	// Where size_t has 32 bits the sizes in bytes wrap to 0
	const Bytes bmp = makeBMP(65536, 65536, 24, 4096), flipped = makeBMP(1, 0x80000000, 24, 4096);
	CHECK(!Formats::decodeBMP(bmp.data(), bmp.size(), img));
	CHECK(!Formats::decodeBMP(flipped.data(), flipped.size(), img));
	const Bytes tga = makeTGA(2, 32768, 32768, 32, 4096);
	CHECK(!Formats::decodeTGA(tga.data(), tga.size(), img));
	// The header of a BMP points past its end, also when the sum wraps
	Bytes header = makeBMP(2, 2, 8, 4096);
	CHECK(Formats::decodeBMP(header.data(), header.size(), img));
	writeLE32(&header[14], 0xFFFFFFF8);
	CHECK(!Formats::decodeBMP(header.data(), header.size(), img));
	header = makeBMP(2, 2, 24, 16);
	CHECK(Formats::decodeBMP(header.data(), header.size(), img));
	writeLE32(&header[10], 0xFFFFFFF8);
	CHECK(!Formats::decodeBMP(header.data(), header.size(), img));
	// Fewer bytes than the pixels need, plain and run-length encoded (a run has 128 at most)
	const Bytes plain = makeTGA(2, 4096, 4096, 24, 4096), rle = makeTGA(10, 4096, 4096, 24, 4096);
	CHECK(!Formats::decodeTGA(plain.data(), plain.size(), img));
	CHECK(!Formats::decodeTGA(rle.data(), rle.size(), img));
	Bytes runs = makeTGA(10, 256, 1, 24, 8);
	runs[18] = runs[22] = 0xFF;
	CHECK(Formats::decodeTGA(runs.data(), runs.size(), img));
	CHECK_EQ(img.w, 256);
	// A colour map with entries of one bit, a byte each
	Bytes map = makeTGA(1, 1, 1, 8, 1);
	map[1] = 1;
	map[5] = 1;
	map[7] = 1;
	map.shrink_to_fit();
	CHECK(!Formats::decodeTGA(map.data(), map.size(), img));
}

TEST(damaged_jpeg) {
	Formats::Image img;
	// The DC differences add up: 300 * 32767 * 255 does not fit an int
	const Bytes sums = makeJPEG(300, 15, 255, 1);
	CHECK(Formats::decodeJPEG(sums.data(), sums.size(), img));
	CHECK_EQ(img.h, 2400);
	// More bits than a difference has
	const Bytes wide = makeJPEG(2, 32, 1, 1);
	CHECK(!Formats::decodeJPEG(wide.data(), wide.size(), img));
	// The same component again and again, each time a whole picture of work
	const Bytes twice = makeJPEG(2, 15, 1, 2);
	CHECK(!Formats::decodeJPEG(twice.data(), twice.size(), img));
	const Bytes large = makeJPEG(Formats::kMaxImageSize / 8 + 1, 15, 1, 1);
	CHECK(!Formats::decodeJPEG(large.data(), large.size(), img));
}

TEST(damaged_wav) {
	// A chunk length that leads back to the same chunk where size_t has 32 bits
	Bytes w = { 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'j', 'u', 'n', 'k' };
	put32(w, 0xFFFFFFF8);
	w.resize(64, 0);
	CHECK(Platform::decodeWav(w.data(), w.size()) == nullptr);
}

TEST(mixer_short_loop) {
	// One frame of a clip far above the output rate: every step goes round it many times
	Platform::Mixer::setOutputRate(22050);
	auto clip = std::make_shared<Platform::PcmClip>();
	clip->rate = 2000000000;
	clip->samples.assign(1, 1000);
	const Platform::Mixer::Handle loop = Platform::Mixer::play(clip, true, Platform::Mixer::kSfx);
	std::int16_t out[2 * 100];
	Platform::Mixer::mix(out, 100);
	CHECK_EQ(out[198], 1000);
	Platform::Mixer::stop(loop);
}

TEST(damaged_archive) {
	const uint32 kBody = 2 + 16 + 0x13C, kNone = 0;
	const Bytes text = { 'h', 'i' }, packed(kFixed, kFixed + sizeof(kFixed));
	CHECK_EQ(readMember(makeArchive(text, 0, kBody, 2, 2, kNone)), std::string("hi"));
	CHECK_EQ(readMember(makeArchive(packed, 2, kBody, (uint32)packed.size(), 29, kNone)), std::string("hello hello hello hello hello"));
	// Sizes that the file, or DEFLATE, cannot have
	CHECK_EQ(readMember(makeArchive(text, 0, kBody, 0xFFFFFFFF, 2, kNone)), std::string("<null>"));
	CHECK_EQ(readMember(makeArchive(text, 0, 0xFFFFFFFF, 2, 2, kNone)), std::string("<null>"));
	CHECK_EQ(readMember(makeArchive(packed, 2, kBody, (uint32)packed.size(), 0xFFFFFFFF, kNone)), std::string("<null>"));
	// The next entry one byte further, and at the end of the address space
	CHECK_EQ(readMember(makeArchive(text, 0, kBody, 2, 2, 19)), std::string("hi"));
	CHECK_EQ(readMember(makeArchive(text, 0, kBody, 2, 2, 0xFFFFFFF0)), std::string("hi"));
	CHECK(Formats::canInflateTo(1, 1032) && !Formats::canInflateTo(1, 2064));
}

TEST(damaged_comments) {
	// Each variable holds the next one 100 times
	std::string file, text = "%a";
	for (char v = 'a'; v < 'j'; v++) {
		file += std::string("%") + v + "=T:\"";
		for (int i = 0; i < 100; i++)
			file += std::string("%") + (char)(v + 1);
		file += "\"\n";
	}
	Comments c;
	c.parse(file);
	CHECK_EQ(c.vars().size(), (size_t)9);
	c.expand(text, [](const std::string &, int) { return 0; });
	CHECK(text.size() < 0x20000);
}

TEST(damaged_3ds) {
	Bytes vertices;
	put16(vertices, 3);
	for (int i = 0; i < 9; i++)
		putFloat(vertices, i % 4 ? 0.0f : 1.0f);
	const Bytes verts = chunk3DS(0x4110, vertices);

	std::map<std::string, Bytes> files;
	files["Data/good.3ds"] = make3DS([&] { Bytes m = verts; put(m, faces3DS(2, 2)); return m; }());
	// A second list of faces, shorter than the first
	files["Data/faces.3ds"] = make3DS([&] { Bytes m = verts; put(m, faces3DS(2000, 2000)); put(m, faces3DS(1, 1)); return m; }());
	// More faces and vertices than the chunks have
	files["Data/count.3ds"] = make3DS([&] { Bytes m = verts, few; put16(few, 0xFFFF); put(m, chunk3DS(0x4110, few)); put(m, faces3DS(0xFFFF, 2)); return m; }());
	// A material's length leads back to a chunk before it: an endless loop
	Bytes back;
	put16(back, 0x1234);
	put32(back, 6);
	put16(back, 0xAFFF);
	put32(back, 0xFFFFFFFA);
	files["Data/wrap.3ds"] = chunk3DS(0x4D4D, chunk3DS(0x3D3D, back));

	Game game(files);
	const struct { const char *file; int meshes; size_t vertices, polys; } kExpected[4] = {
		{ "good.3ds", 1, 3, 2 }, { "faces.3ds", 1, 3, 1 }, { "count.3ds", 1, 3, 2 }, { "wrap.3ds", 0, 0, 0 } };
	for (const auto &e : kExpected) {
		Scene3DS scene;
		CHECK(scene.load(*game.engine->_res, "Data\\", e.file));
		const SceneMesh *m = scene.findMesh("a");
		CHECK_EQ(m ? 1 : 0, e.meshes);
		if (m) {
			CHECK_EQ(m->mesh.vertices.size(), e.vertices);
			CHECK_EQ(m->mesh.polys.size(), e.polys);
			CHECK_EQ(m->materials.size(), e.polys);
		}
	}
}

TEST(damaged_vertices) {
	// Corners that are no number, infinite or so far away that clipping them does not leave them near the picture:
	// the triangle is left out
	Render::Rasterizer r(64, 64);
	r.setProjection(1.0f, 1.0f, 1000.0f);
	r.clear(0, 0, 0);
	const float inf = std::numeric_limits<float>::infinity();
	for (float bad : { std::numeric_limits<float>::quiet_NaN(), inf, -inf, 1e30f, -1e30f }) {
		Render::Vertex v[3] = { { 0, 0, 2, 0, 0, 1, 1, 1, 1 }, { 1, 0, 2, 0, 0, 1, 1, 1, 1 }, { 0, 1, 2, 0, 0, 1, 1, 1, 1 } };
		v[1].x = bad;
		r.drawTriangle(v[0], v[1], v[2], Render::DrawState());
		v[1].x = 1;
		v[2].y = bad;
		r.drawTriangle(v[0], v[1], v[2], Render::DrawState());
	}
	r.drawTriangle({ 1, -1, 2, 0, 0, 1, 1, 1, 1 }, { 1, 1, 1e30f, 0, 0, 1, 1, 1, 1 }, { -1, 0, 1e30f, 0, 0, 1, 1, 1, 1 }, Render::DrawState());
	r.clear(0, 0, 0);
	r.drawTriangle({ 0, 0, 2, 0, 0, 1, 1, 1, 1 }, { 1, 0, 2, 0, 0, 1, 1, 1, 1 }, { 0, 1, 2, 0, 0, 1, 1, 1, 1 }, Render::DrawState());
	r.finish();
	CHECK_EQ(r.pixels()[28 * 64 + 36], 0xFFFF);
}

TEST(damaged_car_meshes) {
	CarSpec good, huge, hollow, empty;
	huge.id = 2;
	huge.meshIndex = 0x7FFFFFFF;
	hollow.id = 3;
	hollow.vertices = false;
	empty.id = 4;
	empty.parts = false;
	Game game({ { "Data/Cars/1.car", makeCar(good) }, { "Data/Cars/2.car", makeCar(huge) }, { "Data/Cars/3.car", makeCar(hollow) },
	            { "Data/Cars/4.car", makeCar(empty) } });
	CarList &cars = game.engine->_cars;
	CHECK_EQ(cars.models().size(), (size_t)4);
	const CarModel *m = cars.find(1, true);
	CHECK(m && m->_meshes.size() == 1 && m->_meshes[0]->polys.size() == 1 && m->_parts[0]->meshIndex == 0);
	// A mesh index without a list for it
	m = cars.find(2, true);
	CHECK(m && m->_meshes.empty() && m->_parts[0]->meshIndex == -1);
	// Polygons without vertices: nothing to draw, nothing to hit
	m = cars.find(3, true);
	CHECK(m && m->_meshes.size() == 1 && m->_meshes[0]->polys.empty());
	float t = 0.0f;
	CHECK(m && !rayHitsMesh(*m->_meshes[0], Mat4(), Vec3(0, 0, -5), Vec3(0, 0, 1), t));
	// Not a car
	CHECK(cars.find(4, false) != nullptr && cars.find(4, true) == nullptr && cars.isUnreadable(4) && !cars.isUnreadable(5));
}

TEST(damaged_car_circular_parts) {
	// Parts 10 and 11 need each other, to go on and to come off
	CarSpec circle;
	circle.attachDep = circle.removeDep = { 11 };
	Game game({ { "Data/Cars/1.car", makeCar(circle) } });
	CarModel *model = game.engine->_cars.find(1, true);
	CHECK(model != nullptr);
	if (!model)
		return;
	CarInstance car(model, game.engine->_rnd);
	CHECK(!car.installRandomPart(10, 3.0f, 0.0f, 100, true));
	CHECK(car._parts.empty());
	for (const PartDef *def : model->_parts)
		car._parts.push_back(createPart(model, def, 3, game.engine->_rnd));
	car.removePartRecursive(10);
	CHECK(car._parts.empty());
}

TEST(damaged_save_foreign_part) {
	// A part of car 2, whose mesh car 1 does not have
	CarSpec one, two;
	two.id = 2;
	two.meshIndex = 50;
	Game game({ { "Data/Cars/1.car", makeCar(one) }, { "Data/Cars/2.car", makeCar(two) } });
	Mechanic m;
	CHECK(loadMechanic(m, makeMechanic(1, 1)));
	CHECK(m._car && m._car->_parts.size() == 1 && m._bank && m._bank->bin.size() == 1);
	CHECK(loadMechanic(m, makeMechanic(1, 2)));
	CHECK(m._car && m._car->_parts.empty() && m._bank && m._bank->bin.empty());
	if (m._car)
		m._car->showRegion(0, true);
}

TEST(damaged_car_file_keeps_save) {
	const Bytes good = makeCar(CarSpec());
	Game game({ { "Data/Cars/1.car", good } });
	// Cut after the header, which is all that is read when the game starts
	game.files->files["Data/Cars/1.car"].resize(good.size() - 10);
	Mechanic m;
	m.init("Before", 7, 5.0f, 1);
	bool carUnreadable = false;
	CHECK(!loadMechanic(m, makeMechanic(1, 1), &carUnreadable));
	CHECK(carUnreadable);
	CHECK_EQ(m._name, std::string("Before"));
	CHECK_EQ(m._id, 7);
	// Another car's part only
	CHECK(!loadMechanic(m, makeMechanic(9, 1)));
	// A car that the game does not have at all is left out, as in the original (the sign-in asks before)
	carUnreadable = false;
	CHECK(loadMechanic(m, makeMechanic(9, 9), &carUnreadable));
	CHECK(!carUnreadable && m._cars.empty());
	// The file is back (a browser's connection): everything is there
	game.files->files["Data/Cars/1.car"] = good;
	CHECK(loadMechanic(m, makeMechanic(1, 1)));
	CHECK(m._car && m._car->_parts.size() == 1);
}

TEST(damaged_car_header_keeps_save) {
	// Cut before the game starts (a copy that stopped half way): the header is refused too, so the game does
	// not know which car it was. The save must not lose one it does not find then
	CarSpec other;
	other.id = 2;
	Bytes cut = makeCar(CarSpec());
	cut.resize(cut.size() / 2);
	Game game({ { "Data/Cars/1.car", cut }, { "Data/Cars/2.car", makeCar(other) } });
	Mechanic m;
	bool carUnreadable = false;
	CHECK(!loadMechanic(m, makeMechanic(1, 1), &carUnreadable));
	CHECK(carUnreadable);
	// A mechanic who needs only cars that are there signs in
	carUnreadable = false;
	CHECK(loadMechanic(m, makeMechanic(2, 2), &carUnreadable));
	CHECK(!carUnreadable && m._car && m._car->_parts.size() == 1);
}

// ---- more cars than the game's own (--cars)

TEST(extra_cars_listed) {
	CarSpec one, two, again, three;
	two.id = 2;
	three.id = 3;
	Game game({ { "Data/Cars/1.car", makeCar(one) } },
	          { { "b.CAR", makeCar(two) }, { "c.car", makeCar(three) }, { "a.car", makeCar(again) }, { "._b.car", { 1 } }, { "readme.txt", { 1 } } });
	CarList &cars = game.engine->_cars;
	// The game's own car 1 stays, and what is not a car file is not taken for a damaged one
	CHECK_EQ(cars.models().size(), (size_t)3);
	CHECK_EQ(cars.ownModels().size(), (size_t)1);
	const CarModel *m = cars.find(1, false);
	CHECK(m && !m->_extra);
	m = cars.find(3, true);
	CHECK(m && m->_extra && m->_parts.size() == 2 && m->_meshes.size() == 1);
	CHECK(!cars.isUnreadable(9));
}

TEST(extra_cars_random_pool) {
	std::map<std::string, Bytes> own, extra;
	for (int i = 1; i <= 4; i++) {
		CarSpec c;
		c.id = i;
		c.skill = i - 1;
		own[format("Data/Cars/%d.car", i)] = makeCar(c);
	}
	for (int i = 10; i < 30; i++) {
		CarSpec c;
		c.id = i;
		c.skill = i == 10 ? 0 : 2;
		extra[format("%d.car", i)] = makeCar(c);
	}
	MsvcRandom rnd, same;
	{
		// As the original draws it: from every car, and no random number is taken
		Game game(own);
		rnd.setSeed(1);
		same.setSeed(1);
		CHECK(&game.engine->_cars.randomPool(rnd, 0) == &game.engine->_cars.models());
		CHECK_EQ(rnd.frand(1.0f), same.frand(1.0f));
	}
	Game game(own, extra);
	const CarList &cars = game.engine->_cars;
	// Of 1 and 1 cars half are extra ones, of 2 and 1 a third, of 4 and 20 still only half
	const int skills[] = { 0, 1, 3 };
	const double shares[] = { 0.5, 1.0 / 3, 0.5 };
	for (int k = 0; k < 3; k++) {
		int n = 0;
		for (int i = 0; i < 6000; i++)
			n += &cars.randomPool(rnd, skills[k]) != &cars.ownModels();
		CHECK(std::abs(n / 6000.0 - shares[k]) < 0.03);
	}
	// None that the skill allows
	Game hard(own, { { "9.car", extra["12.car"] } });
	CHECK(&hard.engine->_cars.randomPool(rnd, 0) == &hard.engine->_cars.ownModels());
}

TEST(extra_cars_folders) {
	// A few cars in a folder of their own beside many: each comes up as often as one of the game's
	std::map<std::string, Bytes> own, extra;
	for (int i = 1; i <= 30; i++) {
		CarSpec c;
		c.id = i;
		c.skill = i == 30 ? 3 : 0;
		(i <= 4 ? own : extra)[format(i <= 4 ? "Data/Cars/%d.car" : i <= 26 ? "%d.car" : i <= 29 ? "few/%d.car" : "hard/%d.car", i)] = makeCar(c);
	}
	extra["few/again.car"] = extra["5.car"];
	extra["few/deeper/31.car"] = { 1 };
	extra["none/readme.txt"] = { 1 };
	Game game(own, extra);
	const CarList &cars = game.engine->_cars;
	CHECK_EQ(cars.models().size(), (size_t)30);
	MsvcRandom rnd;
	rnd.setSeed(1);
	int ofGame = 0, many = 0, few = 0, hard = 0;
	for (int i = 0; i < 14000; i++) {
		const std::vector<CarModel *> &pool = cars.randomPool(rnd, 0);
		ofGame += pool.size() == 4 && !pool[0]->_extra;
		many += pool.size() == 22 && pool[0]->_extra;
		few += pool.size() == 3 && pool[0]->_id == 27;
		hard += pool[0]->_id == 30;
	}
	// Half the game's; the rest 4 (of 22, no more than the game has) to 3
	CHECK_EQ(ofGame + many + few, 14000);
	CHECK(std::abs(ofGame / 14000.0 - 0.5) < 0.02);
	CHECK(std::abs(few / 14000.0 - 0.5 * 3 / 7) < 0.02);
	// None that the skill does not allow, and one it allows now
	CHECK_EQ(hard, 0);
	for (int i = 0; i < 1000; i++)
		hard += cars.randomPool(rnd, 3)[0]->_id == 30;
	CHECK(hard > 0);
}

TEST(factory_colour) {
	const float nan = std::numeric_limits<float>::quiet_NaN();
	CarSpec plain, steel, odd, cut;
	steel.id = 2;
	steel.factoryColour = { 0.5f, 0.25f, 0.75f };
	odd.id = 3;
	odd.factoryColour = { 1e30f, nan, -1.0f };
	cut.id = 4;
	cut.factoryColour = { 0.5f };
	Game game({ { "Data/Cars/1.car", makeCar(plain) }, { "Data/Cars/2.car", makeCar(steel) },
	            { "Data/Cars/3.car", makeCar(odd) }, { "Data/Cars/4.car", makeCar(cut) } });
	for (Vec3 &c : game.engine->_paintColors)
		c = Vec3(0.125f, 0.125f, 0.125f);
	// The random colour of the original, or the factory's: the same random numbers are taken
	const int expected[4][3] = { { 33, 32, 33 }, { 132, 65, 198 }, { 255, 0, 0 }, { 0, 0, 0 } };
	float next = 0.0f;
	for (int i = 0; i < 4; i++) {
		CarModel *model = game.engine->_cars.find(i + 1, true);
		CHECK(model != nullptr);
		if (!model)
			return;
		MsvcRandom rnd;
		rnd.setSeed(5);
		CarInstance car(model, rnd);
		for (int k = 0; k < 3; k++)
			CHECK_EQ((int)car._paintTexture.rgba[k], expected[i][k]);
		const float after = rnd.frand(1.0f);
		CHECK(i == 0 || after == next);
		next = after;
	}
}

TEST(extra_cars_unloaded) {
	CarSpec one, two;
	two.id = 2;
	Game game({ { "Data/Cars/1.car", makeCar(one) } }, { { "2.car", makeCar(two) } });
	CarList &cars = game.engine->_cars;
	CarModel *own = cars.find(1, true), *extra = cars.find(2, false);
	CHECK(own && extra);
	if (!own || !extra)
		return;
	const PartDef *def = nullptr;
	{
		Mechanic m;
		CHECK(loadMechanic(m, makeMechanic(2, 2)));
		CHECK(m._car && m._car->_parts.size() == 1);
		if (!m._car || m._car->_parts.empty())
			return;
		def = m._car->_parts[0]->def;
		// In use
		CHECK_EQ(extra->_instances, 1);
		cars.unloadUnused();
		CHECK(extra->isLoaded() && !extra->_meshes.empty());
	}
	CHECK_EQ(extra->_instances, 0);
	// Not yet: it is the only one
	cars.unloadUnused(1);
	CHECK(extra->isLoaded());
	cars.unloadUnused();
	CHECK(!extra->isLoaded() && extra->_meshes.empty());
	// The game's own stay, as in the original
	CHECK(own->isLoaded());
	// The parts' definitions stay where they are, also when the model is loaded again
	CHECK(extra->_parts.size() == 2 && extra->_parts[0] == def);
	CHECK(cars.find(2, true) == extra && extra->_meshes.size() == 1);
	CHECK(extra->_parts.size() == 2 && extra->_parts[0] == def && def->meshIndex == 0);
	// Another file by now is as good as none, and what points to the definitions still may
	cars.unloadUnused();
	CarSpec other = two;
	other.parts = false;
	game.extraFiles->files["2.car"] = makeCar(other);
	CHECK(cars.isUnreadable(2));
	CHECK(extra->_parts.size() == 2 && extra->_parts[0] == def);
}

TEST(extra_cars_missing_from_save) {
	auto missing = [](const Bytes &mek) {
		MemoryReadStream s(mek.data(), (uint32)mek.size());
		return Mechanic::needsMissingCar(s);
	};
	CarSpec one, two;
	two.id = 2;
	{
		Game game({ { "Data/Cars/1.car", makeCar(one) } }, { { "2.car", makeCar(two) } });
		CHECK(!missing(makeMechanic(1, 1)));
		CHECK(!missing(makeMechanic(2, 2)));
	}
	// The same mechanic without the extra cars: he would lose the car, or only a part of one
	Game game({ { "Data/Cars/1.car", makeCar(one) } });
	CHECK(!missing(makeMechanic(1, 1)));
	CHECK(missing(makeMechanic(2, 2)));
	CHECK(missing(makeMechanic(1, 2)));
	CHECK(!missing(Bytes{ 1, 2, 3 }));
	// The same stream is then loaded
	const Bytes mek = makeMechanic(1, 1), lost = makeMechanic(2, 2);
	Mechanic after;
	MemoryReadStream s(mek.data(), (uint32)mek.size()), l(lost.data(), (uint32)lost.size());
	CHECK(!Mechanic::needsMissingCar(s) && after.load(s) && after._cars.size() == 1);
	CHECK(Mechanic::needsMissingCar(l) && after.load(l) && after._cars.empty());
	// A file that does not say which car it is may be that one: load() refuses the save, nobody is asked
	Game damaged({ { "Data/Cars/1.car", makeCar(one) }, { "Data/Cars/2.car", Bytes{ 1 } } });
	CHECK(!missing(makeMechanic(2, 2)));
	Mechanic m;
	bool carUnreadable = false;
	CHECK(!loadMechanic(m, makeMechanic(2, 2), &carUnreadable) && carUnreadable);
}

TEST(extra_cars_read_fails) {
	// The line goes down in the middle of a car (web/data.js gives no bytes then): the file is given up at
	// once, not read on as zeros to its end
	struct FailingStream : MemoryReadStream {
		int reads = 0;
		int64 good;
		bool failed = false;
		FailingStream(const Bytes &b, int64 n) : MemoryReadStream(b.data(), (uint32)b.size()), good(n) {}
		uint32 read(void *p, uint32 n) override {
			reads++;
			if (pos() + n <= good)
				return MemoryReadStream::read(p, n);
			failed = true;
			return 0;
		}
		bool err() const override { return failed; }
	};
	TLVWriter w;
	w.open(kTag_CARFILE);
	w.begin(kTag_CARDATA);
	w.writeInt(kTag_CD_ID, 1);
	w.writeString(kTag_CD_NAME, std::string(200000, 'x'));
	w.writeInt(kTag_CD_MINSKILL, 0);
	w.end();
	const Bytes car = finish(w);
	for (int64 good : { (int64)0, (int64)8, (int64)30, (int64)car.size() - 14 }) {
		FailingStream a(car, good), b(car, good);
		std::unique_ptr<TLVChunk> whole(TLVReader::parseFile(a, kTag_CARFILE));
		CHECK(!whole && a.reads < 20);
		std::unique_ptr<TLVChunk> header(TLVReader::parseHeader(b, kTag_CARFILE, kTag_CARDATA, { kTag_CD_ID, kTag_CD_NAME, kTag_CD_MINSKILL }));
		CHECK(!header && b.reads < 20);
	}
}
