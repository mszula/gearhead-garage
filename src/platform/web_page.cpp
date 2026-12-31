// SPDX-License-Identifier: GPL-3.0-or-later
// The browser version's data from its page (WebAssembly with Asyncify only)
#include <emscripten.h>

#include "platform/web_data.h"

// The cabinet's bytes from web/data.js: from its cache, or fetched while the game waits
EM_ASYNC_JS(int, ghgPageRead, (int cars, std::uint32_t offset, std::uint32_t length, std::uint8_t *dst), {
	const bytes = await (cars ? Module.ghgCars : Module.ghgData).read(offset >>> 0, length >>> 0);
	if (!bytes)
		return 0;
	HEAPU8.set(bytes, dst >>> 0);
	return 1;
});

namespace Platform {

CabinetReader pageCabinetReader(bool cars) {
	return [cars](std::uint32_t offset, std::uint32_t length, std::uint8_t *dst) {
		return ghgPageRead(cars, offset, length, dst) != 0;
	};
}

} // namespace Platform
