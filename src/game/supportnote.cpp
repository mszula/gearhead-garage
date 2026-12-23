// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>

#include "core/config.h"
#include "game/supportnote.h"

namespace Gearhead {

SupportNote::SupportNote(Core::Config &cfg) : _cfg(cfg), _session(0), _ms(0) {
	cfg.registerDefault("support_note", true);
	cfg.registerDefault("support_note_next", (int)kFirstMinutes);
	cfg.registerDefault("play_minutes", 0);
	// Automated runs play like the original, unless they ask for the note
	_on = cfg.getBool("support_note") && (cfg.hasKey("support_note") || !cfg.hasKey("gearhead_script"));
	_minutes = std::max(0, cfg.getInt("play_minutes"));
	_next = cfg.getInt("support_note_next");
}

void SupportNote::played(std::uint32_t ms) {
	_ms += std::min<std::uint32_t>(ms, 1000);
	if (_ms < 60000)
		return;
	_ms -= 60000;
	_minutes++;
	_session++;
	// (written to the file with the other settings: at the end, when the pause menu closes, ...)
	_cfg.setInt("play_minutes", _minutes);
}

bool SupportNote::due() const {
	return _on && _session >= kSessionMinutes && _minutes >= _next;
}

void SupportNote::later() {
	if (!_on)
		return;
	_next = _minutes + kAgainMinutes;
	_cfg.setInt("support_note_next", _next);
}

void SupportNote::never() {
	_on = false;
	_cfg.setBool("support_note", false);
}

} // End of namespace Gearhead
