// SPDX-License-Identifier: GPL-3.0-or-later
// Files: the game data (looked up without regard to case), the saves and host files
#ifndef PLATFORM_FS_H
#define PLATFORM_FS_H

#include <string>
#include <vector>

namespace Core {
class SeekableReadStream;
class WriteStream;
} // namespace Core

namespace Platform {

/** The directory with ghg.exe and Data\ (or the data files themselves) */
void setDataDir(const std::string &dir);
const std::string &dataDir();
/**
 * Opens a data file by a relative path ('/' or '\\' separated), each part
 * matched without regard to case; nullptr if missing
 */
Core::SeekableReadStream *openData(const std::string &relPath);
bool dataExists(const std::string &relPath);
/** Names of the files in data directory @p relDir matching @p pattern ('*' and '?', case-insensitive) */
std::vector<std::string> listData(const std::string &relDir, const std::string &pattern);
/** A folder with more cars than the game's own (*.car: --cars, --web-cars); "" for none */
void setCarsDir(const std::string &dir);
const std::string &carsDir();
/**
 * The read log (--read-log): every read of a data file as "READ <path> <offset> <length>"
 * (tab separated) on the standard output, among the debug lines. What the game reads and
 * when: tools/web_manifest.py orders the browser version's downloads by it (docs/WEB.md).
 */
void setReadLog(bool on);

void setSaveDir(const std::string &dir);
const std::string &saveDir();
Core::SeekableReadStream *openSave(const std::string &name);
/** Written to a temporary file and moved into place by finalize() (or the destructor) */
Core::WriteStream *createSave(const std::string &name);
bool removeSave(const std::string &name);
std::vector<std::string> listSaves(const std::string &pattern);

/** Host files by path (scripts, screenshots of the automation) */
Core::SeekableReadStream *openFile(const std::string &path);
Core::WriteStream *createFile(const std::string &path);
bool fileExists(const std::string &path);
bool isDirectory(const std::string &path);
bool makeDirectories(const std::string &path);
/** File names in a directory (no "." / ".."); empty if it cannot be read */
std::vector<std::string> listDirectory(const std::string &path);

/**
 * A read-only tree of files that answers instead of the host for the paths under its mount
 * point: openFile(), fileExists(), isDirectory() and listDirectory() go to it (the browser
 * version's data: web_data.h). Its paths are relative to the mount point, '/' separated, ""
 * for the mount point itself.
 */
class VirtualFiles {
public:
	virtual ~VirtualFiles() {}
	virtual bool isDirectory(const std::string &rel) const = 0;
	virtual bool isFile(const std::string &rel) const = 0;
	virtual std::vector<std::string> list(const std::string &rel) const = 0;
	virtual Core::SeekableReadStream *open(const std::string &rel) = 0;
};
/** Puts @p files (owned) at @p mountPoint, instead of what was mounted there before; nullptr unmounts */
void mountVirtualFiles(const std::string &mountPoint, VirtualFiles *files);

/** '*' and '?' wildcards, case-insensitive */
bool matchPattern(const char *str, const char *pattern);
std::string joinPath(const std::string &dir, const std::string &name);

} // namespace Platform

#endif
