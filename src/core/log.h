// SPDX-License-Identifier: GPL-3.0-or-later
// Log output: debug messages by level and channel (--debuglevel, --debugflags), warnings, fatal errors
#ifndef CORE_LOG_H
#define CORE_LOG_H

#include "core/types.h"

namespace Core {

struct DebugChannel {
	uint32 channel;
	const char *name;
	const char *description;
};

/** The channels of --debugflags, terminated by an entry with a null name */
void setDebugChannels(const DebugChannel *defs);
const DebugChannel *debugChannels();
/** Enables a channel by name (case-insensitive) or "all"; false if unknown */
bool enableDebugChannel(const char *name);
void setDebugLevel(int level);
int debugLevel();
bool debugChannelSet(int level, uint32 channel);
/** Called by error() before the program ends (shows the message to the player) */
void setErrorHandler(void (*handler)(const char *message));

} // namespace Core

/** Always printed (stdout) */
void debug(const char *s, ...) GHG_PRINTF(1, 2);
/** Printed when the debug level is at least @p level */
void debug(int level, const char *s, ...) GHG_PRINTF(2, 3);
/** Printed when @p channel is enabled and the debug level is at least @p level */
void debugC(int level, uint32 channel, const char *s, ...) GHG_PRINTF(3, 4);
/** "WARNING: ...!" on stderr */
void warning(const char *s, ...) GHG_PRINTF(1, 2);
/** "ERROR: ...!" on stderr, then the program ends */
void error(const char *s, ...) GHG_PRINTF(1, 2) GHG_NORETURN;

#endif
