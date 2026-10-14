// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_TOKENIZER_H
#define COMPAT_COMMON_TOKENIZER_H

#include "common/str.h"

namespace Common {

/** Splits a string at any of the delimiter characters; empty tokens are skipped */
class StringTokenizer {
public:
	StringTokenizer(const String &str, const String &delimiters = " ") : _str(str), _delimiters(delimiters), _pos(0) {}

	void reset() { _pos = 0; }
	bool empty() const {
		for (uint32 i = _pos; i < _str.size(); i++)
			if (!isDelim(_str[i]))
				return false;
		return true;
	}
	String nextToken() {
		while (_pos < _str.size() && isDelim(_str[_pos]))
			_pos++;
		const uint32 start = _pos;
		while (_pos < _str.size() && !isDelim(_str[_pos]))
			_pos++;
		return String(_str.c_str() + start, _pos - start);
	}
	/** The rest of the string after the current position */
	String rest() const { return _str.substr(_pos); }

private:
	bool isDelim(char c) const { return _delimiters.contains(c); }

	String _str, _delimiters;
	uint32 _pos;
};

} // namespace Common

#endif
