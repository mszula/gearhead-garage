// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_COMMENTS_H
#define GEARHEAD_COMMENTS_H

#include <functional>
#include <string>
#include <vector>

namespace Gearhead {

/**
 * The text dictionary of Service Pack 1's random job generator (jobgen.cpp: Comments, read from
 * Data\Jobs\random\Comments.txt in random.dat). Lines are variables ("%Damaged = Random: "a", "b"")
 * or entries ("PartDam: "..."", "Symptom: Engine: "...""): texts under one or two keys. Texts are
 * handed out in turn, not at random; every list starts at the same random offset, so lists of equal
 * length (the customers' faces, greetings, requests and thanks) stay in step. docs/re/logic/jobgen.md.
 */
class Comments {
public:
	struct Var {
		std::string name;                 ///< "%Damaged"
		std::string type;                 ///< Random, CondRange, PercRange, RegionName
		std::vector<std::string> options; ///< at most 16 tokens per line after the type: 8 options
	};

	/** Picks an option index of a variable: (type, number of options) */
	typedef std::function<int(const std::string &type, int count)> Chooser;

	/** Comments_load: parse the file's text (lines are cut at 1024 bytes) */
	void parse(const std::string &text);
	bool empty() const { return _vars.empty() && _roots.empty(); }

	/** Comments_lookup: the next text of @p key1 / @p key2 (round robin), "" if none */
	std::string lookup(const std::string &key1, const std::string &key2 = std::string());
	/** Comments_advanceAll: every list (roots and children) moves on @p n times */
	void advanceAll(int n);

	/**
	 * Comments_expand: each variable in file order whose name occurs in @p text gets one
	 * option (index from @p choose, clamped) for all its occurrences; then normalize().
	 */
	void expand(std::string &text, const Chooser &choose) const;

	/**
	 * Comments_normalize: a space after every '.', '!' and '?', trimmed, the first letter
	 * of each sentence upper case and every other character lower case.
	 */
	static void normalize(std::string &text);
	/** String_find: case-sensitive; a partial match that fails does not restart at that character */
	static int find(const std::string &s, const std::string &pattern, int from);
	/** String_replaceAll: left to right, continuing after the inserted text */
	static void replaceAll(std::string &s, const std::string &from, const std::string &to);

	const std::vector<Var> &vars() const { return _vars; }

private:
	struct Node {
		std::string name;
		std::vector<Node> children;
		std::vector<std::string> texts;
		int cursor = 0;

		/** CommentNode_next */
		std::string next();
		void advanceAll(int n);
	};

	void addEntry(const std::string &key1, const std::string &key2, const std::string &text);

	std::vector<Var> _vars;
	std::vector<Node> _roots;
};

} // End of namespace Gearhead

#endif // GEARHEAD_COMMENTS_H
