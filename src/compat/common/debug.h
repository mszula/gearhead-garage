// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_DEBUG_H
#define COMPAT_COMMON_DEBUG_H

#include "common/scummsys.h"

namespace Common {

struct DebugChannelDef {
	uint32 channel;
	const char *name;
	const char *description;
};

/** The channels of --debugflags, terminated by an entry with a null name */
void setDebugChannels(const DebugChannelDef *defs);
/** Enables a channel by name (case-insensitive) or "all"; false if unknown */
bool enableDebugChannel(const char *name);
void setDebugLevel(int level);
int debugLevel();
bool debugChannelSet(int level, uint32 channel);
const DebugChannelDef *debugChannels();

} // namespace Common

/** Always printed (stdout) */
void debug(const char *s, ...) GCC_PRINTF(1, 2);
/** Printed when the debug level is at least @p level */
void debug(int level, const char *s, ...) GCC_PRINTF(2, 3);
/** Printed when @p channel is enabled and the debug level is at least @p level */
void debugC(int level, uint32 channel, const char *s, ...) GCC_PRINTF(3, 4);

#endif
