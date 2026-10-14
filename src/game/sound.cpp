// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/debug.h"
#include "common/stream.h"
#include "common/textconsole.h"

#include "game/detection.h"
#include "game/resources.h"
#include "game/sound.h"

namespace Gearhead {

Sound::Sound(Platform::Mixer::Type type) : _loop(false), _type(type) {
	_handles[0] = _handles[1] = 0;
}

Sound::~Sound() {
	stop();
}

bool Sound::load(const byte *data, uint32 size) {
	_clip = Platform::decodeWav(data, size);
	return _clip != nullptr;
}

void Sound::play() {
	// Two instances of a sound can play at once (a third start is dropped)
	for (int i = 0; i < 2; i++) {
		if (Platform::Mixer::isActive(_handles[i]))
			continue;
		_handles[i] = Platform::Mixer::play(_clip, _loop, _type);
		return;
	}
}

void Sound::stop() {
	for (int i = 0; i < 2; i++) {
		Platform::Mixer::stop(_handles[i]);
		_handles[i] = 0;
	}
}

bool Sound::isPlaying() const {
	return Platform::Mixer::isActive(_handles[0]) || Platform::Mixer::isActive(_handles[1]);
}

SoundManager::SoundManager(Resources &res) : _res(res) {
}

SoundManager::~SoundManager() {
	for (SoundMap::iterator it = _cache.begin(); it != _cache.end(); ++it)
		delete it->_value;
}

Sound *SoundManager::loadUncached(const Common::String &name, Platform::Mixer::Type type) {
	Common::SeekableReadStream *s = _res.openSound(name);
	if (!s)
		error("Couldn't load sound: %s", name.c_str());
	const uint32 size = s->size();
	byte *buf = (byte *)malloc(size);
	s->read(buf, size);
	delete s;
	Sound *snd = new Sound(type);
	if (!snd->load(buf, size))
		warning("Sound %s is not a PCM WAVE file", name.c_str());
	free(buf);
	debugC(2, kDebugSound, "Loaded sound %s (%d bytes)", name.c_str(), size);
	return snd;
}

Sound *SoundManager::get(const Common::String &name) {
	SoundMap::iterator it = _cache.find(name);
	if (it != _cache.end())
		return it->_value;
	Sound *snd = loadUncached(name, Platform::Mixer::kSfx);
	_cache[name] = snd;
	return snd;
}

void SoundManager::play(const Common::String &name) {
	get(name)->play();
}

JukeBox::JukeBox(SoundManager &snd) : _snd(snd), _current(nullptr), _currentIndex(-1), _jingle(0) {
	_tracks.push_back("music\\loop1.wav");
	_tracks.push_back("music\\loop2.wav");
	_tracks.push_back("music\\loop4.wav");
}

JukeBox::~JukeBox() {
	stopTrack();
}

void JukeBox::playTrack(int index) {
	stopTrack();
	if (index < 0 || index >= (int)_tracks.size())
		return;
	_current = _snd.loadUncached(_tracks[index], Platform::Mixer::kMusic);
	_current->setLoop(true);
	_current->play();
	_currentIndex = index;
}

void JukeBox::stopTrack() {
	delete _current;
	_current = nullptr;
	_currentIndex = -1;
}

void JukeBox::playJingle() {
	static const char *const kJingles[2] = { "music\\victory2.wav", "music\\victory3.wav" };
	Sound *s = _snd.get(kJingles[_jingle]);
	s->stop();
	s->play();
	_jingle = (_jingle + 1) % 2;
}

} // End of namespace Gearhead
