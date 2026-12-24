// SPDX-License-Identifier: GPL-3.0-or-later
// The GPU renderer's GL context in a browser: WebGL 2 (else 1) on a canvas of its own, hidden (the
// renderer draws into a framebuffer object and reads it back); SDL's renderer keeps its own context
// on the page's canvas, current again after each use of this one. A canvas has one context for good,
// a lost one too, so every context gets a new canvas, which goes with it.
#include <cstdlib>

#include <emscripten.h>
#include <emscripten/html5.h>

#include "platform/gl_context.h"

// The canvas of a new context (1x1: nothing is shown from it), #ghg-gl from now on
EM_JS(void, ghgMakeGLCanvas, (), {
	const old = document.getElementById('ghg-gl');
	if (old)
		old.removeAttribute('id'); // (of a context still in use)
	const c = document.createElement('canvas');
	c.id = 'ghg-gl';
	c.width = c.height = 1;
	c.style.display = 'none';
	document.body.appendChild(c);
});

// No context came of it
EM_JS(void, ghgRemoveGLCanvas, (), {
	document.getElementById('ghg-gl').remove();
});

// The context goes at once, not when the browser gets round to it: a page may have only so many (16
// in Chrome), and one more takes away the oldest, which is the one SDL shows the game with
EM_JS(void, ghgDropGLCanvas, (int context), {
	const gl = GL.getContext(context).GLctx;
	const ext = gl.getExtension('WEBGL_lose_context'); // (null when it is lost already)
	if (ext)
		ext.loseContext();
	gl.canvas.remove();
});

// What the browser says the GPU is: its renderer unmasked where it tells (WEBGL_debug_renderer_info),
// as GL_RENDERER is "WebKit WebGL" in some browsers. A GL in software shows here (SwiftShader).
EM_JS(char *, ghgGLHardware, (int context), {
	const gl = GL.getContext(context).GLctx;
	const ext = gl.getExtension('WEBGL_debug_renderer_info');
	const s = String(ext ? gl.getParameter(ext.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER));
	return stringToNewUTF8(s);
});

// Emscripten keeps glGetString's answers in one cache for every context: the renderer would read
// the version and the extensions of SDL's context (WebGL 1) for its own. Forgotten at each switch
// (only the renderer's set-up and SDL's ask, so nothing piles up).
EM_JS(void, ghgForgetGLStrings, (), {
	GL.stringCache = {};
	GL.stringiCache = {};
});

namespace Platform {

namespace {

class WebGLContext : public GLContext {
public:
	WebGLContext(EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx, int version, bool software) : _ctx(ctx), _prev(0), _bound(false) {
		char *h = ghgGLHardware((int)ctx);
		_hardware = std::string("WebGL ") + std::to_string(version) + ", " + (h ? h : "?");
		if (software)
			_hardware += ", in software (the browser warns of a major performance caveat)";
		free(h);
	}
	~WebGLContext() override {
		if (emscripten_webgl_get_current_context() == _ctx)
			emscripten_webgl_make_context_current(0);
		ghgDropGLCanvas((int)_ctx);
		emscripten_webgl_destroy_context(_ctx);
	}
	Api api() const override { return kApiES2; } // GLSL ES 1.00 runs on WebGL 1 and 2
	bool makeCurrent() override {
		// Called again and again in a frame (restored once at its end): the first call keeps SDL's
		if (_bound)
			return true;
		_prev = emscripten_webgl_get_current_context();
		if (_prev != _ctx) {
			ghgForgetGLStrings();
			if (emscripten_webgl_make_context_current(_ctx) != EMSCRIPTEN_RESULT_SUCCESS)
				return false;
		}
		_bound = true;
		return true;
	}
	void restore() override {
		if (!_bound)
			return;
		// SDL's renderer finds its context current again
		if (_prev != _ctx) {
			ghgForgetGLStrings();
			emscripten_webgl_make_context_current(_prev);
		}
		_bound = false;
	}
	bool lost() override { return emscripten_is_webgl_context_lost(_ctx); }
	std::string hardware() const override { return _hardware; }

private:
	EMSCRIPTEN_WEBGL_CONTEXT_HANDLE _ctx, _prev;
	bool _bound;
	std::string _hardware;
};

} // namespace

GLContext *GLContext::create(std::string &error) {
	ghgMakeGLCanvas();
	EmscriptenWebGLContextAttributes a;
	emscripten_webgl_init_context_attributes(&a);
	a.alpha = false;
	a.depth = false;
	a.stencil = false;
	a.antialias = false;
	a.premultipliedAlpha = false;
	a.preserveDrawingBuffer = false;
	a.enableExtensionsByDefault = true;
	const EMSCRIPTEN_WEBGL_CONTEXT_HANDLE sdl = emscripten_webgl_get_current_context();
	// On the GPU first (failIfMajorPerformanceCaveat refuses a GL in software such as SwiftShader),
	// then any: the renderer's "auto" leaves that one to the rasteriser, whatever the browser calls
	// its GPU (Firefox and Safari mask the name)
	for (int caveat = 1; caveat >= 0; caveat--) {
		for (int version = 2; version >= 1; version--) {
			a.majorVersion = version;
			a.failIfMajorPerformanceCaveat = caveat;
			const EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("#ghg-gl", &a);
			if (emscripten_webgl_get_current_context() != sdl)
				emscripten_webgl_make_context_current(sdl);
			if (ctx > 0)
				return new WebGLContext(ctx, version, !caveat);
		}
	}
	ghgRemoveGLCanvas();
	error = "no WebGL context";
	return nullptr;
}

void *GLContext::getProc(const char *name) {
	return emscripten_webgl_get_proc_address(name);
}

} // namespace Platform
