// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#include <cstdarg>
#include <cstdio>

#include "common/debug.h"
#include "common/str.h"
#include "common/textconsole.h"

namespace Common {

static const DebugChannelDef *g_channels = nullptr;
static uint32 g_enabled = 0;
static int g_level = -1;
static void (*g_errorHandler)(const char *) = nullptr;

void setDebugChannels(const DebugChannelDef *defs) {
	g_channels = defs;
}

const DebugChannelDef *debugChannels() {
	return g_channels;
}

bool enableDebugChannel(const char *name) {
	if (!scumm_stricmp(name, "all")) {
		g_enabled = 0xFFFFFFFF;
		return true;
	}
	for (const DebugChannelDef *d = g_channels; d && d->name; d++) {
		if (!scumm_stricmp(name, d->name)) {
			g_enabled |= 1u << d->channel;
			return true;
		}
	}
	return false;
}

void setDebugLevel(int level) {
	g_level = level;
}

int debugLevel() {
	return g_level;
}

bool debugChannelSet(int level, uint32 channel) {
	return level <= g_level && (g_enabled & (1u << channel));
}

void setErrorHandler(void (*handler)(const char *message)) {
	g_errorHandler = handler;
}

} // namespace Common

static void print(FILE *f, const char *prefix, const char *suffix, const char *s, va_list va) {
	const Common::String msg = Common::String::vformat(s, va);
	std::fprintf(f, "%s%s%s\n", prefix, msg.c_str(), suffix);
	std::fflush(f);
}

void debug(const char *s, ...) {
	va_list va;
	va_start(va, s);
	print(stdout, "", "", s, va);
	va_end(va);
}

void debug(int level, const char *s, ...) {
	if (level > Common::debugLevel())
		return;
	va_list va;
	va_start(va, s);
	print(stdout, "", "", s, va);
	va_end(va);
}

void debugC(int level, uint32 channel, const char *s, ...) {
	if (!Common::debugChannelSet(level, channel))
		return;
	va_list va;
	va_start(va, s);
	print(stdout, "", "", s, va);
	va_end(va);
}

void warning(const char *s, ...) {
	va_list va;
	va_start(va, s);
	print(stderr, "WARNING: ", "!", s, va);
	va_end(va);
}

void error(const char *s, ...) {
	va_list va;
	va_start(va, s);
	const Common::String msg = Common::String::vformat(s, va);
	va_end(va);
	std::fprintf(stderr, "ERROR: %s!\n", msg.c_str());
	std::fflush(stderr);
	if (Common::g_errorHandler)
		Common::g_errorHandler(msg.c_str());
	std::exit(1);
}
