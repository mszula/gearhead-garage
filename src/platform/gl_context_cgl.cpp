// SPDX-License-Identifier: GPL-3.0-or-later
// platform/gl_context.h on macOS: an offscreen CGL context (OpenGL 4.1 core, which has the RGB565
// renderbuffers of ES 2.0), with no window and no SDL, so it also works on the null platform and
// with SDL's dummy video driver (the test scripts)
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <dlfcn.h>

#include "platform/gl_context.h"

namespace Platform {

namespace {

class CGLGLContext : public GLContext {
public:
	explicit CGLGLContext(CGLContextObj ctx) : _ctx(ctx), _prev(nullptr), _bound(false) {}
	~CGLGLContext() override {
		if (CGLGetCurrentContext() == _ctx)
			CGLSetCurrentContext(nullptr);
		CGLDestroyContext(_ctx);
	}

	Api api() const override { return kApiGLCore; }

	bool makeCurrent() override {
		if (_bound)
			return true;
		_prev = CGLGetCurrentContext();
		if (_prev != _ctx && CGLSetCurrentContext(_ctx) != kCGLNoError)
			return false;
		_bound = true;
		return true;
	}

	void restore() override {
		if (!_bound)
			return;
		if (_prev != _ctx)
			CGLSetCurrentContext(_prev);
		_bound = false;
	}

private:
	CGLContextObj _ctx, _prev;
	bool _bound;
};

} // namespace

GLContext *GLContext::create(std::string &error) {
	const CGLPixelFormatAttribute attrs[] = {
		kCGLPFAAccelerated,
		kCGLPFAAllowOfflineRenderers,
		kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_3_2_Core,
		(CGLPixelFormatAttribute)0
	};
	CGLPixelFormatObj pf = nullptr;
	GLint count = 0;
	if (CGLChoosePixelFormat(attrs, &pf, &count) != kCGLNoError || !pf) {
		error = "CGLChoosePixelFormat found no accelerated OpenGL 3.2 core renderer";
		return nullptr;
	}
	CGLContextObj ctx = nullptr;
	const CGLError e = CGLCreateContext(pf, nullptr, &ctx);
	CGLDestroyPixelFormat(pf);
	if (e != kCGLNoError || !ctx) {
		error = std::string("CGLCreateContext: ") + CGLErrorString(e);
		return nullptr;
	}
	return new CGLGLContext(ctx);
}

void *GLContext::getProc(const char *name) {
	// OpenGL.framework is linked: its functions are in the process
	return dlsym(RTLD_DEFAULT, name);
}

} // namespace Platform
