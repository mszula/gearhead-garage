// SPDX-License-Identifier: GPL-3.0-or-later
// The browser version's data: an installed game's files made from the CD's cabinet as they are read
#ifndef PLATFORM_WEB_DATA_H
#define PLATFORM_WEB_DATA_H

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "platform/fs.h"

namespace Platform {

/** Where mountWebData() puts the game's files (the browser version's data folder) */
constexpr const char *kWebDataMount = "/data";
/** And where it puts the optional pack of more cars */
constexpr const char *kWebCarsMount = "/cars";

/** Reads @p length bytes at @p offset of the cabinet into @p dst; false when it cannot */
typedef std::function<bool(std::uint32_t offset, std::uint32_t length, std::uint8_t *dst)> CabinetReader;

/**
 * The files of an installed game (Data\Gfx24.dat, Data\Cars\*.car, ghg.exe, ...) made from the
 * CD's data1.cab, which every file stores as [u16 size][raw DEFLATE] chunks of 10240 bytes
 * unpacked. A manifest (tools/web_manifest.py, which documents its format) tells where each
 * chunk is; a read inflates only the chunks under it, which the reader gets from the cabinet
 * (in the browser, the page's loader fetches them: web/data.js). The manifest also carries the
 * cLib archives' banners and directory entries, so that opening an archive reads nothing.
 * The cabinet may be several files one after the other, the CD's and one with the official
 * updates' files (format 2): the offsets are then in the whole, which is what the reader reads.
 * docs/WEB.md tells the whole design.
 */
class WebData : public VirtualFiles {
public:
	/** nullptr when @p manifest is not one */
	static WebData *create(const std::vector<std::uint8_t> &manifest);
	/** Where the cabinet's bytes come from (set before the first read) */
	void setReader(const CabinetReader &reader) { _reader = reader; }
	/**
	 * Whether a file's unpacked chunks stay when it is closed (they do unless told otherwise). A pack of
	 * cars, each read once and whole, would only pile up
	 */
	void setKeepUnpacked(bool keep) { _keepUnpacked = keep; }

	/** A file of the cabinet: its name, size, and where it starts in the whole */
	struct Part {
		std::string name;
		std::uint32_t size, offset;
	};
	/** The cabinet's files ("data1.cab", and "updates.cab" in format 2) */
	const std::vector<Part> &parts() const { return _parts; }

	bool isDirectory(const std::string &rel) const override;
	bool isFile(const std::string &rel) const override;
	std::vector<std::string> list(const std::string &rel) const override;
	Core::SeekableReadStream *open(const std::string &rel) override;

private:
	friend class WebDataStream;
	struct Overlay {
		std::uint32_t offset;
		std::vector<std::uint8_t> bytes;
	};
	struct File {
		std::string path;
		std::uint32_t size = 0, chunkSize = 0;
		std::vector<std::uint32_t> chunkOffsets; ///< in the cabinet, at the chunk's u16 size
		std::vector<std::uint16_t> chunkLengths; ///< DEFLATE bytes after the u16
		std::vector<Overlay> overlays;
		std::vector<std::vector<std::uint8_t>> unpacked; ///< the chunks inflated so far
		int streams = 0;                                 ///< open now
	};

	WebData() {}
	/** The unpacked chunk @p index of @p f, read and inflated when first needed; nullptr on failure */
	const std::vector<std::uint8_t> *chunk(File &f, std::uint32_t index);
	/** A stream of @p f is gone */
	void closed(File &f);
	static std::string key(const std::string &rel);

	CabinetReader _reader;
	bool _keepUnpacked = true;
	std::vector<Part> _parts;
	std::vector<File> _files;
	std::map<std::string, std::size_t> _byPath;                  ///< lower-case path -> _files
	std::map<std::string, std::vector<std::string>> _directories; ///< lower-case path -> names in it
};

/**
 * Mounts at kWebDataMount (or kWebCarsMount: @p cars) the files the manifest @p path describes, the
 * cabinet's bytes coming from @p reader: pageCabinetReader() in the browser; without one, from the
 * cabinet's files next to the manifest (tests of this layer: --web-data). False when the manifest or
 * a file of the cabinet cannot be read.
 */
bool mountWebData(const std::string &path, const CabinetReader &reader = CabinetReader(), bool cars = false);

/**
 * The browser version only (web_page.cpp): the page's loader (web/data.js) gives the cabinet's
 * bytes, from its cache or fetched, and the game waits for them (Asyncify); @p cars: those of the
 * pack of more cars
 */
CabinetReader pageCabinetReader(bool cars = false);

} // namespace Platform

#endif
