// Runs the C++17 toolchain check without SDL, for targets whose SDL2 is not set up yet
#include <cstdio>

#include "core/cxx_check.h"

int main() {
	const int failed = ghg::cxxCheck();
	std::printf("%s, __cplusplus %ld: %s\n", ghg::compilerInfo(), (long)__cplusplus,
	            failed ? "FAILED" : "OK");
	if (failed)
		std::printf("first failed check: %d\n", failed);
	return failed;
}
