// SPDX-License-Identifier: GPL-3.0-or-later
// Included by the file with main(): where SDL needs its own entry point (Windows, Android, ...)
// main() becomes SDL_main, called by SDL2main or the Java activity.
#ifndef PLATFORM_MAIN_H
#define PLATFORM_MAIN_H

#ifdef GHG_PLATFORM_SDL2
#include <SDL_main.h>
#endif

#endif
