// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_NONCOPYABLE_H
#define COMPAT_COMMON_NONCOPYABLE_H

namespace Common {

class NonCopyable {
protected:
	NonCopyable() {}
	~NonCopyable() {}
	NonCopyable(const NonCopyable &) = delete;
	NonCopyable &operator=(const NonCopyable &) = delete;
};

} // namespace Common

#endif
