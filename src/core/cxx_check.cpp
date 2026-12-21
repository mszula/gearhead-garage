// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/cxx_check.h"

#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#if __cplusplus < 201703L && !(defined(_MSVC_LANG) && _MSVC_LANG >= 201703L)
#error "C++17 is required"
#endif

namespace ghg {

namespace {

inline constexpr int kAnswer = 42;

template<typename... T>
constexpr int sum(T... v) {
	return (v + ... + 0);
}

template<typename T>
int kind(T) {
	if constexpr (sizeof(T) == 1)
		return 1;
	else if constexpr (sizeof(T) == 2)
		return 2;
	else
		return 4;
}

std::optional<int> parseInt(std::string_view s) {
	int v = 0;
	const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
	if (ec != std::errc() || ptr != s.data() + s.size())
		return std::nullopt;
	return v;
}

struct Shape {
	virtual ~Shape() = default;
	virtual int area() const = 0;
};

struct Square final : Shape {
	explicit Square(int s) : side(s) {}
	int area() const override { return side * side; }
	int side;
};

} // namespace

int cxxCheck() {
	// Fold expressions, inline variables, constexpr
	static_assert(sum(1, 2, 3) == 6, "fold");
	if (kAnswer != 42)
		return 1;
	// if constexpr
	if (kind(std::uint8_t(0)) != 1 || kind(std::uint16_t(0)) != 2 || kind(std::uint32_t(0)) != 4)
		return 2;
	// Structured bindings over a map
	std::map<std::string, int> m{{"a", 1}, {"b", 2}};
	int total = 0;
	for (const auto &[key, value] : m)
		total += value * (key == "b" ? 10 : 1);
	if (total != 21)
		return 3;
	// std::optional, std::string_view, <charconv>
	if (parseInt("1999") != 1999 || parseInt("x1").has_value())
		return 4;
	// std::variant + std::visit
	std::variant<int, std::string> var = std::string("ghg");
	const std::size_t len = std::visit([](const auto &x) -> std::size_t {
		if constexpr (std::is_same_v<std::decay_t<decltype(x)>, int>)
			return 0;
		else
			return x.size();
	}, var);
	if (len != 3)
		return 5;
	// unique_ptr, virtual dispatch, class template argument deduction
	std::vector<std::unique_ptr<Shape>> shapes;
	shapes.push_back(std::make_unique<Square>(3));
	std::array arr{1, 2, 3};
	if (shapes[0]->area() != 9 || arr.size() != 3)
		return 6;
	// Little-endian data files are read with memcpy, as the engine does
	const unsigned char bytes[4] = {0x78, 0x56, 0x34, 0x12};
	std::uint32_t word;
	std::memcpy(&word, bytes, 4);
	const bool little = word == 0x12345678u;
	const bool big = word == 0x78563412u;
	if (!little && !big)
		return 7;
	return 0;
}

const char *compilerInfo() {
#if defined(__clang__)
	return "clang " __clang_version__;
#elif defined(__GNUC__)
	return "gcc " __VERSION__;
#elif defined(_MSC_VER)
	return "msvc";
#else
	return "unknown compiler";
#endif
}

} // namespace ghg
