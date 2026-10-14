// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_ARCHIVE_H
#define GEARHEAD_ARCHIVE_H

#include "common/hash-str.h"
#include "common/hashmap.h"
#include "common/str.h"

namespace Common {
class SeekableReadStream;
}

namespace Gearhead {

/**
 * The "lstream" data archives of the ALIBI library (Gfx24.dat, Sound16.dat, ...).
 *
 * After a NUL-terminated text banner come 16 bytes a[8], b[8] with
 * a ^ b == "cLib!317", followed by a linked list of 0x13C-byte directory
 * entries. Every buffer (directory entry or file body) is XOR-ed with a
 * 1024-byte key stream starting at index 0; file bodies are additionally
 * zlib-compressed (flag bit 1). Member names use '/' and are matched
 * case-insensitively.
 */
class CLibArchive {
public:
	CLibArchive();
	~CLibArchive();

	/** Takes ownership of the stream. */
	bool open(Common::SeekableReadStream *stream, const Common::String &name);

	/** @p path: '/'-separated, case-insensitive */
	bool hasFile(const Common::String &path) const;
	/** The decrypted (and inflated) member, or nullptr */
	Common::SeekableReadStream *createReadStreamForMember(const Common::String &path) const;

	const Common::String &getName() const { return _name; }

private:
	enum {
		kFlagBlockCipher = 1,
		kFlagCompressed = 2,
		kEntrySize = 0x13C
	};

	struct Entry {
		uint32 flags;
		uint32 offset;
		uint32 storedSize;
		uint32 size;
	};

	typedef Common::HashMap<Common::String, Entry, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> EntryMap;

	void xorKeyStream(byte *buf, uint32 size) const;

	EntryMap _entries;
	Common::SeekableReadStream *_stream;
	Common::String _name;
	byte _keyStream[1024];
};

} // End of namespace Gearhead

#endif // GEARHEAD_ARCHIVE_H
