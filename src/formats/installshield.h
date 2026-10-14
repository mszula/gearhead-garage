// SPDX-License-Identifier: GPL-3.0-or-later
// InstallShield 5 cabinets (the game's CD: data1.cab, with the file list in data1.hdr or in data1.cab)
#ifndef FORMATS_INSTALLSHIELD_H
#define FORMATS_INSTALLSHIELD_H

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/str.h"
#include "core/stream.h"

namespace Formats {

class InstallShieldCabinet {
public:
	/** Opens a file of the cabinet set by name ("data1.cab", "data1.hdr"); nullptr if missing */
	typedef std::function<Core::SeekableReadStream *(const std::string &name)> Opener;

	/** Reads the file list; @p base is the name without "1.cab" (e.g. "data") */
	bool open(const Opener &opener, const std::string &base = "data");

	/** Files by bare name (the cabinet's directories are not kept), case-insensitive */
	bool hasFile(const std::string &name) const { return _files.count(name) != 0; }
	/** The decompressed file, or nullptr */
	Core::SeekableReadStream *openFile(const std::string &name) const;
	/** The names matching @p pattern ('*' and '?'), sorted */
	std::vector<std::string> list(const std::string &pattern) const;
	std::size_t fileCount() const { return _files.size(); }

private:
	enum Flags { kSplit = 1, kObfuscated = 2, kCompressed = 4, kInvalid = 8 };
	struct Entry {
		std::string name;
		std::uint32_t uncompressedSize = 0, compressedSize = 0, offset = 0;
		std::uint16_t flags = 0;
	};

	Opener _opener;
	std::string _volume;
	std::unordered_map<std::string, Entry, Core::IgnoreCaseHash, Core::IgnoreCaseEqual> _files;
};

} // namespace Formats

#endif
