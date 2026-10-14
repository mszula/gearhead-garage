// SPDX-License-Identifier: GPL-3.0-or-later
// --hello: a test of the platform layer that needs no game data. A 640x480
// frame (a scrolling gradient, so that a stuck or torn frame shows) with the
// software cursor, moved by the mouse; a click turns the cursor white.
#include <cstdio>
#include <vector>

#include "platform/hello.h"
#include "platform/platform.h"

namespace Platform {

static std::uint16_t rgb565(int r, int g, int b) {
	return (std::uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
}

int runHello(int smokeFrames) {
	std::vector<std::uint16_t> frame(kScreenWidth * kScreenHeight);
	std::uint16_t cursor[9 * 9];
	auto makeCursor = [&](std::uint16_t c) {
		for (int y = 0; y < 9; y++)
			for (int x = 0; x < 9; x++)
				cursor[y * 9 + x] = (x == 4 || y == 4) ? c : 0;
		setCursor(cursor, 9, 9, 9 * 2, 4, 4, 0);
	};
	makeCursor(rgb565(255, 220, 0));
	showCursor(true);
	warpMouse(kScreenWidth / 2, kScreenHeight / 2);
	const std::uint32_t start = millis();
	std::uint32_t n = 0;
	for (bool quit = false; !quit; n++) {
		InputEvent e;
		while (pollEvent(e)) {
			if (e.type == InputEvent::kQuit || (e.type == InputEvent::kKeyDown && e.scan == 0x01))
				quit = true;
			else if (e.type == InputEvent::kMouseDown || e.type == InputEvent::kMouseUp)
				makeCursor(e.type == InputEvent::kMouseDown ? rgb565(255, 255, 255) : rgb565(255, 220, 0));
		}
		for (int y = 0; y < kScreenHeight; y++)
			for (int x = 0; x < kScreenWidth; x++)
				frame[y * kScreenWidth + x] = rgb565((x + (int)n) & 255, y * 255 / kScreenHeight, 96);
		present(frame.data(), kScreenWidth * 2);
		if (smokeFrames > 0 && (int)n + 1 >= smokeFrames)
			break;
	}
	const double secs = (millis() - start) / 1000.0;
	std::printf("%u frames in %.2f s (%.1f fps)\n", n + 1, secs, secs > 0 ? (n + 1) / secs : 0.0);
	return 0;
}

} // namespace Platform
