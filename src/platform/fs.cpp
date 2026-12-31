// SPDX-License-Identifier: GPL-3.0-or-later
#include <cerrno>
#include <cstdio>
#include <map>
#include <mutex>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <memory>

#include "core/stream.h"
#include "platform/fs.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

// The browser version's page writes the saves and the settings back to IndexedDB after a change
EM_JS(void, ghgFilesChanged, (), {
	if (Module.ghgFilesChanged)
		Module.ghgFilesChanged();
});
#endif

namespace Platform {

namespace {

bool g_readLog = false;

/** A file was written or removed (the browser version keeps the files in IndexedDB) */
void filesChanged() {
#ifdef __EMSCRIPTEN__
	ghgFilesChanged();
#endif
}
std::map<std::string, std::unique_ptr<VirtualFiles>> g_mounts; ///< by mount point

/** The mounted tree whose mount point @p path is under, with @p path relative to it */
VirtualFiles *mounted(const std::string &path, std::string &rel) {
	for (const auto &m : g_mounts) {
		size_t i = m.first.size();
		if (path.compare(0, i, m.first) != 0 || (i < path.size() && path[i] != '/' && path[i] != '\\'))
			continue;
		while (i < path.size() && (path[i] == '/' || path[i] == '\\'))
			i++;
		rel = path.substr(i);
		for (char &c : rel)
			if (c == '\\')
				c = '/';
		while (!rel.empty() && rel.back() == '/')
			rel.pop_back();
		return m.second.get();
	}
	return nullptr;
}

#ifdef _WIN32
std::wstring widen(const std::string &s) {
	if (s.empty())
		return std::wstring();
	const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
	std::wstring w(n, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
	return w;
}

std::string narrow(const wchar_t *w) {
	const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
	std::string s(n > 0 ? n - 1 : 0, '\0');
	if (n > 1)
		WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
	return s;
}
#endif

FILE *openFileRaw(const std::string &path, const char *mode) {
#ifdef _WIN32
	return _wfopen(widen(path).c_str(), widen(mode).c_str());
#else
	return std::fopen(path.c_str(), mode);
#endif
}

class StdioReadStream : public Core::SeekableReadStream {
public:
	/** @p logName: the name its reads are logged with (setReadLog), or empty */
	explicit StdioReadStream(FILE *f, const std::string &logName = std::string()) : _f(f), _eos(false), _logName(logName) {
		std::fseek(_f, 0, SEEK_END);
		_size = std::ftell(_f);
		std::fseek(_f, 0, SEEK_SET);
	}
	~StdioReadStream() override { std::fclose(_f); }
	uint32 read(void *p, uint32 n) override {
		if (g_readLog && !_logName.empty())
			std::printf("READ\t%s\t%ld\t%u\n", _logName.c_str(), std::ftell(_f), n);
		const size_t got = std::fread(p, 1, n, _f);
		if (got < n)
			_eos = true;
		return (uint32)got;
	}
	bool eos() const override { return _eos; }
	bool err() const override { return std::ferror(_f) != 0; }
	void clearErr() override {
		_eos = false;
		std::clearerr(_f);
	}
	int64 pos() const override { return std::ftell(_f); }
	int64 size() const override { return _size; }
	bool seek(int64 offset, int whence) override {
		_eos = false;
		return std::fseek(_f, (long)offset, whence) == 0;
	}

private:
	FILE *_f;
	int64 _size;
	bool _eos;
	std::string _logName;
};

/**
 * The bytes written to @p f are on the disk when this returns, as far as the system tells: without it a
 * rename may get there before them, and a handheld switched off just then keeps an empty file. False when
 * the disk is full or broken; a file system that knows no such request is not an error.
 */
bool syncFile(FILE *f) {
	if (std::fflush(f) != 0)
		return false;
#if defined(__EMSCRIPTEN__)
	return true; // (files in memory: the page writes them to IndexedDB)
#elif defined(_WIN32)
	return _commit(_fileno(f)) == 0 || (errno != EIO && errno != ENOSPC);
#else
	return fsync(fileno(f)) == 0 || (errno != EIO && errno != ENOSPC);
#endif
}

/** Writes to <path>.tmp, renamed over <path> when finalized */
class StdioWriteStream : public Core::WriteStream {
public:
	StdioWriteStream(FILE *f, const std::string &tmp, const std::string &path)
		: _f(f), _tmp(tmp), _path(path), _err(false) {}
	~StdioWriteStream() override { finalize(); }
	uint32 write(const void *p, uint32 n) override {
		if (!_f)
			return 0;
		const size_t put = std::fwrite(p, 1, n, _f);
		if (put < n)
			_err = true;
		return (uint32)put;
	}
	bool flush() override { return _f && std::fflush(_f) == 0; }
	void finalize() override {
		if (!_f)
			return;
		if (!_err && !syncFile(_f))
			_err = true;
		if (std::fclose(_f) != 0)
			_err = true;
		_f = nullptr;
		if (_tmp.empty())
			return;
		if (_err) {
#ifdef _WIN32
			DeleteFileW(widen(_tmp).c_str());
#else
			std::remove(_tmp.c_str());
#endif
			return;
		}
#ifdef _WIN32
		if (!MoveFileExW(widen(_tmp).c_str(), widen(_path).c_str(), MOVEFILE_REPLACE_EXISTING))
			_err = true;
#else
		if (std::rename(_tmp.c_str(), _path.c_str()) != 0)
			_err = true;
#endif
		if (!_err)
			filesChanged();
	}
	bool err() const override { return _err; }
	int64 pos() const override { return _f ? std::ftell(_f) : 0; }

private:
	FILE *_f;
	std::string _tmp, _path;
	bool _err;
};

std::string g_dataDir, g_carsDir, g_saveDir;
std::mutex g_cacheLock;
std::map<std::string, std::vector<std::string>> g_dirCache;

int lower(int c) {
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

bool equalNoCase(const std::string &a, const std::string &b) {
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); i++)
		if (lower((unsigned char)a[i]) != lower((unsigned char)b[i]))
			return false;
	return true;
}

const std::vector<std::string> &cachedListing(const std::string &dir) {
	std::lock_guard<std::mutex> l(g_cacheLock);
	std::map<std::string, std::vector<std::string>>::iterator it = g_dirCache.find(dir);
	if (it == g_dirCache.end())
		it = g_dirCache.emplace(dir, listDirectory(dir)).first;
	return it->second;
}

std::vector<std::string> splitPath(const std::string &rel) {
	std::vector<std::string> parts;
	std::string cur;
	for (char c : rel) {
		if (c == '/' || c == '\\') {
			if (!cur.empty() && cur != ".")
				parts.push_back(cur);
			cur.clear();
		} else {
			cur += c;
		}
	}
	if (!cur.empty() && cur != ".")
		parts.push_back(cur);
	return parts;
}

/** The real path of a data file, each part matched without regard to case; "" if missing */
std::string resolveData(const std::string &relPath, bool wantDir) {
	if (g_dataDir.empty())
		return std::string();
	std::string path = g_dataDir;
	const std::vector<std::string> parts = splitPath(relPath);
	for (size_t i = 0; i < parts.size(); i++) {
		const std::vector<std::string> &entries = cachedListing(path);
		const std::string *found = nullptr;
		for (const std::string &e : entries) {
			if (e == parts[i]) {
				found = &e;
				break;
			}
			if (!found && equalNoCase(e, parts[i]))
				found = &e;
		}
		if (!found)
			return std::string();
		path = joinPath(path, *found);
	}
	if (wantDir ? !isDirectory(path) : isDirectory(path))
		return std::string();
	return path;
}

} // namespace

std::string joinPath(const std::string &dir, const std::string &name) {
	if (dir.empty())
		return name;
	const char last = dir[dir.size() - 1];
	if (last == '/' || last == '\\')
		return dir + name;
	return dir + "/" + name;
}

bool matchPattern(const char *str, const char *pattern) {
	// Iterative wildcard match with backtracking to the last '*'
	const char *s = str, *p = pattern, *star = nullptr, *mark = nullptr;
	while (*s) {
		if (*p == '?' || (*p && *p != '*' && lower((unsigned char)*p) == lower((unsigned char)*s))) {
			s++;
			p++;
		} else if (*p == '*') {
			star = p++;
			mark = s;
		} else if (star) {
			p = star + 1;
			s = ++mark;
		} else {
			return false;
		}
	}
	while (*p == '*')
		p++;
	return !*p;
}

void mountVirtualFiles(const std::string &mountPoint, VirtualFiles *files) {
	std::lock_guard<std::mutex> l(g_cacheLock);
	std::string point = mountPoint;
	while (point.size() > 1 && (point.back() == '/' || point.back() == '\\'))
		point.pop_back();
	if (files)
		g_mounts[point].reset(files);
	else
		g_mounts.erase(point);
	g_dirCache.clear();
}

std::vector<std::string> listDirectory(const std::string &path) {
	std::string rel;
	if (VirtualFiles *v = mounted(path, rel))
		return v->list(rel);
	std::vector<std::string> names;
#ifdef _WIN32
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW(widen(joinPath(path, "*")).c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE)
		return names;
	do {
		const std::string n = narrow(fd.cFileName);
		if (n != "." && n != "..")
			names.push_back(n);
	} while (FindNextFileW(h, &fd));
	FindClose(h);
#else
	DIR *d = opendir(path.c_str());
	if (!d)
		return names;
	while (struct dirent *e = readdir(d)) {
		const std::string n = e->d_name;
		if (n != "." && n != "..")
			names.push_back(n);
	}
	closedir(d);
#endif
	return names;
}

bool isDirectory(const std::string &path) {
	std::string rel;
	if (const VirtualFiles *v = mounted(path, rel))
		return v->isDirectory(rel);
#ifdef _WIN32
	const DWORD a = GetFileAttributesW(widen(path).c_str());
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
	struct stat st;
	return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

bool fileExists(const std::string &path) {
	std::string rel;
	if (const VirtualFiles *v = mounted(path, rel))
		return v->isFile(rel) || v->isDirectory(rel);
#ifdef _WIN32
	return GetFileAttributesW(widen(path).c_str()) != INVALID_FILE_ATTRIBUTES;
#else
	struct stat st;
	return stat(path.c_str(), &st) == 0;
#endif
}

bool makeDirectories(const std::string &path) {
	std::string cur;
	for (size_t i = 0; i <= path.size(); i++) {
		if (i == path.size() || path[i] == '/' || path[i] == '\\') {
			if (!cur.empty() && !isDirectory(cur)) {
#ifdef _WIN32
				if (!CreateDirectoryW(widen(cur).c_str(), nullptr) && !isDirectory(cur))
					return false;
#else
				if (mkdir(cur.c_str(), 0755) != 0 && !isDirectory(cur))
					return false;
#endif
			}
		}
		if (i < path.size())
			cur += path[i];
	}
	return true;
}

Core::SeekableReadStream *openFile(const std::string &path) {
	std::string rel;
	if (VirtualFiles *v = mounted(path, rel))
		return v->open(rel);
	FILE *f = openFileRaw(path, "rb");
	return f ? new StdioReadStream(f) : nullptr;
}

Core::WriteStream *createFile(const std::string &path) {
	const std::string tmp = path + ".tmp";
	FILE *f = openFileRaw(tmp, "wb");
	return f ? new StdioWriteStream(f, tmp, path) : nullptr;
}

void setDataDir(const std::string &dir) {
	g_dataDir = dir;
	std::lock_guard<std::mutex> l(g_cacheLock);
	g_dirCache.clear();
}

const std::string &dataDir() {
	return g_dataDir;
}

void setCarsDir(const std::string &dir) {
	g_carsDir = dir;
}

const std::string &carsDir() {
	return g_carsDir;
}

Core::SeekableReadStream *openData(const std::string &relPath) {
	const std::string path = resolveData(relPath, false);
	if (path.empty())
		return nullptr;
	std::string rel;
	if (VirtualFiles *v = mounted(path, rel))
		return v->open(rel);
	FILE *f = openFileRaw(path, "rb");
	return f ? new StdioReadStream(f, relPath) : nullptr;
}

void setReadLog(bool on) {
	g_readLog = on;
}

bool dataExists(const std::string &relPath) {
	return !resolveData(relPath, false).empty();
}

std::vector<std::string> listData(const std::string &relDir, const std::string &pattern) {
	std::vector<std::string> out;
	const std::string dir = splitPath(relDir).empty() ? g_dataDir : resolveData(relDir, true);
	if (dir.empty())
		return out;
	for (const std::string &n : cachedListing(dir))
		if (matchPattern(n.c_str(), pattern.c_str()) && !isDirectory(joinPath(dir, n)))
			out.push_back(n);
	return out;
}

void setSaveDir(const std::string &dir) {
	g_saveDir = dir;
	makeDirectories(dir);
}

const std::string &saveDir() {
	return g_saveDir;
}

Core::SeekableReadStream *openSave(const std::string &name) {
	return openFile(joinPath(g_saveDir, name));
}

Core::WriteStream *createSave(const std::string &name) {
	return createFile(joinPath(g_saveDir, name));
}

bool removeSave(const std::string &name) {
	const std::string path = joinPath(g_saveDir, name);
#ifdef _WIN32
	const bool ok = DeleteFileW(widen(path).c_str()) != 0;
#else
	const bool ok = std::remove(path.c_str()) == 0;
#endif
	if (ok)
		filesChanged();
	return ok;
}

std::vector<std::string> listSaves(const std::string &pattern) {
	std::vector<std::string> out;
	for (const std::string &n : listDirectory(g_saveDir))
		if (matchPattern(n.c_str(), pattern.c_str()))
			out.push_back(n);
	return out;
}

} // namespace Platform
