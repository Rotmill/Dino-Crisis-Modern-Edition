// HD texture packs into mods (31.10.2026). Player: "HD texture mods for the PlayStation or the PC - their structure, so that
// the modding tool just takes them in, converts, and it all works at once, almost automatically" (for Dino Crisis).
// A pack is a folder of pictures at any depth or an archive of it (zip, rar, 7z - unpack.h); PNG, JPG, BMP, TGA, and WEBP,
// DDS, JPEG XL, TIFF by the decoders of Windows (wic.h). Each picture finds the game's texture it stands for:
//   1) the studio's own names (Export: tp0016_cx1008_cy505_u0-63_v0-127.png) - page, palette and window from the name, the
//      game file from the folders (rooms\ST100, characters\regina...) or, when several files have that window, by the picture;
//   2) DuckStation's names (Texture Replacement 2.0: texupload-P4-<src hash>-<palette hash>-32x32-0-8-128x24-P0-15.png,
//      texpage-...): the upload by its hash - XXH3-64 of the uploaded words, as DuckStation counts it (the game sends the
//      pictures of a file in 32x32 tiles) - or, when no tile has that hash, by the picture among the tiles of that size; the
//      palette by its hash or by the picture; config.yaml Aliases - more names for one picture;
//   3) pages by their number in a folder of their room (the PC version's pages; Classic REbirth's HD mod: HD\ST100\p05.png -
//      VRAM page 5 of ST100 as its textures see it, 256 x 256 texels at any scale): the room's windows on that page, each
//      compared only where its polygons draw (a window shares its box with other palettes). A page has one colouring, the
//      PlayStation draws some windows with other palettes: the same picture in other colours (its edges where the game's are)
//      is turned into the window's palette - the colours of the game, the edges and detail of the page; another picture there -
//      left out (the game's texels stay); windows of other files at the same texels - by the picture;
//   4) any other name (packs of the Dreamcast version, renamed dumps): by the picture - a whole texture of the game at any
//      scale, or a page of 256 texels across with the textures at their own windows, or a whole 2D screen (4:3);
//   5) DuckStation's whole VRAM writes (vram-write-<XXH3-128 of the words>.png): in this game its 2D screens - title, menus,
//      endings, 320x240 in one write - by the hash, or by the picture when no screen has it.
// What is found is written where Export puts the game's textures, under the same names (mods\<cat>\<folder>\tp*.png); pieces
// (DuckStation's tiles) are put together into whole textures over the game's own texels. Convert all then lists them for the
// game (mods\textures\index.txt). The game takes alpha below 0.5 as a hole and the blending from its own texel. Screens go to
// mods\screens\<FILE>\image.png (image_2.png...) at their own size, opaque: Convert all bakes a 320x240 one into the file and
// lists a bigger one in mods\screens\index.txt - the game shows it instead.
#pragma once
#include <functional>
#include <memory>

#include "export_log.h"   // 07.12.2026 (S109): not export.h - the texture pack import builds without it
#include "library.h"

namespace dc {

class Progress;   // workers.h (08.12.2026, S110): the progress for a window

// 08.12.2026 (S112, the main session's request: "the index one per run, shared by all the packs; the index on every core, the
// result in the files' order, the files byte for byte as now"): the index the pictures are placed by - the texture windows,
// palettes and upload tiles of every room, door, character and item file of the disc (hd_index_files of them), read on every
// core (workers.h: work_in_order), the same as one file after another. One for all the packs of a run (texpacks_run): the
// first pack with pictures builds it, the others take it as it is (no pack with pictures - none built); step(done, total) -
// its progress, the files read, from the calling thread; release - the index given back (texpacks_run: after its last pack,
// before the build - as each import's own was gone by then till S111). Without one each import builds its own, as till S111
class HdIndexShare {
public:
    explicit HdIndexShare(std::function<void(int done, int total)> step_fn = nullptr);
    ~HdIndexShare();
    HdIndexShare(const HdIndexShare&) = delete;
    HdIndexShare& operator=(const HdIndexShare&) = delete;
    std::function<void(int done, int total)> step;
    struct Built;                    // hd_import.cpp
    std::unique_ptr<Built> built;    // the index, once built
    void release();
};
int hd_index_files(const Disc& d);   // the files the index reads

struct HdReport {
    std::vector<std::string> lines;   // the summary first, then what was not placed and why
    std::vector<std::string> done;    // every texture written: from which pictures
    int images = 0, by_name = 0, by_page = 0, by_hash = 0, by_picture = 0, unmatched = 0, unsupported = 0;
    int written = 0, pieced = 0, recoloured = 0, same = 0, kept = 0, errors = 0;
    int screens = 0;                  // 2D screens written (mods\screens\<FILE>\image.png)
};

// replace: pictures already in mods are overwritten (otherwise they stay and the pack's one is left out). 07.12.2026 (S108):
// keep_in - one more folder whose pictures at the same place stay, replace or not (the own files of mods: the package Texture
// Packs the pack goes into is over them in the game)
void hd_import(Disc& d, const Library& lib, const fs::path& pack, const fs::path& mods, bool replace, HdReport& rep,
               ExportLog* log = nullptr, const fs::path& keep_in = fs::path(), HdIndexShare* share = nullptr);   // hd_import_arc.cpp
// 07.12.2026 (S109): a folder of pictures only - hd_import without the archives (the texture pack import of the game,
// texpacks.h); shown - how the report names it. 08.12.2026 (S110): on every core (workers.h); progress - its stages 1 (the
// pictures placed) and 2 (the textures written), or none. 08.12.2026 (S112): share (hd_import's too) - the index of a run's
// packs, built by the first with pictures (its step - the progress of that); none - the import's own
void hd_import_dir(Disc& d, const Library& lib, const fs::path& dir, const std::string& shown, const fs::path& mods, bool replace,
                   HdReport& rep, ExportLog* log = nullptr, const fs::path& keep_in = fs::path(), Progress* progress = nullptr,
                   HdIndexShare* share = nullptr);

// XXH3-64 (xxHash 0.8.0) - the hash DuckStation names textures by; for the self-check
uint64_t hd_xxh3(const void* data, size_t n);
// XXH3-128, high then low in 32 hex digits - DuckStation's name of a VRAM write; for the self-check
std::string hd_xxh128(const void* data, size_t n);
// a file's upload tiles with their hashes, its texture windows and palettes (JSON) - for the checks of hd_import
std::string hd_file_json(Disc& d, const DiscFile& f);

}  // namespace dc
