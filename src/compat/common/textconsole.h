// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_TEXTCONSOLE_H
#define COMPAT_COMMON_TEXTCONSOLE_H

#include "common/scummsys.h"

/** "WARNING: ...!" on stderr */
void warning(const char *s, ...) GCC_PRINTF(1, 2);
/** "ERROR: ...!" on stderr, then the program ends */
NORETURN_PRE void error(const char *s, ...) GCC_PRINTF(1, 2) NORETURN_POST;

namespace Common {
/** Called by error() before the program ends (shows the message to the player) */
void setErrorHandler(void (*handler)(const char *message));
} // namespace Common

#endif
