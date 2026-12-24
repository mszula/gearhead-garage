// SPDX-License-Identifier: GPL-3.0-or-later

#include <cctype>
#include <cstring>

#include "game/comments.h"

namespace Gearhead {

namespace {

/**
 * Nothing is replaced in a longer text (the game's have a few hundred characters): the options of a crafted file's
 * variables can hold the next variable many times over, and the text would grow until the memory is gone
 */
const size_t kMaxText = 0x10000;

bool isSpace(char c) {
	return std::isspace((unsigned char)c) != 0;
}

bool equalsNoCase(const std::string &a, const std::string &b) {
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); i++)
		if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i]))
			return false;
	return true;
}

/**
 * String_nextToken with single-character delimiters: skips white space, then cuts off the
 * token: up to a delimiter or white space, a delimiter on its own, or (with @p quoted) everything up to
 * and including the closing '"' once a '"' is met. @p s keeps the rest.
 */
std::string nextToken(std::string &s, bool quoted, const char *delims) {
	if (s.empty())
		return std::string();
	size_t start = 0;
	while (start < s.size() && isSpace(s[start]))
		start++;
	if (start == s.size()) {
		s.clear();
		return std::string();
	}
	size_t q = start, len = std::string::npos;
	for (; q < s.size(); q++) {
		if (quoted && s[q] == '"') {
			q++;
			while (q < s.size()) {
				const char c = s[q++];
				if (c == '"')
					break;
			}
			len = q - start;
			break;
		}
		if (std::strchr(delims, s[q])) {
			len = (q != start) ? q - start : 1;
			break;
		}
		if (isSpace(s[q])) {
			len = q - start;
			break;
		}
	}
	if (len == std::string::npos)
		len = s.size() - start;
	std::string token = s.substr(start, len);
	s.erase(0, start + len);
	return token;
}

/** String_extractQuoted: the text between the first and the last '"' (all of it without quotes) */
std::string extractQuoted(const std::string &s) {
	const size_t first = s.find('"');
	if (first == std::string::npos)
		return s;
	const size_t last = s.rfind('"');
	if (last <= first)
		return std::string();
	return s.substr(first + 1, last - first - 1);
}

bool isSeparator(const std::string &t) {
	return t == "=" || t == "," || t == ":";
}

} // End of anonymous namespace

std::string Comments::Node::next() {
	if (texts.empty())
		return std::string();
	cursor++;
	if ((int)texts.size() <= cursor)
		cursor = 0;
	return texts[cursor];
}

void Comments::Node::advanceAll(int n) {
	for (int i = 0; i < n; i++)
		next();
	for (size_t i = 0; i < children.size(); i++)
		children[i].advanceAll(n);
}

void Comments::parse(const std::string &text) {
	size_t pos = 0;
	while (pos < text.size()) {
		// LStream_read2 byte by byte: up to and including '\n', at most 1024 bytes
		size_t end = pos;
		while (end < text.size() && end - pos < 0x400) {
			if (text[end++] == '\n')
				break;
		}
		std::string line = text.substr(pos, end - pos);
		pos = end;

		std::string token = nextToken(line, true, ";:=");
		if (token.empty() || token == ";")
			continue;
		if (token[0] == '%') {
			Var v;
			v.name = token;
			nextToken(line, false, "=:,");
			v.type = nextToken(line, false, "=:,");
			for (int i = 0; i < 0x10; i++) {
				const std::string t = nextToken(line, true, "=:,");
				if (t.empty())
					break;
				if (!isSeparator(t))
					v.options.push_back(extractQuoted(t));
			}
			_vars.push_back(v);
		} else {
			std::string key1, key2, entry;
			do {
				if (!isSeparator(token)) {
					if (token[0] == '"')
						entry = extractQuoted(token);
					else if (key1.empty())
						key1 = token;
					else if (key2.empty())
						key2 = token;
				}
				token = nextToken(line, true, "=:,");
			} while (!token.empty());
			addEntry(key1, key2, entry);
		}
	}
}

void Comments::addEntry(const std::string &key1, const std::string &key2, const std::string &text) {
	// Comments_getOrCreatePath: roots by exact name, children by name in any case
	Node *node = nullptr;
	for (size_t i = 0; i < _roots.size() && !node; i++)
		if (_roots[i].name == key1)
			node = &_roots[i];
	if (!node) {
		_roots.push_back(Node());
		node = &_roots.back();
		node->name = key1;
	}
	if (!key2.empty()) {
		Node *child = nullptr;
		for (size_t i = 0; i < node->children.size() && !child; i++)
			if (equalsNoCase(node->children[i].name, key2))
				child = &node->children[i];
		if (!child) {
			node->children.push_back(Node());
			child = &node->children.back();
			child->name = key2;
		}
		node = child;
	}
	node->texts.push_back(text);
}

std::string Comments::lookup(const std::string &key1, const std::string &key2) {
	for (size_t i = 0; i < _roots.size(); i++) {
		if (_roots[i].name != key1)
			continue;
		if (key2.empty())
			return _roots[i].next();
		for (size_t j = 0; j < _roots[i].children.size(); j++)
			if (equalsNoCase(_roots[i].children[j].name, key2))
				return _roots[i].children[j].next();
		return std::string();
	}
	return std::string();
}

void Comments::advanceAll(int n) {
	for (size_t i = 0; i < _roots.size(); i++)
		_roots[i].advanceAll(n);
}

int Comments::find(const std::string &s, const std::string &pattern, int from) {
	const int n = (int)pattern.size();
	if (n == 0 || s.empty() || (int)s.size() < n || (int)s.size() <= from || (int)s.size() < from + n)
		return -1;
	int matched = 0, at = -1;
	for (int i = from; i < (int)s.size(); i++) {
		if (s[i] == pattern[matched]) {
			if (matched == 0)
				at = i;
			if (++matched >= n)
				break;
		} else {
			matched = 0;
			at = -1;
		}
	}
	return matched == n ? at : -1;
}

void Comments::replaceAll(std::string &s, const std::string &from, const std::string &to) {
	int pos = 0;
	for (;;) {
		pos = find(s, from, pos);
		if (pos < 0 || s.size() > kMaxText)
			break;
		s = s.substr(0, pos) + to + s.substr(pos + from.size());
		pos += (int)to.size();
	}
}

void Comments::expand(std::string &text, const Chooser &choose) const {
	for (size_t i = 0; i < _vars.size(); i++) {
		const Var &v = _vars[i];
		if (find(text, v.name, 0) < 0)
			continue;
		int idx = choose(v.type, (int)v.options.size());
		if (idx < 0)
			idx = 0;
		else if ((int)v.options.size() <= idx)
			idx = (int)v.options.size() - 1;
		// Without options the original reads the slot before the first one: the type
		replaceAll(text, v.name, idx >= 0 ? v.options[idx] : v.type);
	}
	normalize(text);
}

void Comments::normalize(std::string &text) {
	replaceAll(text, ".", ". ");
	replaceAll(text, "!", "! ");
	replaceAll(text, "?", "? ");
	// String_trim
	size_t a = 0, b = text.size();
	while (a < b && isSpace(text[a]))
		a++;
	while (b > a && isSpace(text[b - 1]))
		b--;
	text = text.substr(a, b - a);
	bool start = true;
	for (size_t i = 0; i < text.size(); i++) {
		const char c = text[i];
		if (start) {
			if (c != ' ') {
				text[i] = (char)std::toupper((unsigned char)c);
				start = false;
			}
		} else {
			if (c == '.' || c == '!' || c == '?')
				start = true;
			if (!start)
				text[i] = (char)std::tolower((unsigned char)c);
		}
	}
}

} // End of namespace Gearhead
