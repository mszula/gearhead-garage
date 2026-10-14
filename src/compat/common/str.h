// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_STR_H
#define COMPAT_COMMON_STR_H

#include <cstdarg>
#include <string>

#include "common/scummsys.h"

namespace Common {

/** A byte string with the interface of ScummVM's Common::String */
class String {
public:
	static const size_t npos = (size_t)-1;
	typedef char *iterator;
	typedef const char *const_iterator;

	String() {}
	String(const char *s) : _s(s ? s : "") {}
	String(const char *s, uint32 len) : _s(s, len) {}
	String(const char *begin, const char *end) : _s(begin, end) {}
	explicit String(char c) : _s(1, c) {}
	String(const std::string &s) : _s(s) {}

	const char *c_str() const { return _s.c_str(); }
	uint32 size() const { return (uint32)_s.size(); }
	bool empty() const { return _s.empty(); }
	char operator[](int idx) const { return _s[idx]; }
	char firstChar() const { return _s.empty() ? 0 : _s[0]; }
	char lastChar() const { return _s.empty() ? 0 : _s[_s.size() - 1]; }
	const std::string &str() const { return _s; }

	iterator begin() { return &_s[0]; }
	iterator end() { return &_s[0] + _s.size(); }
	const_iterator begin() const { return _s.data(); }
	const_iterator end() const { return _s.data() + _s.size(); }

	String &operator=(const char *s) { _s = s ? s : ""; return *this; }
	String &operator=(char c) { _s.assign(1, c); return *this; }
	String &operator+=(const String &s) { _s += s._s; return *this; }
	String &operator+=(const char *s) { _s += s; return *this; }
	String &operator+=(char c) { _s += c; return *this; }

	bool operator==(const String &x) const { return _s == x._s; }
	bool operator==(const char *x) const { return _s == x; }
	bool operator!=(const String &x) const { return _s != x._s; }
	bool operator!=(const char *x) const { return _s != x; }
	bool operator<(const String &x) const { return _s < x._s; }
	bool operator<=(const String &x) const { return _s <= x._s; }
	bool operator>(const String &x) const { return _s > x._s; }
	bool operator>=(const String &x) const { return _s >= x._s; }

	bool equals(const String &x) const { return _s == x._s; }
	bool equalsIgnoreCase(const String &x) const { return compareToIgnoreCase(x) == 0; }
	int compareTo(const String &x) const { return _s.compare(x._s); }
	int compareToIgnoreCase(const String &x) const;
	bool hasPrefix(const String &x) const { return _s.compare(0, x._s.size(), x._s) == 0; }
	bool hasSuffix(const String &x) const {
		return _s.size() >= x._s.size() && _s.compare(_s.size() - x._s.size(), x._s.size(), x._s) == 0;
	}
	bool hasPrefixIgnoreCase(const String &x) const;
	bool hasSuffixIgnoreCase(const String &x) const;
	bool contains(const String &x) const { return _s.find(x._s) != std::string::npos; }
	bool contains(const char *x) const { return _s.find(x) != std::string::npos; }
	bool contains(char c) const { return _s.find(c) != std::string::npos; }

	size_t find(char c, size_t pos = 0) const { return conv(_s.find(c, pos)); }
	size_t find(const String &x, size_t pos = 0) const { return conv(_s.find(x._s, pos)); }
	size_t find(const char *x, size_t pos = 0) const { return conv(_s.find(x, pos)); }
	size_t rfind(char c, size_t pos = npos) const { return conv(_s.rfind(c, pos)); }
	size_t findFirstOf(char c, size_t pos = 0) const { return conv(_s.find(c, pos)); }
	size_t findFirstOf(const char *chars, size_t pos = 0) const { return conv(_s.find_first_of(chars, pos)); }
	size_t findLastOf(char c, size_t pos = npos) const { return conv(_s.rfind(c, pos)); }
	size_t findLastOf(const char *chars, size_t pos = npos) const { return conv(_s.find_last_of(chars, pos)); }
	size_t findFirstNotOf(char c, size_t pos = 0) const { return conv(_s.find_first_not_of(c, pos)); }
	size_t findLastNotOf(char c) const { return conv(_s.find_last_not_of(c)); }
	String substr(size_t pos = 0, size_t len = npos) const {
		return pos >= _s.size() ? String() : String(_s.substr(pos, len));
	}

	void setChar(char c, uint32 p) { _s[p] = c; }
	void deleteChar(uint32 p) { _s.erase(p, 1); }
	void deleteLastChar() {
		if (!_s.empty())
			_s.erase(_s.size() - 1);
	}
	void insertChar(char c, uint32 p) { _s.insert(_s.begin() + p, c); }
	void erase(uint32 p, uint32 len = (uint32)-1) {
		if (p < _s.size())
			_s.erase(p, len);
	}
	void chop(uint32 len = 1) { _s.erase(_s.size() - MIN<size_t>(len, _s.size())); }
	void clear() { _s.clear(); }
	void toLowercase();
	void toUppercase();
	/** Removes the leading and trailing whitespace */
	void trim();

	static String format(const char *fmt, ...) GCC_PRINTF(1, 2);
	static String vformat(const char *fmt, va_list args);

private:
	static size_t conv(size_t p) { return p == std::string::npos ? npos : p; }

	std::string _s;
};

inline String operator+(const String &x, const String &y) { String r(x); r += y; return r; }
inline String operator+(const char *x, const String &y) { String r(x); r += y; return r; }
inline String operator+(const String &x, const char *y) { String r(x); r += y; return r; }
inline String operator+(const String &x, char y) { String r(x); r += y; return r; }
inline String operator+(char x, const String &y) { String r(x); r += y; return r; }
inline bool operator==(const char *x, const String &y) { return y == x; }
inline bool operator!=(const char *x, const String &y) { return y != x; }

int scumm_stricmp(const char *a, const char *b);

} // namespace Common

using Common::scumm_stricmp;

#endif
