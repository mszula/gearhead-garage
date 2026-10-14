// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FORMATS_INFLATE_H
#define FORMATS_INFLATE_H

#include <cstddef>
#include <cstdint>

namespace Formats {

/**
 * Decompresses a raw DEFLATE stream (RFC 1951) into @p dst. @p dstLen is the
 * room in @p dst on entry and the decompressed size on return.
 */
bool inflateRaw(std::uint8_t *dst, std::size_t *dstLen, const std::uint8_t *src, std::size_t srcLen);

/** A zlib stream (RFC 1950: header, DEFLATE data, Adler-32 checked) */
bool inflateZlib(std::uint8_t *dst, std::size_t *dstLen, const std::uint8_t *src, std::size_t srcLen);

} // namespace Formats

#endif
