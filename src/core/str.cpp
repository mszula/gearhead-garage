// SPDX-License-Identifier: GPL-3.0-or-later
#include <cctype>
#include <cstdio>

#include "core/str.h"

namespace Core {

static inline int lower(int c) {
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

std::string vformat(const char *fmt, va_list args) {
	char buf[256];
	va_list copy;
	va_copy(copy, args);
	const int n = std::vsnprintf(buf, sizeof(buf), fmt, copy);
	va_end(copy);
	if (n < 0)
		return std::string();
	if (n < (int)sizeof(buf))
		return std::string(buf, (std::size_t)n);
	std::vector<char> big((std::size_t)n + 1);
	std::vsnprintf(big.data(), big.size(), fmt, args);
	return std::string(big.data(), (std::size_t)n);
}

std::string format(const char *fmt, ...) {
	va_list va;
	va_start(va, fmt);
	std::string s = vformat(fmt, va);
	va_end(va);
	return s;
}

int compareIgnoreCase(const char *a, const char *b) {
	for (;; a++, b++) {
		const int ca = lower((byte)*a), cb = lower((byte)*b);
		if (ca != cb || !ca)
			return ca - cb;
	}
}

bool startsWith(const std::string &s, const std::string &prefix) {
	return s.compare(0, prefix.size(), prefix) == 0;
}

bool endsWith(const std::string &s, const std::string &suffix) {
	return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool startsWithIgnoreCase(const std::string &s, const std::string &prefix) {
	if (prefix.size() > s.size())
		return false;
	for (std::size_t i = 0; i < prefix.size(); i++)
		if (lower((byte)s[i]) != lower((byte)prefix[i]))
			return false;
	return true;
}

void toLower(std::string &s) {
	for (char &c : s)
		c = (char)lower((byte)c);
}

void toUpper(std::string &s) {
	for (char &c : s)
		if (c >= 'a' && c <= 'z')
			c = (char)(c - 32);
}

void trim(std::string &s) {
	std::size_t b = 0, e = s.size();
	while (b < e && std::isspace((byte)s[b]))
		b++;
	while (e > b && std::isspace((byte)s[e - 1]))
		e--;
	s = s.substr(b, e - b);
}

std::size_t IgnoreCaseHash::operator()(const std::string &s) const {
	std::size_t h = 5381;
	for (char c : s)
		h = h * 33 + (std::size_t)lower((byte)c);
	return h;
}

bool Tokenizer::empty() const {
	for (std::size_t i = _pos; i < _s.size(); i++)
		if (!isDelim(_s[i]))
			return false;
	return true;
}

std::string Tokenizer::nextToken() {
	while (_pos < _s.size() && isDelim(_s[_pos]))
		_pos++;
	const std::size_t start = _pos;
	while (_pos < _s.size() && !isDelim(_s[_pos]))
		_pos++;
	return _s.substr(start, _pos - start);
}

} // namespace Core
