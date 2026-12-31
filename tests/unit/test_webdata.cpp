// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>

#include "core/stream.h"
#include "platform/fs.h"
#include "platform/web_data.h"
#include "test.h"

namespace {

/** A cabinet of [u16 size][raw DEFLATE] chunks (stored blocks ending in a sync flush) and its manifest */
struct TestCabinet {
	std::vector<std::uint8_t> cab, manifest, table;
};

void put16(std::vector<std::uint8_t> &v, std::uint32_t x) {
	v.push_back((std::uint8_t)x);
	v.push_back((std::uint8_t)(x >> 8));
}

void put32(std::vector<std::uint8_t> &v, std::uint32_t x) {
	put16(v, x & 0xFFFF);
	put16(v, x >> 16);
}

void putText(std::vector<std::uint8_t> &v, const std::string &s) {
	put16(v, (std::uint32_t)s.size());
	v.insert(v.end(), s.begin(), s.end());
}

struct TestFile {
	std::string path;
	std::vector<std::uint8_t> data;
	std::vector<std::pair<std::uint32_t, std::uint32_t>> overlays; ///< offset, length
};

/** @p base: where the cabinet starts in a whole of parts (format 2) */
TestCabinet makeCabinet(const std::vector<TestFile> &files, std::uint32_t base = 0) {
	const std::uint32_t kChunk = 10240;
	TestCabinet t;
	t.cab.assign(100, 0xEE); // something before the first file
	std::vector<std::uint8_t> &table = t.table;
	for (const TestFile &f : files) {
		putText(table, f.path);
		put32(table, (std::uint32_t)f.data.size());
		put32(table, base + (std::uint32_t)t.cab.size());
		put32(table, kChunk);
		const std::uint32_t chunks = (std::uint32_t)((f.data.size() + kChunk - 1) / kChunk);
		put32(table, chunks);
		for (std::uint32_t i = 0; i < chunks; i++) {
			const std::uint32_t n = std::min<std::uint32_t>(kChunk, (std::uint32_t)f.data.size() - i * kChunk);
			std::vector<std::uint8_t> deflate = { 0x00 };
			put16(deflate, n);
			put16(deflate, ~n & 0xFFFF);
			deflate.insert(deflate.end(), f.data.begin() + i * kChunk, f.data.begin() + i * kChunk + n);
			const std::uint8_t flush[] = { 0x00, 0x00, 0x00, 0xFF, 0xFF };
			deflate.insert(deflate.end(), flush, flush + 5);
			put16(table, (std::uint32_t)deflate.size());
			put16(t.cab, (std::uint32_t)deflate.size());
			t.cab.insert(t.cab.end(), deflate.begin(), deflate.end());
		}
		put32(table, (std::uint32_t)f.overlays.size());
		for (const auto &o : f.overlays) {
			put32(table, o.first);
			put32(table, o.second);
			table.insert(table.end(), f.data.begin() + o.first, f.data.begin() + o.first + o.second);
		}
	}
	const char magic[8] = { 'G', 'H', 'G', 'W', 'E', 'B', '1', 0 };
	t.manifest.assign(magic, magic + 8);
	put32(t.manifest, (std::uint32_t)t.cab.size());
	t.manifest.insert(t.manifest.end(), 32, 0);
	const std::uint32_t blocks = ((std::uint32_t)t.cab.size() + 16383) / 16384;
	put32(t.manifest, 16384);
	put32(t.manifest, blocks);
	t.manifest.insert(t.manifest.end(), (std::size_t)blocks * 32, 0);
	putText(t.manifest, "test.cab");
	put32(t.manifest, (std::uint32_t)files.size());
	t.manifest.insert(t.manifest.end(), table.begin(), table.end());
	put32(t.manifest, 0);
	put32(t.manifest, 0);
	return t;
}

std::vector<std::uint8_t> pattern(std::size_t n, int seed) {
	std::vector<std::uint8_t> v(n);
	for (std::size_t i = 0; i < n; i++)
		v[i] = (std::uint8_t)(i * 7 + seed + (i >> 8));
	return v;
}

} // namespace

TEST(web_data_reads) {
	const std::vector<std::uint8_t> big = pattern(25000, 3), exe = pattern(100, 9);
	const TestCabinet t = makeCabinet({ { "Data/Big.dat", big, { { 0, 50 }, { 20100, 316 } } }, { "ghg.exe", exe, {} } });
	std::unique_ptr<Platform::WebData> d(Platform::WebData::create(t.manifest));
	CHECK(d != nullptr);
	if (!d)
		return;
	CHECK_EQ(d->parts().size(), (std::size_t)1);
	CHECK_EQ(d->parts()[0].name, std::string("test.cab"));
	std::set<std::uint32_t> reads;
	bool fail = false;
	d->setReader([&](std::uint32_t offset, std::uint32_t length, std::uint8_t *dst) {
		if (fail || offset + length > t.cab.size())
			return false;
		reads.insert(offset);
		std::memcpy(dst, &t.cab[offset], length);
		return true;
	});

	// The folders, without regard to case
	CHECK(d->isDirectory("") && d->isDirectory("DATA") && d->isFile("data/big.DAT") && !d->isFile("Data"));
	CHECK_EQ(d->list("").size(), (std::size_t)2);
	CHECK_EQ(d->list("data").size(), (std::size_t)1);
	CHECK(d->open("Data/Missing.dat") == nullptr);

	std::unique_ptr<Core::SeekableReadStream> s(d->open("Data/Big.dat"));
	CHECK(s && s->size() == 25000);
	if (!s)
		return;
	// The overlays answer without the cabinet
	std::uint8_t buf[12000];
	CHECK_EQ(s->read(buf, 50), (uint32)50);
	CHECK(std::memcmp(buf, big.data(), 50) == 0);
	CHECK(s->seek(20200) && s->read(buf, 100) == 100 && std::memcmp(buf, &big[20200], 100) == 0);
	CHECK(reads.empty());
	// Across the chunks, then the end of the file
	CHECK(s->seek(10000) && s->read(buf, 12000) == 12000 && std::memcmp(buf, &big[10000], 12000) == 0);
	CHECK_EQ(reads.size(), (std::size_t)3);
	CHECK(!s->eos());
	CHECK(s->seek(-100, SEEK_END) && s->read(buf, 200) == 100 && std::memcmp(buf, &big[24900], 100) == 0);
	CHECK(s->eos() && !s->err());
	// A chunk the cabinet cannot give is an error of the stream
	std::unique_ptr<Core::SeekableReadStream> e(d->open("GHG.EXE"));
	fail = true;
	CHECK(e && e->read(buf, 10) == 0 && e->err());
	fail = false;
	e->clearErr();
	CHECK(e->seek(0) && e->read(buf, 100) == 100 && std::memcmp(buf, exe.data(), 100) == 0);

	// Not a manifest, or a cut one
	CHECK(Platform::WebData::create(std::vector<std::uint8_t>(t.cab.begin(), t.cab.begin() + 64)) == nullptr);
	CHECK(Platform::WebData::create(std::vector<std::uint8_t>(t.manifest.begin(), t.manifest.end() - 20)) == nullptr);
}

TEST(web_data_damaged) {
	const TestCabinet t = makeCabinet({ { "a", pattern(100, 1), {} } });
	auto load = [&](std::size_t at, std::uint32_t value) {
		std::vector<std::uint8_t> m = t.manifest;
		Core::writeLE32(&m[at], value);
		std::unique_ptr<Platform::WebData> d(Platform::WebData::create(m));
		if (!d)
			return false;
		d->setReader([&](std::uint32_t offset, std::uint32_t length, std::uint8_t *dst) {
			if (offset > t.cab.size() || length > t.cab.size() - offset)
				return false;
			std::memcpy(dst, &t.cab[offset], length);
			return true;
		});
		std::unique_ptr<Core::SeekableReadStream> s(d->open("a"));
		std::uint8_t buf[100];
		return s && s->read(buf, 100) == 100;
	};
	// The fields: the cabinet's size and SHA-256, the blocks, its name, the number of files, the file's name
	const std::size_t kCabSize = 8, kBlockSize = 44, kBlockCount = 48, kFile = 52 + 32 + 2 + 8 + 4 + 2 + 1;
	const std::size_t kSize = kFile, kOffset = kFile + 4, kChunkSize = kFile + 8, kChunks = kFile + 12, kOverlays = kFile + 18;
	CHECK(load(kCabSize, (std::uint32_t)t.cab.size()));
	// A number of blocks whose size in bytes wraps to 0 where size_t has 32 bits
	std::vector<std::uint8_t> blocks = t.manifest;
	Core::writeLE32(&blocks[kCabSize], 0xFFFFFFFF);
	Core::writeLE32(&blocks[kBlockSize], 1);
	Core::writeLE32(&blocks[kBlockCount], 0x08000000);
	CHECK(Platform::WebData::create(blocks) == nullptr);
	// Chunks and overlays by the billion, in a file of a hundred bytes
	std::vector<std::uint8_t> chunks = t.manifest;
	Core::writeLE32(&chunks[kSize], 0xFFFFFFFF);
	Core::writeLE32(&chunks[kChunkSize], 1);
	Core::writeLE32(&chunks[kChunks], 0xFFFFFFFF);
	CHECK(Platform::WebData::create(chunks) == nullptr);
	CHECK(!load(kOverlays, 0xFFFFFFFF));
	// A file outside the cabinet, also when the sum wraps, and a chunk larger than DEFLATE can make it
	CHECK(!load(kOffset, (std::uint32_t)t.cab.size()));
	CHECK(!load(kOffset, 0xFFFFFFF0));
	std::vector<std::uint8_t> large = t.manifest;
	Core::writeLE32(&large[kSize], 0xF0000000);
	Core::writeLE32(&large[kChunkSize], 0xF0000000);
	std::unique_ptr<Platform::WebData> d(Platform::WebData::create(large));
	CHECK(d != nullptr);
	if (!d)
		return;
	d->setReader([&](std::uint32_t offset, std::uint32_t length, std::uint8_t *dst) {
		std::memcpy(dst, &t.cab[offset], length);
		return true;
	});
	std::unique_ptr<Core::SeekableReadStream> s(d->open("a"));
	std::uint8_t b;
	CHECK(s && s->read(&b, 1) == 0 && s->err());
}

TEST(web_data_mounted) {
	const std::vector<std::uint8_t> big = pattern(12000, 5);
	const TestCabinet t = makeCabinet({ { "Data/Big.dat", big, {} } });
	Platform::WebData *d = Platform::WebData::create(t.manifest);
	CHECK(d != nullptr);
	if (!d)
		return;
	d->setReader([&](std::uint32_t offset, std::uint32_t length, std::uint8_t *dst) {
		std::memcpy(dst, &t.cab[offset], length);
		return true;
	});
	Platform::mountVirtualFiles("/web-test", d);
	CHECK(Platform::isDirectory("/web-test") && Platform::isDirectory("/web-test/Data/"));
	CHECK(Platform::fileExists("/web-test/Data/Big.dat") && !Platform::fileExists("/web-test/Big.dat"));
	CHECK_EQ(Platform::listDirectory("/web-test").size(), (std::size_t)1);
	// The game's own lookups: a data folder, paths without regard to case
	const std::string oldData = Platform::dataDir();
	Platform::setDataDir("/web-test");
	std::unique_ptr<Core::SeekableReadStream> s(Platform::openData("data\\BIG.DAT"));
	std::uint8_t buf[100];
	CHECK(s && s->seek(11000) && s->read(buf, 100) == 100 && std::memcmp(buf, &big[11000], 100) == 0);
	CHECK_EQ(Platform::listData("Data", "*.dat").size(), (std::size_t)1);
	s.reset();
	Platform::setDataDir(oldData);
	Platform::mountVirtualFiles("/web-test", nullptr);
	CHECK(!Platform::isDirectory("/web-test"));
}

TEST(web_data_parts) {
	// Format 2: the CD's cabinet and one of the updates, one after the other from a block
	const std::vector<std::uint8_t> old = pattern(15000, 1), fresh = pattern(21000, 2), exe = pattern(300, 4);
	const TestCabinet a = makeCabinet({ { "Data/Old.dat", old, {} }, { "ghg.exe", pattern(200, 3), {} } });
	const std::uint32_t base = ((std::uint32_t)a.cab.size() + 16383) / 16384 * 16384;
	const TestCabinet b = makeCabinet({ { "Data/Jobs/New.dat", fresh, {} }, { "ghg.exe", exe, {} } }, base);
	std::vector<std::uint8_t> whole = a.cab;
	whole.resize(base, 0);
	whole.insert(whole.end(), b.cab.begin(), b.cab.end());
	std::vector<std::uint8_t> m;
	const char magic[8] = { 'G', 'H', 'G', 'W', 'E', 'B', '2', 0 };
	m.assign(magic, magic + 8);
	put32(m, (std::uint32_t)whole.size());
	m.insert(m.end(), 32, 0);
	const std::uint32_t blocks = ((std::uint32_t)whole.size() + 16383) / 16384;
	put32(m, 16384);
	put32(m, blocks);
	m.insert(m.end(), (std::size_t)blocks * 32, 0);
	put32(m, 2);
	putText(m, "test.cab");
	put32(m, (std::uint32_t)a.cab.size());
	put32(m, 0);
	putText(m, "updates.cab");
	put32(m, (std::uint32_t)b.cab.size());
	put32(m, base / 16384);
	// The updates' ghg.exe instead of the CD's: the files of both tables but that one
	// (Data/Old.dat: its name, size, offset, chunk size and count, 2 chunk sizes, no overlays)
	std::vector<std::uint8_t> table(a.table.begin(), a.table.begin() + 2 + 12 + 16 + 2 * 2 + 4);
	table.insert(table.end(), b.table.begin(), b.table.end());
	put32(m, 3);
	m.insert(m.end(), table.begin(), table.end());
	put32(m, 0);
	put32(m, 0);

	std::unique_ptr<Platform::WebData> d(Platform::WebData::create(m));
	CHECK(d != nullptr);
	if (!d)
		return;
	CHECK_EQ(d->parts().size(), (std::size_t)2);
	CHECK(d->parts()[1].name == "updates.cab" && d->parts()[1].offset == base && d->parts()[1].size == b.cab.size());
	d->setReader([&](std::uint32_t offset, std::uint32_t length, std::uint8_t *dst) {
		if (offset + length > whole.size())
			return false;
		std::memcpy(dst, &whole[offset], length);
		return true;
	});
	std::uint8_t buf[21000];
	std::unique_ptr<Core::SeekableReadStream> s(d->open("data/old.dat"));
	CHECK(s && s->read(buf, 15000) == 15000 && std::memcmp(buf, old.data(), 15000) == 0);
	s.reset(d->open("Data/Jobs/New.dat"));
	CHECK(s && s->read(buf, 21000) == 21000 && std::memcmp(buf, fresh.data(), 21000) == 0);
	s.reset(d->open("ghg.exe"));
	CHECK(s && s->size() == 300 && s->read(buf, 300) == 300 && std::memcmp(buf, exe.data(), 300) == 0);
	s.reset();

	// The native reader: each part a file next to the manifest
	const char *tmp = std::getenv("TMPDIR");
	const std::string dir = Platform::joinPath(tmp && *tmp ? tmp : "/tmp", "ghg-web-data-parts");
	CHECK(Platform::makeDirectories(dir));
	const std::pair<std::string, const std::vector<std::uint8_t> *> files[] = {
		{ "test.manifest", &m }, { "test.cab", &a.cab }, { "updates.cab", &b.cab } };
	for (const auto &f : files) {
		std::unique_ptr<Core::WriteStream> w(Platform::createFile(Platform::joinPath(dir, f.first)));
		CHECK(w && w->write(f.second->data(), (uint32)f.second->size()) == f.second->size());
	}
	CHECK(Platform::mountWebData(Platform::joinPath(dir, "test.manifest")));
	s.reset(Platform::openFile(std::string(Platform::kWebDataMount) + "/Data/Jobs/New.dat"));
	CHECK(s && s->seek(20000) && s->read(buf, 1000) == 1000 && std::memcmp(buf, &fresh[20000], 1000) == 0);
	s.reset(Platform::openFile(std::string(Platform::kWebDataMount) + "/data/old.dat"));
	CHECK(s && s->read(buf, 100) == 100 && std::memcmp(buf, old.data(), 100) == 0);
	s.reset();
	Platform::mountVirtualFiles(Platform::kWebDataMount, nullptr);
}

TEST(web_data_cars) {
	// Two trees at once, the game's and the pack of cars: neither takes the other's place
	const std::vector<std::uint8_t> big = pattern(12000, 5), car = pattern(30000, 7);
	const TestCabinet a = makeCabinet({ { "Data/Big.dat", big, {} } });
	const TestCabinet b = makeCabinet({ { "Two.car", car, { { 0, 40 } } } });
	Platform::WebData *game = Platform::WebData::create(a.manifest), *cars = Platform::WebData::create(b.manifest);
	CHECK(game && cars);
	if (!game || !cars)
		return;
	int reads[2] = { 0, 0 };
	auto reader = [&reads](const TestCabinet &t, int k) {
		return [&t, &reads, k](std::uint32_t offset, std::uint32_t length, std::uint8_t *dst) {
			reads[k]++;
			std::memcpy(dst, &t.cab[offset], length);
			return true;
		};
	};
	game->setReader(reader(a, 0));
	cars->setReader(reader(b, 1));
	cars->setKeepUnpacked(false);
	Platform::mountVirtualFiles("/web-test", game);
	Platform::mountVirtualFiles("/web-test-cars/", cars);
	CHECK(Platform::fileExists("/web-test/Data/Big.dat") && !Platform::fileExists("/web-test/Two.car"));
	CHECK(Platform::fileExists("/web-test-cars/two.CAR") && !Platform::isDirectory("/web-test-cars/Data"));
	CHECK_EQ(Platform::listDirectory("/web-test-cars").size(), (std::size_t)1);

	// The header needs no read; a closed car's chunks are read again, the game's files' are not
	std::vector<std::uint8_t> buf(30000);
	std::unique_ptr<Core::SeekableReadStream> s(Platform::openFile("/web-test-cars/Two.car"));
	CHECK(s && s->read(buf.data(), 40) == 40 && reads[1] == 0);
	std::unique_ptr<Core::SeekableReadStream> second(Platform::openFile("/web-test-cars/Two.car"));
	CHECK(s && s->read(&buf[40], 29960) == 29960 && std::memcmp(buf.data(), car.data(), 30000) == 0);
	const int once = reads[1];
	CHECK(once > 0);
	s.reset();
	CHECK(second && second->read(buf.data(), 30000) == 30000 && reads[1] == once); // (open elsewhere still)
	second.reset();
	s.reset(Platform::openFile("/web-test-cars/Two.car"));
	CHECK(s && s->read(buf.data(), 30000) == 30000 && reads[1] == 2 * once);
	for (int i = 0; i < 2; i++) {
		s.reset(Platform::openFile("/web-test/Data/Big.dat"));
		CHECK(s && s->read(buf.data(), 12000) == 12000);
		if (!i)
			reads[1] = reads[0];
	}
	CHECK_EQ(reads[0], reads[1]);
	s.reset();

	Platform::mountVirtualFiles("/web-test", nullptr);
	CHECK(!Platform::isDirectory("/web-test") && Platform::isDirectory("/web-test-cars"));
	Platform::mountVirtualFiles("/web-test-cars", nullptr);
	CHECK(!Platform::isDirectory("/web-test-cars"));
}
