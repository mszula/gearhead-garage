// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_SOUND_H
#define GEARHEAD_SOUND_H

#include <memory>

#include "game/base.h"
#include "platform/mixer.h"

namespace Gearhead {

class Resources;

/**
 * VSound: a WAV kept in memory. Like the two duplicated DirectSound buffers
 * of the original, at most two instances play at once; play() on a sound
 * whose both instances are busy does nothing. No volume or pan control.
 */
class Sound {
public:
	Sound(Platform::Mixer::Type type = Platform::Mixer::kSfx);
	~Sound();

	bool load(const byte *data, uint32 size);
	/** The WAV @p name of @p res is read at the first play() instead of now */
	void loadLater(Resources *res, const std::string &name);
	void play();
	void stop();
	bool isPlaying() const;
	void setLoop(bool loop) { _loop = loop; }

private:
	std::shared_ptr<const Platform::PcmClip> _clip;
	bool _loop;
	Platform::Mixer::Type _type;
	Platform::Mixer::Handle _handles[2];
	Resources *_pendingRes; ///< loadLater(): read at the first play()
	std::string _pendingName;
};

class SoundManager {
public:
	SoundManager(Resources &res);
	~SoundManager();

	/**
	 * Resourcer_getSound: cached, relative to "Data\Sound16\". Missing sounds are fatal. The
	 * WAV is read at its first play (the original reads it here, and the screens ask for their
	 * sounds at start, many of which a game never plays).
	 */
	Sound *get(const std::string &name);
	/** Uncached (the caller owns it), used for music */
	Sound *loadUncached(const std::string &name, Platform::Mixer::Type type);
	void play(const std::string &name);

private:
	Resources &_res;
	typedef std::unordered_map<std::string, Sound *, IgnoreCaseHash, IgnoreCaseEqual> SoundMap;
	SoundMap _cache;
};

/** Music: three looped tracks and two alternating victory jingles (JukeBox) */
class JukeBox {
public:
	JukeBox(SoundManager &snd);
	~JukeBox();

	void playTrack(int index);
	void stopTrack();
	void playJingle();

private:
	SoundManager &_snd;
	std::vector<std::string> _tracks;
	Sound *_current;
	int _currentIndex;
	int _jingle;
};

} // End of namespace Gearhead

#endif // GEARHEAD_SOUND_H
