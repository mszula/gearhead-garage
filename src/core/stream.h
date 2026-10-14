// SPDX-License-Identifier: GPL-3.0-or-later
// Byte streams: reading and writing files and memory with little-endian helpers
#ifndef CORE_STREAM_H
#define CORE_STREAM_H

#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "core/types.h"

namespace Core {

class ReadStream {
public:
	virtual ~ReadStream() {}
	virtual uint32 read(void *dataPtr, uint32 dataSize) = 0;
	virtual bool eos() const = 0;
	virtual bool err() const { return false; }
	virtual void clearErr() {}

	byte readByte() {
		byte b = 0;
		read(&b, 1);
		return b;
	}
	int8 readSByte() { return (int8)readByte(); }
	uint16 readUint16LE() {
		byte b[2] = { 0, 0 };
		read(b, 2);
		return readLE16(b);
	}
	uint32 readUint32LE() {
		byte b[4] = { 0, 0, 0, 0 };
		read(b, 4);
		return readLE32(b);
	}
	int16 readSint16LE() { return (int16)readUint16LE(); }
	int32 readSint32LE() { return (int32)readUint32LE(); }
	float readFloatLE() {
		const uint32 u = readUint32LE();
		float f;
		std::memcpy(&f, &u, 4);
		return f;
	}
	/** Reads up to (not including) @p terminator or the end of the stream */
	std::string readString(char terminator = 0) {
		std::string s;
		for (;;) {
			byte c;
			if (read(&c, 1) != 1 || (char)c == terminator)
				break;
			s += (char)c;
		}
		return s;
	}
};

class SeekableReadStream : public ReadStream {
public:
	virtual int64 pos() const = 0;
	virtual int64 size() const = 0;
	virtual bool seek(int64 offset, int whence = SEEK_SET) = 0;
	virtual bool skip(uint32 offset) { return seek(offset, SEEK_CUR); }

	/** A line without the line end (LF, CR LF or CR) */
	std::string readLine() {
		std::string s;
		for (;;) {
			byte c;
			if (read(&c, 1) != 1)
				break;
			if (c == '\n')
				break;
			if (c == '\r') {
				byte n;
				if (read(&n, 1) == 1 && n != '\n')
					seek(-1, SEEK_CUR);
				break;
			}
			s += (char)c;
		}
		return s;
	}
};

class WriteStream {
public:
	virtual ~WriteStream() {}
	virtual uint32 write(const void *dataPtr, uint32 dataSize) = 0;
	virtual bool flush() { return true; }
	virtual void finalize() { flush(); }
	virtual bool err() const { return false; }
	virtual int64 pos() const = 0;

	void writeByte(byte b) { write(&b, 1); }
	void writeUint16LE(uint16 v) {
		byte b[2];
		writeLE16(b, v);
		write(b, 2);
	}
	void writeUint32LE(uint32 v) {
		byte b[4];
		writeLE32(b, v);
		write(b, 4);
	}
	void writeSint32LE(int32 v) { writeUint32LE((uint32)v); }
	void writeFloatLE(float f) {
		uint32 u;
		std::memcpy(&u, &f, 4);
		writeUint32LE(u);
	}
	void writeString(const std::string &s) { write(s.data(), (uint32)s.size()); }
};

/** A stream over bytes in memory */
class MemoryReadStream : public SeekableReadStream {
public:
	/** A view of @p data (not owned) */
	MemoryReadStream(const byte *data, uint32 size) : _data(data), _size(size), _pos(0), _eos(false) {}
	/** Owns the bytes */
	explicit MemoryReadStream(std::vector<byte> &&data)
		: _owned(std::move(data)), _data(_owned.data()), _size((uint32)_owned.size()), _pos(0), _eos(false) {}

	uint32 read(void *dataPtr, uint32 dataSize) override {
		if (dataSize > _size - _pos) {
			dataSize = _size - _pos;
			_eos = true;
		}
		if (dataSize)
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
	std::vector<byte> _owned;
	const byte *_data;
	uint32 _size, _pos;
	bool _eos;
};

/** A growing in-memory write stream */
class MemoryWriteStream : public WriteStream {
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

} // namespace Core

#endif
