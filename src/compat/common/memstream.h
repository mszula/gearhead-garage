// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_MEMSTREAM_H
#define COMPAT_COMMON_MEMSTREAM_H

#include <vector>

#include "common/stream.h"

namespace Common {

class MemoryReadStream : public SeekableReadStream {
public:
	/** With DisposeAfterUse::YES the buffer (from malloc) is freed with the stream */
	MemoryReadStream(const byte *data, uint32 size, DisposeAfterUse::Flag dispose = DisposeAfterUse::NO)
		: _data(data), _size(size), _pos(0), _eos(false), _dispose(dispose) {}
	~MemoryReadStream() override {
		if (_dispose == DisposeAfterUse::YES)
			std::free(const_cast<byte *>(_data));
	}

	uint32 read(void *dataPtr, uint32 dataSize) override {
		if (dataSize > _size - _pos) {
			dataSize = _size - _pos;
			_eos = true;
		}
		std::memcpy(dataPtr, _data + _pos, dataSize);
		_pos += dataSize;
		return dataSize;
	}
	bool eos() const override { return _eos; }
	void clearErr() override { _eos = false; }
	int64 pos() const override { return _pos; }
	int64 size() const override { return _size; }
	bool seek(int64 offset, int whence = SEEK_SET) override {
		int64 p = whence == SEEK_CUR ? _pos + offset : (whence == SEEK_END ? _size + offset : offset);
		_eos = false;
		if (p < 0 || p > _size)
			return false;
		_pos = (uint32)p;
		return true;
	}

private:
	const byte *_data;
	uint32 _size, _pos;
	bool _eos;
	DisposeAfterUse::Flag _dispose;
};

/** A growing in-memory write stream */
class MemoryWriteStreamDynamic : public WriteStream {
public:
	uint32 write(const void *dataPtr, uint32 dataSize) override {
		const byte *p = (const byte *)dataPtr;
		_data.insert(_data.end(), p, p + dataSize);
		return dataSize;
	}
	int64 pos() const override { return (int64)_data.size(); }
	const byte *getData() const { return _data.data(); }
	uint32 size() const { return (uint32)_data.size(); }

private:
	std::vector<byte> _data;
};

} // namespace Common

#endif
