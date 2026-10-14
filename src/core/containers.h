// SPDX-License-Identifier: GPL-3.0-or-later
// std::vector helpers for removing and inserting by index
#ifndef CORE_CONTAINERS_H
#define CORE_CONTAINERS_H

#include <cstddef>
#include <utility>
#include <vector>

namespace Core {

/** Removes element @p i and returns it */
template<class T>
T removeAt(std::vector<T> &v, std::size_t i) {
	T x = std::move(v[i]);
	v.erase(v.begin() + i);
	return x;
}

template<class T>
void insertAt(std::vector<T> &v, std::size_t i, const T &x) {
	v.insert(v.begin() + i, x);
}

} // namespace Core

#endif
