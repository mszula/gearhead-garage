// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_STREAM_H
#define COMPAT_COMMON_STREAM_H

#include <cstdio>

#include "common/endian.h"
#include "common/scummsys.h"
#include "common/str.h"

namespace Common {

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
		return READ_LE_UINT16(b);
	}
	uint32 readUint32LE() {
		byte b[4] = { 0, 0, 0, 0 };
		read(b, 4);
		return READ_LE_UINT32(b);
	}
	uint16 readUint16BE() {
		byte b[2] = { 0, 0 };
		read(b, 2);
		return READ_BE_UINT16(b);
	}
	uint32 readUint32BE() {
		byte b[4] = { 0, 0, 0, 0 };
		read(b, 4);
		return READ_BE_UINT32(b);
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
	String readString(char terminator = 0) {
		String s;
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
	String readLine() {
		String s;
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
		WRITE_LE_UINT16(b, v);
		write(b, 2);
	}
	void writeUint32LE(uint32 v) {
		byte b[4];
		WRITE_LE_UINT32(b, v);
		write(b, 4);
	}
	void writeSint32LE(int32 v) { writeUint32LE((uint32)v); }
	void writeFloatLE(float f) {
		uint32 u;
		std::memcpy(&u, &f, 4);
		writeUint32LE(u);
	}
	void writeString(const String &s) { write(s.c_str(), s.size()); }
};

typedef WriteStream OutSaveFile;

} // namespace Common

#endif
