// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_RESOURCES_H
#define GEARHEAD_RESOURCES_H

#include "common/array.h"
#include "common/hash-str.h"
#include "common/hashmap.h"
#include "common/str.h"
#include "common/str-array.h"
#include "graphics/pixelformat.h"

namespace Common {
class SeekableReadStream;
}

namespace Graphics {
class ManagedSurface;
}

namespace Gearhead {

class CLibArchive;

/**
 * File access with the semantics of the original (Resourcer + ALIBI lstream):
 * paths are DOS style ("Data\Gfx24\Fonts\Standard.tga"). A real file always
 * wins; otherwise each path prefix is tried as an archive ("Data.dat",
 * "Data\Gfx24.dat", ...) and the rest of the path is looked up inside it.
 * Files are found in the data directory without regard to case.
 */
class Resources {
public:
	Resources();
	~Resources();

	void init(const Graphics::PixelFormat &screenFormat);

	Common::SeekableReadStream *open(const Common::String &path);
	bool exists(const Common::String &path);

	/** Names (without directory) of the files in @p dir matching @p pattern (e.g. "Data\Cars", "*.car"), sorted */
	Common::StringArray list(const Common::String &dir, const Common::String &pattern);

	/**
	 * Resourcer_getImage: cached and reference counted. With @p useGfxDir the
	 * name is relative to "Data\Gfx24\" (the engine always runs the true-colour
	 * mode of the original). The surface is in the screen pixel format.
	 * Missing images are fatal, like in the original.
	 */
	Graphics::ManagedSurface *getImage(const Common::String &name, bool useGfxDir = true);
	void release(Graphics::ManagedSurface *image);
	/** Resourcer_purge: free every image whose reference count dropped below 1 */
	void purge();

	/** Uncached load, converted to @p format (default: screen format). Returns nullptr on failure. */
	Graphics::ManagedSurface *loadImage(const Common::String &path, const Graphics::PixelFormat *format = nullptr);

	/** Raw bytes of a sound file below "Data\Sound16\" (Resourcer_getSound) */
	Common::SeekableReadStream *openSound(const Common::String &name);

	const Graphics::PixelFormat &screenFormat() const { return _format; }

	static Common::String normalize(const Common::String &path);

private:
	Common::SeekableReadStream *openRaw(const Common::String &norm);
	CLibArchive *getArchive(const Common::String &normArchivePath);

	struct CachedImage {
		Graphics::ManagedSurface *surface;
		int refs;
	};

	typedef Common::HashMap<Common::String, CLibArchive *, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> ArchiveMap;
	typedef Common::HashMap<Common::String, CachedImage, Common::IgnoreCase_Hash, Common::IgnoreCase_EqualTo> ImageMap;

	ArchiveMap _archives;
	ImageMap _images;
	Graphics::PixelFormat _format;
};

} // End of namespace Gearhead

#endif // GEARHEAD_RESOURCES_H
