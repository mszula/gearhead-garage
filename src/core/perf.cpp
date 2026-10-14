// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/perf.h"
#include "core/str.h"

namespace Core {

Perf &perf() {
	static Perf p;
	return p;
}

std::string Perf::report() const {
	const double views = (double)(view3d.count ? view3d.count : 1);
	return format("frame %.2f ms avg, %.2f max (%llu frames); 3D view %.2f ms avg, %.2f max (%llu views), "
	              "CPU %.2f ms; %.0f triangles, %.0f pixels covered, %.0f drawn per view",
	              frame.average(), frame.max, (unsigned long long)frame.count, view3d.average(), view3d.max,
	              (unsigned long long)view3d.count, view3dCpu.average(), triangles / views, pixelsCovered / views,
	              pixelsDrawn / views);
}

} // namespace Core
