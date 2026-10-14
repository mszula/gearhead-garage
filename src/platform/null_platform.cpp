// SPDX-License-Identifier: GPL-3.0-or-later
// A platform without a window, input devices or sound (GHG_PLATFORM=null): for automated runs
// and measurements on toolchains without SDL2. Frames are kept but not shown, events come only
// from pushEvent() (the automation script), sounds are timed by the clock.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <thread>
#include <vector>

#include "platform/fs.h"
#include "platform/mixer.h"
#include "platform/platform.h"

namespace Platform {

namespace {

std::chrono::steady_clock::time_point g_start;
bool g_virtualTime = false;
std::uint32_t g_virtualNow = 0;
std::uint32_t g_lastMix = 0;
std::deque<InputEvent> g_queue;
int g_mouseX = 0, g_mouseY = 0;
bool g_fullscreen = false;
ScaleMode g_scale = kScaleSharp;

void followClock() {
	const std::uint32_t now = millis();
	const std::uint32_t ms = now - g_lastMix;
	if (!ms)
		return;
	g_lastMix = now;
	Mixer::mix(nullptr, (int)((std::uint64_t)ms * Mixer::outputRate() / 1000));
}

} // namespace

bool init(const Options &opt) {
	g_start = std::chrono::steady_clock::now();
	g_virtualTime = opt.virtualTime;
	g_virtualNow = 0;
	g_fullscreen = opt.fullscreen;
	Mixer::setMuted(opt.mute);
	Mixer::setOutputRate(22050);
	g_lastMix = 0;
	return true;
}

void shutdown() {
	Mixer::stopAll();
}

std::uint32_t millis() {
	if (g_virtualTime)
		return g_virtualNow;
	return (std::uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_start).count();
}

void delay(std::uint32_t ms) {
	if (g_virtualTime)
		g_virtualNow += ms;
	else
		std::this_thread::sleep_for(std::chrono::milliseconds(ms));
	followClock();
}

void present(const std::uint16_t *, int) {
	followClock();
}

void setCursor(const std::uint16_t *, int, int, int, int, int, std::uint16_t) {
}

void showCursor(bool) {
}

void warpMouse(int x, int y) {
	g_mouseX = x;
	g_mouseY = y;
}

void moveCursor(int x, int y) {
	g_mouseX = x;
	g_mouseY = y;
}

void setFullscreen(bool on) {
	g_fullscreen = on;
}

bool isFullscreen() {
	return g_fullscreen;
}

void setScaleMode(ScaleMode mode) {
	g_scale = mode;
}

ScaleMode scaleMode() {
	return g_scale;
}

void startTextInput() {
}

void stopTextInput() {
}

int padCount() {
	return 0;
}

bool padHasStick() {
	return true;
}

void setPauseHint(bool) {
}

void pushEvent(const InputEvent &e) {
	g_queue.push_back(e);
}

bool pollEvent(InputEvent &out) {
	if (g_queue.empty())
		return false;
	out = g_queue.front();
	g_queue.pop_front();
	if (out.type == InputEvent::kMouseMove || out.type == InputEvent::kMouseDown || out.type == InputEvent::kMouseUp) {
		g_mouseX = out.x;
		g_mouseY = out.y;
	}
	return true;
}

std::string prefDir() {
	// $XDG_DATA_HOME or ~/.local/share, as SDL does on Linux
	std::string base;
	if (const char *x = std::getenv("XDG_DATA_HOME"))
		base = x;
	else if (const char *h = std::getenv("HOME"))
		base = joinPath(h, ".local/share");
	else
		base = ".";
	const std::string dir = joinPath(base, "gearhead-garage");
	makeDirectories(dir);
	return dir + "/";
}

std::string baseDir() {
	return std::string();
}

void allowDialogs(bool) {
}

void attachConsole() {
}

void showError(const char *) {
	// The message is on stderr already (error())
}

} // namespace Platform
