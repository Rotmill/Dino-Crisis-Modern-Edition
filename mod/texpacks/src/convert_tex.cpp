// 07.12.2026 (S109): out of convert.cpp - convert_tex.h
#include "convert_tex.h"

#include <cstring>
#include <map>
#include <set>

#include "../deps/stb/stb_image.h"
#include "convert_out.h"
#include "iface_map.h"

namespace dc {

bool convert_screen(Disc& d, const DiscFile& f, const fs::path& pd, const fs::path& out, ConvertReport& rep) {
    std::vector<fs::path> pngs;   // по порядку картинок файла: image.png, image_2.png... (какой-то нет - та остаётся игры)
    for (int k = 1; k <= 64; k++) {
        fs::path p = pd / (k == 1 ? std::string("image.png") : strfmt("image_%d.png", k));
        pngs.push_back(fs::exists(p) ? p : fs::path());
    }
    bool any = false;
    for (auto& p : pngs) any |= !p.empty();
    const fs::path old_marker = pd / ".dcme_built.json";
    if (!any) {
        if (marker_ours(out, old_marker)) drop_output(out, old_marker);
        return true;
    }
    Bytes orig;
    bool base_mods = false;
    if (!load_base(d, f, out, old_marker, orig, base_mods, rep)) return false;
    auto ents = parse_container(orig);
    // картинки - блоки в RAM размером 320x240x16 (TITLE: + 64 байта заголовка), по порядку
    std::vector<int> img_entries;
    for (size_t i = 0; i < ents.size(); i++) {
        if (ents[i].type != 7 && ents[i].type != 0) continue;
        Bytes blk;
        if (ents[i].type == 7) { if (!lzss_decode(&orig[ents[i].offset], ents[i].size, blk)) continue; }
        else blk.assign(orig.begin() + ents[i].offset, orig.begin() + ents[i].offset + ents[i].size);
        if (blk.size() == 153600 || blk.size() == 153664) img_entries.push_back((int)i);
    }
    Bytes file = orig;
    int applied = 0;
    for (size_t k = 0; k < pngs.size(); k++) {
        if (pngs[k].empty()) continue;
        if (k >= img_entries.size()) { rep.errors++; rep.lines.push_back(f.name + ": " + path_u8(pngs[k].filename()) + ": the screen has no such picture"); return false; }
        int w = 0, h = 0, n = 0;
        Bytes png;
        read_file(pngs[k], png);
        unsigned char* px = stbi_load_from_memory(png.data(), (int)png.size(), &w, &h, &n, 4);
        if (!px) { rep.errors++; rep.lines.push_back(f.name + ": " + path_u8(pngs[k].filename()) + ": not a PNG"); return false; }
        if (w != 320 || h != 240) {
            // картинка другого размера (крупнее) - не в формат игры: игра показывает её сама вместо залитой (растр, по ключу
            // пикселей картинки игры - FNV-1a 64 без бита 15, как dcvk_screen_begin)
            stbi_image_free(px);
            auto cur = parse_container(file);
            const DatEntry& e = cur[img_entries[k]];
            Bytes blk;
            if (e.type == 7) lzss_decode(&file[e.offset], e.size, blk);
            else blk.assign(file.begin() + e.offset, file.begin() + e.offset + e.size);
            const size_t o = blk.size() - 153600;
            uint64_t key = 0xCBF29CE484222325ull;
            for (int i = 0; i < 320 * 240; i++) {
                const uint16_t c = le16(&blk[o + i * 2]) & 0x7FFF;
                key ^= (uint8_t)c; key *= 0x100000001B3ull;
                key ^= (uint8_t)(c >> 8); key *= 0x100000001B3ull;
            }
            rep.screen_index.push_back(strfmt("320 240 %016llx %s/%s", (unsigned long long)key, f.stem.c_str(),
                                              path_u8(pngs[k].filename()).c_str()));
            rep.lines.push_back(strfmt("%s: %s %dx%d is shown instead of the picture", f.name.c_str(),
                                       path_u8(pngs[k].filename()).c_str(), w, h));
            continue;
        }
        auto cur = parse_container(file);
        const DatEntry& e = cur[img_entries[k]];
        Bytes blk;
        if (e.type == 7) lzss_decode(&file[e.offset], e.size, blk);
        else blk.assign(file.begin() + e.offset, file.begin() + e.offset + e.size);
        size_t o = blk.size() - 153600;
        for (int i = 0; i < 320 * 240; i++) {
            uint16_t old = le16(&blk[o + i * 2]);
            const unsigned char* q = px + i * 4;
            uint32_t was = c15_rgba(old);
            if ((was & 0xFFFFFF) == ((uint32_t)q[0] | ((uint32_t)q[1] << 8) | ((uint32_t)q[2] << 16))) continue;   // как было - байты те же
            uint16_t v = (uint16_t)((q[0] >> 3) | ((q[1] >> 3) << 5) | ((q[2] >> 3) << 10));
            v |= old & 0x8000;
            if (v == 0) v = 0x8000;   // чёрный - непрозрачный (0x0000 у игры - прозрачный)
            put16(&blk[o + i * 2], v);
        }
        stbi_image_free(px);
        Bytes rebuilt;
        std::string err;
        if (!rebuild_container(file, cur, img_entries[k], blk, f.nsec * 2048u, rebuilt, err)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": " + err);
            return false;
        }
        file.swap(rebuilt);
        applied++;
    }
    Bytes disc;
    d.read_file(f, disc);
    if (!applied || file == disc) {   // только крупные картинки или пиксели те же: файл игры не нужен (игра возьмёт диск)
        drop_unchanged(out, old_marker, base_mods);
        if (applied) rep.unchanged++;
        else rep.built++;
        return true;
    }
    if (!keep_player_file(f, out, old_marker, rep)) return false;
    if (!write_file(out, file.data(), file.size())) { rep.errors++; rep.lines.push_back(f.name + ": cannot write " + path_u8(out)); return false; }
    json mk = {{"source", f.name}, {"base", base_mods ? "mods file" : "disc"}, {"applied", applied}, {"output_sha1", sha1_hex(file.data(), file.size())}};
    write_marker(out, mk, old_marker);
    rep.built++;
    rep.lines.push_back(strfmt("%s: %d picture(s) -> %u bytes of %u", f.name.c_str(), applied, (unsigned)file.size(), f.nsec * 2048u));
    return true;
}

// ---------------------------------------------------------------- текстуры PNG → mods\textures\index.txt
// Картинку любого размера игра берёт вместо текстуры сама (gpu_vk_raster.cpp, TEXREP): по странице, палитре и окну UV, если
// содержимое видеопамяти в окне то же, что у игры. Картинки лежат рядом с моделями (mods\characters\regina\tp….png,
// mods\rooms\ST100\tp….png; прежнее место - mods\textures\<ФАЙЛ>\): по имени и папке находится вырезка, ИЗМЕНЁННАЯ (пиксели
// не те) - во все места игры с теми же пикселями, в любом файле. Строка: страница (hex) x палитры, y палитры, u0 v0 u1 v1,
// ключ (hex), путь картинки от mods\textures.

// ключ содержимого, как у игры (trep_key_vram): FNV-1a 64 индексов текселей окна и всех цветов палитры; 15 бит - пикселей;
// цвета без бита 15
static uint64_t tex_key(const Vram& v, uint16_t tpage, int cx, int cy, int u0, int v0, int u1, int v1) {
    uint64_t h = 0xCBF29CE484222325ull;
    auto put = [&](uint8_t b) { h ^= b; h *= 0x100000001B3ull; };
    const int px = (tpage & 15) * 64, py = ((tpage >> 4) & 1) * 256, mode = (tpage >> 7) & 3;
    for (int y = v0; y <= v1; y++)
        for (int x = u0; x <= u1; x++) {
            const size_t row = (size_t)((py + y) & 511) * 1024;
            if (mode == 0) { uint16_t w = v.px[row + ((px + (x >> 2)) & 1023)]; put((uint8_t)((w >> ((x & 3) * 4)) & 15)); }
            else if (mode == 1) { uint16_t w = v.px[row + ((px + (x >> 1)) & 1023)]; put((uint8_t)((w >> ((x & 1) * 8)) & 0xFF)); }
            else { uint16_t w = v.px[row + ((px + x) & 1023)] & 0x7FFF; put((uint8_t)w); put((uint8_t)(w >> 8)); }
        }
    // цвета - без бита 15: игра ставит его палитрам после загрузки
    if (mode < 2) {
        const int n = mode == 0 ? 16 : 256;
        for (int i = 0; i < n; i++) {
            uint16_t c = v.px[(size_t)(cy & 511) * 1024 + ((cx + i) & 1023)] & 0x7FFF;
            put((uint8_t)c); put((uint8_t)(c >> 8));
        }
    }
    return h;
}

uint64_t texture_window_key(const Vram& v, uint16_t tpage, int cx, int cy, int u0, int v0, int u1, int v1) {
    return tex_key(v, tpage, cx, cy, u0, v0, u1, v1);
}

struct TexPlace { const DiscFile* f; TexCrop c; uint64_t key; };

// все вырезки файла (меши и модели) с ключами; файлы без текстурных мешей - пусто
static bool file_tex_places(Disc& d, const DiscFile& f, std::vector<TexPlace>& out) {
    FileContent c;
    if (!analyze(d, f, c)) return false;
    auto add = [&](std::vector<TexCrop>&& cr) {
        for (auto& x : cr) {
            const uint64_t k = tex_key(c.vram, x.tpage, clut_x(x.clut), clut_y(x.clut), x.u0, x.v0, x.u1, x.v1);
            out.push_back({&f, std::move(x), k});
        }
    };
    for (auto& m : c.meshes) add(crops_for_mesh(c.vram, m.tris));
    for (auto& a : c.actors) add(crops_for_model(c.vram, a.model));
    return true;
}

bool texture_owner_file(const DiscFile& f) {
    return !f.stream && (f.cat == "rooms" || f.cat == "doors" || f.cat == "characters" || f.cat == "items");
}

// папка → файл игры, чьи вырезки в ней лежат
const DiscFile* texture_folder_owner(Disc& d, const Library& lib, const std::string& cat, const std::string& folder) {
    if (cat == "characters") { if (const LibActor* a = lib.actor(folder)) return a->at.f; }
    else if (cat == "weapons" || cat == "items" || cat == "doors") { if (const LibMesh* m = lib.mesh(folder)) return m->at.f; }
    return d.find(upper(folder) + ".DAT");
}

// картинка та же, что у игры (поправленной нет): размер и пиксели (у прозрачных - только прозрачность). 31.10.2026: размер
// сначала по заголовку - HD-картинку не надо распаковывать целиком, чтобы узнать, что она другая
bool png_same_pixels(const fs::path& p, int cw, int ch, const std::vector<uint32_t>& rgba) {
    int w = 0, h = 0, n = 0;
    const std::string u = path_u8(p);
    if (!stbi_info(u.c_str(), &w, &h, &n) || w != cw || h != ch || rgba.size() != (size_t)w * (size_t)h) return false;
    unsigned char* px = stbi_load(u.c_str(), &w, &h, &n, 4);
    if (!px) return false;
    bool same = w == cw && h == ch;
    for (size_t i = 0; same && i < rgba.size(); i++) {
        const uint8_t* q = px + i * 4;
        const uint32_t a = rgba[i];
        const uint8_t aa = (uint8_t)(a >> 24);
        if (aa == 0 && q[3] == 0) continue;
        same = q[0] == (uint8_t)a && q[1] == (uint8_t)(a >> 8) && q[2] == (uint8_t)(a >> 16) && q[3] == aa;
    }
    stbi_image_free(px);
    return same;
}

bool png_same_as_crop(const fs::path& p, const TexCrop& c) { return png_same_pixels(p, c.w(), c.h(), c.rgba); }

void convert_textures(Disc& d, const Library& lib, const fs::path& mods, ConvertReport& rep, ExportLog* log) {
    std::error_code ec;
    const fs::path root = mods / "textures";
    const fs::path idx = root / "index.txt";
    struct Pic { fs::path path; std::string rel, shown; const DiscFile* owner = nullptr; unsigned tp = 0; int cx = 0, cy = 0, u0 = 0, u1 = 0, v0 = 0, v1 = 0; };
    std::vector<Pic> pics;
    auto owner_of = [&](const std::string& cat, const std::string& folder) { return texture_folder_owner(d, lib, cat, folder); };
    auto scan = [&](const std::string& cat, const fs::path& dir, const std::string& folder) {
        for (auto& e : fs::directory_iterator(dir, ec)) {
            if (!e.is_regular_file()) continue;
            if (upper(path_u8(e.path().extension())) != ".PNG") continue;
            const std::string nm = path_u8(e.path().filename());
            Pic p;
            char tail = 0;
            if (sscanf(nm.c_str(), "tp%x_cx%d_cy%d_u%d-%d_v%d-%d.pn%c", &p.tp, &p.cx, &p.cy, &p.u0, &p.u1, &p.v0, &p.v1, &tail) != 8) continue;
            p.path = e.path();
            p.rel = rel_to(e.path(), root);   // от mods\textures: «../characters/regina/tp….png»
            p.shown = cat + "\\" + folder + "\\" + nm;
            p.owner = owner_of(cat, folder);
            pics.push_back(p);
        }
    };
    for (const char* cat : {"textures", "characters", "weapons", "items", "doors", "rooms"}) {
        const fs::path cd = mods / cat;
        if (!fs::is_directory(cd, ec)) continue;
        for (auto& e : fs::directory_iterator(cd, ec))
            if (e.is_directory() && path_u8(e.path().filename())[0] != '.') scan(cat, e.path(), path_u8(e.path().filename()));
    }
    // пиксели каждой картинки - по вырезке файла, в папке которого она лежит
    std::map<std::string, std::vector<TexPlace>> places;   // имя файла диска → его вырезки
    auto places_of = [&](const DiscFile& f) -> std::vector<TexPlace>& {
        auto it = places.find(f.name);
        if (it != places.end()) return it->second;
        auto& v = places[f.name];
        file_tex_places(d, f, v);
        return v;
    };
    std::map<std::string, std::string> want;   // хеш пикселей игры → путь картинки
    int same = 0;
    for (auto& p : pics) {
        if (!p.owner || !texture_owner_file(*p.owner)) {
            rep.lines.push_back(p.shown + ": no game file with models for this folder, skipped");
            continue;
        }
        const TexCrop* hit = nullptr;
        for (auto& tp : places_of(*p.owner)) {
            const TexCrop& c = tp.c;
            if (c.tpage == p.tp && clut_x(c.clut) == p.cx && clut_y(c.clut) == p.cy && c.u0 == p.u0 && c.u1 == p.u1 &&
                c.v0 == p.v0 && c.v1 == p.v1) { hit = &c; break; }
        }
        if (!hit) {
            rep.lines.push_back(p.shown + ": no such texture in " + p.owner->name + ", skipped");
            continue;
        }
        if (png_same_as_crop(p.path, *hit)) { same++; continue; }   // не правили - подмена не нужна
        int w = 0, h = 0, n = 0;
        if (!stbi_info(path_u8(p.path).c_str(), &w, &h, &n)) {
            rep.lines.push_back(p.shown + ": not a readable PNG, skipped");
            rep.errors++;
            continue;
        }
        if (!want.count(hit->hash)) want[hit->hash] = p.rel;
        else if (want[hit->hash] != p.rel) rep.lines.push_back(p.shown + ": the same texture is already taken from " + want[hit->hash]);
    }
    if (want.empty()) {
        if (fs::exists(idx, ec)) { fs::remove(idx, ec); rep.lines.push_back("textures: no changed pictures, index.txt removed"); }
        return;
    }
    // все места тех же пикселей во всей игре
    std::vector<const DiscFile*> all;
    for (auto& f : d.files) if (texture_owner_file(f)) all.push_back(&f);
    if (log) { std::lock_guard<std::mutex> lk(log->mu); log->current = "textures"; }
    std::set<std::string> seen;
    std::string out = "# Dino Crisis ME Studio: textures from PNG (page, palette x y, window u0 v0 u1 v1, content key, picture)\n";
    int lines = 0;
    std::set<std::string> used;
    for (const DiscFile* f : all) {
        if (log && log->cancel) return;
        for (auto& tp : places_of(*f)) {
            auto w = want.find(tp.c.hash);
            if (w == want.end()) continue;
            const unsigned tpm = tp.c.tpage & 0x19F;
            std::string ln = strfmt("%03x %d %d %d %d %d %d %016llx ", tpm, clut_x(tp.c.clut), clut_y(tp.c.clut), tp.c.u0, tp.c.v0,
                                    tp.c.u1, tp.c.v1, (unsigned long long)tp.key);
            if (!seen.insert(ln).second) continue;
            out += ln + w->second + "\n";
            used.insert(w->second);
            lines++;
        }
        places.erase(f->name);   // память: вырезки с пикселями больше не нужны
    }
    fs::create_directories(root, ec);
    if (!write_text(idx, out)) { rep.lines.push_back("textures: cannot write " + path_u8(idx)); rep.errors++; return; }
    rep.lines.push_back(strfmt("textures: %d changed pictures, %d places in the game (%d pictures unchanged)", (int)used.size(), lines, same));
    rep.built++;
}

// the screens PNG bigger than 320x240 - the list for the game (mods\screens\index.txt); none - the list away (was in convert_all)
void write_screen_index(const fs::path& mods, ConvertReport& rep) {
    std::error_code ec;
    const fs::path si = mods / "screens" / "index.txt";
    if (!rep.screen_index.empty()) {
        std::string t = "# Dino Crisis ME Studio: screens from PNG (width height key picture)\n";
        for (auto& l : rep.screen_index) t += l + "\n";
        if (!write_text(si, t)) { rep.errors++; rep.lines.push_back("screens: cannot write " + path_u8(si)); }
    } else if (fs::exists(si, ec)) fs::remove(si, ec);
}

// a package of pictures (Texture Packs) - Convert all's steps for what hd_import writes: the screens (mods\screens\<FILE>), in
// the order of the disc's files; the textures; the map screen's pictures; the screens' list. The folders of rooms and models
// there hold only pictures (Convert all leaves such files of the game as they are), so they are not looked at
void convert_tex_pack(Disc& d, const Library& lib, const fs::path& mods, ConvertReport& rep) {
    std::error_code ec;
    std::map<const DiscFile*, fs::path> todo;   // by the disc's order, as convert_all's
    if (fs::is_directory(mods / "screens", ec))
        for (auto& e : fs::directory_iterator(mods / "screens", ec)) {
            if (!e.is_directory()) continue;
            const std::string folder = path_u8(e.path().filename());
            if (folder.empty() || folder[0] == '.') continue;
            const DiscFile* f = d.find(upper(folder) + ".DAT");
            if (!f || f->cat != "screens") { rep.lines.push_back("screens\\" + folder + ": no such file on the disc, skipped"); continue; }
            todo[f] = e.path();
        }
    for (auto& kv : todo) {
        const int e0 = rep.errors;   // a file not built: its lines go to rep.failed (as convert_all's)
        const size_t l0 = rep.lines.size();
        convert_screen(d, *kv.first, kv.second, mods / u8path(kv.first->cat) / u8path(kv.first->name), rep);
        if (rep.errors > e0 && rep.lines.size() > l0) rep.failed.push_back({l0, rep.lines.size()});
    }
    convert_textures(d, lib, mods, rep, nullptr);
    convert_ui_textures(d, mods, rep, nullptr);
    write_screen_index(mods, rep);
    if (rep.built == 0 && rep.errors == 0) rep.lines.push_back("nothing to convert");
}

}  // namespace dc
