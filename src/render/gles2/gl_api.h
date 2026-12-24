// SPDX-License-Identifier: GPL-3.0-or-later
// The part of OpenGL ES 2.0 the GPU renderer uses, loaded at run time through the platform's
// GetProcAddress (SDL_GL_GetProcAddress, eglGetProcAddress, dlsym), so that no GL header or
// library is needed at build time. Everything here is also in desktop OpenGL 2.1 and 3.2 core
// (where the renderer also needs a vertex array object).
#ifndef RENDER_GLES2_GL_API_H
#define RENDER_GLES2_GL_API_H

#include <cstddef>
#include <cstdint>

#if defined(_WIN32)
#define GHG_GLAPI __stdcall
#else
#define GHG_GLAPI
#endif

namespace Render {
namespace GL {

typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef float GLfloat;
typedef char GLchar;
typedef unsigned char GLubyte;
typedef std::ptrdiff_t GLsizeiptr;
typedef std::ptrdiff_t GLintptr;

enum : GLenum {
	ZERO = 0,
	ONE = 1,
	TRIANGLES = 0x0004,
	DEPTH_BUFFER_BIT = 0x0100,
	LEQUAL = 0x0203,
	ALWAYS = 0x0207,
	SRC_COLOR = 0x0300,
	ONE_MINUS_SRC_COLOR = 0x0301,
	SRC_ALPHA = 0x0302,
	ONE_MINUS_SRC_ALPHA = 0x0303,
	DST_ALPHA = 0x0304,
	ONE_MINUS_DST_ALPHA = 0x0305,
	DST_COLOR = 0x0306,
	ONE_MINUS_DST_COLOR = 0x0307,
	OUT_OF_MEMORY = 0x0505,
	INVALID_FRAMEBUFFER_OPERATION = 0x0506,
	CONTEXT_LOST = 0x0507,      ///< GL 4.5, ES 3.2, KHR_robustness
	CULL_FACE = 0x0B44,
	DEPTH_TEST = 0x0B71,
	DITHER = 0x0BD0,
	BLEND = 0x0BE2,
	SCISSOR_TEST = 0x0C11,
	UNPACK_ALIGNMENT = 0x0CF5,
	PACK_ALIGNMENT = 0x0D05,
	MAX_TEXTURE_SIZE = 0x0D33,
	TEXTURE_2D = 0x0DE1,
	UNSIGNED_BYTE = 0x1401,
	FLOAT = 0x1406,
	RGB = 0x1907,
	RGBA = 0x1908,
	VENDOR = 0x1F00,
	RENDERER = 0x1F01,
	VERSION = 0x1F02,
	EXTENSIONS = 0x1F03,
	NEAREST = 0x2600,
	LINEAR = 0x2601,
	NEAREST_MIPMAP_NEAREST = 0x2700,
	LINEAR_MIPMAP_NEAREST = 0x2701,
	NEAREST_MIPMAP_LINEAR = 0x2702,
	LINEAR_MIPMAP_LINEAR = 0x2703,
	TEXTURE_MAG_FILTER = 0x2800,
	TEXTURE_MIN_FILTER = 0x2801,
	TEXTURE_WRAP_S = 0x2802,
	TEXTURE_WRAP_T = 0x2803,
	REPEAT = 0x2901,
	COLOR_BUFFER_BIT = 0x4000,
	RGBA8 = 0x8058,          ///< GL_RGBA8_OES (OES_rgb8_rgba8) on ES
	DEPTH_COMPONENT16 = 0x81A5,
	DEPTH_COMPONENT24 = 0x81A6, ///< GL_DEPTH_COMPONENT24_OES (OES_depth24) on ES
	NUM_EXTENSIONS = 0x821D,    ///< GL 3.0 / ES 3.0 (GetStringi)
	CLAMP_TO_EDGE = 0x812F,
	UNSIGNED_SHORT_5_6_5 = 0x8363,
	TEXTURE0 = 0x84C0,
	TEXTURE_MAX_ANISOTROPY = 0x84FE,     ///< EXT_texture_filter_anisotropic (core in GL 4.6)
	MAX_TEXTURE_MAX_ANISOTROPY = 0x84FF,
	ARRAY_BUFFER = 0x8892,
	STREAM_DRAW = 0x88E0,
	FRAGMENT_SHADER = 0x8B30,
	VERTEX_SHADER = 0x8B31,
	COMPILE_STATUS = 0x8B81,
	LINK_STATUS = 0x8B82,
	INFO_LOG_LENGTH = 0x8B84,
	IMPLEMENTATION_COLOR_READ_TYPE = 0x8B9A,
	IMPLEMENTATION_COLOR_READ_FORMAT = 0x8B9B,
	READ_FRAMEBUFFER = 0x8CA8,           ///< GL 3.0 / ES 3.0 (BlitFramebuffer)
	DRAW_FRAMEBUFFER = 0x8CA9,
	FRAMEBUFFER_COMPLETE = 0x8CD5,
	COLOR_ATTACHMENT0 = 0x8CE0,
	DEPTH_ATTACHMENT = 0x8D00,
	FRAMEBUFFER = 0x8D40,
	RENDERBUFFER = 0x8D41,
	MAX_SAMPLES = 0x8D57,                ///< also MAX_SAMPLES_EXT of EXT_multisampled_render_to_texture
	RGB565 = 0x8D62
};

/** The entry points, filled by load() */
struct Functions {
#define GHG_GL_FUNCTIONS(X) \
	X(void, ActiveTexture, (GLenum texture)) \
	X(void, AttachShader, (GLuint program, GLuint shader)) \
	X(void, BindAttribLocation, (GLuint program, GLuint index, const GLchar *name)) \
	X(void, BindBuffer, (GLenum target, GLuint buffer)) \
	X(void, BindFramebuffer, (GLenum target, GLuint framebuffer)) \
	X(void, BindRenderbuffer, (GLenum target, GLuint renderbuffer)) \
	X(void, BindTexture, (GLenum target, GLuint texture)) \
	X(void, BlendFunc, (GLenum sfactor, GLenum dfactor)) \
	X(void, BufferData, (GLenum target, GLsizeiptr size, const void *data, GLenum usage)) \
	X(GLenum, CheckFramebufferStatus, (GLenum target)) \
	X(void, Clear, (GLbitfield mask)) \
	X(void, ClearColor, (GLfloat r, GLfloat g, GLfloat b, GLfloat a)) \
	X(void, ColorMask, (GLboolean r, GLboolean g, GLboolean b, GLboolean a)) \
	X(void, CompileShader, (GLuint shader)) \
	X(GLuint, CreateProgram, (void)) \
	X(GLuint, CreateShader, (GLenum type)) \
	X(void, DeleteBuffers, (GLsizei n, const GLuint *buffers)) \
	X(void, DeleteFramebuffers, (GLsizei n, const GLuint *framebuffers)) \
	X(void, DeleteProgram, (GLuint program)) \
	X(void, DeleteRenderbuffers, (GLsizei n, const GLuint *renderbuffers)) \
	X(void, DeleteShader, (GLuint shader)) \
	X(void, DeleteTextures, (GLsizei n, const GLuint *textures)) \
	X(void, DepthFunc, (GLenum func)) \
	X(void, DepthMask, (GLboolean flag)) \
	X(void, Disable, (GLenum cap)) \
	X(void, DisableVertexAttribArray, (GLuint index)) \
	X(void, DrawArrays, (GLenum mode, GLint first, GLsizei count)) \
	X(void, Enable, (GLenum cap)) \
	X(void, EnableVertexAttribArray, (GLuint index)) \
	X(void, Finish, (void)) \
	X(void, FramebufferRenderbuffer, (GLenum target, GLenum attachment, GLenum rbtarget, GLuint renderbuffer)) \
	X(void, GenBuffers, (GLsizei n, GLuint *buffers)) \
	X(void, GenFramebuffers, (GLsizei n, GLuint *framebuffers)) \
	X(void, GenRenderbuffers, (GLsizei n, GLuint *renderbuffers)) \
	X(void, GenTextures, (GLsizei n, GLuint *textures)) \
	X(GLenum, GetError, (void)) \
	X(void, GetIntegerv, (GLenum pname, GLint *data)) \
	X(void, GetProgramInfoLog, (GLuint program, GLsizei size, GLsizei *length, GLchar *log)) \
	X(void, GetProgramiv, (GLuint program, GLenum pname, GLint *params)) \
	X(void, GetShaderInfoLog, (GLuint shader, GLsizei size, GLsizei *length, GLchar *log)) \
	X(void, GetShaderiv, (GLuint shader, GLenum pname, GLint *params)) \
	X(const GLubyte *, GetString, (GLenum name)) \
	X(GLint, GetUniformLocation, (GLuint program, const GLchar *name)) \
	X(void, LinkProgram, (GLuint program)) \
	X(void, PixelStorei, (GLenum pname, GLint param)) \
	X(void, ReadPixels, (GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void *pixels)) \
	X(void, RenderbufferStorage, (GLenum target, GLenum format, GLsizei w, GLsizei h)) \
	X(void, Scissor, (GLint x, GLint y, GLsizei w, GLsizei h)) \
	X(void, ShaderSource, (GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length)) \
	X(void, TexImage2D, (GLenum target, GLint level, GLint internalFormat, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const void *pixels)) \
	X(void, TexParameteri, (GLenum target, GLenum pname, GLint param)) \
	X(void, Uniform1f, (GLint location, GLfloat v0)) \
	X(void, Uniform1i, (GLint location, GLint v0)) \
	X(void, Uniform2fv, (GLint location, GLsizei count, const GLfloat *v)) \
	X(void, Uniform3fv, (GLint location, GLsizei count, const GLfloat *v)) \
	X(void, Uniform4fv, (GLint location, GLsizei count, const GLfloat *v)) \
	X(void, UniformMatrix3fv, (GLint location, GLsizei count, GLboolean transpose, const GLfloat *v)) \
	X(void, UseProgram, (GLuint program)) \
	X(void, VertexAttribPointer, (GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer)) \
	X(void, Viewport, (GLint x, GLint y, GLsizei w, GLsizei h))

#define GHG_GL_DECLARE(ret, name, args) ret(GHG_GLAPI *name) args = nullptr;
	GHG_GL_FUNCTIONS(GHG_GL_DECLARE)
#undef GHG_GL_DECLARE
	// Desktop core profiles only (no default vertex array object there)
	void(GHG_GLAPI *GenVertexArrays)(GLsizei n, GLuint *arrays) = nullptr;
	void(GHG_GLAPI *BindVertexArray)(GLuint array) = nullptr;
	void(GHG_GLAPI *DeleteVertexArrays)(GLsizei n, const GLuint *arrays) = nullptr;

	// Optional, for the antialiasing (docs/GRAPHICS.md): nullptr where the GL has no such name. Some
	// GetProcAddress implementations return an address for any name, so the device decides by the
	// version and the extensions whether it may call them.
	void(GHG_GLAPI *FramebufferTexture2D)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) = nullptr;
	/** GL 3.0, ES 3.0 */
	void(GHG_GLAPI *BlitFramebuffer)(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1,
	                                 GLbitfield mask, GLenum filter) = nullptr;
	void(GHG_GLAPI *RenderbufferStorageMultisample)(GLenum target, GLsizei samples, GLenum format, GLsizei w, GLsizei h) = nullptr;
	const GLubyte *(GHG_GLAPI *GetStringi)(GLenum name, GLuint index) = nullptr;
	/** EXT_multisampled_render_to_texture (ES): drawn multisampled, resolved when the tiles are written out */
	void(GHG_GLAPI *FramebufferTexture2DMultisampleEXT)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture,
	                                                    GLint level, GLsizei samples) = nullptr;
	void(GHG_GLAPI *RenderbufferStorageMultisampleEXT)(GLenum target, GLsizei samples, GLenum format, GLsizei w, GLsizei h) = nullptr;

	/**
	 * Resolves every entry point with @p getProc; false (and the name of the first missing one in
	 * @p missing) when one is not there. The optional ones are left nullptr when missing.
	 */
	bool load(void *(*getProc)(const char *name), bool core, const char *&missing);
};

} // namespace GL
} // namespace Render

#endif
