// SPDX-License-Identifier: GPL-3.0-or-later
// std::string helpers: printf-style formatting, comparisons without regard to case (ASCII)
#ifndef CORE_STR_H
#define CORE_STR_H

#include <cstdarg>
#include <string>
#include <vector>

#include "core/types.h"

namespace Core {

std::string format(const char *fmt, ...) GHG_PRINTF(1, 2);
std::string vformat(const char *fmt, va_list args);

int compareIgnoreCase(const char *a, const char *b);
inline int compareIgnoreCase(const std::string &a, const std::string &b) { return compareIgnoreCase(a.c_str(), b.c_str()); }
inline bool equalsIgnoreCase(const std::string &a, const std::string &b) {
	return a.size() == b.size() && compareIgnoreCase(a, b) == 0;
}
bool startsWith(const std::string &s, const std::string &prefix);
bool endsWith(const std::string &s, const std::string &suffix);
bool startsWithIgnoreCase(const std::string &s, const std::string &prefix);
inline bool contains(const std::string &s, const std::string &x) { return s.find(x) != std::string::npos; }
inline bool contains(const std::string &s, char c) { return s.find(c) != std::string::npos; }

/** In place: ASCII letters only */
void toLower(std::string &s);
void toUpper(std::string &s);
/** In place: removes the leading and trailing whitespace */
void trim(std::string &s);

inline char firstChar(const std::string &s) { return s.empty() ? 0 : s[0]; }
inline char lastChar(const std::string &s) { return s.empty() ? 0 : s[s.size() - 1]; }
inline void deleteLastChar(std::string &s) {
	if (!s.empty())
		s.pop_back();
}
/** substr() that gives "" instead of throwing when @p pos is past the end */
inline std::string substrOf(const std::string &s, std::size_t pos, std::size_t len = std::string::npos) {
	return pos >= s.size() ? std::string() : s.substr(pos, len);
}

/** For maps keyed by names that compare without regard to case */
struct IgnoreCaseHash {
	std::size_t operator()(const std::string &s) const;
};
struct IgnoreCaseEqual {
	bool operator()(const std::string &a, const std::string &b) const { return equalsIgnoreCase(a, b); }
};

/** Splits a line into words at any of @p delimiters; empty words are skipped */
class Tokenizer {
public:
	explicit Tokenizer(const std::string &s, const std::string &delimiters = " ") : _s(s), _delim(delimiters), _pos(0) {}
	bool empty() const;
	std::string nextToken();
	/** The rest of the line after the current position */
	std::string rest() const { return substrOf(_s, _pos); }

private:
	bool isDelim(char c) const { return _delim.find(c) != std::string::npos; }

	std::string _s, _delim;
	std::size_t _pos;
};

} // namespace Core

#endif
