// SPDX-License-Identifier: GPL-3.0-or-later

#include "game/base.h"
#include "game/tlv.h"

namespace Gearhead {

TLVChunk::~TLVChunk() {
	for (uint i = 0; i < _children.size(); i++)
		delete _children[i];
}

int32 TLVChunk::asInt() const {
	return _data.size() >= 4 ? (int32)readLE32(_data.data()) : 0;
}

float TLVChunk::asFloat() const {
	if (_data.size() < 4)
		return 0.0f;
	const uint32 bits = readLE32(_data.data());
	float f;
	memcpy(&f, &bits, 4);
	return f;
}

std::string TLVChunk::asString() const {
	return _data.empty() ? std::string() : std::string((const char *)_data.data(), _data.size());
}

std::vector<int32> TLVChunk::asIntArray() const {
	std::vector<int32> out;
	for (uint i = 0; i + 4 <= _data.size(); i += 4)
		out.push_back((int32)readLE32(_data.data() + i));
	return out;
}

std::vector<float> TLVChunk::asFloatArray() const {
	std::vector<float> out;
	for (uint i = 0; i + 4 <= _data.size(); i += 4) {
		const uint32 bits = readLE32(_data.data() + i);
		float f;
		memcpy(&f, &bits, 4);
		out.push_back(f);
	}
	return out;
}

const TLVChunk *TLVChunk::find(uint id) const {
	for (uint i = 0; i < _children.size(); i++)
		if (_children[i]->id() == id)
			return _children[i];
	return nullptr;
}

std::vector<const TLVChunk *> TLVChunk::findAll(uint id) const {
	std::vector<const TLVChunk *> out;
	for (uint i = 0; i < _children.size(); i++)
		if (_children[i]->id() == id)
			out.push_back(_children[i]);
	return out;
}

int32 TLVChunk::getInt(uint id, int32 def) const {
	const TLVChunk *c = find(id);
	return c ? c->asInt() : def;
}

float TLVChunk::getFloat(uint id, float def) const {
	const TLVChunk *c = find(id);
	return c ? c->asFloat() : def;
}

std::string TLVChunk::getString(uint id, const std::string &def) const {
	const TLVChunk *c = find(id);
	return c ? c->asString() : def;
}

bool TLVReader::parseRange(SeekableReadStream &stream, uint32 end, std::vector<TLVChunk *> &out, int depth) {
	if (depth > 32)
		return false;
	// (what is left is compared, never a sum: a crafted size would wrap it in 32 bits)
	uint32 pos = stream.pos();
	while (pos <= end && end - pos >= 8) {
		const uint32 tag = stream.readUint32LE();
		const uint32 size = stream.readUint32LE();
		const uint32 body = pos + 8;
		// (a read that failed gives zeros, which would be chunk after chunk of nothing to the file's end)
		if (stream.err() || size > end - body)
			return false;
		TLVChunk *c = new TLVChunk(tag);
		out.push_back(c);
		if (c->isList()) {
			if (!parseRange(stream, body + size, c->_children, depth + 1))
				return false;
		} else {
			c->_data.resize(size);
			if (size && stream.read(c->_data.data(), size) != size)
				return false;
		}
		pos = body + size;
		stream.seek(pos);
	}
	return true;
}

TLVChunk *TLVReader::parse(SeekableReadStream &stream) {
	std::vector<TLVChunk *> top;
	const bool ok = parseRange(stream, stream.size(), top, 0);
	TLVChunk *root = nullptr;
	for (uint i = 0; i < top.size(); i++) {
		if (ok && !root)
			root = top[i];
		else
			delete top[i];
	}
	return root;
}

TLVChunk *TLVReader::parseFile(SeekableReadStream &stream, uint rootId) {
	TLVChunk *root = parse(stream);
	if (root && (root->id() != rootId || !root->isList() || root->getInt(kTag_VERSION, -1) != 1)) {
		delete root;
		root = nullptr;
	}
	return root;
}

TLVChunk *TLVReader::parseHeader(SeekableReadStream &stream, uint rootId, uint listId, const std::vector<uint> &ids) {
	const int64 fileSize = stream.size();
	if (fileSize < 8 || !stream.seek(0))
		return nullptr;
	const TLVChunk root(stream.readUint32LE());
	const uint32 rootSize = stream.readUint32LE();
	if (root.id() != rootId || !root.isList() || rootSize > std::min<int64>(fileSize, 0xFFFFFFFF) - 8)
		return nullptr;
	// The root's children until VERSION and the list are found (getInt and find take the first)
	const uint32 rootEnd = 8 + rootSize;
	int32 version = -1;
	bool versionFound = false;
	TLVChunk *list = nullptr;
	uint32 listBody = 0, listEnd = 0;
	uint32 pos = 8;
	while (rootEnd - pos >= 8 && (!versionFound || !list)) {
		stream.seek(pos);
		const uint32 tag = stream.readUint32LE();
		const uint32 size = stream.readUint32LE();
		const uint32 body = pos + 8;
		if (stream.err() || size > rootEnd - body) {
			delete list;
			return nullptr;
		}
		const TLVChunk c(tag);
		if (!versionFound && c.id() == kTag_VERSION) {
			versionFound = true;
			byte b[4];
			version = !c.isList() && size >= 4 && stream.read(b, 4) == 4 ? (int32)readLE32(b) : 0;
		} else if (!list && c.id() == listId) {
			list = new TLVChunk(tag);
			listBody = body;
			listEnd = body + size;
		}
		pos = body + size;
	}
	if (version != 1 || !list) {
		delete list;
		return nullptr;
	}
	if (!list->isList())
		return list;
	// The list's children until each of @p ids is found
	std::vector<bool> found(ids.size(), false);
	size_t left = ids.size();
	pos = listBody;
	while (left && listEnd - pos >= 8) {
		stream.seek(pos);
		const uint32 tag = stream.readUint32LE();
		const uint32 size = stream.readUint32LE();
		const uint32 body = pos + 8;
		if (stream.err() || size > listEnd - body) {
			delete list;
			return nullptr;
		}
		for (size_t i = 0; i < ids.size(); i++) {
			if (found[i] || ids[i] != (tag & 0x0FFFFFFF))
				continue;
			found[i] = true;
			left--;
			TLVChunk *c = new TLVChunk(tag);
			list->_children.push_back(c);
			if (!c->isList()) {
				c->_data.resize(size);
				if (size && stream.read(c->_data.data(), size) != size) {
					delete list;
					return nullptr;
				}
			}
			break;
		}
		pos = body + size;
	}
	return list;
}

void TLVWriter::put32(uint32 v) {
	byte b[4];
	writeLE32(b, v);
	for (int i = 0; i < 4; i++)
		_buf.push_back(b[i]);
}

void TLVWriter::markParent() {
	if (!_stack.empty())
		_stack.back().hasChildren = true;
}

void TLVWriter::open(uint rootId) {
	_buf.clear();
	_stack.clear();
	begin(rootId);
	writeInt(kTag_VERSION, 1);
}

bool TLVWriter::close(WriteStream &out) {
	while (!_stack.empty())
		end();
	return out.write(_buf.data(), _buf.size()) == _buf.size();
}

void TLVWriter::begin(uint id) {
	markParent();
	put32(id & 0x0FFFFFFF);
	Open o;
	o.sizeOffset = _buf.size();
	o.hasChildren = false;
	_stack.push_back(o);
	put32(0);
}

void TLVWriter::end() {
	assert(!_stack.empty());
	const Open o = _stack.back();
	_stack.pop_back();
	const uint32 size = _buf.size() - o.sizeOffset - 4;
	writeLE32(_buf.data() + o.sizeOffset, size);
	if (o.hasChildren) {
		uint32 tag = readLE32(_buf.data() + o.sizeOffset - 4);
		writeLE32(_buf.data() + o.sizeOffset - 4, tag | 0x80000000);
	}
}

void TLVWriter::appendInt(int32 v) {
	put32((uint32)v);
}

void TLVWriter::appendFloat(float v) {
	uint32 bits;
	memcpy(&bits, &v, 4);
	put32(bits);
}

void TLVWriter::writeInt(uint id, int32 v) {
	markParent();
	put32((id & 0x0FFFFFFF) | 0x20000000);
	put32(4);
	put32((uint32)v);
}

void TLVWriter::writeFloat(uint id, float v) {
	markParent();
	put32((id & 0x0FFFFFFF) | 0x40000000);
	put32(4);
	appendFloat(v);
}

void TLVWriter::writeString(uint id, const std::string &s) {
	markParent();
	put32((id & 0x0FFFFFFF) | 0x60000000);
	put32(s.size());
	for (uint i = 0; i < s.size(); i++)
		_buf.push_back((byte)s[i]);
}

void TLVWriter::writeBlob(uint id, const byte *data, uint32 size) {
	markParent();
	put32(id & 0x0FFFFFFF);
	put32(size);
	for (uint32 i = 0; i < size; i++)
		_buf.push_back(data[i]);
}

void TLVWriter::writeChunk(const TLVChunk &chunk) {
	if (chunk.isList()) {
		begin(chunk.id());
		for (uint i = 0; i < chunk.children().size(); i++)
			writeChunk(*chunk.children()[i]);
		end();
		return;
	}
	markParent();
	put32(chunk.tag());
	put32(chunk.data().size());
	for (uint i = 0; i < chunk.data().size(); i++)
		_buf.push_back(chunk.data()[i]);
}

} // End of namespace Gearhead
