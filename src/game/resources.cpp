// SPDX-License-Identifier: GPL-3.0-or-later

#include <vector>

#include "common/algorithm.h"
#include "common/debug.h"
#include "common/stream.h"
#include "common/textconsole.h"
#include "formats/image.h"
#include "graphics/managed_surface.h"

#include "game/archive.h"
#include "game/detection.h"
#include "game/resources.h"
#include "platform/fs.h"

namespace Gearhead {

Resources::Resources() {
}

Resources::~Resources() {
	for (ImageMap::iterator it = _images.begin(); it != _images.end(); ++it)
		delete it->_value.surface;
	for (ArchiveMap::iterator it = _archives.begin(); it != _archives.end(); ++it)
		delete it->_value;
}

void Resources::init(const Graphics::PixelFormat &screenFormat) {
	_format = screenFormat;
}

Common::String Resources::normalize(const Common::String &path) {
	Common::String out;
	for (uint i = 0; i < path.size(); i++)
		out += (path[i] == '\\') ? '/' : path[i];
	while (out.hasPrefix("./"))
		out.erase(0, 2);
	return out;
}

Common::SeekableReadStream *Resources::openRaw(const Common::String &norm) {
	return Platform::openData(norm.c_str());
}

CLibArchive *Resources::getArchive(const Common::String &normArchivePath) {
	ArchiveMap::iterator it = _archives.find(normArchivePath);
	if (it != _archives.end())
		return it->_value;

	CLibArchive *archive = nullptr;
	Common::SeekableReadStream *s = openRaw(normArchivePath);
	if (s) {
		archive = new CLibArchive();
		if (!archive->open(s, normArchivePath)) {
			delete archive;
			archive = nullptr;
		}
	}
	_archives[normArchivePath] = archive;
	return archive;
}

Common::SeekableReadStream *Resources::open(const Common::String &path) {
	const Common::String norm = normalize(path);
	Common::SeekableReadStream *s = openRaw(norm);
	if (s) {
		debugC(2, kDebugResources, "open %s: file", norm.c_str());
		return s;
	}

	// Try every path prefix as an archive; the first existing one is used
	for (size_t pos = norm.findFirstOf('/'); pos != Common::String::npos; pos = norm.findFirstOf('/', pos + 1)) {
		CLibArchive *archive = getArchive(Common::String(norm.c_str(), pos) + ".dat");
		if (!archive)
			continue;
		const Common::String member = norm.substr(pos + 1);
		s = archive->createReadStreamForMember(member);
		debugC(2, kDebugResources, "open %s: %s in %s", norm.c_str(), s ? "found" : "NOT found", archive->getName().c_str());
		return s;
	}
	debugC(1, kDebugResources, "open %s: not found", norm.c_str());
	return nullptr;
}

bool Resources::exists(const Common::String &path) {
	Common::SeekableReadStream *s = open(path);
	delete s;
	return s != nullptr;
}

Common::StringArray Resources::list(const Common::String &dir, const Common::String &pattern) {
	Common::StringArray names;
	const std::vector<std::string> files = Platform::listData(normalize(dir).c_str(), pattern.c_str());
	for (const std::string &f : files) {
		bool dup = false;
		for (uint i = 0; i < names.size() && !dup; i++)
			dup = names[i].equalsIgnoreCase(f.c_str());
		if (!dup)
			names.push_back(f.c_str());
	}
	Common::sort(names.begin(), names.end());
	return names;
}

Graphics::ManagedSurface *Resources::loadImage(const Common::String &path, const Graphics::PixelFormat *format) {
	Common::SeekableReadStream *s = open(path);
	if (!s)
		return nullptr;

	Common::String ext;
	const size_t dot = path.findLastOf('.');
	if (dot != Common::String::npos)
		ext = path.substr(dot + 1);
	std::vector<byte> data((size_t)s->size());
	if (!data.empty())
		s->read(data.data(), (uint32)data.size());
	delete s;

	Formats::Image img;
	if (!Formats::decodeImage(data.data(), data.size(), ext.c_str(), img)) {
		warning("Resources: cannot decode %s", path.c_str());
		return nullptr;
	}
	const Graphics::PixelFormat &fmt = format ? *format : _format;
	Graphics::ManagedSurface *out = new Graphics::ManagedSurface(img.w, img.h, fmt);
	const byte *p = img.rgba.data();
	for (int y = 0; y < img.h; y++)
		for (int x = 0; x < img.w; x++, p += 4)
			out->setPixel(x, y, fmt.ARGBToColor(p[3], p[0], p[1], p[2]));
	return out;
}

Graphics::ManagedSurface *Resources::getImage(const Common::String &name, bool useGfxDir) {
	const Common::String path = useGfxDir ? "Data\\Gfx24\\" + name : name;
	const Common::String key = normalize(path);
	ImageMap::iterator it = _images.find(key);
	if (it != _images.end()) {
		it->_value.refs++;
		return it->_value.surface;
	}

	debugC(1, kDebugResources, "Loading Resource: %s", path.c_str());
	Graphics::ManagedSurface *img = loadImage(path);
	if (!img)
		error("Error loading bitmap resource. %s", path.c_str());

	CachedImage c;
	c.surface = img;
	c.refs = 1;
	_images[key] = c;
	return img;
}

void Resources::release(Graphics::ManagedSurface *image) {
	for (ImageMap::iterator it = _images.begin(); it != _images.end(); ++it) {
		if (it->_value.surface == image) {
			it->_value.refs--;
			return;
		}
	}
}

void Resources::purge() {
	Common::StringArray dead;
	for (ImageMap::iterator it = _images.begin(); it != _images.end(); ++it) {
		if (it->_value.refs < 1) {
			delete it->_value.surface;
			dead.push_back(it->_key);
		}
	}
	for (uint i = 0; i < dead.size(); i++)
		_images.erase(dead[i]);
}

Common::SeekableReadStream *Resources::openSound(const Common::String &name) {
	return open("Data\\Sound16\\" + name);
}

} // End of namespace Gearhead
