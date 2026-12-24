// SPDX-License-Identifier: GPL-3.0-or-later

#include "formats/inflate.h"
#include "game/archive.h"
#include "game/base.h"
#include "game/detection.h"

namespace Gearhead {

static const char *const kKeyString =
	"98ru91nb98fH98ufkfQkRAnf09i09kmvVnSjzAc9iu28rir09akdnBCn289ua9f09aRFnf029ur09akQRtan"
	"mzlkAvjb983ur9jaopVAkfmlzrWknlRzxc90i3r09uqtARankfnQdf";

static const char kMagic[8] = { 'c', 'L', 'i', 'b', '!', '3', '1', '7' };

CLibArchive::CLibArchive() : _stream(nullptr) {
	// Key stream generator (7 rounds over a 1024-byte table)
	const byte *key = (const byte *)kKeyString;
	const uint len = strlen(kKeyString);
	for (uint i = 0; i < 1024; i++)
		_keyStream[i] = i & 0xFF;
	uint k = 0;
	for (uint round = 0; round < 7; round++) {
		for (uint i = 0; i < 1024; i++) {
			_keyStream[i] = (byte)(_keyStream[i] + round + 0x11);
			_keyStream[i] = (byte)(key[k] * _keyStream[i]);
			const uint j = (i + 0x13D) & 0x3FF;
			const byte back = key[len - 1 - k];
			k++;
			_keyStream[j] = (byte)(_keyStream[j] + back + _keyStream[i]);
			if (k >= len)
				k = 0;
		}
	}
}

CLibArchive::~CLibArchive() {
	delete _stream;
}

void CLibArchive::xorKeyStream(byte *buf, uint32 size) const {
	for (uint32 i = 0; i < size; i++)
		buf[i] ^= _keyStream[i & 0x3FF];
}

bool CLibArchive::open(SeekableReadStream *stream, const std::string &name) {
	delete _stream;
	_stream = stream;
	_name = name;
	_entries.clear();

	if (!_stream)
		return false;

	const uint32 fileSize = _stream->size();

	// Skip the text banner (NUL terminated, within the first 1024 bytes)
	uint32 pos = 0;
	while (pos < 1024 && pos < fileSize && _stream->readByte() != 0)
		pos++;
	pos++;
	if (pos >= 1024 || fileSize < 16 || pos > fileSize - 16)
		return false;

	byte magic[16];
	_stream->read(magic, 16);
	for (int i = 0; i < 8; i++) {
		if ((magic[i] ^ magic[i + 8]) != (byte)kMagic[i]) {
			warning("CLibArchive: %s is not a cLib archive", name.c_str());
			return false;
		}
	}
	pos += 16;

	byte raw[kEntrySize];
	while (pos <= fileSize && fileSize - pos >= kEntrySize) {
		_stream->seek(pos);
		if (_stream->read(raw, kEntrySize) != kEntrySize)
			break;
		xorKeyStream(raw, kEntrySize);

		uint32 d[7];
		for (int i = 0; i < 7; i++)
			d[i] = readLE32(raw + i * 4) ^ readLE32(raw + 0x120 + i * 4);

		uint nameLen = 0;
		while (nameLen < 0x104 && raw[0x1C + nameLen])
			nameLen++;
		std::string member((const char *)raw + 0x1C, nameLen);
		if (member != "the lstream header") {
			Entry e;
			e.flags = d[0];
			e.offset = d[1];
			e.storedSize = d[2];
			e.size = d[3];
			_entries[member] = e;
			debugC(3, kDebugResources, "CLibArchive %s: %s flags=%d size=%d", name.c_str(), member.c_str(), e.flags, e.size);
		}

		// (nearer than an entry is damage: a crafted chain would go through the file byte by byte)
		const uint32 next = d[4];
		if (next < pos || next - pos < kEntrySize)
			break;
		pos = next;
	}

	debugC(1, kDebugResources, "CLibArchive: opened %s with %d members", name.c_str(), (int)_entries.size());
	return true;
}

bool CLibArchive::hasFile(const std::string &path) const {
	return _entries.count(path) != 0;
}

SeekableReadStream *CLibArchive::createReadStreamForMember(const std::string &path) const {
	EntryMap::const_iterator it = _entries.find(path);
	if (it == _entries.end())
		return nullptr;

	const Entry &e = it->second;
	if (e.flags & kFlagBlockCipher) {
		// Thin-ICE block cipher: never used by the shipped data
		warning("CLibArchive: %s in %s uses the unsupported block cipher", path.c_str(), _name.c_str());
		return nullptr;
	}

	// The sizes are checked before there is room for them: a damaged entry claims gigabytes
	if (e.offset > _stream->size() || e.storedSize > _stream->size() - e.offset ||
	    ((e.flags & kFlagCompressed) && !Formats::canInflateTo(e.storedSize, e.size))) {
		warning("CLibArchive: %s in %s is damaged", path.c_str(), _name.c_str());
		return nullptr;
	}
	std::vector<byte> stored(e.storedSize);
	_stream->seek(e.offset);
	if (_stream->read(stored.data(), e.storedSize) != e.storedSize) {
		warning("CLibArchive: short read of %s", path.c_str());
		return nullptr;
	}
	xorKeyStream(stored.data(), e.storedSize);

	if (!(e.flags & kFlagCompressed))
		return new MemoryReadStream(std::move(stored));

	std::vector<byte> data(e.size);
	size_t outLen = e.size;
	const bool ok = Formats::inflateZlib(data.data(), &outLen, stored.data(), e.storedSize);
	if (!ok || outLen != e.size) {
		warning("CLibArchive: failed to inflate %s", path.c_str());
		return nullptr;
	}
	return new MemoryReadStream(std::move(data));
}

} // End of namespace Gearhead
