// SPDX-License-Identifier: GPL-3.0-or-later

#include <vector>

#include "formats/image.h"
#include "formats/installshield.h"
#include "game/archive.h"
#include "game/base.h"
#include "game/detection.h"
#include "game/resources.h"
#include "platform/fs.h"

namespace Gearhead {

Resources::Resources() {
}

Resources::~Resources() {
	for (ImageMap::iterator it = _images.begin(); it != _images.end(); ++it)
		delete it->second.surface;
	for (ArchiveMap::iterator it = _archives.begin(); it != _archives.end(); ++it)
		delete it->second;
	delete _cabinet;
}

void Resources::init(const PixelFormat &screenFormat, Formats::InstallShieldCabinet *cabinet) {
	_format = screenFormat;
	_cabinet = cabinet;
}

std::string Resources::normalize(const std::string &path) {
	std::string out;
	for (uint i = 0; i < path.size(); i++)
		out += (path[i] == '\\') ? '/' : path[i];
	while (startsWith(out, "./"))
		out.erase(0, 2);
	return out;
}

SeekableReadStream *Resources::openRaw(const std::string &norm) {
	SeekableReadStream *s = Platform::openData(norm);
	if (s || !_cabinet)
		return s;
	// The cabinet has no directories: look the file up by name
	const size_t slash = norm.rfind('/');
	const std::string base = slash == std::string::npos ? norm : norm.substr(slash + 1);
	return _cabinet->hasFile(base) ? _cabinet->openFile(base) : nullptr;
}

CLibArchive *Resources::getArchive(const std::string &normArchivePath) {
	ArchiveMap::iterator it = _archives.find(normArchivePath);
	if (it != _archives.end())
		return it->second;

	CLibArchive *archive = nullptr;
	SeekableReadStream *s = openRaw(normArchivePath);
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

SeekableReadStream *Resources::open(const std::string &path) {
	const std::string norm = normalize(path);
	SeekableReadStream *s = openRaw(norm);
	if (s) {
		debugC(2, kDebugResources, "open %s: file", norm.c_str());
		return s;
	}

	// Try every path prefix as an archive; the first existing one is used
	for (size_t pos = norm.find('/'); pos != std::string::npos; pos = norm.find('/', pos + 1)) {
		CLibArchive *archive = getArchive(std::string(norm.c_str(), pos) + ".dat");
		if (!archive)
			continue;
		const std::string member = substrOf(norm, pos + 1);
		s = archive->createReadStreamForMember(member);
		debugC(2, kDebugResources, "open %s: %s in %s", norm.c_str(), s ? "found" : "NOT found", archive->getName().c_str());
		return s;
	}
	debugC(1, kDebugResources, "open %s: not found", norm.c_str());
	return nullptr;
}

bool Resources::has(const std::string &path) {
	const std::string norm = normalize(path);
	if (Platform::dataExists(norm))
		return true;
	if (_cabinet) {
		const size_t slash = norm.rfind('/');
		if (_cabinet->hasFile(slash == std::string::npos ? norm : norm.substr(slash + 1)))
			return true;
	}
	for (size_t pos = norm.find('/'); pos != std::string::npos; pos = norm.find('/', pos + 1)) {
		CLibArchive *archive = getArchive(std::string(norm.c_str(), pos) + ".dat");
		if (archive)
			return archive->hasFile(substrOf(norm, pos + 1));
	}
	return false;
}

bool Resources::exists(const std::string &path) {
	SeekableReadStream *s = open(path);
	delete s;
	return s != nullptr;
}

std::vector<std::string> Resources::list(const std::string &dir, const std::string &pattern) {
	std::vector<std::string> names;
	std::vector<std::string> files = Platform::listData(normalize(dir), pattern);
	if (_cabinet) {
		const std::vector<std::string> inCab = _cabinet->list(pattern);
		files.insert(files.end(), inCab.begin(), inCab.end());
	}
	for (const std::string &f : files) {
		bool dup = false;
		for (uint i = 0; i < names.size() && !dup; i++)
			dup = equalsIgnoreCase(names[i], f.c_str());
		if (!dup)
			names.push_back(f.c_str());
	}
	std::stable_sort(names.begin(), names.end());
	return names;
}

Surface *Resources::loadImage(const std::string &path, const PixelFormat *format) {
	SeekableReadStream *s = open(path);
	if (!s)
		return nullptr;

	std::string ext;
	const size_t dot = path.rfind('.');
	if (dot != std::string::npos)
		ext = substrOf(path, dot + 1);
	std::vector<byte> data((size_t)s->size());
	if (!data.empty())
		s->read(data.data(), (uint32)data.size());
	delete s;

	Formats::Image img;
	if (!Formats::decodeImage(data.data(), data.size(), ext.c_str(), img)) {
		warning("Resources: cannot decode %s", path.c_str());
		return nullptr;
	}
	const PixelFormat &fmt = format ? *format : _format;
	Surface *out = new Surface(img.w, img.h, fmt);
	const byte *p = img.rgba.data();
	for (int y = 0; y < img.h; y++)
		for (int x = 0; x < img.w; x++, p += 4)
			out->setPixel(x, y, fmt.ARGBToColor(p[3], p[0], p[1], p[2]));
	return out;
}

Surface *Resources::getImage(const std::string &name, bool useGfxDir) {
	const std::string path = useGfxDir ? "Data\\Gfx24\\" + name : name;
	const std::string key = normalize(path);
	ImageMap::iterator it = _images.find(key);
	if (it != _images.end()) {
		it->second.refs++;
		return it->second.surface;
	}

	debugC(1, kDebugResources, "Loading Resource: %s", path.c_str());
	Surface *img = loadImage(path);
	if (!img)
		error("Error loading bitmap resource. %s", path.c_str());

	CachedImage c;
	c.surface = img;
	c.refs = 1;
	_images[key] = c;
	return img;
}

void Resources::release(Surface *image) {
	for (ImageMap::iterator it = _images.begin(); it != _images.end(); ++it) {
		if (it->second.surface == image) {
			it->second.refs--;
			return;
		}
	}
}

void Resources::purge() {
	std::vector<std::string> dead;
	for (ImageMap::iterator it = _images.begin(); it != _images.end(); ++it) {
		if (it->second.refs < 1) {
			delete it->second.surface;
			dead.push_back(it->first);
		}
	}
	for (uint i = 0; i < dead.size(); i++)
		_images.erase(dead[i]);
}

SeekableReadStream *Resources::openSound(const std::string &name) {
	return open("Data\\Sound16\\" + name);
}

bool Resources::hasSound(const std::string &name) {
	return has("Data\\Sound16\\" + name);
}

} // End of namespace Gearhead
