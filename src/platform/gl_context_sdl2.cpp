// SPDX-License-Identifier: GPL-3.0-or-later
// platform/gl_context.h with SDL2: a context of a hidden 1x1 window, OpenGL ES 2.0 where the
// system has it, else desktop OpenGL. Needs a video driver with GL (not "dummy").
#include <SDL.h>

#include "platform/gl_context.h"

namespace Platform {

namespace {

class SDLGLContext : public GLContext {
public:
	SDLGLContext(SDL_Window *window, SDL_GLContext ctx, Api api)
		: _window(window), _ctx(ctx), _api(api), _prevWindow(nullptr), _prev(nullptr), _bound(false) {}
	~SDLGLContext() override {
		if (SDL_GL_GetCurrentContext() == _ctx)
			SDL_GL_MakeCurrent(nullptr, nullptr);
		SDL_GL_DeleteContext(_ctx);
		SDL_DestroyWindow(_window);
	}

	Api api() const override { return _api; }

	bool makeCurrent() override {
		if (_bound)
			return true;
		_prevWindow = SDL_GL_GetCurrentWindow();
		_prev = SDL_GL_GetCurrentContext();
		if (_prev != _ctx && SDL_GL_MakeCurrent(_window, _ctx) != 0)
			return false;
		_bound = true;
		return true;
	}

	void restore() override {
		if (!_bound)
			return;
		// SDL's renderer finds its own context current again (it compares with SDL_GL_GetCurrentContext)
		if (_prev != _ctx)
			SDL_GL_MakeCurrent(_prevWindow, _prev);
		_bound = false;
	}

private:
	SDL_Window *_window;
	SDL_GLContext _ctx;
	Api _api;
	SDL_Window *_prevWindow;
	SDL_GLContext _prev;
	bool _bound;
};

/** Window and context with the attributes set now; the attributes of the process are restored */
bool tryCreate(int profile, int major, int minor, SDL_Window *&window, SDL_GLContext &ctx) {
	int oldProfile = 0, oldMajor = 0, oldMinor = 0;
	SDL_GL_GetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, &oldProfile);
	SDL_GL_GetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, &oldMajor);
	SDL_GL_GetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, &oldMinor);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, profile);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, major);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, minor);
	SDL_GLContext prev = SDL_GL_GetCurrentContext();
	SDL_Window *prevWindow = SDL_GL_GetCurrentWindow();
	window = SDL_CreateWindow("", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1, 1, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
	ctx = window ? SDL_GL_CreateContext(window) : nullptr;
	if (window && !ctx) {
		SDL_DestroyWindow(window);
		window = nullptr;
	}
	// SDL_GL_CreateContext makes the new context current
	if (ctx)
		SDL_GL_MakeCurrent(prevWindow, prev);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, oldProfile);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, oldMajor);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, oldMinor);
	return ctx != nullptr;
}

} // namespace

GLContext *GLContext::create(std::string &error) {
	if (!SDL_WasInit(SDL_INIT_VIDEO)) {
		error = "SDL video is not initialised";
		return nullptr;
	}
	SDL_Window *window = nullptr;
	SDL_GLContext ctx = nullptr;
	if (tryCreate(SDL_GL_CONTEXT_PROFILE_ES, 2, 0, window, ctx))
		return new SDLGLContext(window, ctx, kApiES2);
	if (tryCreate(0, 2, 1, window, ctx))
		return new SDLGLContext(window, ctx, kApiGL21);
	error = std::string("no GL context (video driver ") + (SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "none") +
	        "): " + SDL_GetError();
	return nullptr;
}

void *GLContext::getProc(const char *name) {
	return SDL_GL_GetProcAddress(name);
}

} // namespace Platform
