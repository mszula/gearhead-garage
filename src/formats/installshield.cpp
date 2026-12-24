// SPDX-License-Identifier: GPL-3.0-or-later
// The InstallShield 5 cabinet layout (as documented by unshield): a common header
// "ISc(" with the offset of the cabinet descriptor, which points to the file table.
// Compressed files are raw DEFLATE, either one stream ending with a sync flush or
// chunks of [uint16 size][DEFLATE data] each inflated on its own.
#include <algorithm>
#include <memory>

#include "core/log.h"
#include "formats/inflate.h"
#include "formats/installshield.h"
#include "platform/fs.h"

namespace Formats {

namespace {

constexpr std::uint32_t kSignature = 0x28635349; // "ISc("
constexpr std::uint32_t kMaxFiles = 100000; ///< files and directories (the game's cabinet has 119)
constexpr std::size_t kMaxNameLength = 260; ///< Windows' longest path

/** One DEFLATE stream or a series of chunks, into @p dst (its whole size) */
bool inflateCabFile(std::uint8_t *dst, std::size_t dstLen, const std::uint8_t *src, std::size_t srcLen) {
	if (srcLen >= 4 && src[srcLen - 4] == 0 && src[srcLen - 3] == 0 && src[srcLen - 2] == 0xFF && src[srcLen - 1] == 0xFF) {
		std::size_t len = dstLen;
		return inflateRawFlushed(dst, &len, src, srcLen) && len == dstLen;
	}
	std::size_t in = 0, out = 0;
	while (out < dstLen && in + 2 <= srcLen) {
		const std::size_t chunk = (std::size_t)(src[in] | src[in + 1] << 8);
		in += 2;
		if (in + chunk > srcLen)
			return false;
		std::size_t len = dstLen - out;
		if (!inflateRawFlushed(dst + out, &len, src + in, chunk))
			return false;
		out += len;
		in += chunk;
	}
	return out == dstLen;
}

/** A file name; a longer one is none (without an end, 100000 entries would each read the whole file) */
std::string readName(Core::SeekableReadStream &s) {
	std::string name;
	for (;;) {
		char c;
		if (s.read(&c, 1) != 1 || !c)
			return name;
		if (name.size() == kMaxNameLength)
			return std::string();
		name += c;
	}
}

} // namespace

bool InstallShieldCabinet::open(const Opener &opener, const std::string &base) {
	_opener = opener;
	_volume = base + "1.cab";
	_files.clear();
	// The file list is in data1.hdr, or in data1.cab itself
	std::unique_ptr<Core::SeekableReadStream> hdr(opener(base + "1.hdr"));
	if (!hdr)
		hdr.reset(opener(_volume));
	if (!hdr)
		return false;
	if (hdr->readUint32LE() != kSignature)
		return false;
	const std::uint32_t magic = hdr->readUint32LE();
	int version = (magic >> 24) == 1 ? (int)((magic >> 12) & 0xF) : (int)((magic & 0xFFFF) / 100);
	if (version == 0)
		version = 5;
	if (version != 5) {
		warning("InstallShield cabinet version %d is not supported", version);
		return false;
	}
	hdr->readUint32LE(); // volume info
	const std::uint32_t descriptor = hdr->readUint32LE();

	hdr->seek(descriptor + 12);
	const std::uint32_t tableOffset = hdr->readUint32LE();
	hdr->skip(4);
	hdr->readUint32LE(); // file table size
	hdr->readUint32LE();
	const std::uint32_t dirCount = hdr->readUint32LE();
	hdr->skip(8);
	const std::uint32_t fileCount = hdr->readUint32LE();
	if (hdr->eos() || dirCount > kMaxFiles || fileCount > kMaxFiles - dirCount)
		return false;

	const std::uint32_t table = descriptor + tableOffset;
	hdr->seek(table);
	std::vector<std::uint32_t> offsets(dirCount + fileCount);
	for (std::uint32_t &o : offsets)
		o = hdr->readUint32LE();
	for (std::uint32_t j = dirCount; j < dirCount + fileCount; j++) {
		hdr->seek(table + offsets[j]);
		const std::uint32_t nameOffset = hdr->readUint32LE();
		hdr->readUint32LE(); // directory index
		Entry e;
		e.flags = hdr->readUint16LE();
		e.uncompressedSize = hdr->readUint32LE();
		e.compressedSize = hdr->readUint32LE();
		hdr->skip(20);
		e.offset = hdr->readUint32LE();
		if (!nameOffset || !e.offset || (e.flags & kInvalid))
			continue;
		hdr->seek(table + nameOffset);
		e.name = readName(*hdr);
		// The first entry of a name wins
		if (!e.name.empty() && !_files.count(e.name))
			_files[e.name] = e;
	}
	return !hdr->err();
}

Core::SeekableReadStream *InstallShieldCabinet::openFile(const std::string &name) const {
	auto it = _files.find(name);
	if (it == _files.end())
		return nullptr;
	const Entry &e = it->second;
	if (e.flags & kSplit) {
		warning("InstallShield: %s spans volumes (not supported)", name.c_str());
		return nullptr;
	}
	std::unique_ptr<Core::SeekableReadStream> vol(_opener(_volume));
	if (!vol)
		return nullptr;
	const std::uint32_t stored = (e.flags & kCompressed) ? e.compressedSize : e.uncompressedSize;
	// The sizes are checked before there is room for them: a damaged entry claims gigabytes
	if (e.offset > vol->size() || stored > vol->size() - e.offset ||
	    ((e.flags & kCompressed) && !canInflateTo(stored, e.uncompressedSize))) {
		warning("InstallShield: %s is damaged", name.c_str());
		return nullptr;
	}
	std::vector<std::uint8_t> raw(stored);
	vol->seek(e.offset);
	if (vol->read(raw.data(), stored) != stored) {
		warning("InstallShield: short read of %s", name.c_str());
		return nullptr;
	}
	std::vector<std::uint8_t> data;
	if (e.flags & kCompressed) {
		data.resize(e.uncompressedSize);
		if (stored && !inflateCabFile(data.data(), data.size(), raw.data(), raw.size())) {
			warning("InstallShield: cannot inflate %s", name.c_str());
			return nullptr;
		}
	} else {
		data.swap(raw);
	}
	// The obfuscation covers the file's (decompressed) bytes
	if (e.flags & kObfuscated) {
		for (std::size_t i = 0; i < data.size(); i++) {
			const std::uint8_t x = data[i] ^ 0xD5;
			data[i] = (std::uint8_t)((std::uint8_t)(x >> 2 | x << 6) - (i % 0x47));
		}
	}
	return new Core::MemoryReadStream(std::move(data));
}

std::vector<std::string> InstallShieldCabinet::list(const std::string &pattern) const {
	std::vector<std::string> out;
	for (const auto &f : _files)
		if (Platform::matchPattern(f.first.c_str(), pattern.c_str()))
			out.push_back(f.first);
	std::sort(out.begin(), out.end());
	return out;
}

} // namespace Formats
