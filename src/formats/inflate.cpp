// SPDX-License-Identifier: GPL-3.0-or-later
// A small DEFLATE decoder (RFC 1951) with canonical Huffman decoding.
//
// The Inflater is an altered version of puff.c 2.3 by Mark Adler (contrib/puff of zlib): the same steps
// as a C++ class, with a flag instead of longjmp() for the end of the input and a stream that may end
// without a last block. It is not the original software, whose notice in puff.h is:
//
//   Copyright (C) 2002-2013 Mark Adler, all rights reserved
//   version 2.3, 21 Jan 2013
//
//   This software is provided 'as-is', without any express or implied
//   warranty.  In no event will the author be held liable for any damages
//   arising from the use of this software.
//
//   Permission is granted to anyone to use this software for any purpose,
//   including commercial applications, and to alter it and redistribute it
//   freely, subject to the following restrictions:
//
//   1. The origin of this software must not be misrepresented; you must not
//      claim that you wrote the original software. If you use this software
//      in a product, an acknowledgment in the product documentation would be
//      appreciated but is not required.
//   2. Altered source versions must be plainly marked as such, and must not be
//      misrepresented as being the original software.
//   3. This notice may not be removed or altered from any source distribution.
//
//   Mark Adler    madler@alumni.caltech.edu
#include "formats/inflate.h"

namespace Formats {

namespace {

constexpr int kMaxBits = 15;
constexpr int kMaxLitLen = 288;
constexpr int kMaxDist = 30;

struct Huffman {
	short count[kMaxBits + 1]; ///< number of codes of each length
	short symbol[kMaxLitLen];  ///< symbols ordered by code
};

class Inflater {
public:
	Inflater(std::uint8_t *dst, std::size_t dstLen, const std::uint8_t *src, std::size_t srcLen)
		: _out(dst), _outLen(dstLen), _outPos(0), _in(src), _inLen(srcLen), _inPos(0), _bitBuf(0), _bitCnt(0),
		  _error(false) {}

	/** @p untilEnd: the end of the input after a block also ends the stream */
	bool run(bool untilEnd = false) {
		bool last;
		do {
			if (untilEnd && _inPos >= _inLen && _bitCnt < 3)
				return true;
			last = bits(1);
			const int type = bits(2);
			if (_error)
				return false;
			bool ok;
			if (type == 0)
				ok = stored();
			else if (type == 1)
				ok = fixed();
			else if (type == 2)
				ok = dynamic();
			else
				ok = false;
			if (!ok || _error)
				return false;
		} while (!last);
		return true;
	}

	std::size_t written() const { return _outPos; }
	std::size_t consumed() const { return _inPos; }

private:
	int bits(int need) {
		std::uint32_t val = _bitBuf;
		while (_bitCnt < need) {
			if (_inPos >= _inLen) {
				_error = true;
				return 0;
			}
			val |= (std::uint32_t)_in[_inPos++] << _bitCnt;
			_bitCnt += 8;
		}
		_bitBuf = val >> need;
		_bitCnt -= need;
		return (int)(val & ((1u << need) - 1));
	}

	bool stored() {
		_bitBuf = 0;
		_bitCnt = 0;
		if (_inPos + 4 > _inLen)
			return false;
		const unsigned len = _in[_inPos] | _in[_inPos + 1] << 8;
		const unsigned nlen = _in[_inPos + 2] | _in[_inPos + 3] << 8;
		_inPos += 4;
		if (len != (~nlen & 0xFFFF) || _inPos + len > _inLen || _outPos + len > _outLen)
			return false;
		for (unsigned i = 0; i < len; i++)
			_out[_outPos++] = _in[_inPos++];
		return true;
	}

	/** 0 when the lengths are a complete (or, with a single code, incomplete) code; < 0 over-subscribed */
	static int build(Huffman &h, const short *length, int n) {
		for (int len = 0; len <= kMaxBits; len++)
			h.count[len] = 0;
		for (int sym = 0; sym < n; sym++)
			h.count[length[sym]]++;
		if (h.count[0] == n)
			return 0;
		int left = 1;
		for (int len = 1; len <= kMaxBits; len++) {
			left <<= 1;
			left -= h.count[len];
			if (left < 0)
				return left;
		}
		short offs[kMaxBits + 1];
		offs[1] = 0;
		for (int len = 1; len < kMaxBits; len++)
			offs[len + 1] = (short)(offs[len] + h.count[len]);
		for (int sym = 0; sym < n; sym++)
			if (length[sym] != 0)
				h.symbol[offs[length[sym]]++] = (short)sym;
		return left;
	}

	int decode(const Huffman &h) {
		int code = 0, first = 0, index = 0;
		for (int len = 1; len <= kMaxBits; len++) {
			code |= bits(1);
			if (_error)
				return -1;
			const int count = h.count[len];
			if (code - count < first)
				return h.symbol[index + (code - first)];
			index += count;
			first += count;
			first <<= 1;
			code <<= 1;
		}
		return -1;
	}

	bool codes(const Huffman &lencode, const Huffman &distcode) {
		static const short kLenBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
			35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
		static const short kLenExtra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
			3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
		static const short kDistBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
			257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
		static const short kDistExtra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
			7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
		for (;;) {
			int sym = decode(lencode);
			if (sym < 0)
				return false;
			if (sym < 256) {
				if (_outPos >= _outLen)
					return false;
				_out[_outPos++] = (std::uint8_t)sym;
			} else if (sym == 256) {
				return true;
			} else {
				sym -= 257;
				if (sym >= 29)
					return false;
				const int len = kLenBase[sym] + bits(kLenExtra[sym]);
				const int dsym = decode(distcode);
				if (dsym < 0 || dsym >= 30)
					return false;
				const std::size_t dist = (std::size_t)(kDistBase[dsym] + bits(kDistExtra[dsym]));
				if (_error || dist > _outPos || _outPos + len > _outLen)
					return false;
				for (int i = 0; i < len; i++, _outPos++)
					_out[_outPos] = _out[_outPos - dist];
			}
		}
	}

	bool fixed() {
		Huffman lencode, distcode;
		short lengths[kMaxLitLen];
		int sym = 0;
		for (; sym < 144; sym++)
			lengths[sym] = 8;
		for (; sym < 256; sym++)
			lengths[sym] = 9;
		for (; sym < 280; sym++)
			lengths[sym] = 7;
		for (; sym < kMaxLitLen; sym++)
			lengths[sym] = 8;
		build(lencode, lengths, kMaxLitLen);
		for (sym = 0; sym < kMaxDist; sym++)
			lengths[sym] = 5;
		build(distcode, lengths, kMaxDist);
		return codes(lencode, distcode);
	}

	bool dynamic() {
		static const short kOrder[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
		const int nlen = bits(5) + 257, ndist = bits(5) + 1, ncode = bits(4) + 4;
		if (_error || nlen > kMaxLitLen || ndist > kMaxDist)
			return false;
		short lengths[kMaxLitLen + kMaxDist];
		int index = 0;
		for (; index < ncode; index++)
			lengths[kOrder[index]] = (short)bits(3);
		for (; index < 19; index++)
			lengths[kOrder[index]] = 0;
		Huffman lencode, distcode;
		if (build(lencode, lengths, 19) != 0)
			return false;
		index = 0;
		while (index < nlen + ndist) {
			int sym = decode(lencode);
			if (sym < 0)
				return false;
			if (sym < 16) {
				lengths[index++] = (short)sym;
				continue;
			}
			short len = 0;
			if (sym == 16) {
				if (index == 0)
					return false;
				len = lengths[index - 1];
				sym = 3 + bits(2);
			} else if (sym == 17) {
				sym = 3 + bits(3);
			} else {
				sym = 11 + bits(7);
			}
			if (index + sym > nlen + ndist)
				return false;
			while (sym--)
				lengths[index++] = len;
		}
		if (lengths[256] == 0)
			return false;
		const int err = build(lencode, lengths, nlen);
		if (err < 0 || (err > 0 && nlen - lencode.count[0] != 1))
			return false;
		const int derr = build(distcode, lengths + nlen, ndist);
		if (derr < 0 || (derr > 0 && ndist - distcode.count[0] != 1))
			return false;
		return codes(lencode, distcode);
	}

	std::uint8_t *_out;
	std::size_t _outLen, _outPos;
	const std::uint8_t *_in;
	std::size_t _inLen, _inPos;
	std::uint32_t _bitBuf;
	int _bitCnt;
	bool _error;
};

std::uint32_t adler32(const std::uint8_t *p, std::size_t n) {
	std::uint32_t a = 1, b = 0;
	while (n > 0) {
		const std::size_t chunk = n < 5552 ? n : 5552;
		n -= chunk;
		for (std::size_t i = 0; i < chunk; i++) {
			a += *p++;
			b += a;
		}
		a %= 65521;
		b %= 65521;
	}
	return b << 16 | a;
}

} // namespace

bool inflateRaw(std::uint8_t *dst, std::size_t *dstLen, const std::uint8_t *src, std::size_t srcLen) {
	Inflater inf(dst, *dstLen, src, srcLen);
	const bool ok = inf.run();
	*dstLen = inf.written();
	return ok;
}

bool inflateRawFlushed(std::uint8_t *dst, std::size_t *dstLen, const std::uint8_t *src, std::size_t srcLen) {
	Inflater inf(dst, *dstLen, src, srcLen);
	const bool ok = inf.run(true);
	*dstLen = inf.written();
	return ok;
}

bool inflateZlib(std::uint8_t *dst, std::size_t *dstLen, const std::uint8_t *src, std::size_t srcLen) {
	if (srcLen < 6 || (src[0] & 0x0F) != 8 || ((src[0] << 8) | src[1]) % 31 != 0 || (src[1] & 0x20))
		return false;
	Inflater inf(dst, *dstLen, src + 2, srcLen - 2);
	const bool ok = inf.run();
	*dstLen = inf.written();
	if (!ok)
		return false;
	const std::size_t end = 2 + inf.consumed();
	if (end + 4 > srcLen)
		return false;
	const std::uint32_t want = (std::uint32_t)src[end] << 24 | (std::uint32_t)src[end + 1] << 16 |
	                           (std::uint32_t)src[end + 2] << 8 | src[end + 3];
	return adler32(dst, *dstLen) == want;
}

} // namespace Formats
