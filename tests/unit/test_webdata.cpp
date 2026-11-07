// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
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
	std::vector<std::uint8_t> cab, manifest;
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

TestCabinet makeCabinet(const std::vector<TestFile> &files) {
	const std::uint32_t kChunk = 10240;
	TestCabinet t;
	t.cab.assign(100, 0xEE); // something before the first file
	std::vector<std::uint8_t> table;
	for (const TestFile &f : files) {
		putText(table, f.path);
		put32(table, (std::uint32_t)f.data.size());
		put32(table, (std::uint32_t)t.cab.size());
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
	CHECK_EQ(d->cabinetName(), std::string("test.cab"));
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
	Platform::mountVirtualFiles(std::string(), nullptr);
	CHECK(!Platform::isDirectory("/web-test"));
}
