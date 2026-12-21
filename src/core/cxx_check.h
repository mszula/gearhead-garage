// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace ghg {

/**
 * Exercises the C++17 language and library features the engine may rely on
 * (structured bindings, if constexpr, std::optional/variant/string_view,
 * inline variables, fold expressions, <charconv>). Returns 0 when everything
 * behaves, otherwise the number of the first failed check.
 */
int cxxCheck();

/** The compiler and standard library the program was built with. */
const char *compilerInfo();

} // namespace ghg
