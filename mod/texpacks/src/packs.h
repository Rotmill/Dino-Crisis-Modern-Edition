// Mod packages (10.10.2026, player: "each mod in its own folder, a manager in the studio: on, off, order, conflicts").
// A package is a folder of mods with mod.json and the layout of mods inside (textures, characters, rooms, sound, other...).
// The game reads them itself (dc_mods.c): the own files of mods first, then the packages that are on, in the order of
// mods\load_order.txt (a line - a folder, "-" in front - off; the ones not listed - on, after them, by name); a file with the
// same path is taken from the later one, the lists (index.txt, names.txt) and the game's program data are merged.
#pragma once
#include <set>

#include "core.h"

namespace dc {

struct ModPack {
    std::string dir;                      // folder under mods (UTF-8)
    std::string name, author, version, description;
    bool on = true;
    int files = 0;                        // files it carries (mod.json, preview.png, readme.txt not counted)
    std::vector<std::string> wins;        // its files that a layer before it has too (it wins)
    std::vector<std::string> loses;       // its files that a later layer takes over
    bool merged = false;                  // 08.11.2026: mods\_merged, made by Merge (pack_merge.h): kept last, not a layer of the others
};

struct PackSet {
    fs::path mods;
    int own_files = 0;                    // files of mods outside the packages (names.txt, load_order.txt not counted)
    std::vector<ModPack> packs;           // in the game's order
    bool scan(const fs::path& mods_dir);  // false: no mods folder
    bool save_order(std::string& err) const;
    int find(const std::string& dir) const;
};

// 02.11.2026 (b2 fixes, finding 5): the packages' folders in the game's order, each on or off (load_order.txt as dc_mods.c reads
// it) - PackSet::scan and the mods views (mods_scan.cpp) both take it
std::vector<std::pair<std::string, bool>> pack_order(const fs::path& mods);
// 08.11.2026 (review item 24): the package the merge of rooms makes (pack_merge.h) - its folder; pack_order puts it last
extern const char* const kMergedPack;
bool is_merged_pack(const std::string& dir);
std::string pack_dir_name(const fs::path& mods, const std::string& name);   // a free folder name for a mod name
bool pack_create(const fs::path& mods, const std::string& name, std::string& dir_out, std::string& err);
bool pack_save_info(const fs::path& mods, const ModPack& p, std::string& err);   // mod.json
// 07.12.2026 (S108, the player: "a person downloads the studio, opens it, just drops the HD pack, his folder of textures, on the
// studio's window, and that's all ... they show in his installed game and lie in the folder Texture Packs"): the package the HD
// texture packs go into (a folder or an archive dropped on the window, Import HD pack..., the CLI's texpacks) - mods\Texture Packs
// 08.12.2026 (S111, the player: "rename texture packs - it is unclear here, something like third-party texture packs"; mods has
// textures too, the studio's own): mods\Third-Party Texture Packs (dcme_texpacks.h DCME_TEXPACKS_DIR); kTexPacksOld - its name
// till S110
extern const char* const kTexPacks;
extern const char* const kTexPacksOld;
// the folder of kTexPacksOld moved to kTexPacks once (texpacks_run and the studio's HD import call it first): renamed whole (its
// .packs and skip.txt with it: the packs taken are not imported again), then its line of load_order.txt renamed in its place (on
// or off as it was) and the name in its mod.json; a program that stopped between gets them put right the next time. A folder of
// kTexPacks with no file in it (made by hand over the old one) is taken away first, as if not there. 0 - nothing to move, 1 -
// moved, 2 - both folders there (nothing merged; kTexPacks is the one used), -1 - the old one could not be renamed (a program has
// it open: nothing changed, tried again next time). msg - the line for 1, 2 and -1 (English)
int tex_packs_move_old(const fs::path& mods, std::string& msg);
// made when missing (a folder of that name without mod.json gets one), on; a new one first in the order (a package of one's own
// wins over it; the own files of mods are under every package - the import keeps their pictures). was: 0 - it was on, 1 - it
// was off (on now), 2 - made now. False: err says why
bool tex_packs_ready(const fs::path& mods, int& was, std::string& err);
// the import wrote nothing: back as before tex_packs_ready - made (2): away again (a folder that was there keeps its files, only
// the mod.json goes); turned on (1): off again. cancelled (the import stopped by Cancel - what it wrote is not counted): made -
// it stays a package when anything is in it
void tex_packs_undo(const fs::path& mods, int was, bool cancelled = false);
// a downloaded zip into mods: the package in it (its folder, or the root of the zip) -> mods\<folder>. The folder is there
// already and replace is false: returns false with exists = true (ask, then call again with replace)
bool pack_install_zip(const fs::path& zip, const fs::path& mods, bool replace, std::string& dir_out, bool& exists, std::string& err);
// skip (31.10.2026): paths in the package with '/' to leave out - the mod check's game files and junk (modcheck.h)
bool pack_build_zip(const fs::path& mods, const std::string& dir, const fs::path& zip, std::string& err, int* nfiles = nullptr,
                    const std::set<std::string>* skip = nullptr);

}  // namespace dc
