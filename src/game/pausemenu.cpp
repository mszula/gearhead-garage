// SPDX-License-Identifier: GPL-3.0-or-later

#include <initializer_list>
#include <utility>

#include "core/config.h"
#include "game/autoscript.h"
#include "game/controls.h"
#include "game/font.h"
#include "game/gearhead.h"
#include "game/gfx.h"
#include "game/input.h"
#include "game/mechanic.h"
#include "game/pausemenu.h"
#include "game/renderer3d.h"
#include "game/resources.h"
#include "game/sound.h"
#include "game/supportnote.h"
#include "platform/mixer.h"
#include "platform/platform.h"

namespace Gearhead {

namespace {

const char *const kScaleNames[] = { "sharp", "integer", "smooth" };
const char *const kScaleLabels[] = { "Sharp", "Sharp, whole multiples", "Smooth" };
const int kVolumes[] = { 256, 192, 128, 64, 0 };
const char *const kControlsNames[] = { "auto", "mouse", "pad", "touch" };
const char *const kControlsLabels[] = { "Automatic", "Mouse", "Pad", "Touch" };
const char *const kKeyboardNames[] = { "auto", "system", "off" };
const char *const kPointerNames[] = { "auto", "stick", "dpad" };
const char *const kPointerLabels[] = { "Automatic", "Left stick", "D-pad (X + d-pad: arrows)" };
const char *const kKeyboardLabels[] = { "On-screen keyboard", "System keyboard (touch)", "Keys only" };

int indexOf(const char *const *names, int n, const std::string &value) {
	for (int i = 0; i < n; i++)
		if (value == names[i])
			return i;
	return 0;
}

// The tip jars (also in README.md, site/index.html and .github/FUNDING.yml)
const char *const kTipJars[][2] = {
	{ "Buy me a coffee on Ko-fi", "ko-fi.com/mszula" },
	{ "Pay with BLIK on Suppi (in Polish)", "suppi.pl/mszula" },
};
/** The note comes unasked: what was pressed for the game a moment before must not choose in it */
const uint32 kSupportGraceMs = 700;

// Overlays\Dialog\Frame.tga (247x171): the black title bar is in the top 33 rows
const int kFrameTop = 33, kFrameBottom = 10, kFrameSide = 10, kFrameIcon = 40;

int volumeIndex(int volume) {
	for (int i = 0; i < countOf(kVolumes); i++)
		if (volume >= kVolumes[i])
			return i;
	return countOf(kVolumes) - 1;
}

/** Tiles @p src's rect over @p dst on the front page */
void tile(Gfx &gfx, const Surface &src, const Rect &from, const Rect &dst) {
	for (int y = dst.top; y < dst.bottom; y += from.height())
		for (int x = dst.left; x < dst.right; x += from.width()) {
			const int w = std::min<int>(from.width(), dst.right - x), h = std::min<int>(from.height(), dst.bottom - y);
			gfx.blitRect(kPageFront, src, Rect(from.left, from.top, from.left + w, from.top + h), x, y);
		}
}

} // namespace

PauseMenu::PauseMenu() : _frame(nullptr), _page(kPageMain), _selected(0), _open(false), _close(false), _graphicsChanged(false),
	_graphicsItem(0), _quitItem(0), _slotsRevision(0), _left(false) {
}

PauseMenu::~PauseMenu() {
	if (_frame && g_engine && g_engine->_res)
		g_engine->_res->release(_frame);
}

void PauseMenu::init() {
	_frame = g_engine->_res->getImage("Overlays\\Dialog\\Frame.tga");
}

void PauseMenu::readSlots() {
	_slots.assign(kNumMechanicSlots, std::string());
	for (int slot = 0; slot < kNumMechanicSlots; slot++)
		if (!g_engine->describeMechanic(slot, _slots[slot]))
			_slots[slot].clear();
	_slotsRevision = g_engine->mechanicsRevision();
}

void PauseMenu::build() {
	GearheadEngine *e = g_engine;
	Core::Config &cfg = Core::config();
	_items.clear();
	_text.clear();
	auto add = [this](const std::string &label, bool enabled, const std::string &why, std::function<void()> fn) {
		_items.push_back(Item{ label, enabled, why, std::move(fn) });
	};
	if (_page == kPageMain) {
		_title = "Paused";
		add("Resume", true, "", [this]() { _close = true; });
		std::string why;
		const bool canSave = e->canSaveGameStateCurrently(&why);
		add("Save mechanic...", canSave, why, [this]() {
			_page = kPageSave;
			_selected = 0;
			readSlots();
		});
		const bool canLoad = e->canLoadGameStateCurrently(&why);
		add("Load mechanic...", canLoad, why, [this]() {
			_page = kPageLoad;
			_selected = 0;
			readSlots();
		});
		add(std::string("Fullscreen: ") + (Platform::isFullscreen() ? "On" : "Off"), true, "", [&cfg]() {
			const bool on = !Platform::isFullscreen();
			Platform::setFullscreen(on);
			cfg.setBool("fullscreen", on);
		});
		const int scale = (int)Platform::scaleMode();
		add(std::string("Scaling: ") + kScaleLabels[scale], true, "", [&cfg, scale]() {
			const int next = (scale + 1) % 3;
			Platform::setScaleMode((Platform::ScaleMode)next);
			cfg.set("scaling", kScaleNames[next]);
		});
		const int vol = volumeIndex(cfg.getInt("volume"));
		add(kVolumes[vol] ? format("Sound: %d%%", kVolumes[vol] * 100 / 256) : std::string("Sound: Off"), true, "", [&cfg, vol]() {
			const int next = kVolumes[(vol + 1) % countOf(kVolumes)];
			cfg.setInt("volume", next);
			Platform::Mixer::setVolume(Platform::Mixer::kSfx, next);
			Platform::Mixer::setVolume(Platform::Mixer::kMusic, next);
		});
		{
			// game_version: auto (the data's ghg.exe), then every build
			static const char *const kVersionNames[] = { "auto", "1.0", "sp1", "cf1", "2002" };
			const int vi = indexOf(kVersionNames, countOf(kVersionNames), cfg.get("game_version"));
			const std::string label = vi <= 0 ? std::string("Auto (") + GearheadEngine::versionLabel(e->version()) + ")"
			                                  : std::string(GearheadEngine::versionLabel(e->version()));
			add("Game version: " + label, true, "", [e, &cfg, vi]() {
				const char *next = kVersionNames[(std::max(vi, 0) + 1) % countOf(kVersionNames)];
				cfg.set("game_version", next);
				e->setVersionSetting(next);
			});
		}
		add(std::string("Fix original bugs: ") + (e->fixOriginalBugs() ? "On" : "Off"), true, "", [e, &cfg]() {
			e->setFixOriginalBugs(!e->fixOriginalBugs());
			cfg.setBool("fix_original_bugs", e->fixOriginalBugs());
		});
		if (Controls *c = e->_controls) {
			const int ci = indexOf(kControlsNames, countOf(kControlsNames), c->setting());
			add(std::string("Controls: ") + kControlsLabels[ci] + (ci == 0 ? format(" (%s)", Controls::profileName(c->profile())) : ""),
			    true, "", [c, ci]() { c->setSetting(kControlsNames[(ci + 1) % countOf(kControlsNames)]); });
			if (c->profile() == Controls::kProfilePad) {
				const int pi = indexOf(kPointerNames, countOf(kPointerNames), c->padPointerSetting());
				add(std::string("Pad pointer: ") + kPointerLabels[pi] + (pi == 0 ? (c->dpadPointer() ? " (d-pad)" : " (stick)") : ""),
				    true, "", [c, pi]() { c->setPadPointerSetting(kPointerNames[(pi + 1) % countOf(kPointerNames)]); });
			}
			const int ki = indexOf(kKeyboardNames, countOf(kKeyboardNames), c->keyboardSetting());
			add(std::string("Text entry: ") + kKeyboardLabels[ki], true, "",
			    [c, ki]() { c->setKeyboardSetting(kKeyboardNames[(ki + 1) % countOf(kKeyboardNames)]); });
		}
		if (e->_renderer3d) {
			_graphicsItem = (int)_items.size();
			add("Graphics...", true, "", [this]() {
				_page = kPageGraphics;
				_selected = 0;
			});
		}
		_quitItem = (int)_items.size();
		add("Quit game", true, "", [this, e]() {
			if (e->_mechanic && e->_mechanic->_job) {
				_page = kPageQuitJob;
				_selected = 1;
				return;
			}
			e->quitGame(true);
			_close = true;
		});
		return;
	}
	if (_page == kPageQuitJob) {
		// The question of the workshop's Exit
		_title = "Job Active";
		_text = { { "If you leave now, you'll have to restart this job when you return!", 2 } };
		add("Quit game", true, "", [this, e]() {
			e->quitGame(true);
			_close = true;
		});
		add("Back", true, "", [this]() {
			_page = kPageMain;
			_selected = _quitItem;
		});
		return;
	}
	if (_page == kPageNotSaved) {
		_title = "Not Saved";
		_text = { { _notSaved, (int)_notSaved.size() / 40 + 1 } };
		if (!_leave.empty())
			add(_leave, true, "", [this]() { _left = _close = true; });
		// The last one, and what Esc does
		add(_leave.empty() ? "OK" : "Stay in the garage", true, "", [this]() { _close = true; });
		return;
	}
	if (_page == kPageGraphics) {
		buildGraphics();
		return;
	}
	if (_page == kPageSupport || _page == kPageThanks) {
		buildSupport();
		return;
	}
	const bool save = _page == kPageSave;
	_title = save ? "Save mechanic in slot" : "Load mechanic";
	if (_slotsRevision != e->mechanicsRevision())
		readSlots();
	for (int slot = 0; slot < kNumMechanicSlots; slot++) {
		const bool used = !_slots[slot].empty();
		const std::string label = format("%d  %s", slot, used ? _slots[slot].c_str() : "(empty)");
		if (save) {
			add(label, true, "", [this, e, slot]() {
				_status = e->saveGameState(slot) ? format("Saved in slot %d", slot) : format("Cannot save in slot %d", slot);
				_page = kPageMain;
				_selected = 1;
			});
		} else {
			add(label, used, "The slot is empty", [this, e, slot]() {
				if (e->loadGameState(slot)) {
					_close = true;
				} else {
					_status = format("Cannot load slot %d", slot);
					readSlots();
				}
			});
		}
	}
	add("Back", true, "", [this, save]() {
		_page = kPageMain;
		_selected = save ? 1 : 2;
	});
}

void PauseMenu::buildGraphics() {
	// Each setting cycles through its values; "Automatic" is the default, what it does is in brackets
	Renderer3D *r = g_engine->_renderer3d;
	const GraphicsOptions &o = r->options();
	_title = "Graphics";
	auto add = [this](const std::string &label, bool enabled, const std::string &why, std::function<void()> fn) {
		_items.push_back(Item{ label, enabled, why, std::move(fn) });
	};
	auto setting = [this, r, &add](const char *name, const char *key, std::initializer_list<std::pair<const char *, const char *>> values,
	                         const std::string &automatic) {
		const std::string now = Core::config().get(key);
		int i = 0, current = 0;
		for (const auto &v : values) {
			if (now == v.first)
				current = i;
			i++;
		}
		const auto *list = values.begin();
		const std::string label = std::string(list[current].second) + (std::string(list[current].first) == "auto" ? " (" + automatic + ")" : "");
		const std::string next = list[(current + 1) % (int)values.size()].first;
		const std::string k = key;
		add(std::string(name) + ": " + label, true, "", [this, r, k, next]() {
			Core::config().set(k, next);
			_status = r->applySettings();
			_graphicsChanged = true;
		});
	};
	if (Renderer3D::hasGpuRenderer())
		setting("Renderer", "renderer", { { "auto", "Automatic" }, { "gles2", "GPU" }, { "software", "Software" } },
		        r->usesGPU() ? "GPU" : "software");
	else
		add("Renderer: Software", false, "This build has no GPU renderer", []() {});
	setting("Antialiasing", "antialiasing",
	        { { "auto", "Automatic" }, { "off", "Off" }, { "ssaa", "Supersampling 2x2" }, { "msaa", "Multisampling 4x" } },
	        o.antialiasing == GraphicsOptions::kAAMultisample ? "multisampling"
	        : o.antialiasing == GraphicsOptions::kAASupersample ? "supersampling" : "off");
	setting("Textures", "texture_filter",
	        { { "auto", "Automatic" }, { "original", "Original" }, { "trilinear", "Trilinear" }, { "anisotropic", "Anisotropic" } },
	        o.textureFilter == Render::kFilterAnisotropic ? "anisotropic" : o.textureFilter == Render::kFilterTrilinear ? "trilinear" : "original");
	setting("Lighting", "lighting", { { "auto", "Automatic" }, { "original", "Original" }, { "enhanced", "Enhanced (GPU)" } },
	        o.enhancedLighting ? "enhanced" : "original");
	setting("Photos", "photo", { { "auto", "Automatic" }, { "original", "Original" }, { "raytraced", "Ray-traced" } },
	        o.raytracedPhotos ? "ray-traced" : "original");
	// The ray tracer's samples a pixel: the time of a photo against its noise
	const int samples = Core::config().getInt("photo_samples");
	static const int kSamples[] = { 4, 16, 64 };
	static const char *const kQuality[] = { "Fast", "Normal", "Best" };
	int q = 1;
	for (int i = 0; i < countOf(kSamples); i++)
		if (samples == kSamples[i])
			q = i;
	const bool known = samples == kSamples[q];
	add(std::string("Photo quality: ") + (known ? kQuality[q] : format("%d samples", samples).c_str()), o.raytracedPhotos,
	    "The quality of ray-traced photos", [q]() { Core::config().setInt("photo_samples", kSamples[(q + 1) % countOf(kSamples)]); });
	add("Back", true, "", [this]() {
		_page = kPageMain;
		_selected = _graphicsItem;
	});
}

void PauseMenu::buildSupport() {
	SupportNote *note = g_engine->_supportNote;
	auto add = [this](const std::string &label, std::function<void()> fn) {
		_items.push_back(Item{ label, true, "", std::move(fn) });
	};
	if (_page == kPageThanks) {
		_title = "Thank You!";
		_text = { { "The tip jar is open in your web browser. Every cup goes into the next fixes.", 2 } };
		add("Back to the garage", [this]() { _close = true; });
		return;
	}
	const int minutes = note->minutes();
	const std::string time = minutes < 120 ? format("%d minutes", minutes) : format("%d hours", minutes / 60);
	_title = "Will Wrench For Coffee";
	_text = {
		{ "You have spent " + time + " in this garage! The port is free and stays free, but its author runs on coffee. "
		  "Can you spare a cup?", 3 },
		{ "Tips go to the author of the port, not to the makers of the game.", 2 },
	};
	for (const auto &jar : kTipJars) {
		const std::string address = jar[1];
		add(jar[0], [this, note, address]() {
			if (Platform::openUrl(("https://" + address).c_str())) {
				note->never();
				_page = kPageThanks;
			} else {
				_status = "Open " + address + " on a phone or a PC";
			}
		});
	}
	add("Don't ask again", [this, note]() {
		note->never();
		_close = true;
	});
	// The last one, as "Back" on the other pages, and what Esc does: run() puts the note off
	add("Maybe later", [this]() { _close = true; });
}

int PauseMenu::textHeight() const {
	int h = 0;
	for (const auto &t : _text)
		h += t.second * g_engine->_fonts[kFontDialog].lineHeight() + 8;
	return h;
}

Rect PauseMenu::itemRect(int index) const {
	const int lineH = g_engine->_fonts[kFontDialog].lineHeight() + 4;
	const int top = _panel.top + kFrameTop + 10 + textHeight() + index * lineH;
	return Rect(_panel.left + 20, top, _panel.right - 20, top + lineH);
}

void PauseMenu::drawPanel(const Rect &r) {
	Gfx &gfx = *g_engine->_gfx;
	const Surface &f = *_frame;
	const int fw = f.w, fh = f.h;
	// Nine slices: the corners as they are, the borders and the middle tiled
	const int bands[3][2] = { { 0, kFrameTop }, { kFrameTop, fh - kFrameBottom }, { fh - kFrameBottom, fh } };
	const int dstY[4] = { r.top, r.top + kFrameTop, r.bottom - kFrameBottom, r.bottom };
	for (int b = 0; b < 3; b++) {
		const int left = b == 0 ? kFrameIcon : kFrameSide;
		const Rect dst(r.left, dstY[b], r.right, dstY[b + 1]);
		// (a panel lower than the frame's picture takes only a part of its middle)
		const Rect from(0, bands[b][0], fw, std::min<int>(bands[b][1], bands[b][0] + dst.height()));
		gfx.blitRect(kPageFront, f, Rect(0, from.top, left, from.bottom), dst.left, dst.top);
		tile(gfx, f, Rect(left, from.top, fw - kFrameSide, from.bottom), Rect(dst.left + left, dst.top, dst.right - kFrameSide, dst.bottom));
		gfx.blitRect(kPageFront, f, Rect(fw - kFrameSide, from.top, fw, from.bottom), dst.right - kFrameSide, dst.top);
		if (b == 1) {
			// The middle band is taller than the frame's: tile it down
			for (int y = dst.top + from.height(); y < dst.bottom; y += from.height()) {
				const int h = std::min<int>(from.height(), dst.bottom - y);
				gfx.blitRect(kPageFront, f, Rect(0, from.top, left, from.top + h), dst.left, y);
				tile(gfx, f, Rect(left, from.top, fw - kFrameSide, from.top + h), Rect(dst.left + left, y, dst.right - kFrameSide, y + h));
				gfx.blitRect(kPageFront, f, Rect(fw - kFrameSide, from.top, fw, from.top + h), dst.right - kFrameSide, y);
			}
		}
	}
}

void PauseMenu::draw() {
	GearheadEngine *e = g_engine;
	Gfx &gfx = *e->_gfx;
	Surface &front = gfx.front();
	front.copyFrom(_saved);
	// The game behind, darkened
	uint16 *p = (uint16 *)front.getPixels();
	for (int i = 0; i < front.w * front.h; i++)
		p[i] = (uint16)((p[i] >> 1) & 0x7BEF);

	const BlitFont &font = e->_fonts[kFontDialog];
	const int lineH = font.lineHeight() + 4;
	const int h = kFrameTop + 10 + textHeight() + (int)_items.size() * lineH + 10 + lineH + kFrameBottom;
	const int w = 420;
	_panel = Rect((kScreenWidth - w) / 2, (kScreenHeight - h) / 2, (kScreenWidth + w) / 2, (kScreenHeight + h) / 2);
	drawPanel(_panel);
	e->_fonts[kFontDialogTitle].drawText(gfx, _title, Rect(_panel.left + kFrameIcon, _panel.top + 5, _panel.right - 10, _panel.top + kFrameTop - 4),
	                                     kAlignStart, kAlignCenter, kKeyColor, kPageFront);
	int textTop = _panel.top + kFrameTop + 10;
	for (const auto &t : _text) {
		const int textH = t.second * font.lineHeight();
		font.drawText(gfx, t.first, Rect(_panel.left + 26, textTop, _panel.right - 26, textTop + textH), kAlignStart, kAlignStart,
		              kKeyDefault, kPageFront);
		textTop += textH + 8;
	}
	const uint32 dark = gfx.rgb(0.1f, 0.07f, 0.0f);
	for (int i = 0; i < (int)_items.size(); i++) {
		const Rect r = itemRect(i);
		// Like the message of the game's dialogs: the glyphs bring their own background
		font.drawText(gfx, _items[i].label, Rect(r.left + 6, r.top + 2, r.right - 6, r.bottom), kAlignStart, kAlignCenter,
		              kKeyDefault, kPageFront);
		if (!_items[i].enabled) {
			// Greyed out: halfway to the panel's yellow
			const uint32 bg = gfx.rgb(0.75f, 0.56f, 0.1f);
			for (int y = r.top; y < r.bottom; y++)
				for (int x = r.left; x < r.right; x++) {
					const uint16 c = (uint16)front.getPixel(x, y);
					front.setPixel(x, y, (uint16)(((c >> 1) & 0x7BEF) + ((bg >> 1) & 0x7BEF)));
				}
		}
		if (i == _selected) {
			front.frameRect(r, dark);
			front.frameRect(Rect(r.left + 1, r.top + 1, r.right - 1, r.bottom - 1), dark);
		}
	}
	const Rect status(_panel.left + 20, _panel.bottom - kFrameBottom - lineH - 4, _panel.right - 20, _panel.bottom - kFrameBottom - 4);
	const Controls::Profile profile = e->_controls ? e->_controls->profile() : Controls::kProfileMouse;
	const char *back = profile == Controls::kProfilePad ? "Start or B: back to the game"
	                 : profile == Controls::kProfileTouch ? (_page >= kPageSupport ? "Tap your answer" : "Resume: back to the game")
	                 : "F10 or Esc: back to the game";
	std::string foot = _status.empty() ? back : _status;
	// The address of the tip jar chosen, to type elsewhere where the game cannot open it
	if (_status.empty() && _page == kPageSupport && _selected < countOf(kTipJars))
		foot = kTipJars[_selected][1];
	font.drawText(gfx, foot, status, kAlignCenter, kAlignCenter, kKeyDefault, kPageFront);
}

void PauseMenu::activate(int index) {
	if (index < 0 || index >= (int)_items.size())
		return;
	const Item &it = _items[index];
	if (!it.enabled) {
		_status = it.why;
		return;
	}
	_status.clear();
	it.action();
}

bool PauseMenu::runNotSaved(const std::string &text, const std::string &leave) {
	_notSaved = text;
	_leave = leave;
	_left = false;
	run(kPageNotSaved);
	return _left;
}

void PauseMenu::run(Page page) {
	if (_open || !_frame)
		return;
	GearheadEngine *e = g_engine;
	Gfx &gfx = *e->_gfx;
	Input &in = *e->_input;
	_open = true;
	_close = false;
	_page = page;
	_selected = 0;
	_status.clear();
	e->setPaused(true);
	const char *const name = page == kPageSupport ? "Support note" : page == kPageNotSaved ? "Note on a failed save" : "Pause menu";
	debugC(1, kDebugGame, "%s open", name);
	// The button held (a drag, the Spray Can, Show Condition) will come up in the menu, where nobody
	// below hears of it
	in.cancelLeft();
	_saved.copyFrom(gfx.front());
	KeyHook *hook = in.keyHook();
	in.setKeyHook(nullptr);
	if (in.controls())
		in.controls()->setMenuMode(true);
	in.resetState();

	const int keys[] = { kScanUp, kScanDown, kScanEnter, kScanEsc, kScanF10 };
	bool held[countOf(keys)] = {};
	bool button = false;
	Point lastMouse = in.mouse();
	uint32 deaf = 0;
	const bool note = page != kPageMain; // it comes by itself
	if (note) {
		e->_snd->play("dialog\\dialog8.wav"); // as the game's dialogs do
		build();
		_selected = (int)_items.size() - 1;
		deaf = Platform::millis() + kSupportGraceMs;
	}
	while (!_close) {
		if (!in.poll()) {
			// The window was closed
			e->quitGame(true);
			break;
		}
		if (e->_script)
			e->_script->update();
		build();
		_selected = clip(_selected, 0, (int)_items.size() - 1);
		bool pressed[countOf(keys)];
		for (int k = 0; k < countOf(keys); k++) {
			const bool down = in.isKeyDown(keys[k]);
			pressed[k] = down && !held[k] && Platform::millis() >= deaf;
			held[k] = down;
		}
		const Point m = in.mouse();
		if (m != lastMouse) {
			for (int i = 0; i < (int)_items.size(); i++)
				if (itemRect(i).contains(m))
					_selected = i;
			lastMouse = m;
		}
		const bool click = (in.buttons() & 1) && !button && Platform::millis() >= deaf;
		button = in.buttons() & 1;
		if (pressed[0])
			_selected = (_selected + (int)_items.size() - 1) % (int)_items.size();
		if (pressed[1])
			_selected = (_selected + 1) % (int)_items.size();
		if (pressed[2])
			activate(_selected);
		if (click) {
			// The item under the pointer, also when the pointer did not move since the page changed
			for (int i = 0; i < (int)_items.size(); i++)
				if (itemRect(i).contains(m)) {
					_selected = i;
					activate(i);
					break;
				}
		}
		if (pressed[3]) {
			if (_page == kPageMain || note) { // (a note has no page to go back to)
				_close = true;
			} else {
				_selected = _page == kPageGraphics ? _graphicsItem : _page == kPageQuitJob ? _quitItem : 0;
				_page = kPageMain;
			}
		}
		if (pressed[4])
			_close = true;
		if (_close)
			break;
		build();
		_selected = clip(_selected, 0, (int)_items.size() - 1);
		draw();
		gfx.present();
		Platform::delay(10);
	}

	gfx.front().copyFrom(_saved);
	gfx.present();
	_saved.free();
	if (page == kPageSupport)
		e->_supportNote->later(); // (nothing after "Don't ask again")
	if (_graphicsChanged)
		e->redrawViews();
	_graphicsChanged = false;
	if (in.controls())
		in.controls()->setMenuMode(false);
	in.resetState();
	in.setKeyHook(hook);
	Core::config().save();
	e->setPaused(false);
	_open = false;
	debugC(1, kDebugGame, "%s closed", name);
}

} // End of namespace Gearhead
