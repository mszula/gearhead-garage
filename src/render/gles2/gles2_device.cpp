// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "core/perf.h"
#include "render/gles2/gl_api.h"
#include "render/gles2/gles2_device.h"
#include "render/mipmap.h"

namespace Render {

using namespace GL;

namespace {

/** A GetProcAddress result as a function pointer (memcpy: the cast is only conditionally supported) */
template<class F>
F procCast(void *p) {
	static_assert(sizeof(F) == sizeof(void *), "function and object pointers differ in size");
	F f;
	std::memcpy(&f, &p, sizeof f);
	return f;
}

} // namespace

bool GL::Functions::load(void *(*getProc)(const char *name), bool core, const char *&missing) {
	missing = nullptr;
#define GHG_GL_LOAD(ret, name, args) \
	name = procCast<decltype(name)>(getProc("gl" #name)); \
	if (!name && !missing) \
		missing = "gl" #name;
	GHG_GL_FUNCTIONS(GHG_GL_LOAD)
#undef GHG_GL_LOAD
	if (core) {
		GenVertexArrays = procCast<decltype(GenVertexArrays)>(getProc("glGenVertexArrays"));
		BindVertexArray = procCast<decltype(BindVertexArray)>(getProc("glBindVertexArray"));
		DeleteVertexArrays = procCast<decltype(DeleteVertexArrays)>(getProc("glDeleteVertexArrays"));
		if (!(GenVertexArrays && BindVertexArray && DeleteVertexArrays) && !missing)
			missing = "glGenVertexArrays";
	}
	// The optional ones (the device checks the version and the extensions before it uses them)
	FramebufferTexture2D = procCast<decltype(FramebufferTexture2D)>(getProc("glFramebufferTexture2D"));
	BlitFramebuffer = procCast<decltype(BlitFramebuffer)>(getProc("glBlitFramebuffer"));
	RenderbufferStorageMultisample = procCast<decltype(RenderbufferStorageMultisample)>(getProc("glRenderbufferStorageMultisample"));
	GetStringi = procCast<decltype(GetStringi)>(getProc("glGetStringi"));
	FramebufferTexture2DMultisampleEXT =
		procCast<decltype(FramebufferTexture2DMultisampleEXT)>(getProc("glFramebufferTexture2DMultisampleEXT"));
	RenderbufferStorageMultisampleEXT =
		procCast<decltype(RenderbufferStorageMultisampleEXT)>(getProc("glRenderbufferStorageMultisampleEXT"));
	return !missing;
}

namespace {

/** A vertex as the GPU gets it: clip space (y down the frame), texture coordinates, colour */
struct GpuVertex {
	float x, y, z, w;
	float u, v;
	float r, g, b, a;
};

/** lighting=enhanced: a GpuVertex and what its light needs (GLES2Device::LitVertex) */
struct LitGpuVertex {
	float x, y, z, w;
	float u, v;
	float r, g, b, a;
	float px, py, pz, nx, ny, nz, er, eg, eb, reflect, metal;
};

enum {
	kAttrPos = 0,
	kAttrUV = 1,
	kAttrColour = 2,
	kAttrObjPos = 3,   ///< the lit vertices only
	kAttrNormal = 4,
	kAttrEmit = 5,
	kAttrSurface = 6
};

enum : GLenum {
	kMaxRenderbufferSize = 0x84E8 ///< GL_MAX_RENDERBUFFER_SIZE
};

/** The GL state of a run of triangles */
struct DrawKey {
	GLuint texture = 0;          ///< 0: untextured
	int blendSrc = kOne, blendDst = kZero;
	bool depthTest = true, depthWrite = true;
	int lighting = -1;           ///< lit per pixel: the index of its light (and its vertices are LitGpuVertex)

	bool operator==(const DrawKey &o) const {
		return texture == o.texture && blendSrc == o.blendSrc && blendDst == o.blendDst && depthTest == o.depthTest &&
		       depthWrite == o.depthWrite && lighting == o.lighting;
	}
};

struct Rect {
	int left = 0, top = 0, right = 0, bottom = 0;
	bool operator==(const Rect &o) const { return left == o.left && top == o.top && right == o.right && bottom == o.bottom; }
	bool operator!=(const Rect &o) const { return !(*this == o); }
};

/** What read() replays: clears and runs of triangles, each with the viewport it was recorded in */
struct Command {
	enum Type { kClear, kDraw } type;
	Rect viewport;
	float colour[3];   ///< kClear, exactly what the frame stores
	DrawKey key;       ///< kDraw
	int first, count;  ///< kDraw, vertices
};

const char kVertexShader[] =
	"ATTRIBUTE vec4 aPos;\n"
	"ATTRIBUTE vec2 aUV;\n"
	"ATTRIBUTE vec4 aColour;\n"
	"VARYING vec2 vUV;\n"
	"VARYING vec4 vColourW;\n"
	"VARYING float vW;\n"
	"void main() {\n"
	"	gl_Position = aPos;\n"
	"	vUV = aUV;\n"
	// colour * w and w, both interpolated with perspective: their ratio is linear on the
	// screen, like the colours of the rasteriser (and the 1999 hardware)
	"	vColourW = aColour * aPos.w;\n"
	"	vW = aPos.w;\n"
	"}\n";

const char kFragmentShader[] =
	"uniform sampler2D uTexture;\n"
	"VARYING vec2 vUV;\n"
	"VARYING vec4 vColourW;\n"
	"VARYING float vW;\n"
	"void main() {\n"
	"	vec4 c = clamp(vColourW / vW, 0.0, 1.0);\n"
	"#ifdef TEXTURED\n"
	"	vec4 t = floor(TEXTURE2D(uTexture, vUV) * 255.0 + 0.01);\n"
	"#else\n"
	"	vec4 t = vec4(255.0);\n"
	"#endif\n"
	// 0..255 as (colour * texel) >> 16 of the rasteriser, its colour in 16.16 fixed point
	// (needs 24 bits of mantissa: without highp a little less exact)
	"#ifdef EXACT\n"
	"	vec4 s = floor(floor(c * 65536.0 + 0.03) * t / 65536.0);\n"
	"#else\n"
	"	vec4 s = floor(c * t + 0.01);\n"
	"#endif\n"
	// An RGB565 frame rounds: give it the truncated value exactly (only for unblended writes)
	"#ifdef QUANTISE\n"
	"	FRAG_COLOUR = vec4(floor(s.rgb / vec3(8.0, 4.0, 8.0)) / vec3(31.0, 63.0, 31.0), 1.0);\n"
	"#else\n"
	"	FRAG_COLOUR = s / 255.0;\n"
	"#endif\n"
	"}\n";

// antialiasing=ssaa: the 2x2 samples of a pixel into the frame. The texture coordinate is the
// corner the four samples share, so the bilinear filter gives their average; it is rounded to
// RGB565 like Render::downsample2x2 (an RGBA8 sample frame: truncated from 8 bits like the rest).
const char kResolveVertexShader[] =
	"ATTRIBUTE vec4 aPos;\n"
	"ATTRIBUTE vec2 aUV;\n"
	"VARYING vec2 vUV;\n"
	"void main() {\n"
	"	gl_Position = aPos;\n"
	"	vUV = aUV;\n"
	"}\n";

const char kResolveFragmentShader[] =
	"uniform sampler2D uTexture;\n"
	"VARYING vec2 vUV;\n"
	"void main() {\n"
	"	vec3 c = TEXTURE2D(uTexture, vUV).rgb;\n"
	"#ifdef SAMPLES565\n"
	"	FRAG_COLOUR = vec4(floor(c * vec3(31.0, 63.0, 31.0) + 0.5) / vec3(31.0, 63.0, 31.0), 1.0);\n"
	"#else\n"
	"	FRAG_COLOUR = vec4(floor(floor(c * 255.0 + 0.5) / vec3(8.0, 4.0, 8.0)) / vec3(31.0, 63.0, 31.0), 1.0);\n"
	"#endif\n"
	"}\n";

// lighting=enhanced: the original's light per pixel (diffuse), or its gloss layer per pixel with a
// highlight and a reflection of the workshop (GLOSS). Positions, normals and lights are in the
// mesh's own space, as the original lights its vertices.
const char kLitVertexShader[] =
	"ATTRIBUTE vec4 aPos;\n"
	"ATTRIBUTE vec2 aUV;\n"
	"ATTRIBUTE vec4 aColour;\n"
	"ATTRIBUTE vec3 aObjPos;\n"
	"ATTRIBUTE vec3 aNormal;\n"
	"ATTRIBUTE vec3 aEmit;\n"
	"ATTRIBUTE vec2 aSurface;\n"
	"VARYING vec2 vUV;\n"
	"VARYING vec4 vColour;\n"
	"VARYING vec3 vPos;\n"
	"VARYING vec3 vNormal;\n"
	"VARYING vec3 vEmit;\n"
	"VARYING vec2 vSurface;\n"
	"void main() {\n"
	"	gl_Position = aPos;\n"
	"	vUV = aUV;\n"
	"	vColour = aColour;\n"
	"	vPos = aObjPos;\n"
	"	vNormal = aNormal;\n"
	"	vEmit = aEmit;\n"
	"	vSurface = aSurface;\n"
	"}\n";

const char kLitFragmentShader[] =
	"uniform sampler2D uTexture;\n"
	"uniform float uLightCount;\n"
	"uniform vec4 uLightPos[2];\n"
	"uniform vec3 uLightColour[2];\n"
	"uniform vec2 uLightK[2];\n"
	"uniform vec3 uEye;\n"
	"uniform mat3 uToWorld;\n"
	"uniform vec3 uGlossLight;\n"
	"uniform vec3 uGloss;\n"
	"VARYING vec2 vUV;\n"
	"VARYING vec4 vColour;\n"
	"VARYING vec3 vPos;\n"
	"VARYING vec3 vNormal;\n"
	"VARYING vec3 vEmit;\n"
	"VARYING vec2 vSurface;\n"
	"#ifdef GLOSS\n"
	// The workshop around the car (world space, y up): a dark floor, the grey of the backdrop
	// behind the car, a lighter ceiling with two strip lights along the car
	"vec3 workshop(vec3 r) {\n"
	"	vec3 c = mix(vec3(0.07, 0.07, 0.08), vec3(0.30, 0.29, 0.30), smoothstep(-0.30, 0.05, r.y));\n"
	"	c = mix(c, vec3(0.45, 0.45, 0.47), smoothstep(0.30, 0.70, r.y));\n"
	"	float strips = smoothstep(0.72, 0.88, r.y) * (1.0 - smoothstep(0.06, 0.16, abs(abs(r.x) - 0.30)));\n"
	"	return c + vec3(0.8) * strips;\n"
	"}\n"
	"#endif\n"
	"void main() {\n"
	"#ifdef SHADOW\n"
	// The shadow under the car on the background (vColour): (1 - r^2)^2 darker by vSurface.x at
	// the centre, dithered (4x4 ordered, like 16-bit hardware of the time) to RGB565, so that the
	// gradient does not break into rings that change tint where red and blue step but green not
	"	float q = max(0.0, 1.0 - dot(vUV, vUV));\n"
	"	vec3 c = vColour.rgb * (1.0 - vSurface.x * q * q);\n"
	"	vec2 a = mod(floor(gl_FragCoord.xy), 4.0);\n"
	"	vec2 b = mod(a, 2.0), h = floor(a / 2.0);\n"
	"	float t = (4.0 * (2.0 * b.x + 3.0 * b.y - 4.0 * b.x * b.y) + 2.0 * h.x + 3.0 * h.y - 4.0 * h.x * h.y + 0.5) / 16.0;\n"
	"	FRAG_COLOUR = vec4(floor(c * vec3(31.0, 63.0, 31.0) + t) / vec3(31.0, 63.0, 31.0), 1.0);\n"
	"#else\n"
	"	vec3 n = normalize(vNormal);\n"
	"#ifdef GLOSS\n"
	"	vec3 l = normalize(uGlossLight - vPos);\n"
	"	vec3 v = normalize(uEye - vPos);\n"
	// The original's gloss (CarGloss_mesh, per vertex there): pow(N.L, 15) * 0.55, at most 0.99
	"	float g = min(pow(max(dot(n, l), 0.0), uGloss.x) * uGloss.y, uGloss.z);\n"
	// Shiny surfaces: a small sharp highlight of the same light and the workshop reflected, more
	// at grazing angles (Schlick's Fresnel term); metals tint it with their colour
	"	float shiny = step(0.001, vSurface.x);\n"
	"	float hl = pow(max(dot(n, normalize(l + v)), 0.0), 64.0) * (0.22 + 0.4 * vSurface.y);\n"
	"	float f = vSurface.x + (1.0 - vSurface.x) * pow(1.0 - max(dot(n, v), 0.0), 5.0);\n"
	"	vec3 env = workshop(normalize(uToWorld * reflect(-v, n))) * mix(vec3(1.0), vColour.rgb, vSurface.y) * f;\n"
	"	FRAG_COLOUR = vec4(vec3(g) + (vec3(hl) + env) * shiny, 1.0);\n"
	"#else\n"
	// The original's light (Light_evaluate): the vertex colour and the ambient, then each light:
	// directional N.D, point (k1 / |L| - k2) N.L, nothing where negative; at most 1
	"	vec3 lit = vEmit;\n"
	"	for (int i = 0; i < 2; i++) {\n"
	"		if (float(i) < uLightCount) {\n"
	"			if (uLightPos[i].w > 0.5) {\n"
	"				vec3 L = uLightPos[i].xyz - vPos;\n"
	"				float d = dot(n, L);\n"
	"				float len = length(L);\n"
	"				float f = len > 0.0 ? (uLightK[i].x / len - uLightK[i].y) * d : 0.0;\n"
	"				if (d >= 0.0 && f >= 0.0)\n"
	"					lit += uLightColour[i] * f;\n"
	"			} else {\n"
	"				float d = dot(n, uLightPos[i].xyz);\n"
	"				if (d >= 0.0)\n"
	"					lit += uLightColour[i] * d;\n"
	"			}\n"
	"		}\n"
	"	}\n"
	"	vec4 c = vec4(min(lit, vec3(1.0)) * vColour.rgb, vColour.a);\n"
	"#ifdef TEXTURED\n"
	"	c *= TEXTURE2D(uTexture, vUV);\n"
	"#endif\n"
	"#ifdef QUANTISE\n"
	// Truncated to RGB565 as the rasteriser stores its colours
	"	FRAG_COLOUR = vec4(floor(floor(clamp(c.rgb, 0.0, 1.0) * 255.0 + 0.01) / vec3(8.0, 4.0, 8.0)) / vec3(31.0, 63.0, 31.0), 1.0);\n"
	"#else\n"
	"	FRAG_COLOUR = c;\n"
	"#endif\n"
	"#endif\n"
	"#endif\n"
	"}\n";

GLenum blendFactor(int f) {
	switch (f) {
	case kZero: return ZERO;
	case kOne: return ONE;
	case kSrcColor: return SRC_COLOR;
	case kInvSrcColor: return ONE_MINUS_SRC_COLOR;
	case kSrcAlpha: return SRC_ALPHA;
	case kInvSrcAlpha: return ONE_MINUS_SRC_ALPHA;
	case kDstColor: return DST_COLOR;
	case kInvDstColor: return ONE_MINUS_DST_COLOR;
	case kDstAlpha: return ONE;   // the RGB565 frame has no alpha: 1, as in the rasteriser
	case kInvDstAlpha: return ZERO;
	default: return ONE;
	}
}

inline float clamp01(float v) {
	return v > 0.0f ? (v < 1.0f ? v : 1.0f) : 0.0f;
}

bool hasExtension(const char *list, const char *name) {
	if (!list)
		return false;
	const std::size_t n = std::strlen(name);
	for (const char *p = std::strstr(list, name); p; p = std::strstr(p + 1, name))
		if ((p == list || p[-1] == ' ') && (p[n] == ' ' || p[n] == 0))
			return true;
	return false;
}

/**
 * Sutherland-Hodgman against the view volume, exactly as Rasterizer::drawTriangle clips: the
 * triangle in buf[0][0..2], the polygon out in buf[cur][0..n) (n < 3: nothing left). V starts with
 * x, y, z, w and is N floats, all of them linear in clip space.
 */
template<class V, int N>
int clipToVolume(V (&buf)[2][12], int &cur) {
	static_assert(sizeof(V) == N * sizeof(float), "a vertex is N floats");
	auto outcode = [](const V &v) {
		return (v.w + v.x < 0.0f) | (v.w - v.x < 0.0f) << 1 | (v.w + v.y < 0.0f) << 2 | (v.w - v.y < 0.0f) << 3 |
		       (v.z < 0.0f) << 4 | (v.w - v.z < 0.0f) << 5;
	};
	cur = 0;
	const int oa = outcode(buf[0][0]), ob = outcode(buf[0][1]), oc = outcode(buf[0][2]);
	if (oa & ob & oc)
		return 0;
	int n = 3;
	for (int plane = 0; plane < 6 && n >= 3 && (oa | ob | oc); plane++) {
		auto dist = [plane](const V &v) {
			switch (plane) {
			case 0: return v.w + v.x;
			case 1: return v.w - v.x;
			case 2: return v.w + v.y;
			case 3: return v.w - v.y;
			case 4: return v.z;
			default: return v.w - v.z;
			}
		};
		bool allIn = true;
		for (int i = 0; i < n && allIn; i++)
			allIn = dist(buf[cur][i]) >= 0.0f;
		if (allIn)
			continue;
		const V *in = buf[cur];
		V *out = buf[cur ^ 1];
		int k = 0;
		for (int i = 0; i < n; i++) {
			const V &p = in[i], &q = in[(i + 1) % n];
			const float dp = dist(p), dq = dist(q);
			if (dp >= 0.0f)
				out[k++] = p;
			if ((dp >= 0.0f) != (dq >= 0.0f) && k < 12) {
				const float t = dp / (dp - dq);
				const float *pf = &p.x, *qf = &q.x;
				float *rf = &out[k].x;
				for (int j = 0; j < N; j++)
					rf[j] = pf[j] + (qf[j] - pf[j]) * t;
				k++;
			}
		}
		n = k;
		cur ^= 1;
	}
	return n;
}

/** major * 10 + minor of a GL_VERSION string ("4.1 Metal - 83.1", "OpenGL ES 3.2 v1.r26p0") */
int parseVersion(const char *v) {
	if (!v)
		return 0;
	while (*v && (*v < '0' || *v > '9'))
		v++;
	const int major = std::atoi(v);
	while (*v >= '0' && *v <= '9')
		v++;
	const int minor = *v == '.' ? std::atoi(v + 1) : 0;
	return major * 10 + std::min(minor, 9);
}

} // namespace

class GLES2Device::Impl {
public:
	Impl(int w, int h) : w(w), h(h) {}

	bool init(void *(*getProc)(const char *), Api api);
	void record(const Command &c);
	GLuint texture(const Texture &t);
	void execute();
	void release();

	int w, h;
	Functions gl;
	Api api = kApiES2;
	std::string error, info;
	std::string aaNote, filterNote, lightingNote; ///< what the GL cannot do of each option
	bool webgl = false;
	GLuint fbo = 0, colourRb = 0, depthRb = 0, vbo = 0, vao = 0;
	GLuint programs[4] = {}; ///< bit 0 textured, bit 1 quantised
	bool frame565 = false;   ///< an RGB565 frame (else RGBA8, converted when read)
	bool read565 = false;    ///< glReadPixels gives RGB565 directly
	bool depth24 = false;
	int version = 0;         ///< of the GL, major * 10 + minor
	const char *extensions = nullptr; ///< the extension string (not in core profiles)

	// Antialiasing and texture filter: asked for, and in use
	Antialiasing aaWanted = kAAOff, aa = kAAOff;
	TextureFilter filterWanted = kFilterOriginal, filter = kFilterOriginal;
	bool lightingWanted = false;

	// lighting=enhanced: the programs (bit 0 textured, bit 1 quantised; the gloss layer), their
	// uniforms, the lit vertices and the lights of the view
	struct LitProgram {
		GLuint program = 0;
		GLint lightCount = -1, lightPos = -1, lightColour = -1, lightK = -1, eye = -1, toWorld = -1, glossLight = -1, gloss = -1;
		int uploaded = -1; ///< the index of the light its uniforms hold
	};
	LitProgram litPrograms[4], glossProgram, shadowProgram;
	GLuint litVbo = 0;
	std::vector<LitGpuVertex> litVertices;
	std::vector<Lighting> lightings;
	int ss = 1;              ///< samples a pixel in each direction of the target (supersampling)
	GLuint ssFbo = 0, ssTex = 0, ssDepth = 0; ///< supersampling: the 2x frame (colour a texture)
	GLuint msFbo = 0, msColour = 0, msDepth = 0; ///< MSAA: multisampled renderbuffers, resolved by a blit
	GLuint msrttFbo = 0, msrttTex = 0;        ///< MSAA by EXT_multisampled_render_to_texture (read directly)
	int samples = 0;
	bool target565 = false;  ///< the target drawn into is RGB565 (the quantising shaders)
	GLuint resolveProgram = 0;
	int maxAniso = 0;        ///< anisotropic filtering: the degree used (0: none)

	// Recording
	Rect viewport;
	float d = 1.0f, aspect = 1.0f, q = 1.0f;
	std::vector<GpuVertex> vertices;
	std::vector<Command> commands;
	std::vector<std::uint8_t> readBuffer;
	std::uint64_t executions = 0; ///< execute() calls that drew something

	// Textures, by Texture::id
	struct Tex {
		GLuint name = 0;
		std::uint32_t version = 0;
		int size = 0;
		bool mips = false;            ///< levels 1.. uploaded
		GLint minFilter = -1, magFilter = -1, wrapS = -1, wrapT = -1;
		int aniso = 1;
		std::uint64_t lastUse = 0;
		std::uint64_t usedAt = ~0ull; ///< the executions count when a recorded triangle last used it
	};
	std::unordered_map<std::uint64_t, Tex> textures;
	std::uint64_t reads = 0;

	// What the GL state is now (execute() changes only what differs)
	struct {
		Rect viewport;
		bool valid = false;
		DrawKey key;
		GLuint program = 0;
		bool lit = false; ///< the vertex attributes point into litVbo
	} cur;

	/** The framebuffer object the views are drawn into, and the one read back */
	GLuint target() const { return ssFbo ? ssFbo : (msFbo ? msFbo : (msrttFbo ? msrttFbo : fbo)); }
	GLuint readFbo() const { return msrttFbo ? msrttFbo : fbo; }

	GLuint compile(GLenum type, const std::string &src);
	GLuint link(const char *vertexSource, const char *fragmentSource, const std::string &defines);
	void apply(const DrawKey &k);
	void applyViewport(const Rect &r);
	void clearErrors();
	bool hasExt(const char *name) const;
	bool makeSupersampleTarget(std::string &why);
	bool makeMultisampleTarget(std::string &why);
	bool makeMsrttTarget(std::string &why);
	void clearTarget(GLuint framebuffer, int width, int height);
	/** Deletes the antialiasing's framebuffer objects (none: drawn into the frame) */
	void dropTargets();
	bool linkLit(LitProgram &p, const std::string &defines);
	/** The vertex attributes of the plain or the lit vertices */
	void useLayout(bool lit);
	void upload(LitProgram &p, int lighting);
	void resolveSupersample(int left, int top, int right, int bottom);
	void resolveMultisample(int left, int top, int right, int bottom);
};

GLuint GLES2Device::Impl::compile(GLenum type, const std::string &src) {
	const GLuint s = gl.CreateShader(type);
	const GLchar *text = src.c_str();
	gl.ShaderSource(s, 1, &text, nullptr);
	gl.CompileShader(s);
	GLint ok = 0;
	gl.GetShaderiv(s, COMPILE_STATUS, &ok);
	if (!ok) {
		GLint len = 0;
		gl.GetShaderiv(s, INFO_LOG_LENGTH, &len);
		std::string log(std::max(len, 1), '\0');
		gl.GetShaderInfoLog(s, len, nullptr, &log[0]);
		error = std::string(type == VERTEX_SHADER ? "vertex" : "fragment") + " shader: " + log.c_str();
		gl.DeleteShader(s);
		return 0;
	}
	return s;
}

GLuint GLES2Device::Impl::link(const char *vertexSource, const char *fragmentSource, const std::string &defines) {
	// GLSL ES 1.00 in the source; a few macros make it GLSL 1.20 or 1.50 for desktop GL
	std::string vsHead, fsHead;
	switch (api) {
	case kApiES2:
		vsHead = "#version 100\n#define ATTRIBUTE attribute\n#define VARYING varying\n";
		fsHead = "#version 100\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#define EXACT 1\n#else\nprecision mediump float;\n#endif\n"
		         "#define VARYING varying\n#define TEXTURE2D texture2D\n#define FRAG_COLOUR gl_FragColor\n";
		break;
	case kApiGL21:
		vsHead = "#version 120\n#define ATTRIBUTE attribute\n#define VARYING varying\n";
		fsHead = "#version 120\n#define EXACT 1\n#define VARYING varying\n#define TEXTURE2D texture2D\n#define FRAG_COLOUR gl_FragColor\n";
		break;
	case kApiGLCore:
		vsHead = "#version 150\n#define ATTRIBUTE in\n#define VARYING out\n";
		fsHead = "#version 150\n#define EXACT 1\n#define VARYING in\n#define TEXTURE2D texture\nout vec4 fragColour;\n#define FRAG_COLOUR fragColour\n";
		break;
	}
	fsHead += defines;
	const GLuint vs = compile(VERTEX_SHADER, vsHead + vertexSource);
	const GLuint fs = vs ? compile(FRAGMENT_SHADER, fsHead + fragmentSource) : 0;
	if (!fs) {
		if (vs)
			gl.DeleteShader(vs);
		return 0;
	}
	const GLuint p = gl.CreateProgram();
	gl.AttachShader(p, vs);
	gl.AttachShader(p, fs);
	gl.BindAttribLocation(p, kAttrPos, "aPos");
	gl.BindAttribLocation(p, kAttrUV, "aUV");
	gl.BindAttribLocation(p, kAttrColour, "aColour");
	if (vertexSource == kLitVertexShader) {
		gl.BindAttribLocation(p, kAttrObjPos, "aObjPos");
		gl.BindAttribLocation(p, kAttrNormal, "aNormal");
		gl.BindAttribLocation(p, kAttrEmit, "aEmit");
		gl.BindAttribLocation(p, kAttrSurface, "aSurface");
	}
	gl.LinkProgram(p);
	gl.DeleteShader(vs);
	gl.DeleteShader(fs);
	GLint ok = 0;
	gl.GetProgramiv(p, LINK_STATUS, &ok);
	if (!ok) {
		GLint len = 0;
		gl.GetProgramiv(p, INFO_LOG_LENGTH, &len);
		std::string log(std::max(len, 1), '\0');
		gl.GetProgramInfoLog(p, len, nullptr, &log[0]);
		error = std::string("program: ") + log.c_str();
		gl.DeleteProgram(p);
		return 0;
	}
	gl.UseProgram(p);
	gl.Uniform1i(gl.GetUniformLocation(p, "uTexture"), 0);
	return p;
}

bool GLES2Device::Impl::linkLit(LitProgram &p, const std::string &defines) {
	p = LitProgram();
	p.program = link(kLitVertexShader, kLitFragmentShader, defines);
	if (!p.program)
		return false;
	p.lightCount = gl.GetUniformLocation(p.program, "uLightCount");
	p.lightPos = gl.GetUniformLocation(p.program, "uLightPos");
	p.lightColour = gl.GetUniformLocation(p.program, "uLightColour");
	p.lightK = gl.GetUniformLocation(p.program, "uLightK");
	p.eye = gl.GetUniformLocation(p.program, "uEye");
	p.toWorld = gl.GetUniformLocation(p.program, "uToWorld");
	p.glossLight = gl.GetUniformLocation(p.program, "uGlossLight");
	p.gloss = gl.GetUniformLocation(p.program, "uGloss");
	return true;
}

void GLES2Device::Impl::upload(LitProgram &p, int lighting) {
	if (p.uploaded == lighting)
		return;
	const Lighting &l = lightings[lighting];
	gl.Uniform1f(p.lightCount, (GLfloat)l.lights);
	gl.Uniform4fv(p.lightPos, 2, &l.lightPos[0][0]);
	gl.Uniform3fv(p.lightColour, 2, &l.lightColour[0][0]);
	gl.Uniform2fv(p.lightK, 2, &l.lightK[0][0]);
	gl.Uniform3fv(p.eye, 1, l.eye);
	gl.UniformMatrix3fv(p.toWorld, 1, 0, l.toWorld);
	gl.Uniform3fv(p.glossLight, 1, l.glossLight);
	gl.Uniform3fv(p.gloss, 1, l.glossParams);
	p.uploaded = lighting;
}

void GLES2Device::Impl::useLayout(bool lit) {
	if (cur.lit == lit)
		return;
	cur.lit = lit;
	// The first three attributes are alike in both kinds of vertices; the lit ones add four
	const GLsizei stride = lit ? (GLsizei)sizeof(LitGpuVertex) : (GLsizei)sizeof(GpuVertex);
	gl.BindBuffer(ARRAY_BUFFER, lit ? litVbo : vbo);
	gl.VertexAttribPointer(kAttrPos, 4, FLOAT, 0, stride, (const void *)offsetof(GpuVertex, x));
	gl.VertexAttribPointer(kAttrUV, 2, FLOAT, 0, stride, (const void *)offsetof(GpuVertex, u));
	gl.VertexAttribPointer(kAttrColour, 4, FLOAT, 0, stride, (const void *)offsetof(GpuVertex, r));
	const GLuint extra[4] = { kAttrObjPos, kAttrNormal, kAttrEmit, kAttrSurface };
	if (lit) {
		gl.VertexAttribPointer(kAttrObjPos, 3, FLOAT, 0, stride, (const void *)offsetof(LitGpuVertex, px));
		gl.VertexAttribPointer(kAttrNormal, 3, FLOAT, 0, stride, (const void *)offsetof(LitGpuVertex, nx));
		gl.VertexAttribPointer(kAttrEmit, 3, FLOAT, 0, stride, (const void *)offsetof(LitGpuVertex, er));
		gl.VertexAttribPointer(kAttrSurface, 2, FLOAT, 0, stride, (const void *)offsetof(LitGpuVertex, reflect));
		for (GLuint a : extra)
			gl.EnableVertexAttribArray(a);
	} else {
		for (GLuint a : extra)
			gl.DisableVertexAttribArray(a);
	}
}

void GLES2Device::Impl::clearErrors() {
	for (int k = 0; k < 16 && gl.GetError() != 0; k++) {
	}
}

bool GLES2Device::Impl::hasExt(const char *name) const {
	if (api != kApiGLCore)
		return hasExtension(extensions, name);
	// Core profiles list them one by one
	if (!gl.GetStringi)
		return false;
	GLint n = 0;
	gl.GetIntegerv(NUM_EXTENSIONS, &n);
	for (GLint i = 0; i < n; i++) {
		const char *e = (const char *)gl.GetStringi(EXTENSIONS, (GLuint)i);
		if (e && std::strcmp(e, name) == 0)
			return true;
	}
	return false;
}

void GLES2Device::Impl::clearTarget(GLuint framebuffer, int width, int height) {
	// Black and far, alpha 1, like the frame when it is made
	gl.BindFramebuffer(FRAMEBUFFER, framebuffer);
	gl.Viewport(0, 0, width, height);
	gl.Scissor(0, 0, width, height);
	gl.ColorMask(1, 1, 1, 1);
	gl.ClearColor(0, 0, 0, 1);
	gl.DepthMask(1);
	gl.Clear(COLOR_BUFFER_BIT | DEPTH_BUFFER_BIT);
	gl.ColorMask(1, 1, 1, 0);
}

bool GLES2Device::Impl::makeSupersampleTarget(std::string &why) {
	const bool es = api == kApiES2;
	const int sw = w * 2, sh = h * 2;
	if (!gl.FramebufferTexture2D) {
		why = "no glFramebufferTexture2D";
		return false;
	}
	GLint maxTex = 0, maxRb = 0;
	gl.GetIntegerv(MAX_TEXTURE_SIZE, &maxTex);
	gl.GetIntegerv(kMaxRenderbufferSize, &maxRb);
	if (maxTex < std::max(sw, sh) || maxRb < std::max(sw, sh)) {
		why = "the GPU cannot draw " + std::to_string(sw) + "x" + std::to_string(sh) + " pixels";
		return false;
	}
	clearErrors();
	gl.GenFramebuffers(1, &ssFbo);
	gl.BindFramebuffer(FRAMEBUFFER, ssFbo);
	gl.GenRenderbuffers(1, &ssDepth);
	gl.BindRenderbuffer(RENDERBUFFER, ssDepth);
	gl.RenderbufferStorage(RENDERBUFFER, depth24 ? DEPTH_COMPONENT24 : DEPTH_COMPONENT16, sw, sh);
	gl.FramebufferRenderbuffer(FRAMEBUFFER, DEPTH_ATTACHMENT, RENDERBUFFER, ssDepth);
	gl.GenTextures(1, &ssTex);
	gl.BindTexture(TEXTURE_2D, ssTex);
	gl.TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, LINEAR);
	gl.TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, LINEAR);
	gl.TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, CLAMP_TO_EDGE);
	gl.TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, CLAMP_TO_EDGE);
	// RGB565 samples like the frame (the blends round alike), else RGBA8
	bool complete = false;
	for (int i = 0; i < 2 && !complete; i++) {
		clearErrors();
		if (i == 0)
			gl.TexImage2D(TEXTURE_2D, 0, (GLint)(es ? RGB : RGB565), sw, sh, 0, RGB, UNSIGNED_SHORT_5_6_5, nullptr);
		else
			gl.TexImage2D(TEXTURE_2D, 0, (GLint)(es ? RGBA : RGBA8), sw, sh, 0, RGBA, UNSIGNED_BYTE, nullptr);
		gl.FramebufferTexture2D(FRAMEBUFFER, COLOR_ATTACHMENT0, TEXTURE_2D, ssTex, 0);
		complete = gl.GetError() == 0 && gl.CheckFramebufferStatus(FRAMEBUFFER) == FRAMEBUFFER_COMPLETE;
		target565 = i == 0;
	}
	if (!complete) {
		why = "no framebuffer object with a " + std::to_string(sw) + "x" + std::to_string(sh) + " texture";
		return false;
	}
	resolveProgram = link(kResolveVertexShader, kResolveFragmentShader, target565 ? "#define SAMPLES565 1\n" : "");
	if (!resolveProgram) {
		why = error;
		error.clear();
		return false;
	}
	clearTarget(ssFbo, sw, sh);
	ss = 2;
	return true;
}

bool GLES2Device::Impl::makeMultisampleTarget(std::string &why) {
	const bool es = api == kApiES2;
	// Multisampled renderbuffers and the blit that resolves them: GL 3.0, ES 3.0 (ARB_framebuffer_object on 2.1)
	const bool has = es ? version >= 30 : (api == kApiGLCore || version >= 30 || hasExt("GL_ARB_framebuffer_object"));
	if (!has || !gl.BlitFramebuffer || !gl.RenderbufferStorageMultisample) {
		why = es ? "multisampling needs OpenGL ES 3.0 or EXT_multisampled_render_to_texture" : "multisampling needs OpenGL 3.0";
		return false;
	}
	GLint maxSamples = 0;
	gl.GetIntegerv(MAX_SAMPLES, &maxSamples);
	if (maxSamples < 2) {
		why = "the GL has no multisampling (GL_MAX_SAMPLES " + std::to_string(maxSamples) + ")";
		return false;
	}
	samples = std::min(4, (int)maxSamples);
	clearErrors();
	gl.GenFramebuffers(1, &msFbo);
	gl.BindFramebuffer(FRAMEBUFFER, msFbo);
	gl.GenRenderbuffers(1, &msDepth);
	gl.BindRenderbuffer(RENDERBUFFER, msDepth);
	gl.RenderbufferStorageMultisample(RENDERBUFFER, samples, depth24 ? DEPTH_COMPONENT24 : DEPTH_COMPONENT16, w, h);
	gl.FramebufferRenderbuffer(FRAMEBUFFER, DEPTH_ATTACHMENT, RENDERBUFFER, msDepth);
	gl.GenRenderbuffers(1, &msColour);
	gl.BindRenderbuffer(RENDERBUFFER, msColour);
	// The frame's format (ES resolves only into the same one); desktop GL converts, so RGBA8 is a second choice
	const GLenum formats[2] = { frame565 ? RGB565 : RGBA8, RGBA8 };
	const int tries = frame565 && !es ? 2 : 1;
	bool complete = false;
	for (int i = 0; i < tries && !complete; i++) {
		clearErrors();
		gl.RenderbufferStorageMultisample(RENDERBUFFER, samples, formats[i], w, h);
		gl.FramebufferRenderbuffer(FRAMEBUFFER, COLOR_ATTACHMENT0, RENDERBUFFER, msColour);
		complete = gl.GetError() == 0 && gl.CheckFramebufferStatus(FRAMEBUFFER) == FRAMEBUFFER_COMPLETE;
		target565 = formats[i] == RGB565;
	}
	if (!complete) {
		why = "no multisampled framebuffer object";
		return false;
	}
	clearTarget(msFbo, w, h);
	return true;
}

bool GLES2Device::Impl::makeMsrttTarget(std::string &why) {
	// EXT_multisampled_render_to_texture: the tile memory holds the samples, the texture gets the
	// resolved pixels when the tiles are written out (Mali, Adreno, PowerVR; ES only). Not tried on
	// desktop GL, which has no such extension.
	if (api != kApiES2 || !hasExt("GL_EXT_multisampled_render_to_texture") || !gl.FramebufferTexture2DMultisampleEXT ||
	    !gl.RenderbufferStorageMultisampleEXT) {
		why = "no EXT_multisampled_render_to_texture";
		return false;
	}
	GLint maxSamples = 0;
	gl.GetIntegerv(MAX_SAMPLES, &maxSamples);
	if (maxSamples < 2) {
		why = "EXT_multisampled_render_to_texture without samples";
		return false;
	}
	samples = std::min(4, (int)maxSamples);
	clearErrors();
	gl.GenFramebuffers(1, &msrttFbo);
	gl.BindFramebuffer(FRAMEBUFFER, msrttFbo);
	gl.GenRenderbuffers(1, &msDepth);
	gl.BindRenderbuffer(RENDERBUFFER, msDepth);
	gl.RenderbufferStorageMultisampleEXT(RENDERBUFFER, samples, depth24 ? DEPTH_COMPONENT24 : DEPTH_COMPONENT16, w, h);
	gl.FramebufferRenderbuffer(FRAMEBUFFER, DEPTH_ATTACHMENT, RENDERBUFFER, msDepth);
	gl.GenTextures(1, &msrttTex);
	gl.BindTexture(TEXTURE_2D, msrttTex);
	gl.TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, NEAREST);
	gl.TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, NEAREST);
	gl.TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, CLAMP_TO_EDGE);
	gl.TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, CLAMP_TO_EDGE);
	bool complete = false;
	for (int i = 0; i < 2 && !complete; i++) {
		clearErrors();
		if (i == 0)
			gl.TexImage2D(TEXTURE_2D, 0, (GLint)RGB, w, h, 0, RGB, UNSIGNED_SHORT_5_6_5, nullptr);
		else
			gl.TexImage2D(TEXTURE_2D, 0, (GLint)RGBA, w, h, 0, RGBA, UNSIGNED_BYTE, nullptr);
		gl.FramebufferTexture2DMultisampleEXT(FRAMEBUFFER, COLOR_ATTACHMENT0, TEXTURE_2D, msrttTex, 0, samples);
		complete = gl.GetError() == 0 && gl.CheckFramebufferStatus(FRAMEBUFFER) == FRAMEBUFFER_COMPLETE;
		target565 = i == 0;
	}
	if (!complete) {
		why = "no multisampled framebuffer object (EXT_multisampled_render_to_texture)";
		return false;
	}
	// It is read back directly: its own read format
	GLint fmt = 0, type = 0;
	gl.GetIntegerv(IMPLEMENTATION_COLOR_READ_FORMAT, &fmt);
	gl.GetIntegerv(IMPLEMENTATION_COLOR_READ_TYPE, &type);
	read565 = target565 && fmt == (GLint)RGB && type == (GLint)UNSIGNED_SHORT_5_6_5;
	clearTarget(msrttFbo, w, h);
	return true;
}

bool GLES2Device::Impl::init(void *(*getProc)(const char *), Api a) {
	api = a;
	const char *missing = nullptr;
	if (!gl.load(getProc, api == kApiGLCore, missing)) {
		error = std::string("no ") + missing;
		return false;
	}
	const char *versionString = (const char *)gl.GetString(VERSION);
	const char *renderer = (const char *)gl.GetString(RENDERER);
	if (!versionString) {
		error = "no current GL context";
		return false;
	}
	version = parseVersion(versionString);
	// The extension string (not in core profiles, which have everything needed)
	const char *ext = api == kApiGLCore ? nullptr : (const char *)gl.GetString(EXTENSIONS);
	extensions = ext;
	const bool es = api == kApiES2;

	// The frame: RGB565 like the page (and the rasteriser's buffer), else RGBA8 (ES: OES_rgb8_rgba8)
	gl.GenFramebuffers(1, &fbo);
	gl.BindFramebuffer(FRAMEBUFFER, fbo);
	gl.GenRenderbuffers(1, &colourRb);
	gl.GenRenderbuffers(1, &depthRb);
	// (OpenGL ES 3.0, WebGL 2 too, has them without the extensions of ES 2.0)
	depth24 = !es || version >= 30 || hasExtension(ext, "GL_OES_depth24");
	gl.BindRenderbuffer(RENDERBUFFER, depthRb);
	gl.RenderbufferStorage(RENDERBUFFER, depth24 ? DEPTH_COMPONENT24 : DEPTH_COMPONENT16, w, h);
	gl.FramebufferRenderbuffer(FRAMEBUFFER, DEPTH_ATTACHMENT, RENDERBUFFER, depthRb);
	// A browser the other way round: WebGL reads RGBA8 straight and RGB565 slowly (Chrome on ANGLE
	// converts it pixel by pixel: 4-6 ms a view against 1-1.7 ms on an M1, docs/WEB.md)
	webgl = std::strstr(versionString, "WebGL") != nullptr;
	const GLenum formats[2] = { webgl ? RGBA8 : RGB565, webgl ? RGB565 : RGBA8 };
	bool complete = false;
	for (int i = 0; i < 2 && !complete; i++) {
		if (formats[i] == RGBA8 && es && version < 30 && !hasExtension(ext, "GL_OES_rgb8_rgba8") && !hasExtension(ext, "GL_ARM_rgba8"))
			continue;
		clearErrors();
		gl.BindRenderbuffer(RENDERBUFFER, colourRb);
		gl.RenderbufferStorage(RENDERBUFFER, formats[i], w, h);
		gl.FramebufferRenderbuffer(FRAMEBUFFER, COLOR_ATTACHMENT0, RENDERBUFFER, colourRb);
		complete = gl.GetError() == 0 && gl.CheckFramebufferStatus(FRAMEBUFFER) == FRAMEBUFFER_COMPLETE;
		frame565 = formats[i] == RGB565;
	}
	if (!complete) {
		error = "no RGB565 or RGBA8 framebuffer object";
		return false;
	}
	// ES reads RGBA8888 always, RGB565 only where the implementation says so; desktop GL reads anything
	read565 = false;
	if (frame565) {
		GLint fmt = 0, type = 0;
		if (es) {
			gl.GetIntegerv(IMPLEMENTATION_COLOR_READ_FORMAT, &fmt);
			gl.GetIntegerv(IMPLEMENTATION_COLOR_READ_TYPE, &type);
		}
		read565 = !es || (fmt == (GLint)RGB && type == (GLint)UNSIGNED_SHORT_5_6_5);
	}

	// Antialiasing: MSAA where the GL has it (else supersampling), supersampling (else none)
	target565 = frame565;
	aa = kAAOff;
	Antialiasing want = aaWanted;
	if (want == kAAMultisample) {
		std::string why, why2;
		if (makeMsrttTarget(why)) {
			aa = kAAMultisample;
		} else {
			dropTargets();
			if (makeMultisampleTarget(why2)) {
				aa = kAAMultisample;
			} else {
				dropTargets();
				aaNote = "4x MSAA: " + (es && hasExt("GL_EXT_multisampled_render_to_texture") ? why : why2) + "; 2x2 supersampling instead";
				want = kAASupersample;
			}
		}
	}
	if (want == kAASupersample) {
		std::string why;
		if (makeSupersampleTarget(why)) {
			aa = kAASupersample;
		} else {
			dropTargets();
			aaNote += std::string(aaNote.empty() ? "" : "; ") + "2x2 supersampling: " + why + "; no antialiasing";
		}
	}

	for (int i = 0; i < 4; i++) {
		// The quantised programs only for an RGB565 target (an RGBA8 one is truncated when read)
		if ((i & 2) && !target565) {
			programs[i] = programs[i & 1];
			continue;
		}
		programs[i] = link(kVertexShader, kFragmentShader,
		                   std::string(i & 1 ? "#define TEXTURED 1\n" : "") + (i & 2 ? "#define QUANTISE 1\n" : ""));
		if (!programs[i])
			return false;
	}

	// lighting=enhanced: the programs of drawLitTriangle() (without them: the original lighting)
	if (lightingWanted) {
		bool ok = true;
		for (int i = 0; i < 4 && ok; i++) {
			if ((i & 2) && !target565) {
				litPrograms[i] = litPrograms[i & 1];
				continue;
			}
			ok = linkLit(litPrograms[i], std::string(i & 1 ? "#define TEXTURED 1\n" : "") + (i & 2 ? "#define QUANTISE 1\n" : ""));
		}
		ok = ok && linkLit(glossProgram, "#define GLOSS 1\n") && linkLit(shadowProgram, "#define SHADOW 1\n");
		if (ok) {
			gl.GenBuffers(1, &litVbo);
		} else {
			lightingNote = "per-pixel lighting: " + error + "; the original lighting";
			error.clear();
			for (int i = 0; i < 4; i++)
				if (litPrograms[i].program && (i < 2 || litPrograms[i].program != litPrograms[i & 1].program))
					gl.DeleteProgram(litPrograms[i].program);
			if (glossProgram.program)
				gl.DeleteProgram(glossProgram.program);
			if (shadowProgram.program)
				gl.DeleteProgram(shadowProgram.program);
			for (LitProgram &p : litPrograms)
				p = LitProgram();
			glossProgram = shadowProgram = LitProgram();
		}
	}

	// Texture filter: mipmaps (trilinear) everywhere; anisotropic where the extension is
	filter = filterWanted;
	maxAniso = 0;
	if (filterWanted == kFilterAnisotropic) {
		if (hasExt("GL_EXT_texture_filter_anisotropic") || hasExt("GL_ARB_texture_filter_anisotropic") || (!es && version >= 46)) {
			GLint m = 0;
			gl.GetIntegerv(MAX_TEXTURE_MAX_ANISOTROPY, &m);
			maxAniso = std::min(16, (int)m);
		}
		if (maxAniso < 2) {
			maxAniso = 0;
			filter = kFilterTrilinear;
			filterNote = "no anisotropic filtering (EXT_texture_filter_anisotropic): trilinear";
		}
	}

	gl.BindFramebuffer(FRAMEBUFFER, fbo);
	gl.GenBuffers(1, &vbo);
	if (api == kApiGLCore) {
		gl.GenVertexArrays(1, &vao);
		gl.BindVertexArray(vao);
	}
	gl.BindBuffer(ARRAY_BUFFER, vbo);
	gl.EnableVertexAttribArray(kAttrPos);
	gl.EnableVertexAttribArray(kAttrUV);
	gl.EnableVertexAttribArray(kAttrColour);
	// (off in a new context; one that was drawn with before may have them on, without their buffer)
	for (GLuint a : { kAttrObjPos, kAttrNormal, kAttrEmit, kAttrSurface })
		gl.DisableVertexAttribArray(a);
	gl.VertexAttribPointer(kAttrPos, 4, FLOAT, 0, sizeof(GpuVertex), (const void *)offsetof(GpuVertex, x));
	gl.VertexAttribPointer(kAttrUV, 2, FLOAT, 0, sizeof(GpuVertex), (const void *)offsetof(GpuVertex, u));
	gl.VertexAttribPointer(kAttrColour, 4, FLOAT, 0, sizeof(GpuVertex), (const void *)offsetof(GpuVertex, r));

	gl.Disable(DITHER);
	gl.Disable(CULL_FACE);   // culled on the CPU, like the original
	gl.Enable(SCISSOR_TEST); // the viewport, as the rasteriser limits its pixels to it
	gl.DepthFunc(LEQUAL);
	gl.PixelStorei(PACK_ALIGNMENT, 1);
	gl.PixelStorei(UNPACK_ALIGNMENT, 1);
	gl.ActiveTexture(TEXTURE0);
	// Black and far, like the rasteriser's buffers when they are made; alpha stays 1 (DST_ALPHA)
	gl.Viewport(0, 0, w, h);
	gl.Scissor(0, 0, w, h);
	gl.ColorMask(1, 1, 1, 1);
	gl.ClearColor(0, 0, 0, 1);
	gl.DepthMask(1);
	gl.Clear(COLOR_BUFFER_BIT | DEPTH_BUFFER_BIT);
	gl.ColorMask(1, 1, 1, 0);
	cur.valid = false;
	if (gl.GetError() != 0) {
		error = "GL error while setting up";
		return false;
	}
	info = std::string(versionString) + ", " + (renderer ? renderer : "?") + "; frame " + (frame565 ? "RGB565" : "RGBA8") +
	       (read565 ? " (read as RGB565)" : " (read as RGBA8888)") + ", depth " + (depth24 ? "24" : "16") + " bits";
	if (aa == kAASupersample)
		info += std::string("; 2x2 supersampling (") + std::to_string(2 * w) + "x" + std::to_string(2 * h) + (target565 ? " RGB565" : " RGBA8") + ")";
	else if (aa == kAAMultisample)
		info += "; " + std::to_string(samples) + "x MSAA (" + (msrttFbo ? "EXT_multisampled_render_to_texture" : "renderbuffer + glBlitFramebuffer") +
		        (target565 ? ", RGB565)" : ", RGBA8)");
	if (filter == kFilterTrilinear)
		info += "; trilinear mipmaps";
	else if (filter == kFilterAnisotropic)
		info += "; trilinear mipmaps, " + std::to_string(maxAniso) + "x anisotropic";
	if (glossProgram.program)
		info += "; per-pixel lighting";
	return true;
}

void GLES2Device::Impl::record(const Command &c) {
	// A run of triangles goes on with the same state and viewport
	if (c.type == Command::kDraw && !commands.empty()) {
		Command &last = commands.back();
		if (last.type == Command::kDraw && last.key == c.key && last.viewport == c.viewport &&
		    last.first + last.count == c.first) {
			last.count += c.count;
			return;
		}
	}
	commands.push_back(c);
}

GLuint GLES2Device::Impl::texture(const Texture &t) {
	const std::uint64_t key = t.id ? t.id : ((std::uint64_t)(std::uintptr_t)t.rgba | 1ull << 63);
	Tex &e = textures[key];
	e.lastUse = reads;
	if (!e.name) {
		gl.GenTextures(1, &e.name);
		e.size = 0;
	}
	// Triangles recorded with this texture are drawn first when its texels or parameters change
	const bool pending = e.usedAt == executions && !commands.empty();
	// texture_filter: mipmaps for the bilinear textures (powers of two, as the rasteriser's are)
	const bool canMip = filter != kFilterOriginal && t.bilinear && t.size >= 2 && (t.size & (t.size - 1)) == 0;
	const bool upload = e.size != t.size || e.version != t.version || !t.id;
	if (upload || (canMip && !e.mips)) {
		if (pending)
			execute();
		gl.BindTexture(TEXTURE_2D, e.name);
		cur.key.texture = e.name;
		if (upload)
			gl.TexImage2D(TEXTURE_2D, 0, (GLint)RGBA, t.size, t.size, 0, RGBA, UNSIGNED_BYTE, t.rgba);
		e.mips = false;
		if (canMip) {
			// The levels of the software rasteriser (render/mipmap.h), so that both filter alike
			MipChain chain;
			chain.build(t.rgba, t.size);
			for (int k = 1; k < chain.levels(); k++)
				gl.TexImage2D(TEXTURE_2D, k, (GLint)RGBA, t.size >> k, t.size >> k, 0, RGBA, UNSIGNED_BYTE, chain.level(k));
			e.mips = chain.levels() > 1;
		}
		e.size = t.size;
		e.version = t.version;
		e.minFilter = -1; // forces the parameters below
	}
	const bool mip = e.mips && t.mipmaps;
	const GLint minFilter = (GLint)(mip ? LINEAR_MIPMAP_LINEAR : (t.bilinear ? LINEAR : NEAREST));
	const GLint magFilter = (GLint)(t.bilinear ? LINEAR : NEAREST);
	const GLint wrapS = (GLint)(t.clampU ? CLAMP_TO_EDGE : REPEAT), wrapT = (GLint)(t.clampV ? CLAMP_TO_EDGE : REPEAT);
	const int aniso = mip && maxAniso > 1 ? maxAniso : 1;
	if (e.minFilter != minFilter || e.magFilter != magFilter || e.wrapS != wrapS || e.wrapT != wrapT || e.aniso != aniso) {
		if (e.usedAt == executions && !commands.empty())
			execute();
		if (cur.key.texture != e.name) {
			gl.BindTexture(TEXTURE_2D, e.name);
			cur.key.texture = e.name;
		}
		gl.TexParameteri(TEXTURE_2D, TEXTURE_MIN_FILTER, minFilter);
		gl.TexParameteri(TEXTURE_2D, TEXTURE_MAG_FILTER, magFilter);
		gl.TexParameteri(TEXTURE_2D, TEXTURE_WRAP_S, wrapS);
		gl.TexParameteri(TEXTURE_2D, TEXTURE_WRAP_T, wrapT);
		if (maxAniso > 0 && e.aniso != aniso)
			gl.TexParameteri(TEXTURE_2D, TEXTURE_MAX_ANISOTROPY, aniso);
		e.minFilter = minFilter;
		e.magFilter = magFilter;
		e.wrapS = wrapS;
		e.wrapT = wrapT;
		e.aniso = aniso;
	}
	e.usedAt = executions;
	return e.name;
}

void GLES2Device::Impl::applyViewport(const Rect &r) {
	if (cur.valid && cur.viewport == r)
		return;
	cur.viewport = r;
	// Frame rows are top first (the projection turns y over), so these are the page's coordinates
	// (times the supersampling)
	gl.Viewport(r.left * ss, r.top * ss, (r.right - r.left) * ss, (r.bottom - r.top) * ss);
	const int x0 = std::max(r.left, 0), y0 = std::max(r.top, 0), x1 = std::min(r.right, w), y1 = std::min(r.bottom, h);
	gl.Scissor(x0 * ss, y0 * ss, std::max(0, x1 - x0) * ss, std::max(0, y1 - y0) * ss);
}

void GLES2Device::Impl::apply(const DrawKey &k) {
	const bool opaque = k.blendSrc == kOne && k.blendDst == kZero;
	LitProgram *lit = nullptr;
	if (k.lighting >= 0)
		lit = lightings[k.lighting].shadow ? &shadowProgram
		    : lightings[k.lighting].gloss ? &glossProgram
		                                  : &litPrograms[(k.texture ? 1 : 0) | (opaque && target565 ? 2 : 0)];
	const GLuint program = lit ? lit->program : programs[(k.texture ? 1 : 0) | (opaque && target565 ? 2 : 0)];
	if (!cur.valid || cur.program != program) {
		gl.UseProgram(program);
		cur.program = program;
	}
	if (lit)
		upload(*lit, k.lighting);
	if (k.texture && (!cur.valid || cur.key.texture != k.texture))
		gl.BindTexture(TEXTURE_2D, k.texture);
	if (!cur.valid || cur.key.blendSrc != k.blendSrc || cur.key.blendDst != k.blendDst) {
		if (opaque) {
			gl.Disable(BLEND);
		} else {
			gl.Enable(BLEND);
			gl.BlendFunc(blendFactor(k.blendSrc), blendFactor(k.blendDst));
		}
	}
	if (!cur.valid || cur.key.depthTest != k.depthTest || cur.key.depthWrite != k.depthWrite) {
		// No test but writes: the test that always passes
		if (k.depthTest || k.depthWrite) {
			gl.Enable(DEPTH_TEST);
			gl.DepthFunc(k.depthTest ? LEQUAL : ALWAYS);
		} else {
			gl.Disable(DEPTH_TEST);
		}
		gl.DepthMask(k.depthWrite ? 1 : 0);
	}
	const GLuint tex = k.texture ? k.texture : cur.key.texture;
	cur.key = k;
	cur.key.texture = tex;
	cur.valid = true;
}

void GLES2Device::Impl::execute() {
	if (commands.empty())
		return;
	gl.BindFramebuffer(FRAMEBUFFER, target());
	if (api == kApiGLCore)
		gl.BindVertexArray(vao);
	gl.BindBuffer(ARRAY_BUFFER, vbo);
	if (!vertices.empty())
		gl.BufferData(ARRAY_BUFFER, (GLsizeiptr)(vertices.size() * sizeof(GpuVertex)), vertices.data(), STREAM_DRAW);
	if (!litVertices.empty()) {
		gl.BindBuffer(ARRAY_BUFFER, litVbo);
		gl.BufferData(ARRAY_BUFFER, (GLsizeiptr)(litVertices.size() * sizeof(LitGpuVertex)), litVertices.data(), STREAM_DRAW);
	}
	for (const Command &c : commands) {
		applyViewport(c.viewport);
		if (c.type == Command::kClear) {
			gl.ClearColor(c.colour[0], c.colour[1], c.colour[2], 1.0f);
			gl.DepthMask(1);
			gl.Clear(COLOR_BUFFER_BIT | DEPTH_BUFFER_BIT);
			gl.DepthMask(cur.key.depthWrite ? 1 : 0);
			continue;
		}
		useLayout(c.key.lighting >= 0);
		apply(c.key);
		gl.DrawArrays(TRIANGLES, c.first, c.count);
	}
	commands.clear();
	vertices.clear();
	executions++;
	if (!lightings.empty()) {
		// The lights of these commands are done (a new list for the next ones)
		litVertices.clear();
		lightings.clear();
		for (LitProgram &p : litPrograms)
			p.uploaded = -1;
		glossProgram.uploaded = shadowProgram.uploaded = -1;
	}
}

void GLES2Device::Impl::resolveSupersample(int left, int top, int right, int bottom) {
	// One quad over the rectangle of the frame, each pixel the average of its 2x2 samples
	gl.BindFramebuffer(FRAMEBUFFER, fbo);
	gl.Viewport(left, top, right - left, bottom - top);
	gl.Scissor(left, top, right - left, bottom - top);
	gl.Disable(BLEND);
	gl.Disable(DEPTH_TEST);
	gl.DepthMask(0);
	gl.UseProgram(resolveProgram);
	gl.BindTexture(TEXTURE_2D, ssTex);
	const float u0 = (float)left / (float)w, u1 = (float)right / (float)w;
	const float v0 = (float)top / (float)h, v1 = (float)bottom / (float)h;
	const GpuVertex quad[6] = {
		{ -1, -1, 0, 1, u0, v0, 1, 1, 1, 1 }, { 1, -1, 0, 1, u1, v0, 1, 1, 1, 1 }, { 1, 1, 0, 1, u1, v1, 1, 1, 1, 1 },
		{ -1, -1, 0, 1, u0, v0, 1, 1, 1, 1 }, { 1, 1, 0, 1, u1, v1, 1, 1, 1, 1 }, { -1, 1, 0, 1, u0, v1, 1, 1, 1, 1 }
	};
	if (api == kApiGLCore)
		gl.BindVertexArray(vao);
	useLayout(false);
	gl.BindBuffer(ARRAY_BUFFER, vbo);
	gl.BufferData(ARRAY_BUFFER, (GLsizeiptr)sizeof quad, quad, STREAM_DRAW);
	gl.DrawArrays(TRIANGLES, 0, 6);
	// The state the views expect is set again from scratch
	cur.valid = false;
	cur.key.texture = ssTex;
}

void GLES2Device::Impl::resolveMultisample(int left, int top, int right, int bottom) {
	// The samples of the rectangle into the frame (the scissor would limit the blit)
	gl.BindFramebuffer(READ_FRAMEBUFFER, msFbo);
	gl.BindFramebuffer(DRAW_FRAMEBUFFER, fbo);
	gl.Disable(SCISSOR_TEST);
	gl.BlitFramebuffer(left, top, right, bottom, left, top, right, bottom, COLOR_BUFFER_BIT, NEAREST);
	gl.Enable(SCISSOR_TEST);
	gl.BindFramebuffer(FRAMEBUFFER, fbo);
}

void GLES2Device::Impl::release() {
	for (auto &t : textures)
		if (t.second.name)
			gl.DeleteTextures(1, &t.second.name);
	textures.clear();
	for (int i = 0; i < 4; i++)
		if (programs[i] && (i < 2 || programs[i] != programs[i & 1]))
			gl.DeleteProgram(programs[i]);
	for (int i = 0; i < 4; i++)
		if (litPrograms[i].program && (i < 2 || litPrograms[i].program != litPrograms[i & 1].program))
			gl.DeleteProgram(litPrograms[i].program);
	if (glossProgram.program)
		gl.DeleteProgram(glossProgram.program);
	if (shadowProgram.program)
		gl.DeleteProgram(shadowProgram.program);
	if (litVbo)
		gl.DeleteBuffers(1, &litVbo);
	if (vbo)
		gl.DeleteBuffers(1, &vbo);
	if (vao)
		gl.DeleteVertexArrays(1, &vao);
	dropTargets();
	if (fbo)
		gl.DeleteFramebuffers(1, &fbo);
	if (colourRb)
		gl.DeleteRenderbuffers(1, &colourRb);
	if (depthRb)
		gl.DeleteRenderbuffers(1, &depthRb);
	*this = Impl(w, h);
}

void GLES2Device::Impl::dropTargets() {
	if (resolveProgram)
		gl.DeleteProgram(resolveProgram);
	const GLuint fbos[3] = { ssFbo, msFbo, msrttFbo };
	for (GLuint f : fbos)
		if (f)
			gl.DeleteFramebuffers(1, &f);
	const GLuint rbs[3] = { ssDepth, msColour, msDepth };
	for (GLuint r : rbs)
		if (r)
			gl.DeleteRenderbuffers(1, &r);
	const GLuint texs[2] = { ssTex, msrttTex };
	for (GLuint t : texs)
		if (t)
			gl.DeleteTextures(1, &t);
	resolveProgram = ssFbo = ssTex = ssDepth = msFbo = msColour = msDepth = msrttFbo = msrttTex = 0;
	ss = 1;
	samples = 0;
	target565 = frame565;
	if (fbo)
		gl.BindFramebuffer(FRAMEBUFFER, fbo);
	clearErrors();
}

GLES2Device::GLES2Device(int width, int height) : _w(width), _h(height), _impl(new Impl(width, height)) {
	setViewport(0, 0, width, height);
}

GLES2Device::~GLES2Device() {
}

void GLES2Device::setOptions(Antialiasing aa, TextureFilter filter, bool lighting) {
	_impl->aaWanted = aa;
	_impl->filterWanted = filter;
	_impl->lightingWanted = lighting;
}

bool GLES2Device::init(void *(*getProc)(const char *), Api api) {
	return _impl->init(getProc, api);
}

const std::string &GLES2Device::error() const {
	return _impl->error;
}

std::string GLES2Device::describe() const {
	return _impl->info;
}

GLES2Device::Antialiasing GLES2Device::antialiasing() const {
	return _impl->aa;
}

TextureFilter GLES2Device::textureFilter() const {
	return _impl->filter;
}

const std::string &GLES2Device::antialiasingNote() const {
	return _impl->aaNote;
}

const std::string &GLES2Device::textureFilterNote() const {
	return _impl->filterNote;
}

const std::string &GLES2Device::lightingNote() const {
	return _impl->lightingNote;
}

void GLES2Device::setViewport(int left, int top, int right, int bottom) {
	_impl->viewport.left = left;
	_impl->viewport.top = top;
	_impl->viewport.right = right;
	_impl->viewport.bottom = bottom;
}

void GLES2Device::setProjection(float d, float aspect, float far) {
	_impl->d = d;
	_impl->aspect = aspect;
	_impl->q = 1.0f - d / far;
}

void GLES2Device::clear(float r, float g, float b) {
	Impl &m = *_impl;
	const Rect &vp = m.viewport;
	if (vp.right <= vp.left || vp.bottom <= vp.top)
		return;
	// The colour the rasteriser stores (8 bits truncated, then 5/6/5), exactly
	const int ri = (int)(clamp01(r) * 255.0f), gi = (int)(clamp01(g) * 255.0f), bi = (int)(clamp01(b) * 255.0f);
	Command c;
	c.type = Command::kClear;
	c.viewport = vp;
	if (m.target565) {
		c.colour[0] = (float)(ri >> 3) / 31.0f;
		c.colour[1] = (float)(gi >> 2) / 63.0f;
		c.colour[2] = (float)(bi >> 3) / 31.0f;
	} else {
		c.colour[0] = (float)ri / 255.0f;
		c.colour[1] = (float)gi / 255.0f;
		c.colour[2] = (float)bi / 255.0f;
	}
	c.first = c.count = 0;
	m.commands.push_back(c);
}

void GLES2Device::drawTriangle(const Vertex &a, const Vertex &b, const Vertex &c, const DrawState &state) {
	Impl &m = *_impl;
	const Rect &vp = m.viewport;
	if (vp.right <= vp.left || vp.bottom <= vp.top)
		return;
	// Clipped on the CPU exactly as Rasterizer::drawTriangle does (Sutherland-Hodgman against the
	// view volume, the attributes linear in clip space), so that the cut edges get the same
	// colours: GL would clip with its own interpolation. The GPU then gets only what is inside.
	GpuVertex buf[2][12];
	auto toClip = [&m](const Vertex &v) {
		GpuVertex o;
		o.x = v.x * m.d / m.aspect;
		o.y = v.y * m.d;
		o.z = (v.z - m.d) / m.q; // z / w = (1 - d / z) / q
		o.w = v.z;
		o.u = v.u;
		o.v = v.v;
		o.r = v.r;
		o.g = v.g;
		o.b = v.b;
		o.a = v.a;
		return o;
	};
	buf[0][0] = toClip(a);
	buf[0][1] = toClip(b);
	buf[0][2] = toClip(c);
	int cur = 0;
	const int n = clipToVolume<GpuVertex, 10>(buf, cur);
	if (n < 3)
		return;

	Command cmd;
	cmd.type = Command::kDraw;
	cmd.viewport = vp;
	if (state.texture && state.texture->size > 0 && state.texture->rgba)
		cmd.key.texture = m.texture(*state.texture);
	cmd.key.blendSrc = state.blendSrc;
	cmd.key.blendDst = state.blendDst;
	cmd.key.depthTest = state.depthTest;
	cmd.key.depthWrite = state.depthWrite;
	cmd.first = (int)m.vertices.size();
	cmd.count = 3 * (n - 2);
	// As a fan, with GL's depth range (-w..w) and y down the frame
	for (int i = 0; i < n; i++) {
		GpuVertex &v = buf[cur][i];
		v.y = -v.y;
		v.z = 2.0f * v.z - v.w;
	}
	for (int i = 1; i + 1 < n; i++) {
		m.vertices.push_back(buf[cur][0]);
		m.vertices.push_back(buf[cur][i]);
		m.vertices.push_back(buf[cur][i + 1]);
	}
	m.record(cmd);
	Core::perf().triangles++;
}

bool GLES2Device::canLight() const {
	return _impl->glossProgram.program != 0;
}

void GLES2Device::drawLitTriangle(const Vertex v[3], const LitVertex lit[3], const DrawState &state, const Lighting &lighting) {
	Impl &m = *_impl;
	const Rect &vp = m.viewport;
	if (!m.glossProgram.program || vp.right <= vp.left || vp.bottom <= vp.top)
		return;
	LitGpuVertex buf[2][12];
	for (int i = 0; i < 3; i++) {
		LitGpuVertex &o = buf[0][i];
		o.x = v[i].x * m.d / m.aspect;
		o.y = v[i].y * m.d;
		o.z = (v[i].z - m.d) / m.q;
		o.w = v[i].z;
		o.u = v[i].u;
		o.v = v[i].v;
		o.r = v[i].r;
		o.g = v[i].g;
		o.b = v[i].b;
		o.a = v[i].a;
		o.px = lit[i].px;
		o.py = lit[i].py;
		o.pz = lit[i].pz;
		o.nx = lit[i].nx;
		o.ny = lit[i].ny;
		o.nz = lit[i].nz;
		o.er = lit[i].er;
		o.eg = lit[i].eg;
		o.eb = lit[i].eb;
		o.reflect = lit[i].reflect;
		o.metal = lit[i].metal;
	}
	int cur = 0;
	const int n = clipToVolume<LitGpuVertex, 21>(buf, cur);
	if (n < 3)
		return;
	Command cmd;
	cmd.type = Command::kDraw;
	cmd.viewport = vp;
	// The texture first: an upload can draw what is queued (and starts a new list of lights)
	if (state.texture && state.texture->size > 0 && state.texture->rgba)
		cmd.key.texture = m.texture(*state.texture);
	if (m.lightings.empty() || !(m.lightings.back() == lighting))
		m.lightings.push_back(lighting);
	cmd.key.lighting = (int)m.lightings.size() - 1;
	cmd.key.blendSrc = state.blendSrc;
	cmd.key.blendDst = state.blendDst;
	cmd.key.depthTest = state.depthTest;
	cmd.key.depthWrite = state.depthWrite;
	cmd.first = (int)m.litVertices.size();
	cmd.count = 3 * (n - 2);
	for (int i = 0; i < n; i++) {
		LitGpuVertex &o = buf[cur][i];
		o.y = -o.y;
		o.z = 2.0f * o.z - o.w;
	}
	for (int i = 1; i + 1 < n; i++) {
		m.litVertices.push_back(buf[cur][0]);
		m.litVertices.push_back(buf[cur][i]);
		m.litVertices.push_back(buf[cur][i + 1]);
	}
	m.record(cmd);
	Core::perf().triangles++;
}

bool GLES2Device::read(int left, int top, int right, int bottom, std::uint16_t *dst, int pitchBytes) {
	Impl &m = *_impl;
	bool ok = true;
	Core::Stopwatch clock;
	m.execute();
	left = std::max(left, 0);
	top = std::max(top, 0);
	right = std::min(right, _w);
	bottom = std::min(bottom, _h);
	if (left < right && top < bottom) {
		const int w = right - left, h = bottom - top;
		Functions &gl = m.gl;
		// The samples of the antialiasing into the frame first
		if (m.ssFbo)
			m.resolveSupersample(left, top, right, bottom);
		else if (m.msFbo)
			m.resolveMultisample(left, top, right, bottom);
		gl.BindFramebuffer(FRAMEBUFFER, m.readFbo());
		if (m.read565) {
			if (pitchBytes == w * 2) {
				gl.ReadPixels(left, top, w, h, RGB, UNSIGNED_SHORT_5_6_5, dst);
			} else {
				m.readBuffer.resize((std::size_t)w * h * 2);
				gl.ReadPixels(left, top, w, h, RGB, UNSIGNED_SHORT_5_6_5, m.readBuffer.data());
				for (int y = 0; y < h; y++)
					std::memcpy((std::uint8_t *)dst + (std::size_t)y * pitchBytes, &m.readBuffer[(std::size_t)y * w * 2], (std::size_t)w * 2);
			}
		} else {
			m.readBuffer.resize((std::size_t)w * h * 4);
			gl.ReadPixels(left, top, w, h, RGBA, UNSIGNED_BYTE, m.readBuffer.data());
			for (int y = 0; y < h; y++) {
				const std::uint8_t *s = &m.readBuffer[(std::size_t)y * w * 4];
				std::uint16_t *o = (std::uint16_t *)((std::uint8_t *)dst + (std::size_t)y * pitchBytes);
				for (int x = 0; x < w; x++, s += 4)
					o[x] = (std::uint16_t)((s[0] >> 3) << 11 | (s[1] >> 2) << 5 | (s[2] >> 3));
			}
		}
		// The GPU has just finished, so the question costs next to nothing. Only the errors after
		// which there is no picture count: a driver that dislikes a parameter still draws.
		GLenum e;
		for (int k = 0; !m.webgl && k < 8 && (e = gl.GetError()) != 0; k++)
			ok = ok && e != CONTEXT_LOST && e != OUT_OF_MEMORY && e != INVALID_FRAMEBUFFER_OPERATION;
	}
	// Textures not used for a long time (cars and scenes that are gone) are dropped
	if (++m.reads % 1024 == 0) {
		for (auto it = m.textures.begin(); it != m.textures.end();) {
			if (m.reads - it->second.lastUse > 4096) {
				m.gl.DeleteTextures(1, &it->second.name);
				it = m.textures.erase(it);
			} else {
				++it;
			}
		}
	}
	Core::perf().readback.add(clock.ms());
	return ok;
}

void GLES2Device::release() {
	_impl->release();
}

} // namespace Render
