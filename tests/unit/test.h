// SPDX-License-Identifier: GPL-3.0-or-later
// A minimal unit test runner: TEST(name) { CHECK(...); CHECK_EQ(a, b); }
#ifndef TESTS_UNIT_TEST_H
#define TESTS_UNIT_TEST_H

#include <sstream>
#include <string>
#include <vector>

namespace Test {

struct Case {
	const char *name;
	void (*fn)();
};

extern int g_checks; ///< the checks made so far
std::vector<Case> &registry();
void fail(const char *file, int line, const std::string &what);

struct Registrar {
	Registrar(const char *name, void (*fn)()) { registry().push_back(Case{ name, fn }); }
};

template<class A, class B>
void checkEq(const A &a, const B &b, const char *as, const char *bs, const char *file, int line) {
	g_checks++;
	if (a == b)
		return;
	std::ostringstream o;
	o << as << " == " << bs << " (" << a << " vs " << b << ")";
	fail(file, line, o.str());
}

} // namespace Test

#define TEST(name)                                                   \
	static void test_##name();                                       \
	static Test::Registrar registrar_##name(#name, test_##name);     \
	static void test_##name()

#define CHECK(cond)                                  \
	do {                                             \
		Test::g_checks++;                            \
		if (!(cond))                                 \
			Test::fail(__FILE__, __LINE__, #cond);   \
	} while (0)

#define CHECK_EQ(a, b) Test::checkEq((a), (b), #a, #b, __FILE__, __LINE__)

#endif
