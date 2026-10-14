// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_ALGORITHM_H
#define COMPAT_COMMON_ALGORITHM_H

#include <algorithm>

namespace Common {

/** Stable, so equal elements keep their order on every platform */
template<class It>
void sort(It first, It last) {
	std::stable_sort(first, last);
}

template<class It, class Less>
void sort(It first, It last, Less less) {
	std::stable_sort(first, last, less);
}

} // namespace Common

#endif
