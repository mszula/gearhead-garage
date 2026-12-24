// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_UI_H
#define GEARHEAD_UI_H

#include "game/base.h"

namespace Gearhead {

class BlitFont;
class Sound;

/** Button image types of the standard message boxes (MsgBox_initOkCancel) */
enum DialogButtonType {
	kDlgButtonOk = 0,
	kDlgButtonCancel = 1
};

/** Event types of the original input layer (Input_update) */
enum EventType {
	kEvLHeld = 0x10001,
	kEvLDown = 0x10002,
	kEvLUp = 0x10003,
	kEvRHeld = 0x10004,
	kEvRDown = 0x10005,
	kEvMouseMove = 0x10007,
	kEvHover = 0x10009,
	kEvKeyDown = 0x20001,
	kEvKeyUp = 0x20002,
	kEvRefresh = 0x30001,
	/** Not in the original: the left button was taken away (the pause menu opens, a second finger) */
	kEvLCancel = 0x30002
};

struct Event {
	uint32 type;
	Point pos;
	int key; ///< DirectInput-style (set 1) scan code for key events

	Event(uint32 t = 0, const Point &p = Point(), int k = 0) : type(t), pos(p), key(k) {}
	uint category() const { return type >> 16; }
};

/**
 * Base of every UI object (Widget). The 15 virtual slots of the
 * original map onto the handlers below; onRefresh() is both "redraw" for
 * ordinary widgets and the per-frame tick of the root pane.
 * Rects keep the original {left, top, right, bottom} values; hit tests are
 * inclusive on all edges.
 */
class Widget {
public:
	Widget();
	virtual ~Widget() {}

	virtual void handleEvent(const Event &ev);
	virtual void setDirty(bool dirty) { _dirty = dirty; }
	bool isDirty() const { return _dirty; }

	virtual void onLHeld(const Point &/*p*/) {}
	virtual void onLDown(const Point &/*p*/) {}
	virtual void onLUp(const Point &/*p*/) {}
	/** Instead of onLUp: let go of what the held button does, without doing what its release would */
	virtual void onLCancel() {}
	virtual void onRHeld(const Point &/*p*/) {}
	virtual void onRDown(const Point &/*p*/) {}
	virtual void onMouseMove(const Point &/*p*/) {}
	virtual void onHover(const Point &/*p*/) {}
	virtual void onKeyDown(int /*key*/) {}
	virtual void onKeyUp(int /*key*/) {}
	virtual void onRefresh() {}

	/** Post the 0x30001 "refresh yourself" event */
	void refresh() { handleEvent(Event(kEvRefresh)); }

	bool contains(const Point &p) const {
		return p.x >= _rect.left && p.x <= _rect.right && p.y >= _rect.top && p.y <= _rect.bottom;
	}
	void setRect(int l, int t, int r, int b) { _rect = Rect(l, t, r, b); }
	const Rect &rect() const { return _rect; }

	enum Kind {
		kKindWidget = 0,
		kKindButton = 1
	};
	int _kind;

protected:
	bool _dirty;
	Rect _rect;
};

/** Container (Pane). Events reach every child whose rect contains the point; no z-order, no "handled" stop. */
class Pane : public Widget {
public:
	Pane();
	~Pane() override {}

	void handleEvent(const Event &ev) override;
	void addChild(Widget *w) { _children.push_back(w); }
	void removeChild(Widget *w);
	void clearChildren() { _children.clear(); }
	const std::vector<Widget *> &children() const { return _children; }

	/** Pane_radioRelease */
	void radioRelease(Widget *selected);

protected:
	std::vector<Widget *> _children; ///< not owned
	bool _propagate;
};

class Button;
typedef std::function<void(Button *)> ButtonCallback;

/** A callback to a member function (the button owns it) */
template<class T>
ButtonCallback *makeCallback(T *obj, void (T::*fn)(Button *)) {
	return new ButtonCallback([obj, fn](Button *b) { (obj->*fn)(b); });
}

/** Push / radio button (Button) */
class Button : public Widget {
public:
	enum State {
		kStateUp = 0,
		kStateDown = 1,
		kStateDisabled = 2
	};

	Button(ButtonCallback *onClick = nullptr);
	~Button() override;

	virtual void setState(int state);
	int state() const { return _state; }
	/** Write the state field without redrawing (panes set states directly, then refresh) */
	void setStateSilently(int state) { _state = state; }
	uint32 radioMask() const { return _radioMask; }

	void setOnClick(ButtonCallback *cb);
	void setOnPress(ButtonCallback *cb);
	void setOnRelease(ButtonCallback *cb);
	void setOnHeld(ButtonCallback *cb);
	void setSounds(Sound *click, Sound *press, Sound *release) { _clickSound = click; _pressSound = press; _releaseSound = release; }
	void setPressSound(Sound *s) { _pressSound = s; }
	void setRadio(Pane *parent, uint32 mask, ButtonCallback *onPress);

	void onLDown(const Point &p) override;
	void onLHeld(const Point &p) override;
	void onLUp(const Point &p) override;
	void onLCancel() override;
	void onMouseMove(const Point &p) override;

	int _tag; ///< free for the owner (e.g. the slot index)

protected:
	virtual void onClick();
	virtual void onPress();
	virtual void onRelease();
	virtual void onHeld();

	int _state;
	bool _pressed;
	Sound *_clickSound;
	Sound *_pressSound;
	Sound *_releaseSound;
	uint32 _radioMask;
	Pane *_parent;
	ButtonCallback *_onClick;
	ButtonCallback *_onPress;
	ButtonCallback *_onRelease;
	ButtonCallback *_onHeld;
};

/** Button drawing images[state] (ImageButton) to both pages */
class ImageButton : public Button {
public:
	ImageButton(ButtonCallback *onClick = nullptr);
	~ImageButton() override;

	/** ImageButton_setImages: three images (not owned); the rect takes the size of the up image */
	void setImages(Surface *up, Surface *down, Surface *disabled);
	/** ImageButton_setFromSheets: crop the same rect out of three full-screen sheets (owned copies) */
	void setFromSheets(const Rect &r, const Surface &up, const Surface &down, const Surface &off);
	void setPos(int x, int y);
	Surface *image(int i) const { return _images[i]; }
	/** Replace one picture (not taken over) */
	void setImage(int i, Surface *img) { _images[i] = img; }

	void onRefresh() override;

private:
	void freeOwned();

	Surface *_images[3];
	bool _owned;
};

/** A text field that restores the background under it before drawing (TextBox) */
class TextBox {
public:
	TextBox() {}
	void setRect(const Rect &r) { _rect = r; }
	const Rect &rect() const { return _rect; }
	/** Restore the back page under the box, then draw */
	void draw(const BlitFont &font, const std::string &text, int hAlign, int vAlign, int keyMode, int pages);

private:
	Rect _rect;
};

/**
 * Modal dialog (TDialog, dialogbox.cpp): a frame image with title and message,
 * pushed as the input root while open. The screen under the frame is saved
 * on open and restored on close.
 */
class Dialog : public Pane {
public:
	Dialog();
	~Dialog() override;

	void setFrame(const std::string &image);
	/** Dialog_setPos: frame, title, message rects and the three button anchors */
	void setPos(int x, int y);
	void setFonts(const BlitFont *message, const BlitFont *title) { _msgFont = message; _titleFont = title; }
	void setTexts(const std::string &title, const std::string &message) { _title = title; _message = message; }

	virtual void open();
	virtual void close();
	/** Dialog_setButtons: children = the dialog's own buttons + @p extra */
	void setButtons(const std::vector<Widget *> &own, const std::vector<Widget *> &extra);
	/** Take the keyboard focus while open (+0xb4); key events then go nowhere (text hooks still work) */
	bool _takeFocus;
	/** Pages the frame is pasted to (JobDialog_show: the visible page only) */
	int _framePages;
	/** +0xc0: dialog\\dialog8.wav on open (JobDialog_init clears it) */
	bool _openSound;
	/** +0xc4: dialog\\dialog9.wav on close (the Air Ratchet dialog has none) */
	bool _closeSound;
	bool isOpen() const { return _isOpen; }
	const Rect &frameRect() const { return _frameRect; }
	const std::string &title() const { return _title; }
	const std::string &text() const { return _message; }

	Point _anchorLeft, _anchorRight, _anchorCenter;
	Rect _titleRect, _messageRect;
	int _msgHAlign, _msgVAlign;

protected:
	virtual void drawContents();

	Surface *_frame;
	Surface *_saved[2];
	Rect _frameRect;
	const BlitFont *_msgFont;
	const BlitFont *_titleFont;
	std::string _title;
	std::string _message;
	Widget *_savedRoot;
	Widget *_savedKeyTarget;
	bool _isOpen;
};

/** Yes/no style dialog with two buttons (TPreFabDialog); ask() runs a modal loop */
class PreFabDialog : public Dialog {
public:
	PreFabDialog();
	~PreFabDialog() override;

	/** Image pairs per button type, e.g. 0 = OK, 1 = CANCEL */
	void addButtonType(const std::string &up, const std::string &down);
	void setButtonPositions(const Point &left, const Point &right, const Point &center);

	/** PreFabDialog_ask: true iff the left button was pressed */
	bool ask(const std::string &title, const std::string &message, int typeLeft, int typeRight);
	/** PreFabDialog_message: one centred button */
	void message(const std::string &title, const std::string &message, int type);

private:
	void onLeft(Button *b);
	void onRight(Button *b);
	int run();

	ImageButton _left, _right;
	std::vector<Surface *> _up, _down;
	Point _posLeft, _posRight, _posCenter;
	int _result;
};

/** The game's standard message box (Mechanic+0x80): Frame.tga at (200,135), types OK / CANCEL */
PreFabDialog *createMessageBox();

} // End of namespace Gearhead

#endif // GEARHEAD_UI_H
