// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_HASH_STR_H
#define COMPAT_COMMON_HASH_STR_H

#include "common/hashmap.h"
#include "common/str.h"

namespace Common {

struct IgnoreCase_Hash {
	size_t operator()(const String &x) const {
		size_t h = 5381;
		for (const char *p = x.c_str(); *p; p++) {
			const int c = (*p >= 'A' && *p <= 'Z') ? *p + 32 : (byte)*p;
			h = h * 33 + (size_t)c;
		}
		return h;
	}
};

struct IgnoreCase_EqualTo {
	bool operator()(const String &a, const String &b) const { return a.equalsIgnoreCase(b); }
};

} // namespace Common

#endif
