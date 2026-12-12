// 07.12.2026 (S109): out of iface_map.cpp - the pictures of the map screen as textures of mods (textures\ui\map ->
// textures\index.txt) and the video memory they are read from; apart so that the texture pack import (texpacks.h) builds
// without the screen's render
#include "iface_map.h"

#include <cstring>
#include <iterator>

#include "../deps/stb/stb_image.h"
#include "convert_report.h"
#include "convert_tex.h"
#include "export_log.h"

namespace dc {

namespace {

// pictures: the windows the screen's sprites take (func_8006AD34's parts, CORE.DAT's block 0x80180000)
const UiTex kTexA[] = {   // 07.12.2026 (S109): a table, nothing on the heap
    // the inventory's frame (func_80067F60: every page of the inventory; layer 3)
    {"frame_background", "Background", "Picture behind the map", "Two copies side by side; the page draws it (layer 4) and the inventory's frame "
     "too, behind every page (sprite 0x8019EAD0 at 146, 192)", 0x2D, 0x7D70, 0, 0, 160, 128, "CORE.DAT"},
    {"frame_tab_item", "Frame", "Tab ITEM", "The first of the five tabs (sprite 0x8019E210 at 252, 28)", 0x3D, 0x7D79, 192, 24, 40, 16, "CORE.DAT"},
    {"frame_tab_equip", "Frame", "Tab EQUIP", "The second tab", 0x3D, 0x7D79, 56, 80, 48, 16, "CORE.DAT"},
    {"frame_tab_map", "Frame", "Tab MAP", "The third tab: this page", 0x3D, 0x7D79, 224, 96, 32, 16, "CORE.DAT"},
    {"frame_tab_mix", "Frame", "Tab MIX", "The fourth tab", 0x3D, 0x7D79, 24, 80, 32, 16, "CORE.DAT"},
    {"frame_tab_exit", "Frame", "Tab EXIT", "The fifth tab", 0x3D, 0x7D79, 192, 40, 40, 16, "CORE.DAT"},
    {"frame_tab_plate", "Frame", "Tab plate", "Under each of the five tabs; the picked tab's is tinted (color Tab picked; sprite 0x8019EAE0)",
     0x3D, 0x7D79, 0, 152, 56, 24, "CORE.DAT"},
    {"frame_name", "Frame", "Name REGINA", "Under the portrait (sprite 0x8019EAC8 at 252, 356)", 0x3D, 0x7D70, 56, 168, 48, 8, "CORE.DAT"},
    {"frame_portrait", "Frame", "Portrait", "Her face, 8 bits a texel: the first costume's (CORE00.DAT; the other costumes have their own; sprite 0x8019EAC0 at 244, 230)",
     0xAD, 0x7D7C, 64, 128, 64, 64, "CORE00.DAT"},
    // the legend (func_8006CF90; layer 1)
    {"legend_save_point", "Legend", "SAVE POIN", "The legend's first line - the game keeps its last letter apart (SAVE POINT: sprite 0x8019F1B8 at 235, 275)",
     0x2D, 0x7D78, 160, 112, 40, 8, "CORE.DAT"},
    {"legend_save_point_t", "Legend", "T of SAVE POINT", "The last letter of the first line", 0x2D, 0x7D78, 160, 120, 16, 8, "CORE.DAT"},
    {"legend_dash", "Legend", "Dash", "Before each line of the legend", 0x2D, 0x7D78, 176, 120, 8, 8, "CORE.DAT"},
    {"legend_destination", "Legend", "DESTINATION", "The second line (sprite 0x8019F1A8 at 235, 300)", 0x2D, 0x7D78, 176, 0, 56, 8, "CORE.DAT"},
    {"legend_your_position", "Legend", "YOUR POSITION", "The third line (sprite 0x8019E240 at 235, 325)", 0x2D, 0x7D78, 176, 8, 56, 8, "CORE.DAT"},
    // the floor (func_8006D690; layer 1)
    {"floor_arrow_up", "Floor", "Arrow up", "A floor before this one in the list is open (pulses: color Arrows; sprite 0x8019EBA8 at 103, 30)",
     0x3D, 0x7D79, 112, 168, 8, 8, "CORE.DAT"},
    {"floor_arrow_down", "Floor", "Arrow down", "A floor after this one in the list is open (sprite 0x8019EBB0 at 103, 415)", 0x3D, 0x7D79, 240, 168, 8, 8, "CORE.DAT"},
    {"compass_ring_top", "Compass", "Ring, upper half", "The compass, on her floor only (func_8006D328, sprite 0x8019EB70)", 0x3D, 0x7D77, 136, 152, 40, 24, "CORE.DAT"},
    {"compass_ring_bottom", "Compass", "Ring, lower half", "", 0x3D, 0x7D77, 176, 160, 40, 16, "CORE.DAT"},
    {"compass_left", "Compass", "Left mark", "", 0x3D, 0x7D77, 128, 168, 8, 8, "CORE.DAT"},
    {"compass_top", "Compass", "Top mark", "", 0x3D, 0x7D77, 216, 160, 8, 8, "CORE.DAT"},
    {"compass_right", "Compass", "Right mark", "", 0x3D, 0x7D77, 216, 168, 8, 8, "CORE.DAT"},
    {"compass_bottom", "Compass", "Bottom mark", "", 0x3D, 0x7D77, 24, 128, 8, 8, "CORE.DAT"},
    // marks on the map (func_8006D848)
    {"mark_save", "Marks", "Save point", "On the map (a room with a save point, once visited: command 9) and in the legend; tinted (color Save point tint; sprite 0x8019F1D0)",
     0x2D, 0x7D78, 232, 0, 8, 8, "CORE.DAT"},
    {"mark_destination", "Marks", "Destination mark", "A dot where to go, as the story asks (sprite 0x8019F1D8: one of four places)", 0x2D, 0x7D78, 232, 8, 8, 8, "CORE.DAT"},
    // the letters (func_80067D2C)
    {"letters", "Letters", "Letters (font)", "The game's letters, a 16 x 16 cell each: every text of the game - here the floor's name. Its words: All texts (messages 0x110..0x116)",
     0x2C, 0x7E30, 0, 0, 256, 256, "CORE.DAT"},
};

}  // namespace

// the studio's list of them (made at its first use: the texture pack import never asks for it)
const std::vector<UiTex>& ui_map_textures() {
    static const std::vector<UiTex> v(std::begin(kTexA), std::end(kTexA));
    return v;
}
const UiTex* ui_map_texture(const std::string& id) {
    for (auto& t : ui_map_textures()) if (id == t.id) return &t;
    return nullptr;
}

void ui_tex_pixels(const Vram& v, const UiTex& t, std::vector<uint32_t>& rgba_out) {
    v.decode_rect(t.tpage, clut_x(t.clut), clut_y(t.clut), t.u, t.v, t.w, t.h, rgba_out);
}

bool ui_map_vram(Disc& d, Vram& v, RamBlock& core, std::string* why) {
    v = Vram();
    core = RamBlock();
    Bytes raw;
    const DiscFile* f = d.find("CORE.DAT");
    if (!f || !d.read_file(*f, raw)) {
        if (why) *why = "the image has no CORE.DAT";
        return false;
    }
    const auto ents = parse_container(raw);
    v.apply(raw, ents);
    bool got = false;
    for (auto& b : ram_blocks(raw, ents))
        if (b.dest == 0x80180000u) {
            core = std::move(b);
            got = true;
            break;
        }
    if (const DiscFile* c0 = d.find("CORE00.DAT")) {   // the first costume over it: the portrait
        Bytes r0;
        if (d.read_file(*c0, r0)) v.apply(r0, parse_container(r0));
    }
    if (!got && why) *why = "CORE.DAT has no block at 0x80180000 (the sprites)";
    return got;
}

fs::path ui_map_dir(const fs::path& mods) { return mods / "textures" / "ui" / "map"; }

int ui_map_index_lines(Disc& d, const fs::path& mods, std::string& lines, std::vector<std::string>& notes) {
    const fs::path dir = ui_map_dir(mods);
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return 0;
    Vram v;
    RamBlock core;
    std::string why;
    if (!ui_map_vram(d, v, core, &why) && !d.find("CORE.DAT")) {   // the keys need only the video memory
        notes.push_back("textures\\ui\\map: " + why);
        return 0;
    }
    int n = 0;
    for (auto& t : kTexA) {
        const fs::path p = dir / (std::string(t.id) + ".png");
        if (!fs::is_regular_file(p, ec)) continue;
        std::vector<uint32_t> px;
        ui_tex_pixels(v, t, px);
        if (png_same_pixels(p, t.w, t.h, px)) continue;   // as the game's: nothing to replace
        int w = 0, h = 0, c = 0;
        if (!stbi_info(path_u8(p).c_str(), &w, &h, &c)) {
            notes.push_back(std::string("textures\\ui\\map\\") + t.id + ".png: not a readable PNG, skipped");
            continue;
        }
        const int cx = clut_x(t.clut), cy = clut_y(t.clut), u1 = t.u + t.w - 1, v1 = t.v + t.h - 1;
        const uint64_t key = texture_window_key(v, t.tpage, cx, cy, t.u, t.v, u1, v1);
        lines += strfmt("%03x %d %d %d %d %d %d %016llx ui/map/%s.png\n", t.tpage & 0x19F, cx, cy, t.u, t.v, u1, v1, (unsigned long long)key, t.id);
        n++;
    }
    return n;
}

void convert_ui_textures(Disc& d, const fs::path& mods, ConvertReport& rep, ExportLog* log) {
    if (log && log->cancel) return;
    std::string lines;
    std::vector<std::string> notes;
    const int n = ui_map_index_lines(d, mods, lines, notes);
    for (auto& s : notes) rep.lines.push_back(s);
    if (!n) return;
    const fs::path idx = mods / "textures" / "index.txt";
    std::string t;
    Bytes b;
    if (read_file(idx, b)) t.assign(b.begin(), b.end());   // convert_textures wrote it just now (or there was nothing to write)
    if (t.empty()) t = "# Dino Crisis ME Studio: textures from PNG (page, palette x y, window u0 v0 u1 v1, content key, picture)\n";
    if (t.back() != '\n') t += '\n';
    std::error_code ec;
    fs::create_directories(idx.parent_path(), ec);
    if (!write_text(idx, t + lines)) {
        rep.lines.push_back("textures: cannot write " + path_u8(idx));
        rep.errors++;
        return;
    }
    rep.lines.push_back(strfmt("interface: %d changed pictures of the map screen (textures\\ui\\map)", n));
    rep.built++;
}

}  // namespace dc
