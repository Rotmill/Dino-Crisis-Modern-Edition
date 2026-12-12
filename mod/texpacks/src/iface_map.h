// 21.11.2026 (the player: "people want to replace the game's interface... the map is drawn half procedurally - make it its
// elements, each to replace and to see the result; the same for every icon of the game; a section of the studio: the UI
// elements, the map and its elements, sorted by folders and groups, named right"). Stage 1 - the inventory's MAP screen as
// the game's code draws it (SLUS_009.22 of USA v1.1: func_8006CF90 the page, func_80067F60 the inventory's frame,
// func_8006D690 the floor, func_8006D848 the rooms, func_8006AD34 the sprites, func_80067D2C the letters; the whole map of the
// code: WORK_2026-11-21_UI\ui_elements.md), drawn here in software, and what it is made of: the pictures of CORE.DAT
// (CORE00.DAT: the portrait) and the colors the code paints with. A picture replaced: <mods>\textures\ui\map\<id>.png (any
// size, over the element's window: Convert all puts it into textures\index.txt, as any texture of the game); the colors:
// colors.txt in the same folder (the game's side reads it).
#pragma once
#include <array>
#include <map>
#include <string>
#include <vector>
#include "core.h"
#include "script.h"

namespace dc {

struct ConvertReport;
struct ExportLog;

// a picture of the screen: a window of a page of video memory, as the game's sprites take it
struct UiTex {
    const char* id;        // its file: <id>.png
    const char* group;     // Background, Frame, Legend, Floor, Compass, Marks, Letters
    const char* name;      // as the studio lists it
    const char* tip;       // what the game draws it as, where
    uint16_t tpage, clut;  // the page as the GPU has it (x / 64, y / 256, depth) and the palette
    int u, v, w, h;        // the window
    const char* file;      // the game's file the picture comes from
};
const std::vector<UiTex>& ui_map_textures();
const UiTex* ui_map_texture(const std::string& id);

// a color the code paints with; one that pulses has two ends (func_80071C50: 16 frames from one to the other, 16 back)
struct UiColor {
    const char* id;
    const char* group;
    const char* name;
    const char* tip;
    uint32_t game[2];      // 0xRRGGBB as the game has it; [1] - the pulse's other end (= [0] for a steady one)
    bool pulse;
    const char* code;      // where the code has it (for the game's side)
};
const std::vector<UiColor>& ui_map_colors();
const UiColor* ui_map_color(const std::string& id);
// a mod's colors: id -> both ends (0xRRGGBB). colors.txt: "id = #RRGGBB" or "id = #RRGGBB #RRGGBB" (a pulse); "#" first - a
// note. Ids it does not know are left out (why: which)
using UiColors = std::map<std::string, std::array<uint32_t, 2>>;
bool ui_colors_read(const fs::path& p, UiColors& out, std::string* why = nullptr);
bool ui_colors_write(const fs::path& p, const UiColors& cols);   // only those not as the game has them; none left - removed
std::array<uint32_t, 2> ui_color_of(const UiColors* mod, const std::string& id);   // the mod's, else the game's

// the floors of the map as the program has them (func_8006D848's tables)
struct UiMapCmd {
    uint8_t c[8] = {};      // the command: type, count (the first), w, h / flags, then 4 vertex numbers or s16 x, y
    int pt[4][2] = {};      // types 0, 1, 3: its vertices with the floor's origin
};
struct UiMapRec {
    int key = 0, kind = 0, seen_bit = 0;   // 0xSRR; 1 - drawn only while she is in it, 2 - only seen or the destination
    std::vector<UiMapCmd> cmds;            // all the record has (the count of the first, or of the second for its special case)
};
struct UiMapFloor {
    int ox = 0, oy = 0;                    // the origin of the floor
    std::vector<UiMapRec> recs;
    std::vector<uint16_t> text;            // its name (message 0x110 + floor) as the game's letters
    std::string name;                      // the same in ASCII
    int name_x = 0, name_y = 0, comp_x = 0, comp_y = 0;   // where the name and the compass are
};
struct UiMapData {
    std::vector<UiMapFloor> floors;        // 7: Facility 1F, 2F, B1, Outdoors, Outdoors B1, Facility B2, B3
    uint8_t glyph_w[512] = {};             // the letters' widths (0x80098EC0, by the code's number >> 1)
    bool ok = false;
    std::string why;
};
bool ui_map_read(const ExeImage& x, UiMapData& d);
int ui_map_floor_of(const UiMapData& d, int key);   // the floor a room is drawn on (-1 none)

// what the screen shows (the game's state for it)
struct UiMapState {
    int floor = 0;
    int seen = 2;       // 0 - nothing visited, the floor's map not found; 1 - its map found; 2 - every room visited
    int here = -1;      // her room 0xSRR (-1: none; the compass shows on her floor only)
    int target = -1;    // the destination 0xSRR (-1: none)
    int doors = 0;      // 0 locked, 1 its key found (pulses), 2 opened
    int mark = -1;      // the destination mark: 0..3 (the four places the code has), -1 none
    int frame = 0;      // the pulses' frame
    int facing = 0;     // her facing, 4096 a turn (the compass's needle)
    int tab = 2;        // the inventory's tab picked (0 ITEM, 1 EQUIP, 2 MAP, 3 MIX, 4 EXIT)
    bool inventory = false;   // the inventory's frame too (tabs, portrait): while a tab is picked; on the map itself (and by
                              // the map button) the game leaves it out
};
struct UiPic { int w = 0, h = 0; std::vector<uint32_t> px; };   // RGBA (bytes R, G, B, A)
struct UiMapSrc {
    const Vram* vram = nullptr;                          // CORE.DAT, CORE00.DAT over it
    const RamBlock* core = nullptr;                      // CORE.DAT's block at 0x80180000: the sprites' parts
    const UiMapData* data = nullptr;
    const std::map<std::string, UiPic>* pics = nullptr;  // the mod's pictures by id
    const UiColors* colors = nullptr;                    // the mod's colors
};
// where an element is drawn (menu pixels: 320 x 480 lines), in the order drawn: id - the picture or color, id2 - the color
// that tints that picture
struct UiHit { std::string id, id2; int x0 = 0, y0 = 0, x1 = 0, y1 = 0; };
// the screen into rgba: 640k x 480k, square pixels (a menu pixel is 2k wide, k high)
bool ui_map_draw(const UiMapSrc& s, const UiMapState& st, int k, std::vector<uint32_t>& rgba, std::vector<UiHit>* hits,
                 std::string* why = nullptr);
// a picture element's window decoded (RGBA), as Export writes it and as Convert all compares the mod's with
void ui_tex_pixels(const Vram& v, const UiTex& t, std::vector<uint32_t>& rgba);
// the video memory and the sprites' block the screen is drawn from (CORE.DAT, CORE00.DAT over it)
bool ui_map_vram(Disc& d, Vram& v, RamBlock& core, std::string* why = nullptr);
// the mod's textures\ui\map: its pictures and colors
fs::path ui_map_dir(const fs::path& mods);
void ui_map_load_mod(const fs::path& mods, std::map<std::string, UiPic>& pics, UiColors& cols);
// Convert all: the changed pictures of ui\map into textures\index.txt (lines added to what convert_textures wrote)
int ui_map_index_lines(Disc& d, const fs::path& mods, std::string& lines, std::vector<std::string>& notes);
void convert_ui_textures(Disc& d, const fs::path& mods, ConvertReport& rep, ExportLog* log);   // after convert_textures
// the command line: uimap <image> <out.png> [floor= seen= here= target= doors= mark= facing= frame= scale= mods= hits=]
int ui_map_cli(Disc& d, int argc, char** argv);

}  // namespace dc
