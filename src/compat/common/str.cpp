// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#include <cctype>
#include <cstdio>
#include <vector>

#include "common/str.h"

namespace Common {

static inline int lower(int c) {
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

int scumm_stricmp(const char *a, const char *b) {
	for (;; a++, b++) {
		const int ca = lower((byte)*a), cb = lower((byte)*b);
		if (ca != cb || !ca)
			return ca - cb;
	}
}

int String::compareToIgnoreCase(const String &x) const {
	return scumm_stricmp(c_str(), x.c_str());
}

bool String::hasPrefixIgnoreCase(const String &x) const {
	if (x._s.size() > _s.size())
		return false;
	for (size_t i = 0; i < x._s.size(); i++)
		if (lower((byte)_s[i]) != lower((byte)x._s[i]))
			return false;
	return true;
}

bool String::hasSuffixIgnoreCase(const String &x) const {
	if (x._s.size() > _s.size())
		return false;
	const size_t off = _s.size() - x._s.size();
	for (size_t i = 0; i < x._s.size(); i++)
		if (lower((byte)_s[off + i]) != lower((byte)x._s[i]))
			return false;
	return true;
}

void String::toLowercase() {
	for (char &c : _s)
		c = (char)lower((byte)c);
}

void String::toUppercase() {
	for (char &c : _s)
		if (c >= 'a' && c <= 'z')
			c = (char)(c - 32);
}

void String::trim() {
	size_t b = 0, e = _s.size();
	while (b < e && std::isspace((byte)_s[b]))
		b++;
	while (e > b && std::isspace((byte)_s[e - 1]))
		e--;
	_s = _s.substr(b, e - b);
}

String String::vformat(const char *fmt, va_list args) {
	char buf[256];
	va_list copy;
	va_copy(copy, args);
	const int n = std::vsnprintf(buf, sizeof(buf), fmt, copy);
	va_end(copy);
	if (n < 0)
		return String();
	if (n < (int)sizeof(buf))
		return String(buf, (uint32)n);
	std::vector<char> big(n + 1);
	std::vsnprintf(big.data(), big.size(), fmt, args);
	return String(big.data(), (uint32)n);
}

String String::format(const char *fmt, ...) {
	va_list va;
	va_start(va, fmt);
	String s = vformat(fmt, va);
	va_end(va);
	return s;
}

} // namespace Common
