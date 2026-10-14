// Phase 0 "hello SDL2": the 640x480 RGB565 frame the game will draw into, scaled to the window,
// with a cursor driven by mouse, touch or a game controller. It proves the toolchain, SDL2 and
// the presentation path on every target before any engine code moves here.
//
//   gearhead-garage [--info] [--smoke FRAMES] [--shot FILE.bmp] [--fullscreen]
#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/cxx_check.h"

namespace {

constexpr int kScreenWidth = 640;
constexpr int kScreenHeight = 480;

struct Options {
	bool info = false;
	bool fullscreen = false;
	int smokeFrames = 0; // > 0: draw that many frames and exit
	const char *shot = nullptr; // the last frame saved as BMP on exit
};

Options parseArgs(int argc, char **argv) {
	Options o;
	for (int i = 1; i < argc; i++) {
		if (!std::strcmp(argv[i], "--info"))
			o.info = true;
		else if (!std::strcmp(argv[i], "--fullscreen"))
			o.fullscreen = true;
		else if (!std::strcmp(argv[i], "--smoke") && i + 1 < argc)
			o.smokeFrames = std::atoi(argv[++i]);
		else if (!std::strcmp(argv[i], "--shot") && i + 1 < argc)
			o.shot = argv[++i];
	}
	return o;
}

std::uint16_t rgb565(int r, int g, int b) {
	return (std::uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
}

void printInfo() {
	SDL_version linked;
	SDL_GetVersion(&linked);
	std::printf("gearhead-garage %s\n", GHG_VERSION);
	std::printf("compiler: %s, C++ %ld\n", ghg::compilerInfo(), (long)__cplusplus);
	std::printf("C++17 check: %s\n", ghg::cxxCheck() == 0 ? "OK" : "FAILED");
	std::printf("SDL %d.%d.%d (built against %d.%d.%d), platform %s\n", linked.major, linked.minor,
	            linked.patch, SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_PATCHLEVEL, SDL_GetPlatform());
	std::printf("video driver: %s\n", SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "(none)");
	for (int i = 0; i < SDL_GetNumRenderDrivers(); i++) {
		SDL_RendererInfo ri;
		if (SDL_GetRenderDriverInfo(i, &ri) == 0)
			std::printf("render driver %d: %s\n", i, ri.name);
	}
	SDL_DisplayMode dm;
	if (SDL_GetDesktopDisplayMode(0, &dm) == 0)
		std::printf("display 0: %dx%d @ %d Hz\n", dm.w, dm.h, dm.refresh_rate);
}

class Hello {
public:
	bool init(const Options &opt);
	void run(int smokeFrames);
	bool saveShot(const char *path);
	~Hello();

private:
	void handle(const SDL_Event &e);
	void update(float dt);
	void draw(std::uint32_t frame);
	void openController(int index);

	SDL_Window *_window = nullptr;
	SDL_Renderer *_renderer = nullptr;
	SDL_Texture *_texture = nullptr;
	SDL_GameController *_pad = nullptr;
	std::vector<std::uint16_t> _pixels = std::vector<std::uint16_t>(kScreenWidth * kScreenHeight);
	float _cursorX = kScreenWidth / 2.0f, _cursorY = kScreenHeight / 2.0f;
	float _stickX = 0, _stickY = 0;
	bool _pressed = false;
	bool _quit = false;
};

bool Hello::init(const Options &opt) {
	Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
	if (opt.fullscreen)
		flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
	_window = SDL_CreateWindow("Gearhead Garage", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
	                           kScreenWidth, kScreenHeight, flags);
	if (!_window) {
		std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
		return false;
	}
	_renderer = SDL_CreateRenderer(_window, -1, SDL_RENDERER_PRESENTVSYNC);
	if (!_renderer)
		_renderer = SDL_CreateRenderer(_window, -1, SDL_RENDERER_SOFTWARE);
	if (!_renderer) {
		std::fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
		return false;
	}
	// 640x480 with black bars on wider screens; the scaling quality is chosen per device later
	SDL_RenderSetLogicalSize(_renderer, kScreenWidth, kScreenHeight);
	_texture = SDL_CreateTexture(_renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING,
	                             kScreenWidth, kScreenHeight);
	if (!_texture) {
		std::fprintf(stderr, "SDL_CreateTexture: %s\n", SDL_GetError());
		return false;
	}
	SDL_RendererInfo ri;
	if (SDL_GetRendererInfo(_renderer, &ri) == 0)
		std::printf("renderer: %s\n", ri.name);
	for (int i = 0; i < SDL_NumJoysticks() && !_pad; i++)
		openController(i);
	return true;
}

Hello::~Hello() {
	if (_pad)
		SDL_GameControllerClose(_pad);
	if (_texture)
		SDL_DestroyTexture(_texture);
	if (_renderer)
		SDL_DestroyRenderer(_renderer);
	if (_window)
		SDL_DestroyWindow(_window);
}

void Hello::openController(int index) {
	if (_pad || !SDL_IsGameController(index))
		return;
	_pad = SDL_GameControllerOpen(index);
	if (_pad)
		std::printf("controller: %s\n", SDL_GameControllerName(_pad));
}

void Hello::handle(const SDL_Event &e) {
	switch (e.type) {
	case SDL_QUIT:
		_quit = true;
		break;
	case SDL_KEYDOWN:
		if (e.key.keysym.sym == SDLK_ESCAPE)
			_quit = true;
		break;
	case SDL_MOUSEMOTION:
		if (e.motion.which != SDL_TOUCH_MOUSEID) {
			_cursorX = (float)e.motion.x;
			_cursorY = (float)e.motion.y;
		}
		break;
	case SDL_MOUSEBUTTONDOWN:
	case SDL_MOUSEBUTTONUP:
		if (e.button.which != SDL_TOUCH_MOUSEID && e.button.button == SDL_BUTTON_LEFT)
			_pressed = e.type == SDL_MOUSEBUTTONDOWN;
		break;
	case SDL_FINGERDOWN:
	case SDL_FINGERMOTION:
	case SDL_FINGERUP: {
		// Touch coordinates are normalised to the window; map them through the letterbox
		int ww, wh;
		SDL_GetWindowSize(_window, &ww, &wh);
		const float scale = std::min(ww / (float)kScreenWidth, wh / (float)kScreenHeight);
		const float ox = (ww - kScreenWidth * scale) / 2, oy = (wh - kScreenHeight * scale) / 2;
		_cursorX = std::clamp((e.tfinger.x * ww - ox) / scale, 0.0f, kScreenWidth - 1.0f);
		_cursorY = std::clamp((e.tfinger.y * wh - oy) / scale, 0.0f, kScreenHeight - 1.0f);
		_pressed = e.type != SDL_FINGERUP;
		break;
	}
	case SDL_CONTROLLERDEVICEADDED:
		openController(e.cdevice.which);
		break;
	case SDL_CONTROLLERDEVICEREMOVED:
		if (_pad && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(_pad))) {
			SDL_GameControllerClose(_pad);
			_pad = nullptr;
			_stickX = _stickY = 0;
			std::printf("controller removed\n");
		}
		break;
	case SDL_CONTROLLERBUTTONDOWN:
	case SDL_CONTROLLERBUTTONUP:
		if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A)
			_pressed = e.type == SDL_CONTROLLERBUTTONDOWN;
		else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK && e.type == SDL_CONTROLLERBUTTONDOWN &&
		         SDL_GameControllerGetButton(_pad, SDL_CONTROLLER_BUTTON_START))
			_quit = true;
		break;
	case SDL_CONTROLLERAXISMOTION: {
		const float v = e.caxis.value / 32767.0f;
		if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX)
			_stickX = v;
		else if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY)
			_stickY = v;
		break;
	}
	default:
		break;
	}
}

void Hello::update(float dt) {
	// Virtual cursor: left stick or d-pad, with a dead zone
	float dx = std::fabs(_stickX) > 0.2f ? _stickX : 0, dy = std::fabs(_stickY) > 0.2f ? _stickY : 0;
	if (_pad) {
		dx += SDL_GameControllerGetButton(_pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) -
		      SDL_GameControllerGetButton(_pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
		dy += SDL_GameControllerGetButton(_pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN) -
		      SDL_GameControllerGetButton(_pad, SDL_CONTROLLER_BUTTON_DPAD_UP);
	}
	_cursorX = std::clamp(_cursorX + dx * 400 * dt, 0.0f, kScreenWidth - 1.0f);
	_cursorY = std::clamp(_cursorY + dy * 400 * dt, 0.0f, kScreenHeight - 1.0f);
}

void Hello::draw(std::uint32_t frame) {
	// A gradient that scrolls, so a stuck or torn frame is visible
	for (int y = 0; y < kScreenHeight; y++) {
		std::uint16_t *row = &_pixels[y * kScreenWidth];
		for (int x = 0; x < kScreenWidth; x++)
			row[x] = rgb565((x + frame) & 255, y * 255 / kScreenHeight, 96);
	}
	// The cursor: a 9x9 cross, white while pressed
	const std::uint16_t c = _pressed ? rgb565(255, 255, 255) : rgb565(255, 220, 0);
	const int cx = (int)_cursorX, cy = (int)_cursorY;
	for (int i = -4; i <= 4; i++) {
		if (cx + i >= 0 && cx + i < kScreenWidth)
			_pixels[cy * kScreenWidth + cx + i] = c;
		if (cy + i >= 0 && cy + i < kScreenHeight)
			_pixels[(cy + i) * kScreenWidth + cx] = c;
	}
	SDL_UpdateTexture(_texture, nullptr, _pixels.data(), kScreenWidth * 2);
	SDL_SetRenderDrawColor(_renderer, 0, 0, 0, 255);
	SDL_RenderClear(_renderer);
	SDL_RenderCopy(_renderer, _texture, nullptr, nullptr);
	SDL_RenderPresent(_renderer);
}

void Hello::run(int smokeFrames) {
	Uint64 last = SDL_GetPerformanceCounter();
	const Uint64 start = last;
	std::uint32_t frame = 0;
	while (!_quit) {
		SDL_Event e;
		while (SDL_PollEvent(&e))
			handle(e);
		const Uint64 now = SDL_GetPerformanceCounter();
		update((float)(now - last) / SDL_GetPerformanceFrequency());
		last = now;
		draw(frame++);
		if (smokeFrames > 0 && (int)frame >= smokeFrames)
			break;
	}
	const double secs = (double)(SDL_GetPerformanceCounter() - start) / SDL_GetPerformanceFrequency();
	std::printf("%u frames in %.2f s (%.1f fps)\n", frame, secs, secs > 0 ? frame / secs : 0.0);
}

bool Hello::saveShot(const char *path) {
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(_pixels.data(), kScreenWidth, kScreenHeight, 16,
	                                                    kScreenWidth * 2, SDL_PIXELFORMAT_RGB565);
	const bool ok = s && SDL_SaveBMP(s, path) == 0;
	if (!ok)
		std::fprintf(stderr, "saving %s: %s\n", path, SDL_GetError());
	SDL_FreeSurface(s);
	return ok;
}

} // namespace

int main(int argc, char **argv) {
	const Options opt = parseArgs(argc, argv);
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
		std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
		return 1;
	}
	int rc = 0;
	if (opt.info) {
		printInfo();
	} else {
		if (ghg::cxxCheck() != 0) {
			std::fprintf(stderr, "C++17 check failed\n");
			rc = 2;
		} else {
			Hello hello;
			if (hello.init(opt)) {
				hello.run(opt.smokeFrames);
				if (opt.shot && !hello.saveShot(opt.shot))
					rc = 1;
			} else {
				rc = 1;
			}
		}
	}
	SDL_Quit();
	return rc;
}
