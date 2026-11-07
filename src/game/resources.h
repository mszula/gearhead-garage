// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_RESOURCES_H
#define GEARHEAD_RESOURCES_H

#include "game/base.h"

namespace Formats {
class InstallShieldCabinet;
}

namespace Gearhead {

class CLibArchive;

/**
 * File access with the semantics of the original (Resourcer + ALIBI lstream):
 * paths are DOS style ("Data\Gfx24\Fonts\Standard.tga"). A real file always
 * wins; otherwise each path prefix is tried as an archive ("Data.dat",
 * "Data\Gfx24.dat", ...) and the rest of the path is looked up inside it.
 * Files are found in the data directory without regard to case. When the game
 * runs from the CD, files are also looked up by bare name in the (flat)
 * InstallShield cabinet.
 */
class Resources {
public:
	Resources();
	~Resources();

	/** @p cabinet: the CD's InstallShield cabinet, or nullptr (owned) */
	void init(const PixelFormat &screenFormat, Formats::InstallShieldCabinet *cabinet = nullptr);

	SeekableReadStream *open(const std::string &path);
	bool exists(const std::string &path);

	/** Names (without directory) of the files in @p dir matching @p pattern (e.g. "Data\Cars", "*.car"), sorted */
	std::vector<std::string> list(const std::string &dir, const std::string &pattern);

	/**
	 * Resourcer_getImage: cached and reference counted. With @p useGfxDir the
	 * name is relative to "Data\Gfx24\" (the engine always runs the true-colour
	 * mode of the original). The surface is in the screen pixel format.
	 * Missing images are fatal, like in the original.
	 */
	Surface *getImage(const std::string &name, bool useGfxDir = true);
	void release(Surface *image);
	/** Resourcer_purge: free every image whose reference count dropped below 1 */
	void purge();

	/** Uncached load, converted to @p format (default: screen format). Returns nullptr on failure. */
	Surface *loadImage(const std::string &path, const PixelFormat *format = nullptr);

	/** Raw bytes of a sound file below "Data\Sound16\" (Resourcer_getSound) */
	SeekableReadStream *openSound(const std::string &name);
	/** Whether openSound() would find @p name, from the archive's directory (no data read) */
	bool hasSound(const std::string &name);

	const PixelFormat &screenFormat() const { return _format; }

	static std::string normalize(const std::string &path);

private:
	SeekableReadStream *openRaw(const std::string &norm);
	/** open() without opening: a file, a cabinet file, or a member of the first archive found */
	bool has(const std::string &path);
	CLibArchive *getArchive(const std::string &normArchivePath);

	struct CachedImage {
		Surface *surface;
		int refs;
	};

	typedef std::unordered_map<std::string, CLibArchive *, IgnoreCaseHash, IgnoreCaseEqual> ArchiveMap;
	typedef std::unordered_map<std::string, CachedImage, IgnoreCaseHash, IgnoreCaseEqual> ImageMap;

	ArchiveMap _archives;
	ImageMap _images;
	Formats::InstallShieldCabinet *_cabinet = nullptr;
	PixelFormat _format;
};

} // End of namespace Gearhead

#endif // GEARHEAD_RESOURCES_H
