// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_UTIL_H
#define COMPAT_COMMON_UTIL_H

#include <cctype>

#include "common/textconsole.h"

template<typename T> inline T ABS(T x) { return x >= 0 ? x : -x; }
template<typename T> inline T MIN(T a, T b) { return a < b ? a : b; }
template<typename T> inline T MAX(T a, T b) { return a > b ? a : b; }
template<typename T> inline T CLIP(T v, T amin, T amax) { return v < amin ? amin : (v > amax ? amax : v); }
template<typename T> inline void SWAP(T &a, T &b) { T tmp = a; a = b; b = tmp; }

namespace Common {

inline bool isAlnum(int c) { return c >= 0 && c < 128 && std::isalnum(c); }
inline bool isAlpha(int c) { return c >= 0 && c < 128 && std::isalpha(c); }
inline bool isDigit(int c) { return c >= '0' && c <= '9'; }
inline bool isSpace(int c) { return c >= 0 && c < 128 && std::isspace(c); }
inline bool isUpper(int c) { return c >= 'A' && c <= 'Z'; }
inline bool isLower(int c) { return c >= 'a' && c <= 'z'; }
inline bool isPrint(int c) { return c >= 32 && c < 127; }

} // namespace Common

#endif
