// SPDX-License-Identifier: GPL-3.0-or-later
// An OpenGL context for the GPU renderer of the 3D views (render/gles2), without a window of its
// own: it draws into a framebuffer object and reads the pixels back, so the presentation (SDL's
// renderer, or nothing on the null platform) does not change. Implemented with CGL on macOS
// (gl_context_cgl.cpp, also without SDL), with WebGL on a hidden canvas in a browser
// (gl_context_web.cpp) and with a hidden SDL window elsewhere (gl_context_sdl2.cpp). A port that
// presents with GL itself would hand over that context instead.
#ifndef PLATFORM_GL_CONTEXT_H
#define PLATFORM_GL_CONTEXT_H

#include <string>

namespace Platform {

class GLContext {
public:
	/** The GL the context speaks (the shaders depend on it) */
	enum Api {
		kApiES2,    ///< OpenGL ES 2.0
		kApiGL21,   ///< desktop OpenGL 2.1
		kApiGLCore  ///< desktop OpenGL 3.2 or newer, core profile
	};

	/** A new context, or nullptr with the reason in @p error */
	static GLContext *create(std::string &error);
	virtual ~GLContext() {}

	virtual Api api() const = 0;
	/** Makes the context current on this thread and remembers the one that was */
	virtual bool makeCurrent() = 0;
	/** The context that was current before makeCurrent() again */
	virtual void restore() = 0;
	/**
	 * The system took the context away (a browser does, when the GPU fails or it runs short of
	 * contexts) and says so without a wait for the GPU: nothing is drawn or read with it any more.
	 * Elsewhere makeCurrent() fails or the GL's own error tells (Render::GLES2Device::read()).
	 */
	virtual bool lost() { return false; }
	/**
	 * What runs the context beyond GL_RENDERER, where that hides it (a browser's unmasked renderer:
	 * "WebKit WebGL" says nothing), or empty
	 */
	virtual std::string hardware() const { return std::string(); }
	/** The address of a GL entry point (nullptr if there is none) */
	static void *getProc(const char *name);
};

} // namespace Platform

#endif
