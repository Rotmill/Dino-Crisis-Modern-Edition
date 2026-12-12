// 07.12.2026 (S109): stb_image and stb_image_write of the core (were in convert.cpp and export.cpp) and the PNG writer - one
// place for the studio and the texture pack import (texpacks.h). Whoever builds this file in defines no stb of its own.
#include "export_log.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_WINDOWS_UTF8
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG   // 31.10.2026: HD packs (hd_import) also come as JPG, BMP, TGA
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#include "../deps/stb/stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBIW_WINDOWS_UTF8
#include "../deps/stb/stb_image_write.h"

namespace dc {

// 08.12.2026 (S110): the PNG made in memory - the texture pack import makes it on every core and writes the file apart (a few
// files at once: workers.h); the bytes are those write_png writes
bool encode_png(int w, int h, const uint32_t* rgba, Bytes& out) {
    out.clear();
    stbi_write_png_to_func(
        [](void* ctx, void* data, int size) {
            Bytes* o = (Bytes*)ctx;
            o->insert(o->end(), (uint8_t*)data, (uint8_t*)data + size);
        },
        &out, w, h, 4, rgba, w * 4);
    return !out.empty();
}

bool write_png(const fs::path& p, int w, int h, const uint32_t* rgba) {
    Bytes out;
    return encode_png(w, h, rgba, out) && write_file(p, out.data(), out.size());
}

}  // namespace dc
