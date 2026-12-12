// Pictures stb_image does not read - WEBP, DDS, JPEG XL, TIFF, AVIF (31.10.2026, player: HD packs in WEBP too): by the
// decoders Windows has (WIC), nothing of ours to carry. A kind this Windows has no decoder for (DDS other than DXT1-DXT5:
// BC7, uncompressed; AVIF or JPEG XL without their extensions) is not read.
#pragma once
#include "core.h"

namespace dc {

// a picture into RGBA, 8 bits a channel, rows from the top; channels - 4 when some pixel is not opaque, otherwise 3
bool wic_decode(const uint8_t* data, size_t n, int& w, int& h, int& channels, std::vector<uint8_t>& rgba);

}  // namespace dc
