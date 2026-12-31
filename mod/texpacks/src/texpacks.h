// 07.12.2026 (S109): the HD texture packs put into <mods>\Texture Packs - the game's import (dcme_texpacks.h, built inside the
// game) and the studio's CLI texpacks (cli_main.cpp) are this one. Each folder (or archive, when the caller can unpack one) at
// the top of Texture Packs that is new or changed goes into that package as the game's textures (hd_import), then the package is
// built - pictures only (convert_tex_pack: textures\index.txt, the screens); a pack taken goes into .packs\, one not taken stays
// and is listed in .packs\skip.txt (name|bytes|time|why) - not tried again till it changes (the file away: all of them again).
// Nothing new: the image is not even opened.
// 08.12.2026 (S111): the folder is mods\Third-Party Texture Packs (packs.h kTexPacks, dcme_texpacks.h DCME_TEXPACKS_DIR) - the
// player: "rename texture packs - it is unclear here, something like third-party texture packs"; Texture Packs of a game till
// S110 moved there first (tex_packs_move_old)
#pragma once
#include <functional>
#include <string>

#include "hd_import.h"

namespace dc {

bool is_archive(const fs::path& p);   // .zip .rar .7z .tar .tgz .tar.gz .tar.xz .tar.bz2 (unpack.h has it too)

// an archive into the package: into - Texture Packs, keep_in - mods (the CLI: hd_import, which unpacks it). None: an archive is
// left with a line - the game takes folders of pictures only (the player unpacks an archive). 08.12.2026 (S112): share - the
// index of the run's packs (hd_import.h), for hd_import
using TexPackArchive = std::function<void(Disc& d, const Library& lib, const fs::path& arc, const fs::path& into,
                                          const fs::path& keep_in, HdReport& rep, HdIndexShare* share)>;

// image - the game's image, mods - its mods folder; each line goes to line() (English, the last one "texture packs: ...");
// 0 - done or nothing new, 1 - a pack not taken or an error. 08.12.2026 (S110): progress (workers.h) - its base set to Texture
// Packs; stage 0 (the image opened and a pack's index: name - the pack, empty while the image opens), 1 (its pictures placed:
// done of total, name - the picture, HD\ST105\p21.png), 2 (its textures written: done of total, name - the picture), 3 (the
// lists built); 0, 1, 2 again for each pack. Nothing new - no call at all. 08.12.2026 (S112): stage 0 - done of total files of
// the disc read (the textures' catalog, then the index the pictures are placed by: one for all the packs, read by the first
// with pictures; a pack after it - done = total), 0 of 0 while the image opens
int texpacks_run(const fs::path& image, const fs::path& mods, const std::function<void(const std::string&)>& line,
                 const TexPackArchive& archive = nullptr, Progress* progress = nullptr,
                 const std::vector<fs::path>* folders = nullptr);   // 28.12.2026 (the game): the packs of pictures it has found in mods - these alone; one outside the packs' folder stays where it is

}  // namespace dc
