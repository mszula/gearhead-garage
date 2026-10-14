// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_ENDIAN_H
#define COMPAT_COMMON_ENDIAN_H

#include "common/scummsys.h"

inline uint16 READ_LE_UINT16(const void *p) {
	const byte *b = (const byte *)p;
	return (uint16)(b[0] | b[1] << 8);
}
inline uint32 READ_LE_UINT32(const void *p) {
	const byte *b = (const byte *)p;
	return (uint32)b[0] | (uint32)b[1] << 8 | (uint32)b[2] << 16 | (uint32)b[3] << 24;
}
inline uint16 READ_BE_UINT16(const void *p) {
	const byte *b = (const byte *)p;
	return (uint16)(b[0] << 8 | b[1]);
}
inline uint32 READ_BE_UINT32(const void *p) {
	const byte *b = (const byte *)p;
	return (uint32)b[0] << 24 | (uint32)b[1] << 16 | (uint32)b[2] << 8 | (uint32)b[3];
}
inline int32 READ_LE_INT32(const void *p) { return (int32)READ_LE_UINT32(p); }
inline void WRITE_LE_UINT16(void *p, uint16 v) {
	byte *b = (byte *)p;
	b[0] = (byte)v;
	b[1] = (byte)(v >> 8);
}
inline void WRITE_LE_UINT32(void *p, uint32 v) {
	byte *b = (byte *)p;
	b[0] = (byte)v;
	b[1] = (byte)(v >> 8);
	b[2] = (byte)(v >> 16);
	b[3] = (byte)(v >> 24);
}
inline void WRITE_BE_UINT32(void *p, uint32 v) {
	byte *b = (byte *)p;
	b[0] = (byte)(v >> 24);
	b[1] = (byte)(v >> 16);
	b[2] = (byte)(v >> 8);
	b[3] = (byte)v;
}

#endif
