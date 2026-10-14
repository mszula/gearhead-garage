// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer: the subset of the ScummVM API the engine was written
// against, implemented on the standard library. To be replaced by plain C++ (port phase 2).
#ifndef COMPAT_COMMON_SCUMMSYS_H
#define COMPAT_COMMON_SCUMMSYS_H

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
// sqrtf, sinf, fabs ... in the global namespace, as the engine uses them
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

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
typedef std::uintptr_t uintptr;

#if defined(__GNUC__) || defined(__clang__)
#define GCC_PRINTF(x, y) __attribute__((format(printf, x, y)))
#define NORETURN_POST __attribute__((noreturn))
#else
#define GCC_PRINTF(x, y)
#define NORETURN_POST
#endif
#define NORETURN_PRE

#undef ARRAYSIZE // <windows.h> has its own
#define ARRAYSIZE(x) ((int)(sizeof(x) / sizeof(x[0])))

namespace DisposeAfterUse {
enum Flag { NO, YES };
}

#include "common/util.h"

#endif
