// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_TLV_H
#define GEARHEAD_TLV_H

#include "game/base.h"
#include "game/tags.h"

namespace Gearhead {

/**
 * One chunk of the VMech tagged file format:
 *   uint32 tag  -- tag >> 28 = value type, tag & 0x0FFFFFFF = field id (TagId)
 *   uint32 size -- payload size
 *   payload     -- raw bytes, or a sequence of chunks for lists
 */
class TLVChunk {
public:
	enum Type {
		kTypeBlob = 0x0,
		kTypeInt = 0x2,
		kTypeFloat = 0x4,
		kTypeString = 0x6,
		kTypeList = 0x8
	};

	TLVChunk(uint32 tag) : _tag(tag) {}
	~TLVChunk();

	uint32 tag() const { return _tag; }
	uint type() const { return _tag >> 28; }
	uint id() const { return _tag & 0x0FFFFFFF; }
	bool isList() const { return type() == kTypeList; }

	const std::vector<byte> &data() const { return _data; }
	const std::vector<TLVChunk *> &children() const { return _children; }

	int32 asInt() const;
	float asFloat() const;
	std::string asString() const;
	/** Raw blob interpreted as consecutive little-endian values */
	std::vector<int32> asIntArray() const;
	std::vector<float> asFloatArray() const;

	const TLVChunk *find(uint id) const;
	std::vector<const TLVChunk *> findAll(uint id) const;
	int32 getInt(uint id, int32 def = 0) const;
	float getFloat(uint id, float def = 0.0f) const;
	std::string getString(uint id, const std::string &def = std::string()) const;

private:
	friend class TLVReader;
	uint32 _tag;
	std::vector<byte> _data;
	std::vector<TLVChunk *> _children;
};

class TLVReader {
public:
	/**
	 * Parse a whole file. Returns the first top-level chunk (the root, e.g.
	 * CARFILE) or nullptr if the data is malformed. The caller owns the result.
	 */
	static TLVChunk *parse(SeekableReadStream &stream);

	/** parse() plus a check of the root id and VERSION == 1 */
	static TLVChunk *parseFile(SeekableReadStream &stream, uint rootId);

	/**
	 * The children @p ids of the list @p listId under the root, as parseFile() and find()
	 * give them (the first list, the first child of each id), reading only the chunk
	 * headers on the way and stopping when all are found: a car's name without its 3D
	 * data. Returns that list with only those children (without their own children), or
	 * nullptr where parseFile() finds no valid root, or there is no such list. Unlike
	 * parseFile(), it does not notice a file broken after the part it reads.
	 */
	static TLVChunk *parseHeader(SeekableReadStream &stream, uint rootId, uint listId, const std::vector<uint> &ids);

private:
	static bool parseRange(SeekableReadStream &stream, uint32 end, std::vector<TLVChunk *> &out, int depth);
};

/**
 * In-memory writer with the semantics of the original TagWriter: a chunk
 * becomes a list (bit 31) only if sub-chunks were written into it, so raw
 * int arrays are written as begin() + appendInt()... + end() blobs.
 */
class TLVWriter {
public:
	TLVWriter() {}

	/** Starts the root chunk and writes VERSION = 1, like TagWriter_open */
	void open(uint rootId);
	/** Ends the root chunk and writes the buffer */
	bool close(WriteStream &out);

	void begin(uint id);
	void end();
	void appendInt(int32 v);
	void appendFloat(float v);

	void writeInt(uint id, int32 v);
	void writeFloat(uint id, float v);
	void writeString(uint id, const std::string &s);
	void writeBlob(uint id, const byte *data, uint32 size);
	/** Re-serialise a parsed chunk tree unchanged */
	void writeChunk(const TLVChunk &chunk);

	const std::vector<byte> &buffer() const { return _buf; }

private:
	void put32(uint32 v);
	void markParent();

	struct Open {
		uint32 sizeOffset;
		bool hasChildren;
	};
	std::vector<byte> _buf;
	std::vector<Open> _stack;
};

} // End of namespace Gearhead

#endif // GEARHEAD_TLV_H
