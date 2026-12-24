// SPDX-License-Identifier: GPL-3.0-or-later
// A synthetic InstallShield 5 cabinet with three files: stored, one sync-flushed stream, chunks
#include <cstring>
#include <memory>

#include "core/stream.h"
#include "formats/installshield.h"
#include "test.h"
#include "zlib_vectors.h"

namespace {

struct CabBuilder {
	std::vector<std::uint8_t> d;

	void u16(std::size_t at, std::uint16_t v) { Core::writeLE16(&d[at], v); }
	void u32(std::size_t at, std::uint32_t v) { Core::writeLE32(&d[at], v); }
	std::size_t append(const void *p, std::size_t n) {
		const std::size_t at = d.size();
		d.insert(d.end(), (const std::uint8_t *)p, (const std::uint8_t *)p + n);
		return at;
	}
};

std::vector<std::uint8_t> buildCabinet() {
	CabBuilder b;
	b.d.resize(0x200 + 0x40, 0);
	b.u32(0, 0x28635349);    // "ISc("
	b.u32(4, 0x01000004);    // version 5 (as on the game CD)
	b.u32(12, 0x200);        // cabinet descriptor
	const std::size_t desc = 0x200;
	const std::uint32_t tableOffset = 0x40;
	b.u32(desc + 12, tableOffset);
	b.u32(desc + 28, 1);     // one directory
	b.u32(desc + 40, 3);     // three files
	// File table: offsets of 1 directory + 3 files, then the descriptors and names
	const std::size_t table = desc + tableOffset;
	b.d.resize(table + 4 * 4, 0);
	const std::uint8_t *fixedRaw = kFixed + 2;              // zlib header off
	const std::size_t fixedRawLen = sizeof(kFixed) - 2 - 4; // and the Adler-32
	struct File {
		const char *name;
		std::uint16_t flags;
		std::uint32_t size;
		std::vector<std::uint8_t> stored;
	} files[3] = {
		{ "Plain.txt", 0, 5, { 'p', 'l', 'a', 'i', 'n' } },
		{ "Flushed.TXT", 4, 31, std::vector<std::uint8_t>(kSyncFlushed, kSyncFlushed + sizeof(kSyncFlushed)) },
		{ "Chunks.dat", 4, 29 * 2, {} },
	};
	// Two chunks of the same raw stream: "hello hello..." twice
	for (int k = 0; k < 2; k++) {
		files[2].stored.push_back((std::uint8_t)fixedRawLen);
		files[2].stored.push_back(0);
		files[2].stored.insert(files[2].stored.end(), fixedRaw, fixedRaw + fixedRawLen);
	}
	for (int i = 0; i < 3; i++) {
		const std::size_t entry = b.d.size();
		b.u32(table + 4 * (1 + i), (std::uint32_t)(entry - table));
		b.d.resize(entry + 0x30, 0);
		const std::size_t name = b.append(files[i].name, std::strlen(files[i].name) + 1);
		const std::size_t data = b.append(files[i].stored.data(), files[i].stored.size());
		b.u32(entry, (std::uint32_t)(name - table));
		b.u16(entry + 8, files[i].flags);
		b.u32(entry + 10, files[i].size);
		b.u32(entry + 14, (std::uint32_t)files[i].stored.size());
		b.u32(entry + 38, (std::uint32_t)data);
	}
	return b.d;
}

std::string readAll(Core::SeekableReadStream *s) {
	std::unique_ptr<Core::SeekableReadStream> p(s);
	if (!p)
		return "<null>";
	std::string out((std::size_t)p->size(), '\0');
	p->read(&out[0], (uint32)out.size());
	return out;
}

} // namespace

TEST(installshield_cabinet) {
	const std::vector<std::uint8_t> cab = buildCabinet();
	Formats::InstallShieldCabinet c;
	CHECK(c.open([&cab](const std::string &name) -> Core::SeekableReadStream * {
		return name == "data1.cab" ? new Core::MemoryReadStream(cab.data(), (uint32)cab.size()) : nullptr;
	}));
	CHECK_EQ(c.fileCount(), (size_t)3);
	CHECK(c.hasFile("plain.TXT"));
	CHECK_EQ(readAll(c.openFile("Plain.txt")), std::string("plain"));
	CHECK_EQ(readAll(c.openFile("flushed.txt")), std::string("InstallShield sync flushed data"));
	CHECK_EQ(readAll(c.openFile("Chunks.dat")), std::string("hello hello hello hello hello") + "hello hello hello hello hello");
	const std::vector<std::string> txt = c.list("*.txt");
	CHECK_EQ(txt.size(), (size_t)2);
	CHECK(c.openFile("missing.bin") == nullptr);
}

TEST(installshield_damaged) {
	const std::vector<std::uint8_t> good = buildCabinet();
	std::vector<std::uint8_t> cab;
	Formats::InstallShieldCabinet c;
	auto open = [&] {
		return c.open([&cab](const std::string &name) -> Core::SeekableReadStream * {
			return name == "data1.cab" ? new Core::MemoryReadStream(cab.data(), (uint32)cab.size()) : nullptr;
		});
	};
	// Fields of the entries (in the order of the files) that claim gigabytes: stored in the cabinet,
	// uncompressed, and an offset past its end
	const std::size_t table = 0x240;
	const struct { int file; std::size_t field; const char *name; } kFields[] = {
		{ 0, 10, "Plain.txt" }, { 0, 38, "Plain.txt" }, { 1, 10, "Flushed.txt" }, { 1, 14, "Flushed.txt" }, { 2, 10, "Chunks.dat" } };
	for (const auto &f : kFields) {
		cab = good;
		Core::writeLE32(&cab[table + Core::readLE32(&cab[table + 4 * (1 + f.file)]) + f.field], 0xFFFFFFF0);
		CHECK(open());
		CHECK(c.openFile(f.name) == nullptr);
	}
	// Two counts whose sum wraps to a small one
	cab = good;
	Core::writeLE32(&cab[0x200 + 28], 0xFFFFFFFE);
	CHECK(!open());
	// A name without an end is none
	cab = good;
	cab.resize(cab.size() + 1000, 'x');
	const std::size_t entry = table + Core::readLE32(&cab[table + 4]);
	Core::writeLE32(&cab[entry], (std::uint32_t)(good.size() - table));
	CHECK(open());
	CHECK_EQ(c.fileCount(), (size_t)2);
}
