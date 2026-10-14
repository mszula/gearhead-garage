// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <vector>

#include "core/config.h"
#include "formats/image.h"
#include "game/base.h"
#include "game/car.h"
#include "game/cardata.h"
#include "game/gearhead.h"
#include "game/gfx.h"
#include "game/input.h"
#include "game/mechanic.h"
#include "game/renderer3d.h"
#include "game/resources.h"
#include "game/snapshot.h"
#include "game/sound.h"
#include "platform/fs.h"
#include "render/raytracer.h"

namespace Gearhead {

static void surfaceToRGBA(const Surface &s, std::vector<byte> &out) {
	out.resize(s.w * s.h * 4);
	for (int y = 0; y < s.h; y++)
		for (int x = 0; x < s.w; x++) {
			byte r, g, b;
			s.format.colorToRGB(s.getPixel(x, y), r, g, b);
			byte *p = &out[(y * s.w + x) * 4];
			p[0] = r;
			p[1] = g;
			p[2] = b;
			p[3] = 255;
		}
}

/**
 * Bitmap_convert(8) for the BMP files: an adaptive palette of the 256 most
 * used colours (the original uses NeuQuant), every pixel mapped to the nearest
 */
static void quantize8(int w, int h, const std::vector<byte> &rgba, Surface &out, byte *palette) {
	std::unordered_map<uint32, uint32> counts;
	for (int i = 0; i < w * h; i++) {
		const byte *p = &rgba[i * 4];
		counts[(uint32)(p[0] >> 3) << 10 | (uint32)(p[1] >> 3) << 5 | (p[2] >> 3)]++;
	}
	std::vector<uint32> keys;
	for (std::unordered_map<uint32, uint32>::const_iterator it = counts.begin(); it != counts.end(); ++it)
		keys.push_back(it->first);
	// The most frequent colours first
	std::stable_sort(keys.begin(), keys.end(), [&counts](uint32 a, uint32 b) {
		return counts[a] != counts[b] ? counts[a] > counts[b] : a < b;
	});
	const uint n = std::min<uint>(keys.size(), 256);
	memset(palette, 0, 256 * 3);
	for (uint i = 0; i < n; i++) {
		palette[i * 3] = (byte)(((keys[i] >> 10) & 31) << 3 | 4);
		palette[i * 3 + 1] = (byte)(((keys[i] >> 5) & 31) << 3 | 4);
		palette[i * 3 + 2] = (byte)((keys[i] & 31) << 3 | 4);
	}
	out.create(w, h, PixelFormat::createFormatCLUT8());
	std::unordered_map<uint32, byte> cache;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			const byte *p = &rgba[(y * w + x) * 4];
			const uint32 key = (uint32)(p[0] >> 3) << 10 | (uint32)(p[1] >> 3) << 5 | (p[2] >> 3);
			std::unordered_map<uint32, byte>::const_iterator c = cache.find(key);
			byte best = 0;
			if (c != cache.end()) {
				best = c->second;
			} else {
				int bestD = 0x7fffffff;
				for (uint i = 0; i < n; i++) {
					const int dr = palette[i * 3] - p[0], dg = palette[i * 3 + 1] - p[1], db = palette[i * 3 + 2] - p[2];
					const int d = dr * dr + dg * dg + db * db;
					if (d < bestD) {
						bestD = d;
						best = (byte)i;
					}
				}
				cache[key] = best;
			}
			*(byte *)out.getBasePtr(x, y) = best;
		}
}

CameraTool::CameraTool() : _sound(nullptr), _logo(nullptr) {
}

CameraTool::~CameraTool() {
	delete _logo;
}

void CameraTool::init() {
	Resources *res = g_engine->_res;
	// photo: original (the 3D view's picture) or raytraced (docs/GRAPHICS.md), photo_samples a pixel
	Core::config().registerDefault("photo", std::string("original"));
	Core::config().registerDefault("photo_samples", 16);
	const std::string photo = Core::config().get("photo");
	if (photo != "original" && photo != "raytraced")
		warning("Unknown photo \"%s\" (original or raytraced)", photo.c_str());
	setCursor("Pointers\\camera.tga");
	// Overlays\MekadaLogo.tga (128x213) becomes a 256x256 texture drawn at half size, (5,5)-(69,111)
	const Surface *img = res->getImage("Overlays\\MekadaLogo.tga");
	if (img) {
		const int w = (int)(img->w * 0.5), h = (int)(img->h * 0.5);
		std::vector<byte> src, tex, small;
		surfaceToRGBA(*img, src);
		resizeRGBA(img->w, img->h, src, 256, 256, tex);
		resizeRGBA(256, 256, tex, w, h, small);
		const PixelFormat &fmt = g_engine->_gfx->format();
		_logo = new Surface(w, h, fmt);
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++) {
				const byte *p = &small[(y * w + x) * 4];
				_logo->setPixel(x, y, fmt.RGBToColor(p[0], p[1], p[2]));
			}
	}
	_sound = g_engine->_snd->get("misc\\camera.wav");
}

void CameraTool::flashWhite() {
	Gfx *gfx = g_engine->_gfx;
	gfx->fill(kPageFront, Rect(kScreenWidth, kScreenHeight), gfx->rgb(0.99f, 0.99f, 0.99f));
	gfx->present();
}

void CameraTool::showPicture(const std::vector<float> &rgb) {
	Gfx *gfx = g_engine->_gfx;
	Surface &front = gfx->front();
	// 4x4 ordered dither into the 16-bit page (like the hardware of the time), so that the smooth
	// shades of the ray tracer do not break into bands
	for (int y = 0; y < kScreenHeight; y++) {
		uint16 *row = (uint16 *)front.getBasePtr(0, y);
		for (int x = 0; x < kScreenWidth; x++) {
			const int bx = x & 1, by = y & 1, cx = (x >> 1) & 1, cy = (y >> 1) & 1;
			const float t = (float)(4 * (2 * bx + 3 * by - 4 * bx * by) + 2 * cx + 3 * cy - 4 * cx * cy) / 16.0f + 1.0f / 32.0f;
			const float *p = &rgb[((size_t)y * kScreenWidth + x) * 3];
			const int r = std::min(31, (int)(p[0] * 31.0f + t)), g = std::min(63, (int)(p[1] * 63.0f + t)),
			          b = std::min(31, (int)(p[2] * 31.0f + t));
			row[x] = (uint16)(r << 11 | g << 5 | b);
		}
	}
	if (_logo)
		gfx->blit(kPageFront, *_logo, 5, 5);
}

Surface *CameraTool::rayTracePicture(const Vec3 &clearColour) {
	Gfx *gfx = g_engine->_gfx;
	Render::RtScene scene;
	g_engine->_workShop->_carView.buildRayScene(scene, Rect(kScreenWidth, kScreenHeight), clearColour);
	Render::RtOptions options;
	options.width = kScreenWidth;
	options.height = kScreenHeight;
	options.samples = std::max(1, Core::config().getInt("photo_samples"));
	// Every core (render_threads, when it is set, also limits the photo)
	options.threads = Core::config().hasKey("render_threads") ? Core::config().getInt("render_threads") : 0;
	std::vector<float> rgb;
	const Stopwatch clock;
	const int passes = Render::rayTrace(scene, options, rgb, [&](int pass, const std::vector<float> &picture) {
		if ((pass & (pass - 1)) == 0 || pass == options.samples) {
			showPicture(picture);
			gfx->present();
		}
		return true;
	});
	debugC(1, kDebugGame, "Ray-traced photo: %d triangles, %d samples a pixel, %.2f s", (int)scene.triangles.size(), passes,
	       clock.ms() / 1000.0);
	// The saved picture keeps the 24 bits (the page shows them dithered)
	Surface *shot = new Surface(kScreenWidth, kScreenHeight, PixelFormat::createFormatABGR32());
	for (int y = 0; y < kScreenHeight; y++)
		for (int x = 0; x < kScreenWidth; x++) {
			const float *p = &rgb[((size_t)y * kScreenWidth + x) * 3];
			shot->setPixel(x, y, shot->format.RGBToColor((byte)(p[0] * 255.0f + 0.5f), (byte)(p[1] * 255.0f + 0.5f), (byte)(p[2] * 255.0f + 0.5f)));
		}
	if (_logo)
		shot->simpleBlitFrom(*_logo, Point(5, 5));
	return shot;
}

Surface *CameraTool::takePicture(const Vec3 &clearColour) {
	if (Core::config().get("photo") == "raytraced")
		return rayTracePicture(clearColour);
	Gfx *gfx = g_engine->_gfx;
	Renderer3D *r3d = g_engine->_renderer3d;
	// The car over the whole screen with the current camera, the logo in the corner, presented
	const Rect full(kScreenWidth, kScreenHeight);
	g_engine->_workShop->_carView.renderScene(full, clearColour);
	if (r3d)
		r3d->endFrame(*gfx);
	if (_logo)
		gfx->blit(kPageFront, *_logo, 5, 5);
	gfx->present();
	// Snapshot_grabScreen
	Surface *shot = new Surface(kScreenWidth, kScreenHeight, gfx->front().format);
	shot->simpleBlitFrom(gfx->front());
	return shot;
}

/** Writes @p data to <save dir>/@p name */
static bool writeSave(const std::string &name, const std::vector<byte> &data) {
	std::unique_ptr<WriteStream> f(Platform::createSave(name.c_str()));
	if (!f)
		return false;
	f->write(data.data(), (uint32)data.size());
	f->finalize();
	return !f->err();
}

/** An 8-bit BMP of an RGBA picture (Bitmap_convert(8) + Bitmap_save) */
static bool writeBMP8(const std::string &name, int w, int h, const std::vector<byte> &rgba) {
	Surface pal8;
	byte palette[256 * 3];
	quantize8(w, h, rgba, pal8, palette);
	std::vector<byte> indices((size_t)w * h);
	for (int y = 0; y < h; y++)
		memcpy(&indices[(size_t)y * w], pal8.getBasePtr(0, y), w);
	pal8.free();
	std::vector<byte> bmp;
	return Formats::encodeBMP8(w, h, indices.data(), palette, bmp) && writeSave(name, bmp);
}

void CameraTool::save(Surface *img, bool printable) {
	if (!img)
		return;
	// <save dir>/SnapShots/Shots_<name>/Shot<N>.jpg (+ the 100x75 thumbnail Shot<N>.bmp) or
	// Shot<N>p.bmp: the first free N of 0..999 (Shot999 is overwritten when all are taken)
	std::string who = g_engine->_mechanic->_name;
	for (uint i = 0; i < who.size(); i++)
		if (!std::isalnum((byte)who[i]))
			who[i] = '_';
	const std::string dir = "SnapShots/Shots_" + who;
	Platform::makeDirectories(Platform::joinPath(Platform::saveDir(), dir.c_str()));
	const std::string base = dir + "/Shot";
	const char *ext = printable ? "p.bmp" : ".jpg";
	std::string name;
	for (int n = 0; n < 1000; n++) {
		name = base + format("%i", n) + ext;
		if (!Platform::fileExists(Platform::joinPath(Platform::saveDir(), name.c_str())))
			break;
	}
	std::vector<byte> rgba;
	surfaceToRGBA(*img, rgba);
	if (printable) {
		// Converted to 8 bits and saved as BMP
		if (writeBMP8(name, img->w, img->h, rgba))
			_lastFiles.push_back(name);
	} else {
		// Bitmap_saveEx {8, 75}: JPEG quality 75
		std::vector<byte> rgb((size_t)img->w * img->h * 3), jpg;
		for (size_t i = 0; i < (size_t)img->w * img->h; i++)
			memcpy(&rgb[i * 3], &rgba[i * 4], 3);
		if (Formats::encodeJPEG(img->w, img->h, rgb.data(), 75, jpg) && writeSave(name, jpg))
			_lastFiles.push_back(name);
		// The 100x75 thumbnail Shot<N>.bmp, 8 bits
		std::vector<byte> thumb;
		resizeRGBA(img->w, img->h, rgba, 100, 75, thumb);
		const std::string tname = substrOf(name, 0, name.size() - 4) + ".bmp";
		if (writeBMP8(tname, 100, 75, thumb))
			_lastFiles.push_back(tname);
	}
	debugC(1, kDebugGame, "Snapshot saved as %s", name.c_str());
	delete img;
}

void CameraTool::onLeftDown(const Point &/*p*/) {
	Mechanic *m = g_engine->_mechanic;
	WorkShopScreen *ws = g_engine->_workShop;
	CarInstance *car = m->_car;
	if (!car)
		return;
	_lastFiles.clear();
	// "Model in Photo": the model's mesh named "model" is shown for the picture
	int model = -1;
	bool modelWasVisible = false;
	if (ws->_modelInPhoto) {
		const CarModel *cm = car->model();
		for (uint i = 0; i < cm->_meshes.size(); i++)
			if (cm->_meshes[i] && equalsIgnoreCase(cm->_meshes[i]->name, "model"))
				model = i;
		if (model >= 0 && model < (int)car->_meshVisible.size()) {
			modelWasVisible = car->_meshVisible[model];
			car->_meshVisible[model] = true;
		}
	}
	_sound->play();
	flashWhite();
	// -PrintableSnaps: also a picture on white (Shot<N>p.bmp)
	if (Core::config().getBool("gearhead_printablesnaps"))
		save(takePicture(Vec3(0.9999f, 0.9999f, 0.9999f)), true);
	save(takePicture(Vec3(0.3f, 0.29f, 0.3f)), false);
	// The picture stays while the button is held
	Input *input = g_engine->_input;
	while (input->buttons() & 1) {
		if (!g_engine->pollOnly())
			break;
	}
	flashWhite();
	if (model >= 0 && model < (int)car->_meshVisible.size())
		car->_meshVisible[model] = modelWasVisible;
	// The workshop is repainted
	g_engine->_gfx->blit(kPageBoth, *g_engine->_res->getImage("WorkShop.tga"), 0, 0);
	m->drawCash();
	m->drawName();
	ws->refresh();
}

} // End of namespace Gearhead
