// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_JOBENGINE_H
#define GEARHEAD_JOBENGINE_H

#include "game/jobgen.h"
#include "game/ui.h"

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
	std::string _feeText, _difficultyText, _hintText;
	Rect _portraitRect, _hintRect, _difficultyRect, _feeRect;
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
	/** The random jobs of Service Pack 1 (JobEngine+0x290) */
	JobGen &jobGen() { return _jobGen; }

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
	JobGen _jobGen;
	Surface *_tabImage;    ///< JobTab.tga with the portrait (up and down image)
	Surface *_tabErase;    ///< WorkShop.tga under the tab (disabled image)
	Job *_current;
	Sound *_offerSound;
	Sound *_tabSound;
	int _savedCash;
	bool _cheatLatch; ///< g_JobCheatLatch
	bool _completionRequested;
};

} // End of namespace Gearhead

#endif // GEARHEAD_JOBENGINE_H
