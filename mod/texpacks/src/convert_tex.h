// 07.12.2026 (S109): the pictures of mods for the game - out of convert.cpp: textures PNG -> textures\index.txt (the game shows
// a picture of any size instead of its texture), the 2D screens into their files or screens\index.txt. Apart from convert.cpp so
// that the texture pack import (texpacks.h) builds without the rest of it
#pragma once
#include "convert_report.h"
#include "export_log.h"
#include "library.h"

namespace dc {

// 31.10.2026: textures for the mod check (modcheck.cpp) as Convert all takes them
bool texture_owner_file(const DiscFile& f);   // a file whose models carry textures (rooms, doors, characters, items)
// the game file whose texture windows a folder of mods holds (characters\regina, rooms\ST100, textures\ST100...)
const DiscFile* texture_folder_owner(Disc& d, const Library& lib, const std::string& cat, const std::string& folder);
// the PNG is the game's picture (size and pixels; where both are transparent, only that): not edited
bool png_same_pixels(const fs::path& p, int w, int h, const std::vector<uint32_t>& rgba);
// 21.11.2026 (the section Interface, iface_map.cpp): the content key of a texture window, as the game's (trep_key_vram)
uint64_t texture_window_key(const Vram& v, uint16_t tpage, int cx, int cy, int u0, int v0, int u1, int v1);
bool png_same_as_crop(const fs::path& p, const TexCrop& c);
// Convert all's pictures: the textures of the folders of mods (textures, characters, weapons, items, doors, rooms) into
// textures\index.txt; one 2D screen (pd - mods\screens\<FILE>, out - its file in mods); the list of the screens bigger than
// 320x240 (mods\screens\index.txt)
void convert_textures(Disc& d, const Library& lib, const fs::path& mods, ConvertReport& rep, ExportLog* log);
bool convert_screen(Disc& d, const DiscFile& f, const fs::path& pd, const fs::path& out, ConvertReport& rep);
void write_screen_index(const fs::path& mods, ConvertReport& rep);
// a package of pictures only (Texture Packs: what hd_import writes) built as Convert all builds its pictures - the screens, the
// textures, the map screen's pictures, screens\index.txt; rooms, models, motions and their lists are not looked at (Convert all
// builds them)
void convert_tex_pack(Disc& d, const Library& lib, const fs::path& mods, ConvertReport& rep);

}  // namespace dc
