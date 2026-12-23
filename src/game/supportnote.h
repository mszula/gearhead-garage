// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_SUPPORTNOTE_H
#define GEARHEAD_SUPPORTNOTE_H

#include <cstdint>

namespace Core {
class Config;
}

namespace Gearhead {

/**
 * When the port asks for a tip (not in the original): after half an hour of play, and again
 * every three hours for a player who answers "Maybe later". The time adds up over the sessions
 * (setting play_minutes), but nobody is asked in the first minutes after a start. The pause menu
 * draws the note (PauseMenu::runSupportNote), the engine picks the moment: between two jobs.
 */
class SupportNote {
public:
	enum {
		kFirstMinutes = 30,  ///< of play before the first note
		kAgainMinutes = 180, ///< of play from one "Maybe later" to the next note
		kSessionMinutes = 5  ///< of play since the start of the program
	};

	/** Reads the settings support_note, support_note_next and play_minutes of @p cfg */
	explicit SupportNote(Core::Config &cfg);

	/**
	 * Counts @p ms of play. A longer gap than a frame can take (a browser tab behind another, a
	 * laptop asleep) is not play and counts as one second.
	 */
	void played(std::uint32_t ms);
	bool due() const;
	/** The minutes played in all sessions */
	int minutes() const { return _minutes; }

	/** "Maybe later", or the note was closed; nothing after never() */
	void later();
	/** "Don't ask again", or the tip jar was opened */
	void never();

private:
	Core::Config &_cfg;
	bool _on;
	int _minutes, _next;
	int _session;      ///< minutes since the start of the program
	std::uint32_t _ms; ///< of the minute under way
};

} // End of namespace Gearhead

#endif // GEARHEAD_SUPPORTNOTE_H
