// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PLATFORM_MIXER_H
#define PLATFORM_MIXER_H

#include <cstdint>
#include <memory>
#include <vector>

namespace Platform {

/** Decoded PCM: 16-bit signed samples, interleaved when stereo */
struct PcmClip {
	int rate = 22050;
	int channels = 1;
	std::vector<std::int16_t> samples;

	std::size_t frames() const { return channels ? samples.size() / channels : 0; }
};

/** A RIFF WAVE file with 8- or 16-bit PCM; nullptr if it is not one */
std::shared_ptr<const PcmClip> decodeWav(const std::uint8_t *data, std::size_t size);

namespace Mixer {

enum Type { kSfx, kMusic };
typedef std::uint32_t Handle; ///< 0 = none

/** Starts a voice; it holds a reference to the clip */
Handle play(const std::shared_ptr<const PcmClip> &clip, bool loop, Type type);
bool isActive(Handle h);
void stop(Handle h);
void stopAll();
void setVolume(Type type, int volume); ///< 0..256
void setMuted(bool muted);

/**
 * Advances the voices by @p frames at the output rate (called by the audio
 * device, or by the clock when there is no device) and mixes them into
 * @p out (stereo, interleaved) when it is not null.
 */
void mix(std::int16_t *out, int frames);
void setOutputRate(int rate);
int outputRate();

} // namespace Mixer

} // namespace Platform

#endif
