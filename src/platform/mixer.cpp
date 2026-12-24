// SPDX-License-Identifier: GPL-3.0-or-later
// Software mixer: linear-interpolated resampling of every voice to the output rate.
// The audio thread calls mix(); the game thread starts and stops voices. A mutex
// guards the voice list (the callback holds it for one buffer only).
#include <algorithm>
#include <cstring>
#include <mutex>

#include "platform/mixer.h"

namespace Platform {

static std::uint32_t le32(const std::uint8_t *p) {
	return (std::uint32_t)p[0] | (std::uint32_t)p[1] << 8 | (std::uint32_t)p[2] << 16 | (std::uint32_t)p[3] << 24;
}

static std::uint16_t le16(const std::uint8_t *p) {
	return (std::uint16_t)(p[0] | p[1] << 8);
}

std::shared_ptr<const PcmClip> decodeWav(const std::uint8_t *data, std::size_t size) {
	if (size < 12 || std::memcmp(data, "RIFF", 4) || std::memcmp(data + 8, "WAVE", 4))
		return nullptr;
	int format = 0, channels = 0, rate = 0, bits = 0;
	const std::uint8_t *pcm = nullptr;
	std::size_t pcmSize = 0;
	std::size_t pos = 12;
	while (pos + 8 <= size) {
		const std::uint32_t len = le32(data + pos + 4);
		const std::uint8_t *chunk = data + pos + 8;
		const std::size_t avail = size - pos - 8;
		if (!std::memcmp(data + pos, "fmt ", 4) && len >= 16 && avail >= 16) {
			format = le16(chunk);
			channels = le16(chunk + 2);
			rate = (int)le32(chunk + 4);
			bits = le16(chunk + 14);
		} else if (!std::memcmp(data + pos, "data", 4)) {
			pcm = chunk;
			pcmSize = std::min<std::size_t>(len, avail);
			break;
		}
		if (len > avail)
			break;
		pos += 8 + (std::size_t)len + (len & 1);
	}
	if (format != 1 || (channels != 1 && channels != 2) || rate <= 0 || (bits != 8 && bits != 16) || !pcm)
		return nullptr;
	std::shared_ptr<PcmClip> clip = std::make_shared<PcmClip>();
	clip->rate = rate;
	clip->channels = channels;
	if (bits == 8) {
		clip->samples.resize(pcmSize);
		for (std::size_t i = 0; i < pcmSize; i++)
			clip->samples[i] = (std::int16_t)((pcm[i] - 128) * 256);
	} else {
		clip->samples.resize(pcmSize / 2);
		for (std::size_t i = 0; i < pcmSize / 2; i++)
			clip->samples[i] = (std::int16_t)le16(pcm + i * 2);
	}
	// Whole frames only
	clip->samples.resize(clip->frames() * channels);
	return clip;
}

namespace Mixer {

namespace {

struct Voice {
	Handle handle;
	std::shared_ptr<const PcmClip> clip;
	bool loop;
	Type type;
	std::uint64_t pos; ///< 32.32 fixed point frame position
	std::uint64_t step;
};

std::mutex g_lock;
std::vector<Voice> g_voices;
Handle g_next = 1;
int g_volume[2] = { 256, 256 };
bool g_muted = false;
int g_rate = 44100;

} // namespace

void setOutputRate(int rate) {
	std::lock_guard<std::mutex> l(g_lock);
	g_rate = rate;
	for (Voice &v : g_voices)
		v.step = ((std::uint64_t)v.clip->rate << 32) / (std::uint64_t)g_rate;
}

int outputRate() {
	return g_rate;
}

Handle play(const std::shared_ptr<const PcmClip> &clip, bool loop, Type type) {
	if (!clip || !clip->frames())
		return 0;
	std::lock_guard<std::mutex> l(g_lock);
	Voice v;
	v.handle = g_next++;
	if (!g_next)
		g_next = 1;
	v.clip = clip;
	v.loop = loop;
	v.type = type;
	v.pos = 0;
	v.step = ((std::uint64_t)clip->rate << 32) / (std::uint64_t)g_rate;
	g_voices.push_back(v);
	return v.handle;
}

bool isActive(Handle h) {
	if (!h)
		return false;
	std::lock_guard<std::mutex> l(g_lock);
	for (const Voice &v : g_voices)
		if (v.handle == h)
			return true;
	return false;
}

void stop(Handle h) {
	if (!h)
		return;
	std::lock_guard<std::mutex> l(g_lock);
	g_voices.erase(std::remove_if(g_voices.begin(), g_voices.end(), [h](const Voice &v) { return v.handle == h; }),
	               g_voices.end());
}

void stopAll() {
	std::lock_guard<std::mutex> l(g_lock);
	g_voices.clear();
}

void setVolume(Type type, int volume) {
	std::lock_guard<std::mutex> l(g_lock);
	g_volume[type] = std::max(0, std::min(256, volume));
}

void setMuted(bool muted) {
	std::lock_guard<std::mutex> l(g_lock);
	g_muted = muted;
}

void mix(std::int16_t *out, int frames) {
	std::lock_guard<std::mutex> l(g_lock);
	std::vector<int> acc;
	if (out)
		acc.assign((std::size_t)frames * 2, 0);
	for (Voice &v : g_voices) {
		const PcmClip &c = *v.clip;
		const std::uint64_t len = (std::uint64_t)c.frames() << 32;
		const int vol = g_muted ? 0 : g_volume[v.type];
		if (!out || !vol) {
			// Silent: only the position moves on
			v.pos += v.step * (std::uint64_t)frames;
			if (v.loop && len)
				v.pos %= len;
			continue;
		}
		for (int i = 0; i < frames; i++) {
			if (v.pos >= len) {
				if (!v.loop)
					break;
				v.pos %= len; // (a step can be longer than a short clip)
			}
			{
				const std::size_t f = (std::size_t)(v.pos >> 32);
				const int frac = (int)((v.pos >> 16) & 0xFFFF);
				const std::size_t g = f + 1 < c.frames() ? f + 1 : (v.loop ? 0 : f);
				for (int ch = 0; ch < 2; ch++) {
					const int sc = c.channels == 2 ? ch : 0;
					const int a = c.samples[f * c.channels + sc], b = c.samples[g * c.channels + sc];
					const int s = a + (int)(((long long)(b - a) * frac) >> 16);
					acc[(std::size_t)i * 2 + ch] += s * vol >> 8;
				}
			}
			v.pos += v.step;
		}
	}
	g_voices.erase(std::remove_if(g_voices.begin(), g_voices.end(),
	                              [](const Voice &v) { return !v.loop && v.pos >= ((std::uint64_t)v.clip->frames() << 32); }),
	               g_voices.end());
	if (out)
		for (std::size_t i = 0; i < acc.size(); i++)
			out[i] = (std::int16_t)std::max(-32768, std::min(32767, acc[i]));
}

} // namespace Mixer

} // namespace Platform
