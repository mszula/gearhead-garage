// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_ARCHIVE_H
#define GEARHEAD_ARCHIVE_H

#include "game/base.h"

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
	bool open(SeekableReadStream *stream, const std::string &name);

	/** @p path: '/'-separated, case-insensitive */
	bool hasFile(const std::string &path) const;
	/** The decrypted (and inflated) member, or nullptr */
	SeekableReadStream *createReadStreamForMember(const std::string &path) const;

	const std::string &getName() const { return _name; }

	/** Encrypts or decrypts a directory entry or a member (public: the unit tests build an archive with it) */
	void xorKeyStream(byte *buf, uint32 size) const;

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

	typedef std::unordered_map<std::string, Entry, IgnoreCaseHash, IgnoreCaseEqual> EntryMap;

	EntryMap _entries;
	SeekableReadStream *_stream;
	std::string _name;
	byte _keyStream[1024];
};

} // End of namespace Gearhead

#endif // GEARHEAD_ARCHIVE_H
