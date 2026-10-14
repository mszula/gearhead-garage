// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_SOUND_H
#define GEARHEAD_SOUND_H

#include <memory>

#include "common/array.h"
#include "common/hash-str.h"
#include "common/hashmap.h"
#include "common/str.h"
#include "common/str-array.h"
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
	void play();
	void stop();
	bool isPlaying() const;
	void setLoop(bool loop) { _loop = loop; }

private:
	std::shared_ptr<const Platform::PcmClip> _clip;
	bool _loop;
	Platform::Mixer::Type _type;
	Platform::Mixer::Handle _handles[2];
};

class SoundManager {
public:
	SoundManager(Resources &res);
	~SoundManager();

	/** Resourcer_getSound: cached, relative to "Data\Sound16\". Missing sounds are fatal. */
	Sound *get(const Common::String &name);
	/** Uncached (the caller owns it), used for music */
	Sound *loadUncached(const Common::String &name, Platform::Mixer::Type type);
	void play(const Common::String &name);

private:
	Resources &_res;
	typedef Common::HashMap<Common::String, Sound *, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> SoundMap;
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
	Common::StringArray _tracks;
	Sound *_current;
	int _currentIndex;
	int _jingle;
};

} // End of namespace Gearhead

#endif // GEARHEAD_SOUND_H
