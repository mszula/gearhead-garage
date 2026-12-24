// SPDX-License-Identifier: GPL-3.0-or-later
// gearhead-tests [FILTER]: runs the unit tests whose names contain FILTER
#include <cstdio>
#include <cstring>

#include "test.h"

namespace Test {

int g_checks = 0;
static int g_failures = 0;
static const char *g_current = "";

std::vector<Case> &registry() {
	static std::vector<Case> r;
	return r;
}

void fail(const char *file, int line, const std::string &what) {
	std::printf("  FAILED %s (%s:%d): %s\n", g_current, file, line, what.c_str());
	g_failures++;
}

} // namespace Test

int main(int argc, char **argv) {
	const char *filter = argc > 1 ? argv[1] : nullptr;
	int run = 0, failedTests = 0;
	for (const Test::Case &c : Test::registry()) {
		if (filter && !std::strstr(c.name, filter))
			continue;
		Test::g_current = c.name;
		const int before = Test::g_failures;
		c.fn();
		run++;
		if (Test::g_failures != before)
			failedTests++;
	}
	std::printf("%d tests, %d failed (%d checks, %d failed)\n", run, failedTests, Test::g_checks, Test::g_failures);
	return failedTests ? 1 : 0;
}
