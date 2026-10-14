// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PLATFORM_HELLO_H
#define PLATFORM_HELLO_H

namespace Platform {

/** The platform test (--hello): runs until Esc / the window closes, or @p smokeFrames frames */
int runHello(int smokeFrames);

} // namespace Platform

#endif
