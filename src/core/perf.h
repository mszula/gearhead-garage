// SPDX-License-Identifier: GPL-3.0-or-later
// Timing of the frame and of the 3D views (the console's "perf"); measured on a real clock (the
// thread's CPU time where there is one), also under --virtual-time, and never fed back into the game
#ifndef CORE_PERF_H
#define CORE_PERF_H

#include <chrono>
#include <ctime>
#include <string>

#include "core/types.h"

namespace Core {

/**
 * Milliseconds since construction: wall time, or with @p cpu the CPU time of the
 * calling thread where the system has it (POSIX), which other programs on the
 * machine do not change (but which leaves out other threads' work)
 */
class Stopwatch {
public:
	explicit Stopwatch(bool cpu = false) : _cpu(cpu), _t0(now(cpu)) {}
	double ms() const { return now(_cpu) - _t0; }

private:
	static double now(bool cpu) {
#if defined(CLOCK_THREAD_CPUTIME_ID) && !defined(_WIN32)
		if (cpu) {
			timespec ts;
			clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
			return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1.0e6;
		}
#else
		(void)cpu;
#endif
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	bool _cpu;
	double _t0;
};

struct PerfStat {
	uint64 count = 0;
	double total = 0, max = 0;

	void add(double ms) {
		count++;
		total += ms;
		if (ms > max)
			max = ms;
	}
	double average() const { return count ? total / count : 0.0; }
};

struct Perf {
	PerfStat frame;   ///< a pass of the main loop, without its wait (wall time)
	PerfStat view3d;  ///< a 3D view: beginFrame() .. endFrame() (wall time)
	PerfStat view3dCpu; ///< the same in the CPU time of the main thread (steadier on a busy machine)
	PerfStat readback;  ///< GPU renderer: drawing what is queued and reading the view back (wall time)
	PerfStat present;   ///< showing a frame: Platform::present() (the copy, the cursor, the scaling; wall time)
	/** In the rasteriser: the pixels inside the triangles, and those that passed the depth test */
	uint64 triangles = 0, pixelsCovered = 0, pixelsDrawn = 0;

	void reset() { *this = Perf(); }
	/** One line per stat */
	std::string report() const;
};

Perf &perf();

} // namespace Core

#endif
