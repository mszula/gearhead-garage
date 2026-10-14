// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_SIGNIN_H
#define GEARHEAD_SIGNIN_H

#include "game/input.h"
#include "game/mechanic.h"
#include "game/ui.h"

namespace Gearhead {

class SignInScreen;
class Sound;

/** One roster line (ProfileRow) */
class ProfileRow : public Pane {
public:
	ProfileRow();
	~ProfileRow() override;

	void init(SignInScreen *owner, int slot, int y);
	void setProfile(const MechSummary &summary);
	void clearProfile();
	bool hasProfile() const { return _summary != nullptr; }
	const MechSummary *summary() const { return _summary; }
	int slot() const { return _slot; }

	bool _highlighted;
	Common::Rect _clickRect;

	void onLUp(const Common::Point &p) override;
	void onHover(const Common::Point &p) override;
	void onRefresh() override;

private:
	void onNew(Button *b);
	void onDelete(Button *b);

	SignInScreen *_owner;
	int _slot;
	int _y;
	Graphics::ManagedSurface *_strip;
	Graphics::ManagedSurface *_stripHighlighted;
	MechSummary *_summary;
	TextBox _columns[5];
	ImageButton _delete;
	ImageButton _new;
};

/** Name entry (TextInput): the text always ends with the cursor character '-' */
class TextInput : public KeyHook {
public:
	TextInput() { reset(); }
	void reset();
	void onKeyHook(int scanCode, bool released, int ascii) override;
	const Common::String &text() const { return _text; }

	Common::Functor0<void> *_onOk;
	Common::Functor0<void> *_onCancel;
	Common::Functor0<void> *_onChange;

private:
	Common::String _text;
	bool _keyDown[256];
};

/** "Create New Mechanic" (NewMechDlg) */
class NewMechDialog : public Dialog {
public:
	NewMechDialog(SignInScreen *owner);
	~NewMechDialog() override;

	void init();
	void open() override;
	void close() override;

private:
	void onOk(Button *b);
	void onCancel(Button *b);
	void ok();
	void cancel();
	void drawField();

	SignInScreen *_owner;
	ImageButton _ok, _cancel;
	TextInput _input;
	TextBox _field;
};

/** The sign-in screen (SignIn, signin.cpp) */
class SignInScreen : public Pane {
public:
	SignInScreen();
	~SignInScreen() override;

	void init();
	/** SignIn_activate */
	void activate(bool saveFirst);
	void refreshRows();
	void repaint();

	void signIn(ProfileRow *row);
	/** Signs in the mechanic of a slot and opens the workshop (also a load from the menu and --load) */
	bool signInSlot(int slot);
	void createMechanic(const Common::String &name);
	void askDelete(ProfileRow *row);

	void onRefresh() override;
	void onKeyDown(int key) override {}

	ProfileRow *_currentRow;
	Graphics::ManagedSurface *_background;
	NewMechDialog *_newMechDialog;
	PreFabDialog *_prefab;

private:
	void onExit(Button *b);
	void onCredits(Button *b);

	ImageButton _exit, _credits;
	ProfileRow _rows[kNumMechanicSlots];
	Sound *_zipper;
	bool _active;
};

} // End of namespace Gearhead

#endif // GEARHEAD_SIGNIN_H
