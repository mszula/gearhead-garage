// SPDX-License-Identifier: GPL-3.0-or-later
// Integer types and small helpers used across the project
#ifndef CORE_TYPES_H
#define CORE_TYPES_H

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

typedef std::uint8_t byte;
typedef std::uint8_t uint8;
typedef std::int8_t int8;
typedef std::uint16_t uint16;
typedef std::int16_t int16;
typedef std::uint32_t uint32;
typedef std::int32_t int32;
typedef std::uint64_t uint64;
typedef std::int64_t int64;
typedef unsigned int uint;

#if defined(__GNUC__) || defined(__clang__)
#define GHG_PRINTF(x, y) __attribute__((format(printf, x, y)))
#define GHG_NORETURN __attribute__((noreturn))
#else
#define GHG_PRINTF(x, y)
#define GHG_NORETURN
#endif

namespace Core {

constexpr double kPi = 3.14159265358979323846;

/**
 * Whether the build can start threads: not WebAssembly without pthreads, where std::thread
 * fails (the browser build: docs/WEB.md). The rasteriser and the ray tracer then use one.
 */
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
constexpr bool kThreads = false;
#else
constexpr bool kThreads = true;
#endif

/** @p v limited to [lo, hi]; with lo > hi the result is lo below lo and hi above it */
template<typename T>
inline T clip(T v, T lo, T hi) {
	return v < lo ? lo : (v > hi ? hi : v);
}

/** The number of elements of an array, as an int */
template<typename T, std::size_t N>
constexpr int countOf(const T (&)[N]) {
	return (int)N;
}

inline std::uint16_t readLE16(const void *p) {
	const byte *b = (const byte *)p;
	return (std::uint16_t)(b[0] | b[1] << 8);
}

inline std::uint32_t readLE32(const void *p) {
	const byte *b = (const byte *)p;
	return (std::uint32_t)b[0] | (std::uint32_t)b[1] << 8 | (std::uint32_t)b[2] << 16 | (std::uint32_t)b[3] << 24;
}

inline void writeLE16(void *p, std::uint16_t v) {
	byte *b = (byte *)p;
	b[0] = (byte)v;
	b[1] = (byte)(v >> 8);
}

inline void writeLE32(void *p, std::uint32_t v) {
	byte *b = (byte *)p;
	b[0] = (byte)v;
	b[1] = (byte)(v >> 8);
	b[2] = (byte)(v >> 16);
	b[3] = (byte)(v >> 24);
}

} // namespace Core

#endif
