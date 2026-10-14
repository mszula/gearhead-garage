/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef GEARHEAD_JOBENGINE_H
#define GEARHEAD_JOBENGINE_H

#include "gearhead/ui.h"

namespace Gearhead {

struct Job;
struct JobPhase;
class Sound;

/**
 * The job dialog (JobDialog): Overlays\Job\JobFrame.tga at
 * (175,90) with the customer's portrait, the phase text, difficulty, fee and
 * a hint line; buttons OK, CANCEL and RESTART.
 */
class JobDialog : public Dialog {
public:
	JobDialog();
	~JobDialog() override;

	/** JobDialog_init */
	void init();

	/** JobDialog_askRequest: "Job Request"; true = OK */
	bool askRequest(Job &job, bool autoMode);
	/** JobDialog_askUpdate: "Job Update"; true = continue (also when there is no hint) */
	bool askUpdate(Job &job, bool autoMode);
	/** JobDialog_showComplete: "Job Complete!" */
	void showComplete(Job &job);

protected:
	void drawContents() override;

private:
	/** JobDialog_show + the modal loop */
	int run(const JobPhase &phase);
	void onOk(Button *b);
	void onCancel(Button *b);

	ImageButton _restart, _cancel, _ok;
	Common::String _feeText, _difficultyText, _hintText;
	Common::Rect _portraitRect, _hintRect, _difficultyRect, _feeRect;
	const JobPhase *_phase;
	int _result; ///< g_JobDialogResult
};

/**
 * Job manager (JobEngine 0x294 bytes, g_JobEngine): offers jobs, runs the
 * "Job Help" tab of the workshop and pays the mechanic.
 */
class JobEngine : public JobDialog {
public:
	JobEngine();
	~JobEngine() override;

	/** JobEngine_init */
	void init();

	/** JobEngine_update: called about once a second by the workshop */
	void update();
	/** JobEngine_offerJob */
	void offerJob();
	/** The second half of JobEngine_offerJob: the request dialog for @p job, then the start */
	void offer(Job *job);
	/** Console: the job ends as completed at the next update, like the PgUp + Insert cheat */
	void requestCompletion() { _completionRequested = true; }
	/** JobEngine_startJob */
	void startJob(Job *job);
	/** JobEngine_endJob */
	void endJob(bool success, bool silent);

	Job *current() const { return _current; }
	ImageButton *tab() { return &_tab; }

private:
	/** JobEngine_onTabClick */
	void onTabClick(Button *b);
	/** JobEngine_celebrate: the car spins for 3 s */
	void celebrate();
	/** JobEngine_showTabPortrait */
	void showTabPortrait(int phaseType);
	/** JobEngine_hideTab / showTab: redraw with another image, keep the state */
	void drawTab(int state);

	ImageButton _tab;
	Graphics::ManagedSurface *_tabImage;    ///< JobTab.tga with the portrait (up and down image)
	Graphics::ManagedSurface *_tabErase;    ///< WorkShop.tga under the tab (disabled image)
	Job *_current;
	Sound *_offerSound;
	Sound *_tabSound;
	int _savedCash;
	bool _cheatLatch; ///< g_JobCheatLatch
	bool _completionRequested;
};

} // End of namespace Gearhead

#endif // GEARHEAD_JOBENGINE_H
