// 07.12.2026 (S109): the report of a build (convert.h) - apart, for the texture pack import (texpacks.h)
#pragma once
#include "core.h"

namespace dc {

// 03.12.2026 (S104): a piece copied into a room (a "from" line under its CREATE, pieces.h) - where the build put its group (the
// room block, else the memory for mods), its triangles and quads and its sig as the game checks it (roombake.h bake_sig)
struct PieceCopyPut {
    uint32_t addr = 0, sig = 0;
    bool in_room = false;
    uint16_t nt = 0, nq = 0;
    bool unbuilt = false;   // 05.12.2026 (S104, review): the Studio's look-up - the room the game reads has no such copy (built without it)
};

struct ConvertReport {
    std::vector<std::string> lines;
    int built = 0, unchanged = 0, errors = 0;
    std::vector<std::pair<size_t, size_t>> failed;   // (S64) the lines [from, to) of each file not built (the report shows them first)
    std::vector<std::string> screen_index;   // строки mods\screens\index.txt (экраны PNG не 320x240 - картинка вместо залитой)
    // 21.11.2026 (S81): a room built - its commands by the studio's names ("0610" - a command's place on the disc, "N3" - a new
    // one's number) -> their places in the script built ("0690": the game finds a cutscene and its shots by them)
    std::map<std::string, std::map<std::string, std::string>> places;   // room ("ST109") -> those
    std::map<std::string, std::map<std::string, PieceCopyPut>> pieces;   // (S104) room ("ST103") -> its "from" text -> its copy
};

}  // namespace dc
