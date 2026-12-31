// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cstring>
#include <memory>

#include "core/stream.h"
#include "core/types.h"
#include "formats/inflate.h"
#include "platform/web_data.h"

namespace Platform {

namespace {

/** The manifest's fields in order, with bounds checks (a short manifest is not one) */
class ManifestReader {
public:
	explicit ManifestReader(const std::vector<std::uint8_t> &data) : _d(data) {}
	bool ok() const { return _ok; }
	/** Whether @p count items of @p itemSize bytes can still come: asked before there is room for them */
	bool has(std::uint32_t count, std::size_t itemSize) const { return _ok && count <= (_d.size() - _p) / itemSize; }
	std::uint32_t u32() {
		if (!need(4))
			return 0;
		const std::uint32_t v = Core::readLE32(&_d[_p]);
		_p += 4;
		return v;
	}
	std::uint16_t u16() {
		if (!need(2))
			return 0;
		const std::uint16_t v = Core::readLE16(&_d[_p]);
		_p += 2;
		return v;
	}
	std::string text() {
		const std::uint16_t n = u16();
		if (!need(n))
			return std::string();
		std::string s((const char *)&_d[_p], n);
		_p += n;
		return s;
	}
	bool bytes(std::size_t n, std::vector<std::uint8_t> &out) {
		if (!need(n))
			return false;
		out.assign(_d.begin() + _p, _d.begin() + _p + n);
		_p += n;
		return true;
	}
	void skip(std::size_t n) {
		if (need(n))
			_p += n;
	}

private:
	bool need(std::size_t n) {
		if (_ok && n <= _d.size() - _p)
			return true;
		_ok = false;
		return false;
	}
	const std::vector<std::uint8_t> &_d;
	std::size_t _p = 0;
	bool _ok = true;
};

} // namespace

/** A file of WebData: reads go to the unpacked chunks under them, or to an overlay */
class WebDataStream : public Core::SeekableReadStream {
public:
	WebDataStream(WebData *data, WebData::File *file) : _data(data), _file(file) { _file->streams++; }
	~WebDataStream() override { _data->closed(*_file); }

	uint32 read(void *dataPtr, uint32 dataSize) override {
		const WebData::File &f = *_file;
		std::uint8_t *out = (std::uint8_t *)dataPtr;
		const uint32 want = _pos >= f.size ? 0 : (uint32)std::min<int64>(dataSize, f.size - _pos);
		uint32 done = 0;
		for (const WebData::Overlay &o : f.overlays) {
			if (want && _pos >= o.offset && _pos + want <= o.offset + (int64)o.bytes.size()) {
				std::memcpy(out, &o.bytes[(std::size_t)(_pos - o.offset)], want);
				done = want;
				break;
			}
		}
		while (done < want) {
			const std::uint32_t index = (std::uint32_t)((_pos + done) / f.chunkSize);
			const std::vector<std::uint8_t> *c = _data->chunk(*_file, index);
			if (!c) {
				_err = true;
				break;
			}
			const std::size_t at = (std::size_t)(_pos + done - (int64)index * f.chunkSize);
			const uint32 take = (uint32)std::min<std::size_t>(want - done, c->size() - at);
			std::memcpy(out + done, c->data() + at, take);
			done += take;
		}
		_pos += done;
		if (done < dataSize)
			_eos = true;
		return done;
	}
	bool eos() const override { return _eos; }
	bool err() const override { return _err; }
	void clearErr() override { _eos = _err = false; }
	int64 pos() const override { return _pos; }
	int64 size() const override { return _file->size; }
	bool seek(int64 offset, int whence) override {
		const int64 p = whence == SEEK_SET ? offset : whence == SEEK_CUR ? _pos + offset : _file->size + offset;
		if (p < 0)
			return false;
		_pos = p;
		_eos = false;
		return true;
	}

private:
	WebData *_data;
	WebData::File *_file;
	int64 _pos = 0;
	bool _eos = false, _err = false;
};

std::string WebData::key(const std::string &rel) {
	std::string k = rel;
	for (char &c : k) {
		if (c == '\\')
			c = '/';
		else if (c >= 'A' && c <= 'Z')
			c = (char)(c + 32);
	}
	while (!k.empty() && k.back() == '/')
		k.pop_back();
	return k;
}

WebData *WebData::create(const std::vector<std::uint8_t> &manifest) {
	// Format 1: one cabinet; 2: its parts one after the other (the CD's, the updates')
	static const char kMagic[7] = { 'G', 'H', 'G', 'W', 'E', 'B', 0 };
	if (manifest.size() < 8 || std::memcmp(manifest.data(), kMagic, 6) != 0 || manifest[7] != 0 ||
	    (manifest[6] != '1' && manifest[6] != '2'))
		return nullptr;
	const bool parts = manifest[6] == '2';
	ManifestReader r(manifest);
	r.skip(8);
	const std::uint32_t cabSize = r.u32();
	r.skip(32); // its SHA-256: the page's loader checks the blocks
	const std::uint32_t blockSize = r.u32(), blockCount = r.u32();
	if (!blockSize || blockCount > cabSize / blockSize + 1 || !r.has(blockCount, 32))
		return nullptr;
	r.skip((std::size_t)blockCount * 32);
	std::unique_ptr<WebData> d(new WebData());
	if (parts) {
		const std::uint32_t n = r.u32();
		if (!r.ok() || !n || n > 16)
			return nullptr;
		d->_parts.resize(n);
		for (Part &p : d->_parts) {
			p.name = r.text();
			p.size = r.u32();
			const std::uint32_t first = r.u32();
			if (!r.ok() || p.name.empty() || first > cabSize / blockSize || p.size > cabSize - first * blockSize)
				return nullptr;
			p.offset = first * blockSize;
		}
	} else {
		d->_parts.push_back(Part { r.text(), cabSize, 0 });
	}
	const std::uint32_t fileCount = r.u32();
	if (!r.ok() || fileCount > 10000)
		return nullptr;
	d->_files.resize(fileCount);
	d->_directories[std::string()];
	for (File &f : d->_files) {
		f.path = r.text();
		f.size = r.u32();
		std::uint32_t offset = r.u32();
		f.chunkSize = r.u32();
		const std::uint32_t chunks = r.u32();
		if (!r.ok() || f.path.empty() || !f.chunkSize || chunks != f.size / f.chunkSize + (f.size % f.chunkSize ? 1 : 0) ||
		    !r.has(chunks, 2))
			return nullptr;
		f.chunkOffsets.resize(chunks);
		f.chunkLengths.resize(chunks);
		for (std::uint32_t i = 0; i < chunks; i++) {
			f.chunkOffsets[i] = offset;
			f.chunkLengths[i] = r.u16();
			const std::uint32_t length = 2 + f.chunkLengths[i];
			if (offset > cabSize || length > cabSize - offset)
				return nullptr;
			offset += length;
		}
		f.unpacked.resize(chunks);
		const std::uint32_t overlays = r.u32();
		if (!r.has(overlays, 8))
			return nullptr;
		f.overlays.resize(overlays);
		for (Overlay &o : f.overlays) {
			o.offset = r.u32();
			const std::uint32_t length = r.u32();
			if (!r.bytes(length, o.bytes) || o.offset > f.size || length > f.size - o.offset)
				return nullptr;
		}
		if (!r.ok())
			return nullptr;
		// The file and its folders
		const std::string k = key(f.path);
		if (d->_byPath.count(k))
			return nullptr;
		d->_byPath[k] = (std::size_t)(&f - d->_files.data());
		std::size_t from = 0;
		for (;;) {
			const std::size_t slash = f.path.find('/', from);
			const std::string parent = key(f.path.substr(0, from ? from - 1 : 0));
			const std::string name = f.path.substr(from, slash == std::string::npos ? std::string::npos : slash - from);
			std::vector<std::string> &names = d->_directories[parent];
			if (std::find_if(names.begin(), names.end(), [&](const std::string &n) { return key(n) == key(name); }) == names.end())
				names.push_back(name);
			if (slash == std::string::npos)
				break;
			d->_directories[key(f.path.substr(0, slash))];
			from = slash + 1;
		}
	}
	return d.release();
}

bool WebData::isDirectory(const std::string &rel) const {
	return _directories.count(key(rel)) != 0;
}

bool WebData::isFile(const std::string &rel) const {
	return _byPath.count(key(rel)) != 0;
}

std::vector<std::string> WebData::list(const std::string &rel) const {
	const std::map<std::string, std::vector<std::string>>::const_iterator it = _directories.find(key(rel));
	return it == _directories.end() ? std::vector<std::string>() : it->second;
}

Core::SeekableReadStream *WebData::open(const std::string &rel) {
	const std::map<std::string, std::size_t>::const_iterator it = _byPath.find(key(rel));
	return it == _byPath.end() ? nullptr : new WebDataStream(this, &_files[it->second]);
}

void WebData::closed(File &f) {
	if (--f.streams || _keepUnpacked)
		return;
	for (std::vector<std::uint8_t> &c : f.unpacked)
		std::vector<std::uint8_t>().swap(c);
}

const std::vector<std::uint8_t> *WebData::chunk(File &f, std::uint32_t index) {
	if (index >= f.unpacked.size())
		return nullptr;
	std::vector<std::uint8_t> &out = f.unpacked[index];
	if (!out.empty())
		return &out;
	const std::uint32_t length = 2 + f.chunkLengths[index];
	std::vector<std::uint8_t> raw(length);
	if (!_reader || !_reader(f.chunkOffsets[index], length, raw.data()) || Core::readLE16(raw.data()) != f.chunkLengths[index])
		return nullptr;
	std::size_t size = std::min<std::uint32_t>(f.chunkSize, f.size - index * f.chunkSize);
	if (!Formats::canInflateTo(f.chunkLengths[index], size))
		return nullptr;
	out.resize(size);
	if (!Formats::inflateRawFlushed(out.data(), &size, raw.data() + 2, f.chunkLengths[index]) || size != out.size()) {
		out.clear();
		return nullptr;
	}
	return &out;
}

bool mountWebData(const std::string &path, const CabinetReader &reader, bool cars) {
	std::unique_ptr<Core::SeekableReadStream> s(openFile(path));
	if (!s)
		return false;
	std::vector<std::uint8_t> manifest((std::size_t)s->size());
	if (!manifest.empty() && s->read(manifest.data(), (uint32)manifest.size()) != manifest.size())
		return false;
	std::unique_ptr<WebData> data(WebData::create(manifest));
	if (!data)
		return false;
	if (reader) {
		data->setReader(reader);
	} else {
		// The cabinet's files next to the manifest, each read where it is in the whole (a chunk is
		// never in two)
		const std::size_t slash = path.find_last_of("/\\");
		const std::string dir = slash == std::string::npos ? std::string() : path.substr(0, slash);
		std::vector<std::pair<WebData::Part, std::shared_ptr<Core::SeekableReadStream>>> files;
		for (const WebData::Part &p : data->parts()) {
			std::shared_ptr<Core::SeekableReadStream> f(openFile(joinPath(dir, p.name)));
			if (!f)
				return false;
			files.push_back(std::make_pair(p, f));
		}
		data->setReader([files](std::uint32_t offset, std::uint32_t length, std::uint8_t *dst) {
			for (const auto &f : files)
				if (offset >= f.first.offset && length <= f.first.size && offset - f.first.offset <= f.first.size - length)
					return f.second->seek(offset - f.first.offset) && f.second->read(dst, length) == length;
			return false;
		});
	}
	data->setKeepUnpacked(!cars);
	mountVirtualFiles(cars ? kWebCarsMount : kWebDataMount, data.release());
	return true;
}

} // namespace Platform
