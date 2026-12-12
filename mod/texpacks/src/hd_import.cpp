// HD texture packs into mods (31.10.2026): what and why - hd_import.h
#include "hd_import.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <memory>
#include <set>
#include <thread>
#include <tuple>
#include <unordered_map>

#include "../deps/stb/stb_image.h"
#define XXH_INLINE_ALL
#include "../deps/xxhash/xxhash.h"
#include "wic.h"
#include "workers.h"   // 08.12.2026 (S110): threads, memory, disk, progress

namespace dc {

uint64_t hd_xxh3(const void* data, size_t n) { return XXH3_64bits(data, n); }

std::string hd_xxh128(const void* data, size_t n) {
    const XXH128_hash_t h = XXH3_128bits(data, n);
    return strfmt("%016llX%016llX", (unsigned long long)h.high64, (unsigned long long)h.low64);
}

namespace {

const float kThr = 20.0f;   // rms (0..255, colour times alpha) under which a picture shows the game's texture
const float kPageThr = 40.0f;   // the same for a window of a page named by its number in its room's folder (the place is sure)
const float kRecolErr = 18.0f;  // such a window with its colours off by more (by blocks of 3 x 3 texels) and its edges at the
const float kEdge = 0.2f;       // game's places (correlated by more) - another palette: turned into the window's palette
const float kFlat = 4.0f;   // brightness spread under which a picture is one colour: not placed by the picture

// a texture of the game: one per content (TexCrop::hash) - the pixels of its window
struct Pix { std::string hash; int w = 0, h = 0; std::vector<uint32_t> rgba; bool flat = false, holes = false; int solid = 0; };
// a window of one file (the textures of its meshes and models, as Convert all sees them). A window is the box of its polygons'
// UVs: other texels in the box may be drawn by other palettes - used marks those its polygons draw from (n_used of them)
struct Crop {
    uint16_t tpage = 0, clut = 0;
    int u0 = 0, v0 = 0, u1 = 0, v1 = 0, pix = -1;
    std::vector<uint8_t> used;
    int n_used = 0;
};
struct FileIx {
    const DiscFile* f = nullptr;
    std::vector<Crop> crops;
    std::map<uint16_t, std::vector<uint16_t>> pals;            // palette words (256) of the file's CLUTs
    std::unordered_map<int, std::vector<int>> grid;            // VRAM cell of 32x32 words -> the windows over it
};
struct Tile { int file = 0, x = 0, y = 0, w = 0, h = 0; };   // an upload tile: VRAM rectangle in 16-bit words
struct Index {
    std::vector<FileIx> files;
    std::vector<Pix> pics;
    std::unordered_map<std::string, int> pic_of;
    std::unordered_multimap<uint64_t, Tile> tiles;              // XXH3-64 of the tile's words -> the tile
    std::map<std::pair<int, int>, std::vector<Tile>> by_size;   // tile size in words -> tiles (search by the picture)
};

int mode_of(uint16_t tp) { return (tp >> 7) & 3; }
int shift_of(int mode) { return mode == 0 ? 2 : mode == 1 ? 1 : 0; }
int page_of(uint16_t tp) { return (tp & 15) + ((tp >> 4) & 1) * 16; }   // VRAM page: x = % 16 * 64 words, y = / 16 * 256 rows

// the texels a triangle draws from (UV in page texels, a vertex at a texel's centre): centres within 0.75 of the triangle - its
// edges and thin or flat triangles too
void mark_tri(Crop& k, const int (&u)[3], const int (&v)[3]) {
    const int w = k.u1 - k.u0 + 1, h = k.v1 - k.v0 + 1;
    if (k.used.size() != (size_t)w * h) k.used.assign((size_t)w * h, 0);
    const int x0 = std::max(k.u0, std::min({u[0], u[1], u[2]})), x1 = std::min(k.u1, std::max({u[0], u[1], u[2]}));
    const int y0 = std::max(k.v0, std::min({v[0], v[1], v[2]})), y1 = std::min(k.v1, std::max({v[0], v[1], v[2]}));
    const double ax = u[0] + 0.5, ay = v[0] + 0.5, bx = u[1] + 0.5, by = v[1] + 0.5, cx = u[2] + 0.5, cy = v[2] + 0.5;
    const double area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    const double e[3][4] = {{ax, ay, bx, by}, {bx, by, cx, cy}, {cx, cy, ax, ay}};
    auto seg = [](double px, double py, const double* s) {   // distance from a segment
        const double dx = s[2] - s[0], dy = s[3] - s[1], l2 = dx * dx + dy * dy;
        const double t = l2 > 0 ? std::clamp(((px - s[0]) * dx + (py - s[1]) * dy) / l2, 0.0, 1.0) : 0.0;
        return std::hypot(px - s[0] - t * dx, py - s[1] - t * dy);
    };
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            const double px = x + 0.5, py = y + 0.5;
            bool in = true;
            if (std::abs(area) < 1e-6) in = seg(px, py, e[0]) <= 0.75 || seg(px, py, e[1]) <= 0.75 || seg(px, py, e[2]) <= 0.75;
            else
                for (auto& s : e) {
                    const double l = std::hypot(s[2] - s[0], s[3] - s[1]);
                    if (l <= 0) continue;
                    const double d = ((s[2] - s[0]) * (py - s[1]) - (s[3] - s[1]) * (px - s[0])) / l * (area > 0 ? 1 : -1);
                    if (d < -0.75) { in = false; break; }
                }
            if (in) k.used[(size_t)(y - k.v0) * w + (x - k.u0)] = 1;
        }
}

float spread_pix(const Pix& p) {
    double s = 0, s2 = 0;
    int n = 0;
    for (uint32_t c : p.rgba) {
        if (!(c >> 24)) continue;
        const double l = 0.30 * (c & 255) + 0.59 * ((c >> 8) & 255) + 0.11 * ((c >> 16) & 255);
        s += l; s2 += l * l; n++;
    }
    if (n < 2) return 0;
    const double m = s / n;
    return (float)std::sqrt(std::max(0.0, s2 / n - m * m));
}

float spread_cells(const std::vector<float>& c) {
    double s = 0, s2 = 0;
    const size_t n = c.size() / 3;
    for (size_t i = 0; i < n; i++) {
        const double l = 0.30 * c[i * 3] + 0.59 * c[i * 3 + 1] + 0.11 * c[i * 3 + 2];
        s += l; s2 += l * l;
    }
    if (n < 2) return 0;
    const double m = s / n;
    return (float)std::sqrt(std::max(0.0, s2 / n - m * m));
}

// the tiles of an upload (types 1 and 8: 32x32 words, the last in a row or column smaller - as Vram::blit_tiled; the game
// sends them one by one, so each is a VRAM write of its own for DuckStation). A narrower tile keeps 32 words a row in the
// file: hashed both ways (the rows as written, and all 32 words). 21.11.2026 (S88): a file keeps every tile whole, 2048 bytes,
// the last row's too (as Vram::blit_tiled since S87) - the next tile is 2048 bytes on. The game sends a last row's tile th rows
// high (its VRAM: DOOR02.DAT's last row at 768,456 there, the rows under it still CORE.DAT's, not the tile's zero rows), so its
// hash stays of 32 x th words. Was 32 x th on: the hashes of the last row's tiles after the first were of the wrong words (the
// 82 such fills of USA v1.1: CORE.DAT 832,0 64x432, CORE00..03 896,0 128x464, DOOR*.DAT 768,424). Too short for whole tiles - as before
// 08.12.2026 (S112): into out in their order, Tile::file 0 - put into the index at the file's turn (put_tiles): the files are
// read on several threads
void add_tiles(const uint8_t* d, size_t n, int x, int y, int w, int h, std::vector<std::pair<uint64_t, Tile>>& out) {
    std::vector<uint8_t> rows;
    const bool whole = n >= (size_t)((w + 31) / 32) * ((h + 31) / 32) * 2048;
    size_t src = 0;
    for (int ty = 0; ty < h && src < n; ty += 32) {
        const int th = std::min(32, h - ty);
        for (int tx = 0; tx < w && src < n; tx += 32) {
            const int tw = std::min(32, w - tx);
            const size_t need = (size_t)32 * th * 2;
            if (src + need > n) return;
            auto put = [&](uint64_t hsh, int ww) { out.push_back({hsh, Tile{0, x + tx, y + ty, ww, th}}); };
            if (tw == 32) put(XXH3_64bits(d + src, need), 32);
            else {
                rows.clear();
                for (int r = 0; r < th; r++) rows.insert(rows.end(), d + src + (size_t)r * 64, d + src + (size_t)r * 64 + (size_t)tw * 2);
                put(XXH3_64bits(rows.data(), rows.size()), tw);
                put(XXH3_64bits(d + src, need), 32);
            }
            src += whole ? (size_t)2048 : need;
        }
    }
}

// 08.12.2026 (S112): a file's tiles (add_tiles) into the index - fi, its number there
void put_tiles(Index& ix, int fi, const std::vector<std::pair<uint64_t, Tile>>& tiles) {
    for (const auto& ht : tiles) {
        Tile t = ht.second;
        t.file = fi;
        ix.tiles.emplace(ht.first, t);
        ix.by_size[{t.w, t.h}].push_back(t);
    }
}

bool owner_file(const DiscFile& f) {   // as Convert all (texture_owner_file): files with textured meshes and models
    return !f.stream && (f.cat == "rooms" || f.cat == "doors" || f.cat == "characters" || f.cat == "items");
}

// the 2D screens of a file of screens (title, menus, endings): its blocks of a whole 320x240 picture in their order - image.png,
// image_2.png... (as Export and convert_screen count them); the game sends each to VRAM in one write (A0 320x240)
std::vector<std::vector<uint16_t>> screen_words(const Bytes& raw) {
    std::vector<std::vector<uint16_t>> out;
    Bytes blk;
    for (auto& e : parse_container(raw)) {
        if ((e.type != 7 && e.type != 0) || (size_t)e.offset + e.size > raw.size()) continue;
        if (e.type == 7) {
            if (!lzss_decode(&raw[e.offset], e.size, blk)) continue;
        } else blk.assign(raw.begin() + e.offset, raw.begin() + e.offset + e.size);
        if (blk.size() != 153600 && blk.size() != 153664) continue;   // the picture - the last 153600 bytes (TITLE's has 64 before)
        std::vector<uint16_t> w(320 * 240);
        for (size_t i = 0; i < w.size(); i++) w[i] = le16(&blk[blk.size() - 153600 + i * 2]);
        out.push_back(std::move(w));
    }
    return out;
}

// DuckStation's names of a VRAM write of these words: vram-write-<XXH3-128 of them, high then low> - 32 hex digits, and without
// leading zeros (older versions); the mask bit as it is, cleared and set (the hash is of the words the game sends, a file may
// have it otherwise). Lowercase
void vram_write_names(const std::vector<uint16_t>& w, std::set<std::string>& out) {
    std::vector<uint16_t> v(w.size());
    for (int m = 0; m < 3; m++) {
        for (size_t i = 0; i < w.size(); i++) v[i] = m == 0 ? w[i] : m == 1 ? (uint16_t)(w[i] & 0x7FFF) : (uint16_t)(w[i] | 0x8000);
        const XXH128_hash_t h = XXH3_128bits(v.data(), v.size() * 2);
        out.insert(strfmt("%016llx%016llx", (unsigned long long)h.high64, (unsigned long long)h.low64));
        out.insert(strfmt("%llx%llx", (unsigned long long)h.high64, (unsigned long long)h.low64));
    }
}

// a name vram-write-<hex>: its hash, lowercase
bool vram_write_name(const std::string& name, std::string& hex) {
    if (name.size() < 11) return false;
    for (size_t i = 0; i < 11; i++)
        if (tolower((unsigned char)name[i]) != "vram-write-"[i]) return false;
    hex.clear();
    for (size_t i = 11; i < name.size() && isxdigit((unsigned char)name[i]); i++) hex += (char)tolower((unsigned char)name[i]);
    return true;
}

// 08.12.2026 (S112): a file of the index read and analysed on a thread of the work (index_file), put into the index at its
// turn, in the files' order (commit_file) - the index one file after another built: the pictures new to it in the order the
// files have them, the tiles with the file's number there
struct FileWork {
    bool ok = false;                                // analysed: a file of the index
    FileIx fx;                                      // its windows; their pix - in pics below till the commit
    std::vector<Pix> pics;                          // the file's pictures, each once, in the order its windows have them
    std::vector<std::pair<uint64_t, Tile>> tiles;   // its upload tiles in their order
};

void index_file(Disc& d, const DiscFile& f, FileWork& w) {
    FileContent c;
    if (!analyze(d, f, c)) return;
    w.ok = true;
    FileIx& fx = w.fx;
    fx.f = &f;
    std::unordered_map<std::string, int> pic_of;   // the file's pictures (w.pics)
    // the windows of a mesh or a model; (page, palette) -> the window in fx.crops (where its polygons are marked)
    auto add = [&](std::vector<TexCrop>&& cr) {
        std::map<std::pair<uint16_t, uint16_t>, int> at;
        for (auto& x : cr) {
            if (x.w() <= 0 || x.h() <= 0 || x.rgba.size() != (size_t)x.w() * x.h()) continue;
            auto it = pic_of.find(x.hash);
            if (it == pic_of.end()) {
                Pix p;
                p.hash = x.hash;
                p.w = x.w();
                p.h = x.h();
                p.rgba = std::move(x.rgba);
                p.flat = spread_pix(p) < kFlat;
                p.solid = (int)std::count_if(p.rgba.begin(), p.rgba.end(), [](uint32_t v) { return (v >> 24) != 0; });
                p.holes = p.solid < p.w * p.h;
                it = pic_of.emplace(p.hash, (int)w.pics.size()).first;
                w.pics.push_back(std::move(p));
            }
            const Crop k{x.tpage, x.clut, x.u0, x.v0, x.u1, x.v1, it->second};
            auto same = std::find_if(fx.crops.begin(), fx.crops.end(), [&](const Crop& o) {
                return o.tpage == k.tpage && o.clut == k.clut && o.u0 == k.u0 && o.v0 == k.v0 && o.u1 == k.u1 && o.v1 == k.v1;
            });
            at[{k.tpage, k.clut}] = same != fx.crops.end() ? (int)(same - fx.crops.begin()) : (int)fx.crops.size();
            if (same == fx.crops.end()) fx.crops.push_back(k);
            if (mode_of(x.tpage) < 2 && !fx.pals.count(x.clut)) {
                std::vector<uint16_t> pw(256);
                for (int i = 0; i < 256; i++) pw[i] = c.vram.at(clut_x(x.clut) + i, clut_y(x.clut));
                fx.pals[x.clut] = std::move(pw);
            }
        }
        return at;
    };
    for (auto& m : c.meshes) {
        const auto at = add(crops_for_mesh(c.vram, m.tris));
        for (auto& t : m.tris) {
            auto it = at.find({t.tpage, t.clut});
            if (it == at.end()) continue;
            const int u[3] = {t.v[0].u, t.v[1].u, t.v[2].u}, v[3] = {t.v[0].v, t.v[1].v, t.v[2].v};
            mark_tri(fx.crops[it->second], u, v);
        }
    }
    for (auto& a : c.actors) {
        const auto at = add(crops_for_model(c.vram, a.model));
        for (auto& p : a.model.prims) {
            auto it = at.find({p.tpage, p.clut});
            if (it == at.end()) continue;
            const int u[3] = {p.uv[0] & 0xFF, p.uv[1] & 0xFF, p.uv[2] & 0xFF}, v[3] = {p.uv[0] >> 8, p.uv[1] >> 8, p.uv[2] >> 8};
            mark_tri(fx.crops[it->second], u, v);
        }
    }
    for (auto& k : fx.crops) k.n_used = (int)std::count(k.used.begin(), k.used.end(), (uint8_t)1);
    for (int ci = 0; ci < (int)fx.crops.size(); ci++) {   // the windows by VRAM cells (a tile finds its windows at once)
        const Crop& k = fx.crops[ci];
        const int sh = shift_of(mode_of(k.tpage)), px = (k.tpage & 15) * 64, py = ((k.tpage >> 4) & 1) * 256;
        for (int cy = (py + k.v0) / 32; cy <= std::min(511, py + k.v1) / 32; cy++)
            for (int cx = (px + (k.u0 >> sh)) / 32; cx <= std::min(1023, px + (k.u1 >> sh)) / 32; cx++) fx.grid[cy * 32 + cx].push_back(ci);
    }
    Bytes tmp;
    for (auto& e : c.ents) {
        if ((e.type != 1 && e.type != 8) || (size_t)e.offset + e.size > c.raw.size()) continue;
        if (e.type == 8) {
            if (!lzss_decode(&c.raw[e.offset], e.size, tmp)) continue;
            add_tiles(tmp.data(), tmp.size(), e.x(), e.y(), e.w(), e.h(), w.tiles);
        } else add_tiles(&c.raw[e.offset], e.size, e.x(), e.y(), e.w(), e.h(), w.tiles);
    }
}

// the file's pictures new to the index after those it has (in the order the file has them), its windows to them, its tiles
void commit_file(FileWork& w, Index& ix) {
    if (!w.ok) return;
    const int fi = (int)ix.files.size();
    std::vector<int> to(w.pics.size());
    for (size_t i = 0; i < w.pics.size(); i++) {
        auto it = ix.pic_of.find(w.pics[i].hash);
        if (it == ix.pic_of.end()) {
            it = ix.pic_of.emplace(w.pics[i].hash, (int)ix.pics.size()).first;
            ix.pics.push_back(std::move(w.pics[i]));
        }
        to[i] = it->second;
    }
    for (auto& k : w.fx.crops) k.pix = to[(size_t)k.pix];
    ix.files.push_back(std::move(w.fx));
    put_tiles(ix, fi, w.tiles);
}

// 08.12.2026 (S112): the files on every core (work_in_order) - the same index as one file after another; step(done, total) -
// the files done, from the calling thread
void build_index(Disc& d, Index& ix, ExportLog* log, const std::function<void(int, int)>& step) {
    std::vector<const DiscFile*> files;
    for (auto& f : d.files)
        if (owner_file(f)) files.push_back(&f);
    const int n = (int)files.size();
    std::vector<FileWork> works((size_t)n);
    work_in_order(n, 0, [&](int i) {
        if (log && log->cancel) return;
        index_file(d, *files[(size_t)i], works[(size_t)i]);
    }, [&](int i) {
        if (log) {
            if (log->cancel) return false;
            std::lock_guard<std::mutex> lk(log->mu);
            log->current = files[(size_t)i]->name;
        }
        commit_file(works[(size_t)i], ix);
        works[(size_t)i] = FileWork();   // what is left of it
        if (log) log->done++;
        if (step) step(i + 1, n);
        return true;
    });
}

// ---------------------------------------------------------------- pictures of the pack
struct Img { int w = 0, h = 0, channels = 0; std::vector<uint8_t> px; };

// a picture's file decoded (08.12.2026, S110: apart from reading it - the import reads a few files at once, decodes on every core)
bool decode_img(const Bytes& b, Img& im) {
    if (b.empty()) return false;
    int w = 0, h = 0, n = 0;
    unsigned char* d = stbi_load_from_memory(b.data(), (int)b.size(), &w, &h, &n, 4);
    if (!d) {   // WEBP, DDS, JPEG XL, TIFF, AVIF: by the decoders of Windows (wic.h)
        im = Img();
        return wic_decode(b.data(), b.size(), im.w, im.h, im.channels, im.px) && im.w > 0 && im.h > 0;
    }
    im.w = w;
    im.h = h;
    im.channels = n;
    im.px.assign(d, d + (size_t)w * h * 4);
    stbi_image_free(d);
    return w > 0 && h > 0;
}

// what a picture's decoding takes (its file, the decoder's rows and the pixels) and what it holds decoded - for MemGate
struct Dim { int w = 0, h = 0; int64_t file = 0; };
int64_t decode_mem(const Dim& m) {
    return m.w > 0 ? m.file + (int64_t)m.w * m.h * 12 : std::max<int64_t>((int64_t)64 << 20, m.file * 16);   // WEBP, DDS...: a guess
}

// runs on the way out of a scope (a throw too)
struct OnExit {
    std::function<void()> f;
    ~OnExit() {
        if (f) f();
    }
};

std::string cannot_read(const fs::path& p) {   // a picture not read: why, by its kind
    std::string e = path_u8(p.extension());
    for (auto& ch : e) ch = (char)tolower((unsigned char)ch);
    if (e == ".dds") return "cannot read the picture (Windows reads DDS in DXT1-DXT5 only) - save it as PNG";
    if (e == ".webp" || e == ".jxl" || e == ".avif" || e == ".tif" || e == ".tiff")
        return "cannot read the picture (this Windows has no decoder for it) - save it as PNG";
    return "cannot read the picture";
}

bool own_alpha(const Img& im) {   // holes of its own: otherwise the game's holes are cut into it
    if (im.channels != 2 && im.channels != 4) return false;
    for (size_t i = 3; i < im.px.size(); i += 4)
        if (im.px[i] < 128) return true;
    return false;
}

// holes of its own in the rectangle [x0,x1) x [y0,y1) (pixels): a page may have them for one texture and not for another
bool own_alpha_in(const Img& im, double x0, double y0, double x1, double y1) {
    if (im.channels != 2 && im.channels != 4) return false;
    const int ax = std::clamp((int)x0, 0, im.w), bx = std::clamp((int)std::ceil(x1), 0, im.w);
    const int ay = std::clamp((int)y0, 0, im.h), by = std::clamp((int)std::ceil(y1), 0, im.h);
    for (int y = ay; y < by; y++)
        for (int x = ax; x < bx; x++)
            if (im.px[((size_t)y * im.w + x) * 4 + 3] < 128) return true;
    return false;
}

// the picture's rectangle [x0,x1) x [y0,y1) (pixels) as gw x gh texels: colour times alpha, 3 floats a texel; al - the alpha
// alone (0..1)
void cells(const Img& im, double x0, double y0, double x1, double y1, int gw, int gh, std::vector<float>& out,
           std::vector<float>* al = nullptr) {
    out.assign((size_t)gw * gh * 3, 0.0f);
    if (al) al->assign((size_t)gw * gh, 0.0f);
    const double sx = (x1 - x0) / gw, sy = (y1 - y0) / gh;
    const int nx = std::clamp((int)std::ceil(sx - 1e-6), 1, 6), ny = std::clamp((int)std::ceil(sy - 1e-6), 1, 6);
    const float k = 1.0f / (255.0f * nx * ny);
    for (int gy = 0; gy < gh; gy++)
        for (int gx = 0; gx < gw; gx++) {
            float r = 0, g = 0, b = 0, a = 0;
            for (int j = 0; j < ny; j++) {
                const int py = std::clamp((int)(y0 + (gy + (j + 0.5) / ny) * sy), 0, im.h - 1);
                for (int i = 0; i < nx; i++) {
                    const int px = std::clamp((int)(x0 + (gx + (i + 0.5) / nx) * sx), 0, im.w - 1);
                    const uint8_t* q = &im.px[((size_t)py * im.w + px) * 4];
                    r += (float)q[0] * q[3];
                    g += (float)q[1] * q[3];
                    b += (float)q[2] * q[3];
                    a += q[3];
                }
            }
            float* o = &out[((size_t)gy * gw + gx) * 3];
            o[0] = r * k;
            o[1] = g * k;
            o[2] = b * k;
            if (al) (*al)[(size_t)gy * gw + gx] = a * k;
        }
}

struct Diff {
    double sum = 0;
    int n = 0;
    float rms() const { return n ? (float)std::sqrt(sum / (3.0 * n)) : 1e9f; }
};

// texels of a game texture (its window px0, py0, w x h) against the picture's cells (gw wide, from cx0, cy0). The game's holes
// count only when the picture has holes of its own: without them a picture may keep any colour there (a colour key, black)
void diff_rect(const std::vector<float>& cl, int gw, int cx0, int cy0, const Pix& p, int px0, int py0, int w, int h, bool alpha,
               double bound, Diff& d) {
    for (int y = 0; y < h && d.sum <= bound; y++) {
        const uint32_t* t = &p.rgba[(size_t)(py0 + y) * p.w + px0];
        const float* c = &cl[((size_t)(cy0 + y) * gw + cx0) * 3];
        for (int x = 0; x < w; x++, c += 3) {
            const uint32_t v = t[x];
            float dr = c[0], dg = c[1], db = c[2];
            if (v >> 24) { dr -= (float)(v & 255); dg -= (float)((v >> 8) & 255); db -= (float)((v >> 16) & 255); }
            else if (!alpha) continue;
            d.sum += (double)dr * dr + (double)dg * dg + (double)db * db;
            d.n++;
        }
    }
}

// enough texels compared to tell the texture: a quarter of it, or of its solid texels (a picture without holes of its own is
// compared only there - a fence or leaves are mostly holes), and no fewer than 64
bool enough(const Diff& d, const Pix& p) { return d.n >= std::min(p.w * p.h / 4, std::max(p.solid, 64)); }

// a whole window against a page's cells (gw wide, the window at its own texels), only where the window's polygons draw
void diff_used(const std::vector<float>& cl, int gw, const Crop& k, const Pix& p, bool alpha, double bound, Diff& d) {
    if (k.used.size() != p.rgba.size()) return;
    for (int y = 0; y < p.h && d.sum <= bound; y++) {
        const uint32_t* t = &p.rgba[(size_t)y * p.w];
        const uint8_t* m = &k.used[(size_t)y * p.w];
        const float* c = &cl[((size_t)(k.v0 + y) * gw + k.u0) * 3];
        for (int x = 0; x < p.w; x++, c += 3) {
            if (!m[x]) continue;
            const uint32_t v = t[x];
            float dr = c[0], dg = c[1], db = c[2];
            if (v >> 24) { dr -= (float)(v & 255); dg -= (float)((v >> 8) & 255); db -= (float)((v >> 16) & 255); }
            else if (!alpha) continue;
            d.sum += (double)dr * dr + (double)dg * dg + (double)db * db;
            d.n++;
        }
    }
}

// a window's colours on a page. A page of the PC version has one colouring of its texels, a room of the PlayStation draws some
// of them with several palettes: the same picture in other colours keeps its edges where the game has them (the colour changes
// where the palette's entry does) - such a window is turned into its palette (Recolour). Colours are compared by blocks of
// 3 x 3 texels: a thin pattern half a texel off (an upscaled picture) averages out there, another palette does not
struct PalFit {
    float err3 = 1e9f;  // rms of the page against the game by blocks of 3 x 3 texels
    float edge = 0;     // the change of colour across each texel, the game's against the page's, correlated: the same edges
    int n = 0;          // texels compared (drawn, solid)
};
PalFit pal_fit(const std::vector<float>& cl, int gw, const Crop& k, const Pix& p) {
    PalFit f;
    if (k.used.size() != p.rgba.size()) return f;
    auto solid = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < p.w && y < p.h && k.used[(size_t)y * p.w + x] && (p.rgba[(size_t)y * p.w + x] >> 24);
    };
    auto gc = [&](int x, int y, int ch) { return (double)((p.rgba[(size_t)y * p.w + x] >> (ch * 8)) & 255); };
    auto hc = [&](int x, int y, int ch) { return (double)cl[((size_t)(k.v0 + y) * gw + k.u0 + x) * 3 + ch]; };
    double s3 = 0, n3 = 0;
    for (int y = 0; y < p.h; y += 3)
        for (int x = 0; x < p.w; x += 3) {
            double g[3] = {0, 0, 0}, h[3] = {0, 0, 0}, c = 0;
            for (int yy = y; yy < std::min(p.h, y + 3); yy++)
                for (int xx = x; xx < std::min(p.w, x + 3); xx++)
                    if (solid(xx, yy)) {
                        for (int ch = 0; ch < 3; ch++) {
                            g[ch] += gc(xx, yy, ch);
                            h[ch] += hc(xx, yy, ch);
                        }
                        c++;
                    }
            f.n += (int)c;
            if (c < 5) continue;
            for (int ch = 0; ch < 3; ch++) s3 += (g[ch] - h[ch]) * (g[ch] - h[ch]) / c;
            n3 += c;
        }
    if (n3) f.err3 = (float)std::sqrt(s3 / (3 * n3));
    double sg = 0, sh = 0, sgg = 0, shh = 0, sgh = 0, m = 0;
    for (int y = 1; y + 1 < p.h; y++)
        for (int x = 1; x + 1 < p.w; x++) {
            if (!solid(x - 1, y) || !solid(x + 1, y) || !solid(x, y - 1) || !solid(x, y + 1)) continue;
            double g = 0, h = 0;
            for (int ch = 0; ch < 3; ch++) {
                const double gx = gc(x + 1, y, ch) - gc(x - 1, y, ch), gy = gc(x, y + 1, ch) - gc(x, y - 1, ch);
                const double hx = hc(x + 1, y, ch) - hc(x - 1, y, ch), hy = hc(x, y + 1, ch) - hc(x, y - 1, ch);
                g += gx * gx + gy * gy;
                h += hx * hx + hy * hy;
            }
            g = std::sqrt(g);
            h = std::sqrt(h);
            sg += g; sh += h; sgg += g * g; shh += h * h; sgh += g * h; m++;
        }
    if (m >= 8) {
        const double vg = sgg - sg * sg / m, vh = shh - sh * sh / m, cv = sgh - sg * sh / m;
        f.edge = vg > 0 && vh > 0 ? (float)(cv / std::sqrt(vg * vh)) : 0.0f;
    }
    return f;
}

// a window against a page by blocks of kBlock x kBlock page texels, where its polygons draw and the page has no holes (al: the
// page's alpha; a thin bar of the PC page is a texel narrower, its edge is not grain): the PC version moved or redrew parts of
// some pages (ST10E page 7: corrugated metal of the PlayStation, panels of the PC). The page's colours are first carried to the
// window's palette (recol: by channel, a * page + b fitted over the window's cells, the cells far off left out; a palette of the
// PlayStation may even turn the brightness over - ST10E's crates), as they are otherwise; colours of the page that tell next to
// nothing of the window's (gain under kGainMin) - another picture as a whole. Another picture in a block only on evidence:
// stripes on one side (grain along one way) and next to none on the other - noise of the PlayStation over a smooth page is the
// same picture; the game's grain along one way and the page's every way (the change of colour to the next texel; 1-texel
// stripes count); shapes on one side and none on the other (the block's 4 x 4 cells of 4 x 4 texels, their brightness: grain
// averaged out - the noise of a concrete is not the same noise in a picture made bigger, its shapes are; 16 cells are too few to
// tell shapes at other places from a sign redrawn with letters). Colours alone are no evidence: the PC version tinted some parts
// (ST30B's diamond plate), a block of them kept would be a patch. Such blocks keep the game's texels (keep: 1 a texel of the
// window)
const int kBlock = 16;
const float kFlatB = 12.0f;   // grain (the mean change to the next texel, 0..255 a channel, the 3 together) that counts
const float kLoseB = 0.2f;    // the finer one's grain against the other's under which they are not one picture...
const float kOneWay = 0.6f;   // ...when the other's is along one way: |(x - y) / (x + y)| from (1 along x only, -1 along y only)
const float kWayB = 0.5f;     // grain along one way off by more
const float kFlat4 = 6.0f;    // shapes (the cells' brightness, standard deviation, 0..255) that count
const float kLose4 = 0.1f;    // the flatter one's shapes against the other's under which they are not one picture
const float kSame4 = 0.3f;    // shapes on both sides by this at least, not the other way round - grain along another way is no evidence
const float kGainMin = 0.15f; // the carried colours' mean |a| under which the page is another picture
struct BlockFit {
    struct One {
        int u = 0, v = 0, m = 0, n4 = 0;
        float eg = 0, eh = 0, wg = 0, wh = 0, sg = 0, sh = 0, corr4 = 0, err4 = 0;
        bool other = false;
        std::string why;   // G stripes on one side, W the game's stripes not on the page, S shapes on one side
    };
    std::vector<One> blocks;  // the blocks with enough texels to tell
    int used = 0, other_used = 0;   // texels its polygons draw: all, in blocks of another picture
    float a[3] = {1, 1, 1}, b[3] = {0, 0, 0};   // the page's colour carried to the window's: a * page + b
    bool unlike = false;      // carried, the page's colours tell next to nothing of the window's
};
BlockFit block_fit(const std::vector<float>& cl, const std::vector<float>& al, int gw, const Crop& k, const Pix& p, bool recol,
                   std::vector<uint8_t>& keep) {
    BlockFit bf;
    keep.clear();
    if (k.used.size() != p.rgba.size()) return bf;
    auto solid = [&](int x, int y) {
        return x < p.w && y < p.h && k.used[(size_t)y * p.w + x] && (p.rgba[(size_t)y * p.w + x] >> 24) &&
               (al.empty() || al[(size_t)(k.v0 + y) * gw + k.u0 + x] >= 0.95f);
    };
    auto gc = [&](int x, int y, int ch) { return (double)((p.rgba[(size_t)y * p.w + x] >> (ch * 8)) & 255); };
    auto hc = [&](int x, int y, int ch) { return (double)cl[((size_t)(k.v0 + y) * gw + k.u0 + x) * 3 + ch]; };
    const int bx0 = k.u0 / kBlock, by0 = k.v0 / kBlock;
    const int nbx = (k.u0 + p.w - 1) / kBlock - bx0 + 1, nby = (k.v0 + p.h - 1) / kBlock - by0 + 1;
    const int C = kBlock / 4, NC = C * C;   // cells a side, a block
    struct Acc {
        double gx = 0, gy = 0, hx = 0, hy = 0; int m = 0, used = 0;   // grain along x and y
        double g4[kBlock / 4 * kBlock / 4][3] = {}, h4[kBlock / 4 * kBlock / 4][3] = {};
        int n4[kBlock / 4 * kBlock / 4] = {};
    };
    std::vector<Acc> acc((size_t)nbx * nby);
    for (int y = 0; y < p.h; y++)
        for (int x = 0; x < p.w; x++) {
            if (!solid(x, y)) continue;
            const int u = k.u0 + x, v = k.v0 + y;
            Acc& a = acc[(size_t)(v / kBlock - by0) * nbx + u / kBlock - bx0];
            a.used++;
            const int cell = (v % kBlock / 4) * C + u % kBlock / 4;
            for (int ch = 0; ch < 3; ch++) { a.g4[cell][ch] += gc(x, y, ch); a.h4[cell][ch] += hc(x, y, ch); }
            a.n4[cell]++;
            if (!solid(x + 1, y) || !solid(x, y + 1)) continue;
            double gx = 0, gy = 0, hx = 0, hy = 0;
            for (int ch = 0; ch < 3; ch++) {
                const double ax = gc(x + 1, y, ch) - gc(x, y, ch), ay = gc(x, y + 1, ch) - gc(x, y, ch);
                const double bx = hc(x + 1, y, ch) - hc(x, y, ch), by = hc(x, y + 1, ch) - hc(x, y, ch);
                gx += ax * ax; gy += ay * ay; hx += bx * bx; hy += by * by;
            }
            a.gx += std::sqrt(gx); a.gy += std::sqrt(gy); a.hx += std::sqrt(hx); a.hy += std::sqrt(hy);
            a.m++;
        }
    // the cells (half their texels drawn) of every block: the game's colour and the page's
    std::vector<std::array<float, 6>> cells_gh;
    for (auto& a : acc)
        for (int c = 0; c < NC; c++)
            if (a.n4[c] * 2 >= 16)
                cells_gh.push_back({(float)(a.g4[c][0] / a.n4[c]), (float)(a.g4[c][1] / a.n4[c]), (float)(a.g4[c][2] / a.n4[c]),
                                    (float)(a.h4[c][0] / a.n4[c]), (float)(a.h4[c][1] / a.n4[c]), (float)(a.h4[c][2] / a.n4[c])});
    bool fitted = false;
    if (recol && cells_gh.size() >= 16) {
        // least squares by channel, then again without the cells far off (a block of another picture), three times
        std::vector<uint8_t> in(cells_gh.size(), 1);
        fitted = true;
        for (int it = 0; it < 3; it++) {
            for (int ch = 0; ch < 3; ch++) {
                double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
                for (size_t i = 0; i < cells_gh.size(); i++) {
                    if (!in[i]) continue;
                    const double hx = cells_gh[i][3 + ch], gy = cells_gh[i][ch];
                    n++; sx += hx; sy += gy; sxx += hx * hx; sxy += hx * gy;
                }
                if (n < 8) break;
                const double vx = sxx - sx * sx / n;
                bf.a[ch] = vx > n * 4.0 ? (float)((sxy - sx * sy / n) / vx) : 1.0f;
                bf.b[ch] = (float)((sy - bf.a[ch] * sx) / n);
            }
            std::vector<float> r(cells_gh.size());
            for (size_t i = 0; i < cells_gh.size(); i++) {
                double e = 0;
                for (int ch = 0; ch < 3; ch++) {
                    const double d = cells_gh[i][ch] - (bf.a[ch] * cells_gh[i][3 + ch] + bf.b[ch]);
                    e += d * d;
                }
                r[i] = (float)std::sqrt(e / 3);
            }
            std::vector<float> s = r;
            std::nth_element(s.begin(), s.begin() + s.size() / 2, s.end());
            const float cut = std::max(8.0f, 2.0f * s[s.size() / 2]);
            for (size_t i = 0; i < r.size(); i++) in[i] = r[i] <= cut;
        }
    }
    const float gain = (std::fabs(bf.a[0]) + std::fabs(bf.a[1]) + std::fabs(bf.a[2])) / 3;
    bf.unlike = fitted && gain < kGainMin;
    std::vector<uint8_t> other(acc.size(), 0);
    for (int by = 0; by < nby; by++)
        for (int bx = 0; bx < nbx; bx++) {
            const Acc& a = acc[(size_t)by * nbx + bx];
            bf.used += a.used;
            if (a.m < kBlock * kBlock / 4) continue;   // a thin bar or an edge: its own edges, not the picture
            BlockFit::One o;
            o.u = (bx0 + bx) * kBlock; o.v = (by0 + by) * kBlock; o.m = a.m;
            o.eg = (float)((a.gx + a.gy) / a.m); o.eh = (float)((a.hx + a.hy) / a.m) * gain;
            o.wg = a.gx + a.gy > 0 ? (float)((a.gx - a.gy) / (a.gx + a.gy)) : 0.0f;
            o.wh = a.hx + a.hy > 0 ? (float)((a.hx - a.hy) / (a.hx + a.hy)) : 0.0f;
            // the cells: brightness (shapes) and colour, the page's carried to the window's palette
            double yg[kBlock / 4 * kBlock / 4], yh[kBlock / 4 * kBlock / 4], e2 = 0;
            for (int c = 0; c < NC; c++) {
                if (a.n4[c] * 2 < 16) continue;
                double g[3], h[3];
                for (int ch = 0; ch < 3; ch++) {
                    g[ch] = a.g4[c][ch] / a.n4[c];
                    h[ch] = bf.a[ch] * (a.h4[c][ch] / a.n4[c]) + bf.b[ch];
                    e2 += (g[ch] - h[ch]) * (g[ch] - h[ch]);
                }
                yg[o.n4] = 0.3 * g[0] + 0.59 * g[1] + 0.11 * g[2];
                yh[o.n4] = 0.3 * h[0] + 0.59 * h[1] + 0.11 * h[2];
                o.n4++;
            }
            if (o.n4 >= 8) {
                double mg = 0, mh = 0, vg = 0, vh = 0, cv = 0;
                for (int i = 0; i < o.n4; i++) { mg += yg[i]; mh += yh[i]; }
                mg /= o.n4; mh /= o.n4;
                for (int i = 0; i < o.n4; i++) {
                    vg += (yg[i] - mg) * (yg[i] - mg);
                    vh += (yh[i] - mh) * (yh[i] - mh);
                    cv += (yg[i] - mg) * (yh[i] - mh);
                }
                o.sg = (float)std::sqrt(vg / o.n4);
                o.sh = (float)std::sqrt(vh / o.n4);
                o.corr4 = vg > 0 && vh > 0 ? (float)(cv / std::sqrt(vg * vh)) : 0.0f;
                o.err4 = (float)std::sqrt(e2 / (3.0 * o.n4));
            }
            const float hi = std::max(o.eg, o.eh), lo = std::min(o.eg, o.eh);
            const float hi4 = std::max(o.sg, o.sh), lo4 = std::min(o.sg, o.sh);
            const float way_hi = std::fabs(o.eg >= o.eh ? o.wg : o.wh);
            const bool like_shapes = o.n4 >= 8 && hi4 >= kFlat4 && lo4 >= kSame4 * hi4 && o.corr4 >= 0.0f;
            // grain along one way: the game's stripes a texel wide (half the block's texels at least) not on the page - lines of a
            // page made sharper over the PlayStation's dithering are the same picture; only where the shapes cannot tell or do not
            // agree
            const bool other_way = hi >= kFlatB && lo >= 4.0f && o.m >= kBlock * kBlock / 2 && !like_shapes &&
                                   std::fabs(o.wg) >= 0.8f && std::fabs(o.wg - o.wh) > kWayB;
            if (hi >= kFlatB && lo < kLoseB * hi && way_hi >= kOneWay) o.why += 'G';
            if (other_way) o.why += 'W';
            if (o.n4 >= 8 && hi4 >= kFlat4 && lo4 < kLose4 * hi4) o.why += 'S';
            o.other = !o.why.empty();
            if (o.other) { other[(size_t)by * nbx + bx] = 1; bf.other_used += a.used; }
            bf.blocks.push_back(o);
        }
    if (!bf.other_used) return bf;
    keep.assign(p.rgba.size(), 0);
    for (int y = 0; y < p.h; y++)
        for (int x = 0; x < p.w; x++)
            keep[(size_t)y * p.w + x] = other[(size_t)((k.v0 + y) / kBlock - by0) * nbx + (k.u0 + x) / kBlock - bx0];
    return bf;
}

// ---------------------------------------------------------------- names
struct Ours { unsigned tp = 0; int cx = 0, cy = 0, u0 = 0, u1 = 0, v0 = 0, v1 = 0; };
bool parse_ours(const std::string& stem, Ours& o) {
    char tail = 0;
    return sscanf(stem.c_str(), "tp%x_cx%d_cy%d_u%d-%d_v%d-%d%c", &o.tp, &o.cx, &o.cy, &o.u0, &o.u1, &o.v0, &o.v1, &tail) == 7;
}

// a page by its number (the PC version's pages; Classic REbirth's HD mod: HD\ST100\p05.png): p05 - VRAM page 5 (x = % 16 * 64
// words, y = / 16 * 256 rows) as its textures see it, 256 x 256 texels; -1 - not such a name
int parse_page(const std::string& stem) {
    if (stem.size() < 2 || stem.size() > 3 || (stem[0] != 'p' && stem[0] != 'P')) return -1;
    int n = 0;
    for (size_t i = 1; i < stem.size(); i++) {
        if (!isdigit((unsigned char)stem[i])) return -1;
        n = n * 10 + (stem[i] - '0');
    }
    return n < 32 ? n : -1;
}

// DuckStation (TextureReplacementName): {texupload|texpage}-{mode}-{src hash}[-{palette hash}]-{src w}x{src h}-{x}-{y}-{w}x{h}
// [-P{min}-{max}]; src w x h - the VRAM write in 16-bit words, x and w in texels, y and h in rows (from the write's corner;
// texpage - from the page's)
struct Duck {
    bool page = false, st = false, pal = false;
    int mode = 0, sw = 0, sh = 0, ox = 0, oy = 0, w = 0, h = 0, pmin = 0, pmax = 0;
    uint64_t src = 0, palh = 0;
};
bool parse_duck(const std::string& stem, Duck& k) {
    std::vector<std::string> t;
    size_t a = 0;
    for (;;) {
        const size_t b = stem.find('-', a);
        t.push_back(stem.substr(a, b == std::string::npos ? std::string::npos : b - a));
        if (b == std::string::npos) break;
        a = b + 1;
    }
    if (t.size() < 7) return false;
    if (t[0] == "texupload") k.page = false;
    else if (t[0] == "texpage") k.page = true;
    else return false;
    const std::string& m = t[1];
    k.st = m.compare(0, 2, "ST") == 0;
    const std::string mm = k.st ? m.substr(2) : m;
    if (mm == "P4") k.mode = 0;
    else if (mm == "P8") k.mode = 1;
    else if (mm == "C16") k.mode = 2;
    else return false;
    k.pal = k.mode < 2;
    auto hex16 = [](const std::string& s, uint64_t& v) {
        if (s.size() != 16) return false;
        char* e = nullptr;
        v = strtoull(s.c_str(), &e, 16);
        return e && *e == 0;
    };
    auto wh = [](const std::string& s, int& x, int& y) { return sscanf(s.c_str(), "%dx%d", &x, &y) == 2 && x > 0 && y > 0; };
    size_t i = 2;
    if (!hex16(t[i++], k.src)) return false;
    if (k.pal && !hex16(t[i++], k.palh)) return false;
    if (t.size() < i + 4 + (k.pal ? 2 : 0)) return false;
    if (!wh(t[i++], k.sw, k.sh)) return false;
    k.ox = atoi(t[i++].c_str());
    k.oy = atoi(t[i++].c_str());
    if (!wh(t[i++], k.w, k.h)) return false;
    if (k.pal) {
        if (t[i].empty() || t[i][0] != 'P') return false;
        k.pmin = atoi(t[i].c_str() + 1);
        k.pmax = atoi(t[i + 1].c_str());
        if (k.pmin < 0 || k.pmin > k.pmax || k.pmax > 255) return false;
    }
    return k.ox >= 0 && k.oy >= 0;
}

// DuckStation's palette hash (HashPalette; HashPartialPalette - from the CLUT's start, max - min + 1 entries) of the palette
// words as the file uploads them and as the game may keep them after loading (bit 15 on colours): 1.. - which one fits, 0 - none
int pal_fits(const std::vector<uint16_t>& pw, int cx, const Duck& k) {
    const int full = k.mode == 0 ? 16 : 256;
    for (int var = 0; var < 4; var++) {
        uint16_t w[256];
        for (int i = 0; i < 256; i++) {
            uint16_t c = pw[i];
            if (var == 1) c = c ? (uint16_t)(c | 0x8000) : c;   // bit 15 on every colour but 0000
            else if (var == 2) c = (uint16_t)(c | 0x8000);      // on every one
            else if (var == 3) c &= 0x7FFF;                     // on none
            w[i] = c;
        }
        uint64_t h;
        if (k.pmin == 0 && k.pmax == full - 1) h = XXH3_64bits(w, (size_t)((k.mode == 1 && cx + 256 > 1024) ? 1024 - cx : full) * 2);
        else {
            if (cx + k.pmax >= 1024) continue;
            h = XXH3_64bits(w, (size_t)(k.pmax - k.pmin + 1) * 2);
        }
        if (h == k.palh) return var + 1;
    }
    return 0;
}

// ---------------------------------------------------------------- places of a region
// the windows a region of the picture covers, with one page and palette (or each window alone), and how close it is there
struct Cover { int crop = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0; };   // the overlap in page texels
struct Group {
    int file = 0;
    uint16_t tpage = 0, clut = 0;
    int tx0 = 0, ty0 = 0;   // the region's corner in page texels (= cell 0, 0)
    Diff d;
    std::vector<Cover> cov;
    int pal = 0;            // pal_fits
    std::shared_ptr<const std::vector<uint8_t>> recol;   // turned into the window's palette: the texels its polygons draw
    std::shared_ptr<const std::vector<uint8_t>> keep;    // blocks with another picture on the page: the game's texels (block_fit)
};

void group_add(std::vector<Group>& gs, int fi, const Crop& k, int ci, int tx0, int ty0, int W, int H, bool per_crop) {
    const int x0 = std::max(k.u0, tx0), x1 = std::min(k.u1, tx0 + W - 1);
    const int y0 = std::max(k.v0, ty0), y1 = std::min(k.v1, ty0 + H - 1);
    if (x0 > x1 || y0 > y1) return;
    Group* g = nullptr;
    if (!per_crop)
        for (auto& o : gs)
            if (o.file == fi && o.tpage == k.tpage && o.clut == k.clut && o.tx0 == tx0 && o.ty0 == ty0) { g = &o; break; }
    if (!g) {
        gs.push_back(Group());
        g = &gs.back();
        g->file = fi; g->tpage = k.tpage; g->clut = k.clut; g->tx0 = tx0; g->ty0 = ty0;
    }
    g->cov.push_back({ci, x0, y0, x1, y1});
}

void group_diff(const Index& ix, Group& g, const std::vector<float>& cl, int W, bool alpha, double bound) {
    for (auto& c : g.cov) {
        const Crop& k = ix.files[g.file].crops[c.crop];
        diff_rect(cl, W, c.x0 - g.tx0, c.y0 - g.ty0, ix.pics[k.pix], c.x0 - k.u0, c.y0 - k.v0, c.x1 - c.x0 + 1, c.y1 - c.y0 + 1, alpha,
                  bound, g.d);
    }
}

// a region of VRAM in one file (texupload: the tile and the picture's place in it), mode of its texels; vx0 - its left edge in
// texels from VRAM's x 0 (the word << shift + the texel in the word: a region may start inside a word)
void groups_vram(const Index& ix, int fi, int mode, int vx0, int ry0, int W, int H, std::vector<Group>& gs) {
    const int sh = shift_of(mode);
    const FileIx& fx = ix.files[fi];
    std::vector<int> near;
    const int rx0 = vx0 >> sh, wx1 = (vx0 + W - 1) >> sh, wy1 = ry0 + H - 1;
    for (int cy = std::max(0, ry0) / 32; cy <= std::min(511, wy1) / 32; cy++)
        for (int cx = std::max(0, rx0) / 32; cx <= std::min(1023, wx1) / 32; cx++) {
            auto it = fx.grid.find(cy * 32 + cx);
            if (it != fx.grid.end()) near.insert(near.end(), it->second.begin(), it->second.end());
        }
    std::sort(near.begin(), near.end());
    near.erase(std::unique(near.begin(), near.end()), near.end());
    for (int ci : near) {
        const Crop& k = fx.crops[ci];
        if (mode_of(k.tpage) != mode) continue;
        const int px = (k.tpage & 15) * 64, py = ((k.tpage >> 4) & 1) * 256;
        group_add(gs, fi, k, ci, vx0 - (px << sh), ry0 - py, W, H, false);
    }
}

// a region of page texels in every file (texpage, a whole page of a pack); mode < 0 - any
void groups_page(const Index& ix, int mode, int ox, int oy, int W, int H, bool per_crop, std::vector<Group>& gs) {
    for (int fi = 0; fi < (int)ix.files.size(); fi++) {
        const auto& cr = ix.files[fi].crops;
        for (int ci = 0; ci < (int)cr.size(); ci++)
            if (mode < 0 || mode_of(cr[ci].tpage) == mode) group_add(gs, fi, cr[ci], ci, ox, oy, W, H, per_crop);
    }
}

// ---------------------------------------------------------------- what goes into a texture
enum { BY_NAME = 0, BY_HASH = 1, BY_PICTURE = 2 };
struct Part {
    int img = -1;
    double sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0;   // the picture's rectangle (pixels)
    int dx0 = 0, dy0 = 0, dx1 = 0, dy1 = 0;      // into the texture's texels (inclusive)
    float rms = 0;
    int how = BY_PICTURE;
    bool st = false;                             // DuckStation's ST dump: alpha turned over - holes from the game
    std::shared_ptr<const std::vector<uint8_t>> recol;   // another palette there: turned into the window's (Recolour)
    std::shared_ptr<const std::vector<uint8_t>> keep;    // texels of the window left the game's (another picture there)
};
struct Target { int file = -1, crop = -1; std::vector<Part> parts; };

struct PackPic { fs::path path; std::string rel, name; bool alias = false; };   // name - what it goes by (an alias: the alias)

std::string lower_s(std::string s) {
    for (auto& ch : s) ch = (char)tolower((unsigned char)ch);
    return s;
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

std::string unquote(std::string s) {
    s = trim(s);
    if (s.size() >= 2 && (s[0] == '"' || s[0] == '\'') && s.back() == s[0]) s = s.substr(1, s.size() - 2);
    return s;
}

// the place of a picture of this content: the owner in the tree (Library::tex_owner) - a model (characters\<id>), a mesh
// (weapons|items|doors\<id>) or a room (rooms\<ROOM>) - with the window as it is in the owner's own file (that is where Export
// puts it and what Convert all finds it by); when the owner's file has no such window - textures\<FILE> of the file it was
// found in (Convert all takes any file by the folder's name)
void out_place(const Library& lib, const Index& ix, int pix, int fi, int ci, std::string& dir, const Crop*& at) {
    auto it = lib.tex_owner.find(ix.pics[pix].hash);
    if (it != lib.tex_owner.end() && it->second.size() > 1) {
        const std::string& o = it->second;
        std::string folder;
        const DiscFile* rf = nullptr;
        const int i = atoi(o.c_str() + 1);
        if (o[0] == 'a' && i >= 0 && i < (int)lib.actors.size()) { folder = "characters/" + lib.actors[i].id; rf = lib.actors[i].at.f; }
        else if (o[0] == 'm' && i >= 0 && i < (int)lib.meshes.size()) { folder = lib.meshes[i].cat + "/" + lib.meshes[i].id; rf = lib.meshes[i].at.f; }
        else if (o[0] == 'r') {
            folder = "rooms/" + o.substr(1);
            for (auto& fx : ix.files) if (fx.f->stem == o.substr(1)) rf = fx.f;
        }
        if (rf)
            for (auto& fx : ix.files)
                if (fx.f == rf)
                    for (auto& k : fx.crops)
                        if (k.pix == pix) { dir = folder; at = &k; return; }
    }
    dir = "textures/" + ix.files[fi].f->stem;
    at = &ix.files[fi].crops[ci];
}

uint32_t bilinear(const Img& im, double x, double y) {
    x = std::clamp(x, 0.0, (double)im.w - 1);
    y = std::clamp(y, 0.0, (double)im.h - 1);
    const int x0 = (int)x, y0 = (int)y, x1 = std::min(x0 + 1, im.w - 1), y1 = std::min(y0 + 1, im.h - 1);
    const double fx = x - x0, fy = y - y0;
    const uint8_t* a = &im.px[((size_t)y0 * im.w + x0) * 4];
    const uint8_t* b = &im.px[((size_t)y0 * im.w + x1) * 4];
    const uint8_t* c = &im.px[((size_t)y1 * im.w + x0) * 4];
    const uint8_t* e = &im.px[((size_t)y1 * im.w + x1) * 4];
    uint32_t out = 0;
    for (int ch = 0; ch < 4; ch++) {
        const double v = (a[ch] * (1 - fx) + b[ch] * fx) * (1 - fy) + (c[ch] * (1 - fx) + e[ch] * fx) * fy;
        out |= (uint32_t)std::clamp((int)std::lround(v), 0, 255) << (ch * 8);
    }
    return out;
}

// a window turned into its palette (another palette on the page): the game's texel minus the page's average over it, carried to
// each pixel from the 5 x 5 texels around that look like it on the page (joint bilateral) and added to it - the edges and the
// detail of the page, the colours of the game. Texels its polygons do not draw, holes of the game or of the page - left out
class Recolour {
public:
    // the window's texels x0..x1, y0..y1 at the picture's rectangle sx0, sy0 - sx1, sy1 (pixels); S output pixels a texel
    Recolour(const Pix& p, const std::vector<uint8_t>& used, const Img& im, int x0, int y0, int x1, int y1, double sx0, double sy0,
             double sx1, double sy1, int S)
        : x0_(x0), y0_(y0), x1_(x1), y1_(y1), w_(x1 - x0 + 1), S_(S) {
        const size_t n = (size_t)w_ * (y1 - y0 + 1);
        hm_.assign(n * 3, 0.0f);
        dg_.assign(n * 3, 0.0f);
        pw_.assign(n, 0.0f);
        ok_.assign(n, 0);
        const double tw = (sx1 - sx0) / w_, th = (sy1 - sy0) / (y1 - y0 + 1);
        for (int ty = y0; ty <= y1; ty++)
            for (int tx = x0; tx <= x1; tx++) {
                const uint32_t g = p.rgba[(size_t)ty * p.w + tx];
                if (!used[(size_t)ty * p.w + tx] || !(g >> 24)) continue;
                // the page's average over the texel: the pixels with their centres in it, colour times alpha
                const double ax = sx0 + (tx - x0) * tw, ay = sy0 + (ty - y0) * th;
                const int px0 = std::clamp((int)std::ceil(ax - 0.5), 0, im.w - 1);
                const int px1 = std::clamp((int)std::ceil(ax + tw - 0.5) - 1, px0, im.w - 1);
                const int py0 = std::clamp((int)std::ceil(ay - 0.5), 0, im.h - 1);
                const int py1 = std::clamp((int)std::ceil(ay + th - 0.5) - 1, py0, im.h - 1);
                double c[3] = {0, 0, 0}, c2 = 0, a = 0;
                for (int y = py0; y <= py1; y++)
                    for (int x = px0; x <= px1; x++) {
                        const uint8_t* q = &im.px[((size_t)y * im.w + x) * 4];
                        for (int ch = 0; ch < 3; ch++) {
                            c[ch] += (double)q[ch] * q[3];
                            c2 += (double)q[ch] * q[ch] * q[3];
                        }
                        a += q[3];
                    }
                if (a * 2 < 255.0 * (px1 - px0 + 1) * (py1 - py0 + 1)) continue;   // mostly a hole of the page
                const size_t i = (size_t)(ty - y0) * w_ + (tx - x0);
                double var = c2 / a;
                for (int ch = 0; ch < 3; ch++) {
                    hm_[i * 3 + ch] = (float)(c[ch] / a);
                    dg_[i * 3 + ch] = (float)((g >> (ch * 8)) & 255) - hm_[i * 3 + ch];
                    var -= (c[ch] / a) * (c[ch] / a);
                }
                // a texel across an edge of the page says little of its palette (its average is neither side): it counts less
                pw_[i] = (float)(1.0 / (1.0 + std::max(0.0, var / 3) / (24.0 * 24.0)));
                ok_[i] = 1;
            }
        sp_.resize((size_t)S * 5);   // by the distance to the texel's centre: sigma a texel
        for (int s = 0; s < S; s++)
            for (int k = 0; k < 5; k++) {
                const double d = (s + 0.5) / S - 0.5 - (k - 2);
                sp_[(size_t)s * 5 + k] = (float)std::exp(-d * d / 2);
            }
    }
    // the output pixel x, y of the texture (S a texel) with the page's colour v there
    uint32_t apply(uint32_t v, int x, int y) const {
        // by the page's colour (squared distance / 16): sigma 24 of 0..255. 07.12.2026 (S109): a table of its own, not on the
        // heap (the texture pack import inside the game keeps nothing after it returns)
        struct Rg {
            float t[3 * 255 * 255 / 16 + 1];
            Rg() {
                for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++) t[i] = (float)std::exp(-(i * 16.0 + 8) / (2 * 24.0 * 24.0)) + 0.02f;
            }
        };
        static const Rg rgt;
        const size_t rg_n = sizeof(rgt.t) / sizeof(rgt.t[0]);
        const float* const rg = rgt.t;
        const int tx = x / S_, ty = y / S_;
        const float* wx = &sp_[(size_t)(x % S_) * 5];
        const float* wy = &sp_[(size_t)(y % S_) * 5];
        const float c[3] = {(float)(v & 255), (float)((v >> 8) & 255), (float)((v >> 16) & 255)};
        float sw = 0, d[3] = {0, 0, 0};
        for (int j = 0; j < 5; j++) {
            const int yy = ty + j - 2;
            if (yy < y0_ || yy > y1_) continue;
            for (int k = 0; k < 5; k++) {
                const int xx = tx + k - 2;
                if (xx < x0_ || xx > x1_) continue;
                const size_t i = (size_t)(yy - y0_) * w_ + (xx - x0_);
                if (!ok_[i]) continue;
                const float* h = &hm_[i * 3];
                const float dr = c[0] - h[0], dgr = c[1] - h[1], db = c[2] - h[2];
                const size_t q = std::min(rg_n - 1, (size_t)((dr * dr + dgr * dgr + db * db) / 16));
                const float w = wx[k] * wy[j] * rg[q] * pw_[i];
                sw += w;
                for (int ch = 0; ch < 3; ch++) d[ch] += w * dg_[i * 3 + ch];
            }
        }
        if (sw <= 0) return v;
        uint32_t out = v & 0xFF000000u;
        for (int ch = 0; ch < 3; ch++) out |= (uint32_t)std::clamp((int)std::lround(c[ch] + d[ch] / sw), 0, 255) << (ch * 8);
        return out;
    }

private:
    int x0_, y0_, x1_, y1_, w_, S_;
    std::vector<float> hm_, dg_, pw_, sp_;   // per texel: the page's average r g b, the game's minus it, its weight; weights
                                             // by the distance
    std::vector<uint8_t> ok_;
};

}  // namespace

// 08.12.2026 (S112): the index of a run's packs (hd_import.h)
struct HdIndexShare::Built {
    Index ix;
};
HdIndexShare::HdIndexShare(std::function<void(int, int)> step_fn) : step(std::move(step_fn)) {}
HdIndexShare::~HdIndexShare() = default;
void HdIndexShare::release() { built.reset(); }

int hd_index_files(const Disc& d) {
    int n = 0;
    for (auto& f : d.files) n += owner_file(f) ? 1 : 0;
    return n;
}

std::string hd_file_json(Disc& d, const DiscFile& f) {
    Index ix;
    FileContent c;
    if (!analyze(d, f, c)) return "{}";
    Bytes tmp;
    std::vector<std::pair<uint64_t, Tile>> tl;   // 08.12.2026 (S112): the file's tiles (add_tiles), then into ix (put_tiles)
    for (auto& e : c.ents) {
        if ((e.type != 1 && e.type != 8) || (size_t)e.offset + e.size > c.raw.size()) continue;
        if (e.type == 8) {
            if (!lzss_decode(&c.raw[e.offset], e.size, tmp)) continue;
            add_tiles(tmp.data(), tmp.size(), e.x(), e.y(), e.w(), e.h(), tl);
        } else add_tiles(&c.raw[e.offset], e.size, e.x(), e.y(), e.w(), e.h(), tl);
    }
    put_tiles(ix, 0, tl);
    std::string out = "{\"tiles\": [";
    bool first = true;
    for (auto& kv : ix.tiles) {
        out += strfmt("%s[%d, %d, %d, %d, \"%016llX\"]", first ? "" : ", ", kv.second.x, kv.second.y, kv.second.w, kv.second.h,
                      (unsigned long long)kv.first);
        first = false;
    }
    out += "], \"crops\": [";
    first = true;
    std::set<uint16_t> cluts;
    auto add = [&](const std::vector<TexCrop>& cr) {
        for (auto& x : cr) {
            out += strfmt("%s[%d, %d, %d, %d, %d, %d, \"%s\"]", first ? "" : ", ", x.tpage, x.clut, x.u0, x.v0, x.u1, x.v1, x.hash.c_str());
            first = false;
            if (mode_of(x.tpage) < 2) cluts.insert(x.clut);
        }
    };
    for (auto& m : c.meshes) add(crops_for_mesh(c.vram, m.tris));
    for (auto& a : c.actors) add(crops_for_model(c.vram, a.model));
    out += "], \"pals\": {";
    first = true;
    for (uint16_t cl : cluts) {
        out += strfmt("%s\"%d\": [", first ? "" : ", ", cl);
        for (int i = 0; i < 256; i++) out += strfmt("%s%d", i ? ", " : "", c.vram.at(clut_x(cl) + i, clut_y(cl)));
        out += "]";
        first = false;
    }
    // DuckStation's hashes of these palettes as the file uploads them: 16 colours (P4), 256 (P8)
    out += "}, \"palh\": {";
    first = true;
    for (uint16_t cl : cluts) {
        uint16_t w[256];
        const int n8 = std::min(256, 1024 - clut_x(cl));
        for (int i = 0; i < n8; i++) w[i] = c.vram.at(clut_x(cl) + i, clut_y(cl));
        out += strfmt("%s\"%d\": [\"%016llX\", \"%016llX\"]", first ? "" : ", ", cl, (unsigned long long)XXH3_64bits(w, 32),
                      (unsigned long long)XXH3_64bits(w, (size_t)n8 * 2));
        first = false;
    }
    // the screens (a file of screens): DuckStation's names of their VRAM writes - the words as they are, the mask bit cleared, set
    out += "}, \"screens\": [";
    first = true;
    for (auto& w : screen_words(c.raw)) {
        std::vector<uint16_t> v(w);
        out += first ? "[" : ", [";
        for (int m = 0; m < 3; m++) {
            for (size_t i = 0; i < w.size(); i++) v[i] = m == 0 ? w[i] : m == 1 ? (uint16_t)(w[i] & 0x7FFF) : (uint16_t)(w[i] | 0x8000);
            out += strfmt("%s\"vram-write-%s\"", m ? ", " : "", hd_xxh128(v.data(), v.size() * 2).c_str());
        }
        out += "]";
        first = false;
    }
    return out + "]}";
}

// ---------------------------------------------------------------- the import
namespace {

// a folder of pictures (shown - how the report names it)
// a folder's name that names a game file, a model or a mesh (ST100, regina) - as hint_files reads the folders of a pack
static bool names_game_part(const Disc& d, const Library& lib, const std::string& part) {
    return !part.empty() && (d.find(upper(part) + ".DAT") || lib.actor(part) || lib.mesh(part));
}

void import_dir(Disc& d, const Library& lib, const fs::path& pack_in, const std::string& shown, const fs::path& mods, bool replace,
                HdReport& rep, ExportLog* log, const fs::path& keep_in, Progress* progress, HdIndexShare* share) {
    std::error_code ec;
    std::vector<std::string> notes;   // what was not placed and why (after the summary)
    auto note = [&](const std::string& s) { if (notes.size() < 400) notes.push_back(s); };
    // a DuckStation folder (textures\SLUS-00922): its pictures are in replacements\, dumps\ are the game's own
    fs::path pack = pack_in;
    if (fs::is_directory(pack / "replacements", ec)) pack = pack / "replacements";
    // (07.12.2026, S108) the pack itself the folder of a room, a model or a mesh (ST100 by itself; HD\ST100 alone in a zip is
    // unpacked down to ST100): its name stays in the pictures' paths - it tells their file, as in HD\ST100\p05.png
    fs::path rel_from = pack.has_filename() ? pack : pack.parent_path();
    if (names_game_part(d, lib, path_u8(rel_from.filename()))) rel_from = rel_from.parent_path();
    std::vector<PackPic> pics;
    int unsupported = 0;
    std::string unsupported_ex;
    for (auto it = fs::recursive_directory_iterator(pack, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string ext = lower_s(path_u8(it->path().extension()));
        const std::string rel = path_u8(it->path().lexically_relative(rel_from));
        // WEBP, DDS, JPEG XL, TIFF, AVIF - by the decoders of Windows (decode_img)
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga" || ext == ".webp" || ext == ".dds" ||
            ext == ".jxl" || ext == ".tif" || ext == ".tiff" || ext == ".avif")
            pics.push_back({it->path(), rel, path_u8(it->path().stem())});
        else if (ext == ".ktx" || ext == ".ktx2") {
            if (!unsupported++) unsupported_ex = rel;
        }
    }
    // config.yaml (DuckStation): Aliases - more names for a picture; merged uploads - not the game's tiles
    for (const fs::path& cfg : {pack / "config.yaml", pack.parent_path() / "config.yaml"}) {
        std::string txt;
        {
            Bytes b;
            if (!read_file(cfg, b)) continue;
            txt.assign(b.begin(), b.end());
        }
        bool in_alias = false;
        size_t pos = 0;
        while (pos < txt.size()) {
            size_t e = txt.find('\n', pos);
            if (e == std::string::npos) e = txt.size();
            const std::string ln = txt.substr(pos, e - pos);
            pos = e + 1;
            const std::string tl = trim(ln);
            if (tl.empty() || tl[0] == '#') continue;
            const size_t colon = tl.find(':');
            if (ln[0] != ' ' && ln[0] != '\t') {
                in_alias = tl == "Aliases:";
                if (colon != std::string::npos) {
                    const std::string key = tl.substr(0, colon), val = trim(tl.substr(colon + 1));
                    if ((key == "MaxVRAMWriteCoalesceWidth" || key == "MaxVRAMWriteCoalesceHeight") && atoi(val.c_str()) > 0)
                        note("config.yaml: " + key + " " + val + " - merged uploads are not the game's tiles, such pictures are placed by the picture");
                }
                continue;
            }
            if (!in_alias || colon == std::string::npos) continue;
            const std::string key = unquote(tl.substr(0, colon)), val = unquote(tl.substr(colon + 1));
            if (key.empty() || val.empty()) continue;
            const fs::path p = pack / u8path(val);
            if (fs::is_regular_file(p, ec)) pics.push_back({p.lexically_normal(), path_u8(p.lexically_relative(pack)) + " (as " + key + ")", key, true});
            else note("config.yaml: alias " + key + " - no picture " + val);
        }
        break;
    }
    {   // a picture aliases name goes by them; by its own name only when that is a texture's or a screen's name too
        std::set<fs::path> named;
        for (auto& p : pics) if (p.alias) named.insert(p.path);
        Ours o;
        Duck k;
        std::string hx;
        pics.erase(std::remove_if(pics.begin(), pics.end(), [&](const PackPic& p) {
                       return !p.alias && named.count(p.path.lexically_normal()) && !parse_ours(p.name, o) && !parse_duck(p.name, k) &&
                              !vram_write_name(p.name, hx);
                   }), pics.end());
    }
    if (pics.empty() && !unsupported) {
        rep.lines.push_back("no pictures (PNG, JPG, WEBP, DDS, BMP, TGA) in " + shown);
        rep.errors++;
        return;
    }
    if (log) { log->total = (int)pics.size(); log->done = 0; }
    // 08.12.2026 (S112): the index of a run's packs (share, texpacks_run) - built by its first pack with pictures, then taken as
    // it is; without one - this import's own, as till S111. On every core either way (build_index)
    if (!share || !share->built)
        for (auto& f : d.files) if (owner_file(f) && log) log->total++;

    Index own;
    if (!share)
        build_index(d, own, log, nullptr);
    else if (!share->built) {
        std::unique_ptr<HdIndexShare::Built> b(new HdIndexShare::Built);
        build_index(d, b->ix, log, share->step);
        if (!(log && log->cancel)) share->built = std::move(b);
    }
    if (log && log->cancel) return;
    const Index& ix = share ? share->built->ix : own;

    // 08.12.2026 (S110): files read or written at once - 3 (a hard disk reads one file faster than several; the pictures are
    // decoded and compared on every core)
    IoGate io(3);
    std::atomic<bool> stop{false};   // the import stopped (Cancel, an error): its threads leave what they do
    auto stopped = [&]() { return stop.load() || (log && log->cancel); };

    // the game's 2D screens (files of screens: title, menus, endings), read when a picture may be one: DuckStation's whole VRAM
    // writes by their hash, other pictures of 4:3 that are like no texture - by the picture
    struct Screen { const DiscFile* f = nullptr; int k = 0; std::vector<uint16_t> w; bool flat = false; };
    std::vector<Screen> screens;
    std::unordered_multimap<std::string, int> screen_of;   // DuckStation's names (vram_write_names) -> screens
    std::once_flag screens_once;   // 08.12.2026 (S110): by the thread of the first picture that needs them (the disc read once)
    auto read_screens = [&]() {
        std::call_once(screens_once, [&]() {
            screens.clear();
            screen_of.clear();
            Bytes raw;
            for (auto& f : d.files) {
                if (f.cat != "screens" || f.stream || !d.read_file(f, raw)) continue;
                auto ws = screen_words(raw);
                for (size_t k = 0; k < ws.size(); k++) {
                    std::set<std::string> names;
                    vram_write_names(ws[k], names);
                    for (auto& n : names) screen_of.emplace(n, (int)screens.size());
                    Pix p;   // one colour (a black screen): not placed by the picture
                    p.rgba.resize(ws[k].size());
                    for (size_t i = 0; i < ws[k].size(); i++) p.rgba[i] = c15_rgba(ws[k][i]) | 0xFF000000u;
                    screens.push_back({&f, (int)k + 1, std::move(ws[k]), spread_pix(p) < kFlat});
                }
            }
        });
    };
    // a picture of a whole screen at any scale (4:3; colours by the texels of 320 x 240, its alpha aside - a dump may have the
    // mask bit there): the closest screen closer than kThr and the screens with its pixels (one picture in two files); another
    // screen about as close - none (why says it)
    auto screens_like = [&](const Img& im, std::string& why) {
        std::vector<int> out;
        if (im.w < 320 || std::abs((double)im.w * 240 - (double)im.h * 320) > 0.02 * im.w * 240) {
            why = strfmt(": %dx%d - not a whole screen of the game (320 x 240 at any scale)", im.w, im.h);
            return out;
        }
        read_screens();
        std::vector<double> cl((size_t)320 * 240 * 3, 0.0);
        std::vector<int> cn((size_t)320 * 240, 0);
        for (int y = 0; y < im.h; y++) {
            const int gy = y * 240 / im.h;
            for (int x = 0; x < im.w; x++) {
                const int g = gy * 320 + x * 320 / im.w;
                const uint8_t* q = &im.px[((size_t)y * im.w + x) * 4];
                for (int ch = 0; ch < 3; ch++) cl[(size_t)g * 3 + ch] += q[ch];
                cn[g]++;
            }
        }
        std::vector<std::pair<double, int>> by;
        for (int s = 0; s < (int)screens.size(); s++) {
            if (screens[s].flat) continue;
            double e = 0;
            for (int i = 0; i < 320 * 240; i++) {
                const uint32_t c = c15_rgba(screens[s].w[i]);
                for (int ch = 0; ch < 3; ch++) {
                    const double dd = cl[(size_t)i * 3 + ch] / std::max(1, cn[i]) - (double)((c >> (ch * 8)) & 255);
                    e += dd * dd;
                }
            }
            by.push_back({std::sqrt(e / (3.0 * 320 * 240)), s});
        }
        std::sort(by.begin(), by.end());
        if (by.empty() || by[0].first >= kThr) {
            why = strfmt(": %dx%d - like none of the game's screens", im.w, im.h);
            return out;
        }
        auto twin = [&](int a, int b) {
            for (int i = 0; i < 320 * 240; i++)
                if ((screens[a].w[i] ^ screens[b].w[i]) & 0x7FFF) return false;
            return true;
        };
        out.push_back(by[0].second);
        for (size_t h = 1; h < by.size(); h++) {
            if (twin(by[h].second, by[0].second)) out.push_back(by[h].second);
            else if (by[h].first < by[0].first * 1.2 + 1) {
                why = strfmt(": like several screens of the game (%s, %s) - give it DuckStation's name of its VRAM write",
                             screens[by[0].second].f->stem.c_str(), screens[by[h].second].f->stem.c_str());
                out.clear();
                return out;
            }
        }
        return out;
    };
    // a screen from a picture: mods\screens\<FILE>\image.png (image_2.png...) at its own size, opaque - Convert all bakes a 320x240
    // one into the file and lists a bigger one in mods\screens\index.txt (the game shows it instead). 08.12.2026 (S110): made on the
    // picture's thread (the same as the game, or its PNG - make_screen), written in the pictures' order (put_screen)
    struct ScreenOut { int s = 0; bool same = false; Bytes png; };
    auto make_screen = [&](const Img& im, int s, ScreenOut& o) {
        o.s = s;
        if (im.w == 320 && im.h == 240) {   // the same as the game (a dump not made bigger): nothing to replace
            bool same = true;
            for (int i = 0; same && i < 320 * 240; i++) {
                const uint8_t* q = &im.px[(size_t)i * 4];
                const uint16_t c = screens[s].w[i];
                same = (q[0] >> 3) == (c & 31) && (q[1] >> 3) == ((c >> 5) & 31) && (q[2] >> 3) == ((c >> 10) & 31);
            }
            if (same) { o.same = true; return; }
        }
        std::vector<uint32_t> px((size_t)im.w * im.h);
        memcpy(px.data(), im.px.data(), px.size() * 4);
        for (auto& v : px) v |= 0xFF000000u;
        encode_png(im.w, im.h, px.data(), o.png);   // none: cannot write
    };
    auto put_screen = [&](const PackPic& pp, const ScreenOut& o) {
        const Screen& s = screens[o.s];
        const std::string name = s.k == 1 ? std::string("image.png") : strfmt("image_%d.png", s.k);
        const std::string shown = "screens/" + s.f->stem + "/" + name;
        if (o.same) { rep.same++; return; }
        const fs::path out = mods / "screens" / u8path(s.f->stem) / name;
        std::error_code ec2;
        // 07.12.2026 (S108): a screen at the same place among the own files of mods (keep_in) stays too, replace or not
        const bool kept_there = (!replace && fs::exists(out, ec2)) ||
                                (!keep_in.empty() && fs::exists(keep_in / "screens" / u8path(s.f->stem) / name, ec2));
        if (kept_there) { rep.kept++; note(shown + ": already in mods, kept (" + pp.rel + " left out)"); return; }
        fs::create_directories(out.parent_path(), ec2);
        bool ok = !o.png.empty();
        if (ok) {
            IoSlot slot(io);
            ok = write_file(out, o.png.data(), o.png.size());
        }
        if (!ok) { rep.errors++; note(shown + ": cannot write"); return; }
        rep.screens++;
        rep.done.push_back(shown + " <- " + pp.rel);
    };

    // 08.12.2026 (S110): what one picture found (on its thread) - taken in the pictures' order on the import's own thread, as
    // one thread took them before: the same textures, notes and lines whatever the threads
    enum { EV_NOTE, EV_PART, EV_SCREEN, EV_PAGE_OFF };
    struct Ev {
        int kind = EV_NOTE;
        std::string text;               // a note (EV_PAGE_OFF: its note, the first 40 of them)
        int pix = 0, fi = 0, ci = 0;    // EV_PART: into which texture; EV_PAGE_OFF: pix - windows with another picture
        Part part;
        ScreenOut scr;                  // EV_SCREEN
    };
    struct PicRes {
        std::vector<Ev> ev;
        std::vector<std::string> dbg;
        int unsupported = 0, unmatched = 0, by_name = 0, by_hash = 0, by_page = 0, by_picture = 0, page_part = 0, page_recol = 0;
        std::exception_ptr ex;   // what it threw (no memory): thrown at its turn
        bool done = false;
        void note(std::string s) {
            Ev e;
            e.text = std::move(s);
            ev.push_back(std::move(e));
        }
        void part(int pix, int fi, int ci, const Part& p) {
            Ev e;
            e.kind = EV_PART;
            e.pix = pix;
            e.fi = fi;
            e.ci = ci;
            e.part = p;
            ev.push_back(std::move(e));
        }
    };

    // folders of the pack that name a game file, a model or a mesh (rooms\ST100, characters\regina): which file a window is from
    auto hint_files = [&](const std::string& rel) {
        std::set<const DiscFile*> out;
        const fs::path rp = u8path(rel);
        for (auto it = rp.begin(); it != rp.end(); ++it) {
            if (std::next(it) == rp.end()) break;   // the picture itself
            const std::string part = path_u8(*it);
            if (const DiscFile* f = d.find(upper(part) + ".DAT")) out.insert(f);
            if (const LibActor* a = lib.actor(part)) { out.insert(a->at.f); for (auto& p : a->also) out.insert(p.f); }
            if (const LibMesh* m = lib.mesh(part)) { out.insert(m->at.f); for (auto& p : m->also) out.insert(p.f); }
        }
        return out;
    };

    std::map<int, Target> tg;   // pixels (Index::pics) -> what goes into them
    auto add_part = [&](int pix, int fi, int ci, const Part& p) {
        Target& t = tg[pix];
        if (t.file < 0) { t.file = fi; t.crop = ci; }
        for (auto& o : t.parts)   // the same picture into the same texels twice (the same tile in two files) - once
            if (o.img == p.img && o.dx0 == p.dx0 && o.dy0 == p.dy0 && o.dx1 == p.dx1 && o.dy1 == p.dy1) return;
        t.parts.push_back(p);
    };
    // a group's windows get the picture's cells over them: the rectangle of the picture for each overlap (into r: add_part in turn)
    auto take_group = [&](const Group& g, int img, const Img& im, int W, int H, int how, bool st, PicRes& r) {
        const double kx = (double)im.w / W, ky = (double)im.h / H;
        for (auto& c : g.cov) {
            const Crop& k = ix.files[g.file].crops[c.crop];
            Part p;
            p.img = img;
            p.sx0 = (c.x0 - g.tx0) * kx; p.sx1 = (c.x1 + 1 - g.tx0) * kx;
            p.sy0 = (c.y0 - g.ty0) * ky; p.sy1 = (c.y1 + 1 - g.ty0) * ky;
            p.dx0 = c.x0 - k.u0; p.dx1 = c.x1 - k.u0;
            p.dy0 = c.y0 - k.v0; p.dy1 = c.y1 - k.v0;
            p.rms = g.d.rms();
            p.how = how;
            p.st = st;
            p.recol = g.recol;
            p.keep = g.keep;
            r.part(k.pix, g.file, c.crop, p);
        }
    };
    // a page 256 texels across (cells cl, gh rows) against the windows: each whole window at its own texels, compared only where
    // its polygons draw (other palettes share a window's box). A window of rooms the page is of by its name, on page pg - closer
    // than kPageThr, or the page's picture in another palette there (turned into the window's); the rest - closer than kThr, not
    // tiny. Blocks of the page with another picture keep the game's texels, mostly such blocks - the window is left out (block_fit).
    // One colour - left out (a bigger picture of it is the same); the same pixels at the same window - once
    const char* dbg_env = getenv("DC_HD_DEBUG");   // every window of a named page with its measures (after the notes); 2 - and blocks
    const bool debug = dbg_env != nullptr, debug_blocks = debug && std::string(dbg_env) == "2";
    std::vector<std::string> dbg;
    int page_part = 0;   // windows with blocks of another picture (those blocks keep the game's texels)
    // (08.12.2026, S110: on the picture's thread - the debug lines, the windows with blocks of another picture and the parts go
    // into r)
    auto on_page = [&](const std::vector<float>& cl, const std::vector<float>& al, int gh, const Img& im, int img, int pg,
                       const std::set<const DiscFile*>& rooms, int& in_room, int& off, int& recol, PicRes& r) {
        const double kx = im.w / 256.0;
        std::set<std::tuple<int, int, int>> seen;
        int n = 0;
        for (int pass = 0; pass < 2; pass++)   // the room's own windows first
            for (int fi = 0; fi < (int)ix.files.size(); fi++) {
                if (stopped()) return n;   // the import stopped: what this picture found is not taken
                const bool room = rooms.count(ix.files[fi].f) != 0;
                if (pass == 0 && !room) continue;
                for (int ci = 0; ci < (int)ix.files[fi].crops.size(); ci++) {
                    const Crop& k = ix.files[fi].crops[ci];
                    const bool mine = room && page_of(k.tpage) == pg;
                    if ((pass == 0) != mine || k.v1 >= gh || !k.n_used) continue;
                    const Pix& p = ix.pics[k.pix];
                    if (p.flat || (!mine && p.w * p.h < 64)) continue;
                    if (mine) in_room++;
                    if (!seen.insert({k.pix, k.u0, k.v0}).second) continue;
                    const float thr = mine ? kPageThr : kThr;
                    Diff df;
                    diff_used(cl, 256, k, p, own_alpha_in(im, k.u0 * kx, k.v0 * kx, (k.u1 + 1) * kx, (k.v1 + 1) * kx),
                              mine ? 1e30 : (double)thr * thr * 3 * k.n_used, df);
                    const bool enough_n = df.n >= std::max(8, std::min(k.n_used, p.solid) / 3);
                    bool ok = enough_n && df.rms() < thr, pal = false;
                    PalFit pf;
                    if (mine && enough_n) {
                        // the same colours by blocks (a thin pattern off by half a texel) - as it is; other colours with the same
                        // edges - another palette; other colours and edges - another picture (left out unless close anyway)
                        pf = pal_fit(cl, 256, k, p);
                        const bool same = pf.n >= 8 && pf.err3 < kRecolErr;
                        pal = pf.n >= 8 && !same && pf.edge >= kEdge;
                        ok = ok || same || pal;
                    }
                    BlockFit bf;
                    std::vector<uint8_t> keep;
                    const bool carried = ok && pal;
                    if (ok) {
                        // mostly another picture - left out; a window of another room taken by the picture alone - on any block
                        bf = block_fit(cl, al, 256, k, p, pal, keep);
                        if (bf.unlike || bf.other_used * 2 > bf.used || (!mine && bf.other_used)) ok = pal = false;
                    }
                    if (debug && enough_n && (mine || bf.other_used)) {
                        r.dbg.push_back(strfmt("  %s tp%04x_cx%d_cy%d_u%d-%d_v%d-%d%s: rms %.1f, by 3 x 3 texels %.1f, edges %.2f, "
                                             "texels %d of %d drawn (%d solid), in blocks of another picture %d%s",
                                             pics[img].rel.c_str(), k.tpage, clut_x(k.clut), clut_y(k.clut), k.u0, k.u1, k.v0,
                                             k.v1, mine ? "" : " (another room's, by the picture)", df.rms(), pf.err3, pf.edge,
                                             df.n, k.n_used, p.solid, bf.other_used,
                                             pal ? " - turned into its palette" : ok ? "" : " - another picture"));
                        if (debug_blocks) {
                            if (carried)
                                r.dbg.push_back(strfmt("    the page's colours carried: %.2f %+.0f, %.2f %+.0f, %.2f %+.0f", bf.a[0],
                                                       bf.b[0], bf.a[1], bf.b[1], bf.a[2], bf.b[2]));
                            for (auto& o : bf.blocks)
                                r.dbg.push_back(strfmt("    block u%d v%d: %d texels, grain game %.1f page %.1f (x against y %+.2f %+.2f), "
                                                     "shapes game %.1f page %.1f correlated %.2f, colours off %.1f%s", o.u, o.v, o.m,
                                                     o.eg, o.eh, o.wg, o.wh, o.sg, o.sh, o.corr4, o.err4,
                                                     o.other ? (" - another picture " + o.why).c_str() : ""));
                        }
                    }
                    if (!ok) { if (mine) off++; continue; }
                    Group g;
                    g.file = fi; g.tpage = k.tpage; g.clut = k.clut; g.d = df;
                    g.cov.push_back({ci, k.u0, k.v0, k.u1, k.v1});
                    if (pal) {
                        g.recol = std::make_shared<const std::vector<uint8_t>>(k.used);
                        recol++;
                    }
                    if (!keep.empty()) {
                        g.keep = std::make_shared<const std::vector<uint8_t>>(std::move(keep));
                        r.page_part++;
                    }
                    take_group(g, img, im, 256, gh, mine ? BY_NAME : BY_PICTURE, false, r);
                    n++;
                }
            }
        return n;
    };
    int page_off = 0, page_off_pages = 0;   // windows of rooms with another picture on their named pages
    int page_recol = 0;                     // with the same picture in another palette (turned into theirs)

    // 08.12.2026 (S110): the pictures on every core (the player: lifting the limits, all cores - if it is not dangerous, do it;
    // before - 12 threads reading ahead, one placing): each picture read, decoded and compared with the game on a thread of its
    // own (work_threads: the processors this process may run on), the slow ones first (by any other name: compared with every
    // texture of the game) so that none is left alone at the end; what each found is taken in the pictures' order on this
    // thread, as one thread took them - the same textures, notes and lines whatever the threads. Pictures decoded at once - as
    // many as half the free memory holds (MemGate: a picture bigger than all of it goes alone); the import's threads below
    // normal priority (the game's go first)
    const int threads = work_threads();
    std::vector<Dim> dims(pics.size());   // each picture as decoded (what its textures take)
    auto read_img = [&](const fs::path& p, Img& im) {   // a picture read (a few files at once) and decoded
        Bytes b;
        {
            IoSlot slot(io);
            if (!read_file(p, b)) b.clear();
        }
        const bool ok = decode_img(b, im);
        if (!ok) im = Img();
        return ok;
    };
    // one picture against the game, on any thread (it reads the index, the screens and the pack's names): what it finds - into r
    auto place = [&](int ii, const Img& im, PicRes& r) {
        const PackPic& pp = pics[ii];
        if (!im.w) {
            r.unsupported++;
            r.note(pp.rel + ": " + cannot_read(pp.path));
            return;
        }
        std::string hx;
        if (vram_write_name(pp.name, hx)) {
            // DuckStation's whole VRAM write: in this game its 2D screens (320x240 in one write) - by the hash of the words, or by
            // the picture when no screen has it (another version of the game)
            read_screens();
            std::vector<int> hit;
            auto rng = screen_of.equal_range(hx);
            for (auto it = rng.first; it != rng.second; ++it)
                if (std::find(hit.begin(), hit.end(), it->second) == hit.end()) hit.push_back(it->second);
            const bool by_hash = !hit.empty();
            std::string why;
            if (!by_hash) hit = screens_like(im, why);
            if (hit.empty()) {
                r.unmatched++;
                r.note(pp.rel + ": no screen of the game has that hash" + why);
                return;
            }
            for (int s : hit) {
                Ev e;
                e.kind = EV_SCREEN;
                make_screen(im, s, e.scr);
                r.ev.push_back(std::move(e));
            }
            if (by_hash) r.by_hash++;
            else r.by_picture++;
            return;
        }
        const bool alpha = own_alpha(im);
        Ours o;
        Duck k;
        if (parse_ours(pp.name, o)) {
            // the studio's name: the window from the name, the file from the folders or by the picture
            std::vector<std::pair<int, int>> cand;
            for (int fi = 0; fi < (int)ix.files.size(); fi++)
                for (int ci = 0; ci < (int)ix.files[fi].crops.size(); ci++) {
                    const Crop& c = ix.files[fi].crops[ci];
                    if (c.tpage == o.tp && clut_x(c.clut) == o.cx && clut_y(c.clut) == o.cy && c.u0 == o.u0 && c.u1 == o.u1 && c.v0 == o.v0 &&
                        c.v1 == o.v1)
                        cand.push_back({fi, ci});
                }
            if (cand.empty()) { r.unmatched++; r.note(pp.rel + ": no such texture window in the game"); return; }
            const std::set<const DiscFile*> hint = hint_files(pp.rel);
            if (!hint.empty()) {
                std::vector<std::pair<int, int>> in;
                for (auto& c : cand) if (hint.count(ix.files[c.first].f)) in.push_back(c);
                if (!in.empty()) cand.swap(in);
            }
            std::set<int> kinds;
            for (auto& c : cand) kinds.insert(ix.files[c.first].crops[c.second].pix);
            std::pair<int, int> pick = cand[0];
            float rms = 0;
            if (kinds.size() > 1) {   // other pixels under that window in other files: the closest to the picture
                const Pix& p0 = ix.pics[ix.files[cand[0].first].crops[cand[0].second].pix];
                std::vector<float> cl;
                cells(im, 0, 0, im.w, im.h, p0.w, p0.h, cl);
                std::map<int, float> by;
                for (int px : kinds) {
                    Diff df;
                    diff_rect(cl, p0.w, 0, 0, ix.pics[px], 0, 0, p0.w, p0.h, alpha, 1e30, df);
                    by[px] = df.rms();
                }
                int best = -1;
                for (auto& kv : by) if (best < 0 || kv.second < by[best]) best = kv.first;
                float second = 1e9f;
                for (auto& kv : by) if (kv.first != best) second = std::min(second, kv.second);
                if (!(by[best] < kThr && second > by[best] * 1.2f)) {
                    r.unmatched++;
                    r.note(pp.rel + strfmt(": %d files have this window with other pixels, the picture is like none of them - put it into "
                                           "a folder of the file (rooms\\ST100, characters\\regina)", (int)kinds.size()));
                    return;
                }
                rms = by[best];
                for (auto& c : cand) if (ix.files[c.first].crops[c.second].pix == best) { pick = c; break; }
            }
            const Crop& c = ix.files[pick.first].crops[pick.second];
            Part p;
            p.img = ii;
            p.sx1 = im.w; p.sy1 = im.h;
            p.dx1 = c.u1 - c.u0; p.dy1 = c.v1 - c.v0;
            p.rms = rms;
            p.how = BY_NAME;
            r.part(c.pix, pick.first, pick.second, p);
            r.by_name++;
            return;
        }
        if (parse_duck(pp.name, k)) {
            // DuckStation: the picture is the region k.w x k.h texels of an upload (texupload) or of a page (texpage)
            std::vector<float> cl;
            cells(im, 0, 0, im.w, im.h, k.w, k.h, cl);
            const bool a2 = alpha && !k.st;
            const double bound = (double)kThr * kThr * 3 * k.w * k.h * 4;
            std::vector<Group> gs;
            bool by_hash = false;
            if (!k.page) {
                const int sh = shift_of(k.mode);
                auto rng = ix.tiles.equal_range(k.src);
                for (auto it = rng.first; it != rng.second; ++it)
                    if (it->second.w == k.sw && it->second.h == k.sh)
                        groups_vram(ix, it->second.file, k.mode, (it->second.x << sh) + k.ox, it->second.y + k.oy, k.w, k.h, gs);
                by_hash = !gs.empty();
                if (!by_hash) {   // no tile with that hash (another dump's tiles): by the picture among the tiles of that size
                    auto bs = ix.by_size.find({k.sw, k.sh});
                    if (bs != ix.by_size.end())
                        for (auto& t : bs->second) groups_vram(ix, t.file, k.mode, (t.x << sh) + k.ox, t.y + k.oy, k.w, k.h, gs);
                }
            } else groups_page(ix, k.mode, k.ox, k.oy, k.w, k.h, false, gs);
            for (auto& g : gs) {
                auto pw = ix.files[g.file].pals.find(g.clut);
                g.pal = k.pal && pw != ix.files[g.file].pals.end() ? pal_fits(pw->second, clut_x(g.clut), k) : 0;
                group_diff(ix, g, cl, k.w, a2, g.pal || by_hash ? 1e30 : bound);
            }
            std::vector<const Group*> take;
            for (auto& g : gs) if (g.pal) take.push_back(&g);        // the palette by its hash
            if (take.empty()) {
                // the closest palette and those that give the same colours there (a room keeps one texture under several
                // palettes - a picture is for one of them; the pack has another picture for the next); the place sure by the
                // hash - the closest even when the pack's colours are its own
                const Group* best = nullptr;
                for (auto& g : gs) if (g.d.n && (!best || g.d.rms() < best->d.rms())) best = &g;
                if (best && (by_hash || best->d.rms() < kThr))
                    for (auto& g : gs) if (g.d.n && g.d.rms() <= best->d.rms() + 2.0f) take.push_back(&g);
            }
            if (take.empty()) {
                r.unmatched++;
                r.note(pp.rel + (k.page ? ": no page of the game has these texels there"
                                        : by_hash ? ": the upload is found, but no texture of the game draws from that part"
                                                  : ": no upload of the game with that hash or these texels"));
                return;
            }
            for (const Group* g : take) take_group(*g, ii, im, k.w, k.h, by_hash || g->pal ? BY_HASH : BY_PICTURE, k.st, r);
            if (by_hash || take[0]->pal) r.by_hash++;
            else r.by_picture++;
            return;
        }
        // a page by its number in a folder of its room (HD\ST100\p05.png): the place is sure by the name - the room's windows on
        // that page are taken unless the page has other colours there (another palette); windows of other files at the same
        // texels - by the picture, as on any page
        const int pg = parse_page(pp.name);
        std::set<const DiscFile*> rooms_of;
        if (pg >= 0 && im.w >= 256 && std::abs(im.w - im.h) <= im.w / 64)
            for (const DiscFile* f : hint_files(pp.rel))
                if (f->cat == "rooms") rooms_of.insert(f);
        if (!rooms_of.empty()) {
            std::vector<float> cl, al;
            cells(im, 0, 0, im.w, im.h, 256, 256, cl, own_alpha(im) ? &al : nullptr);
            int in_room = 0, off = 0;
            const int n = on_page(cl, al, 256, im, ii, pg, rooms_of, in_room, off, r.page_recol, r);
            if (off) {
                Ev e;
                e.kind = EV_PAGE_OFF;
                e.pix = off;
                e.text = pp.rel + strfmt(": %d of the room's %d windows on page %d have another picture there - they keep the "
                                         "game's texels", off, in_room, pg);
                r.ev.push_back(std::move(e));
            }
            if (n) { r.by_page++; return; }
            r.unmatched++;
            r.note(pp.rel + (in_room ? strfmt(": none of the room's %d windows on page %d is like it", in_room, pg)
                                     : strfmt(": no texture of the room's 3D models on page %d, nothing like it elsewhere", pg)));
            return;
        }
        // any other name: a whole texture of the game at any scale, or a page 256 texels across
        std::vector<float> small;
        cells(im, 0, 0, im.w, im.h, std::min(im.w, 32), std::min(im.h, 32), small);
        if (spread_cells(small) < kFlat) {
            r.unmatched++;
            r.note(pp.rel + ": one colour - not placed by the picture (give it the studio's name)");
            return;
        }
        std::map<std::pair<int, int>, std::vector<float>> by_size;
        std::vector<std::pair<float, int>> hits;   // rms, pixels
        for (int pi = 0; pi < (int)ix.pics.size(); pi++) {
            if (!(pi & 255) && stopped()) return;   // the import stopped: what this picture found is not taken
            const Pix& p = ix.pics[pi];
            if (p.flat || p.w * p.h < 64 || im.w < p.w || im.h < p.h) continue;
            if (std::abs((double)im.w * p.h - (double)im.h * p.w) > 0.02 * (double)im.w * p.h) continue;
            auto& cl = by_size[{p.w, p.h}];
            if (cl.empty()) cells(im, 0, 0, im.w, im.h, p.w, p.h, cl);
            Diff df;
            diff_rect(cl, p.w, 0, 0, p, 0, 0, p.w, p.h, alpha, (double)kThr * kThr * 3 * p.w * p.h, df);
            if (enough(df, p) && df.rms() < kThr) hits.push_back({df.rms(), pi});
        }
        std::sort(hits.begin(), hits.end());
        if (!hits.empty()) {
            // the closest; others close to it only when they are the same picture (one texture, palettes a little apart)
            const Pix& b = ix.pics[hits[0].second];
            std::vector<int> take{hits[0].second};
            bool unsure = false;
            for (size_t h = 1; h < hits.size(); h++) {
                const Pix& p = ix.pics[hits[h].second];
                bool twin = p.w == b.w && p.h == b.h;
                if (twin) {
                    double s = 0;
                    for (size_t q = 0; q < p.rgba.size(); q++) {
                        const uint32_t x = p.rgba[q], y = b.rgba[q];
                        for (int ch = 0; ch < 24; ch += 8) { const double dd = (double)((x >> ch) & 255) - ((y >> ch) & 255); s += dd * dd; }
                    }
                    twin = std::sqrt(s / (3.0 * p.rgba.size())) < 8;
                }
                if (twin) take.push_back(hits[h].second);
                else if (hits[h].first < hits[0].first * 1.2f + 1) unsure = true;
            }
            if (unsure) {
                r.unmatched++;
                r.note(pp.rel + ": looks like several textures of the game - give it the studio's name");
                return;
            }
            for (int pi : take) {
                int fi = -1, ci = -1;
                for (int f2 = 0; f2 < (int)ix.files.size() && fi < 0; f2++)
                    for (int c2 = 0; c2 < (int)ix.files[f2].crops.size(); c2++)
                        if (ix.files[f2].crops[c2].pix == pi) { fi = f2; ci = c2; break; }
                if (fi < 0) continue;
                const Pix& p = ix.pics[pi];
                Part part;
                part.img = ii;
                part.sx1 = im.w; part.sy1 = im.h;
                part.dx1 = p.w - 1; part.dy1 = p.h - 1;
                part.rms = hits[0].first;
                part.how = BY_PICTURE;
                r.part(pi, fi, ci, part);
            }
            r.by_picture++;
            return;
        }
        {   // a whole screen of the game at any scale (4:3) - after the whole textures (a dark screen made small is like many of
            // them), before the pages (its dark parts are like dark windows there)
            std::string why;
            const std::vector<int> hit = screens_like(im, why);
            if (!hit.empty()) {
                for (int sc : hit) {
                    Ev e;
                    e.kind = EV_SCREEN;
                    make_screen(im, sc, e.scr);
                    r.ev.push_back(std::move(e));
                }
                r.by_picture++;
                return;
            }
        }
        // a page: 256 texels across (scale = width / 256), the textures at their own windows, each on its own
        const double s = im.w / 256.0;
        const int gh = (int)std::lround(im.h / s);
        if (im.w >= 256 && gh >= 16 && gh <= 256) {
            std::vector<float> cl, al;
            cells(im, 0, 0, im.w, gh * s, 256, gh, cl, own_alpha(im) ? &al : nullptr);
            int in_room = 0, off = 0, recol = 0;
            if (on_page(cl, al, gh, im, ii, -1, {}, in_room, off, recol, r)) { r.by_picture++; return; }
        }
        r.unmatched++;
        r.note(pp.rel + strfmt(": %dx%d - like no texture, page or screen of the game", im.w, im.h));
    };
    // the order the threads take them in: the slow ones first - by any other name (compared with every texture of the game, a
    // whole screen, a page; the biggest first), then the rest as they are
    std::vector<int> order;
    {
        std::vector<std::pair<int64_t, int>> slow;
        std::vector<int> rest;
        for (int ii = 0; ii < (int)pics.size(); ii++) {
            const PackPic& pp = pics[ii];
            std::string hx;
            Ours o;
            Duck k;
            bool quick = vram_write_name(pp.name, hx) || parse_ours(pp.name, o) || parse_duck(pp.name, k);
            if (!quick && parse_page(pp.name) >= 0)
                for (const DiscFile* f : hint_files(pp.rel)) quick = quick || f->cat == "rooms";
            if (quick) {
                rest.push_back(ii);
                continue;
            }
            std::error_code e;
            const uintmax_t sz = fs::file_size(pp.path, e);
            slow.push_back({e ? 0 : -(int64_t)sz, ii});
        }
        std::sort(slow.begin(), slow.end());
        for (auto& x : slow) order.push_back(x.second);
        order.insert(order.end(), rest.begin(), rest.end());
    }
    std::vector<PicRes> res1(pics.size());
    std::mutex mu1;
    std::condition_variable cv1;
    std::atomic<size_t> next1{0};
    std::atomic<int> placed{0};
    MemGate mem(work_memory());
    auto lay = [&]() {
        work_thread_low();
        for (size_t q; !stopped() && (q = next1++) < order.size();) {
            const int ii = order[q];
            PicRes& r = res1[ii];
            try {
                // the memory it takes decoded (its size from its header - a few bytes read) waited for holding none; then only
                // what it holds while compared
                Dim& dm = dims[ii];
                std::error_code e;
                const uintmax_t sz = fs::file_size(pics[ii].path, e);
                dm.file = e ? 0 : (int64_t)sz;
                {
                    int w = 0, h = 0, c = 0;
                    IoSlot slot(io);
                    if (stbi_info(path_u8(pics[ii].path).c_str(), &w, &h, &c) && w > 0 && h > 0) { dm.w = w; dm.h = h; }
                }
                MemHold hold(mem);
                hold.take(decode_mem(dm));
                Img im;
                read_img(pics[ii].path, im);
                dm.w = im.w;
                dm.h = im.h;
                hold.keep((int64_t)im.px.size() + ((int64_t)16 << 20));   // the picture and what comparing it takes
                place(ii, im, r);
            } catch (...) {
                r.ex = std::current_exception();
            }
            {
                std::lock_guard<std::mutex> lk(mu1);
                r.done = true;
            }
            cv1.notify_all();
            if (progress) progress->at(1, ++placed, (int)pics.size(), pics[ii].path);
        }
    };
    {
        std::vector<std::thread> th;
        OnExit stop_all{[&] {   // a return (Cancel) or a throw: the threads leave what they do and are waited for
            stop = true;
            for (auto& x : th)
                if (x.joinable()) x.join();
        }};
        for (int i = 0; i < std::min(threads, (int)pics.size()); i++) th.emplace_back(lay);
        for (int ii = 0; ii < (int)pics.size(); ii++) {
            const PackPic& pp = pics[ii];
            if (log) {
                if (log->cancel) return;
                std::lock_guard<std::mutex> lk(log->mu);
                log->current = pp.rel;
            }
            if (log) log->done++;
            rep.images++;
            PicRes& r = res1[ii];
            {
                std::unique_lock<std::mutex> lk(mu1);
                while (!r.done) {
                    if (log && log->cancel) return;
                    cv1.wait_for(lk, std::chrono::milliseconds(50));
                }
            }
            if (log && log->cancel) return;
            if (r.ex) std::rethrow_exception(r.ex);
            rep.unsupported += r.unsupported;
            rep.unmatched += r.unmatched;
            rep.by_name += r.by_name;
            rep.by_hash += r.by_hash;
            rep.by_page += r.by_page;
            rep.by_picture += r.by_picture;
            page_part += r.page_part;
            page_recol += r.page_recol;
            for (Ev& e : r.ev) {
                if (e.kind == EV_NOTE) note(e.text);
                else if (e.kind == EV_PART) add_part(e.pix, e.fi, e.ci, e.part);
                else if (e.kind == EV_SCREEN) put_screen(pp, e.scr);
                else if (e.kind == EV_PAGE_OFF) {
                    page_off += e.pix;
                    if (page_off_pages++ < 40) note(e.text);
                }
            }
            for (auto& x : r.dbg) dbg.push_back(std::move(x));
            r = PicRes();   // its memory back
        }
    }

    // ---------------------------------------------------------------- the textures: one picture, or pieces over the game's texels
    struct Job { int pix = 0; Target* t = nullptr; };
    std::vector<Job> jobs;
    for (auto& kv : tg) {
        Target& t = kv.second;
        const Pix& p = ix.pics[kv.first];
        // the best goes last (over the others): by name, by hash, by the picture; closer colours later
        std::stable_sort(t.parts.begin(), t.parts.end(), [](const Part& a, const Part& b) {
            if (a.how != b.how) return a.how > b.how;
            return a.rms > b.rms;
        });
        // only what better parts do not cover all over: a texture found on many pages reads one picture, not all of them
        std::vector<uint8_t> cov((size_t)p.w * p.h, 0);
        std::vector<Part> need;
        for (size_t i = t.parts.size(); i-- > 0;) {
            const Part& q = t.parts[i];
            bool adds = false;
            for (int y = q.dy0; y <= q.dy1; y++)
                for (int x = q.dx0; x <= q.dx1; x++) {
                    uint8_t& c = cov[(size_t)y * p.w + x];
                    if (!c) { c = 1; adds = true; }
                }
            if (adds) need.push_back(q);
        }
        std::reverse(need.begin(), need.end());
        t.parts.swap(need);
        if (!t.parts.empty()) jobs.push_back({kv.first, &t});
    }
    // on several threads; the textures of one picture one after another (they share it: read once for all of them)
    std::stable_sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) { return a.t->parts.back().img < b.t->parts.back().img; });
    struct Res { int state = -1; bool pieced = false, recol = false, part = false; std::string line; };   // 0 written (line: from what), 1 the
                                                                            // same as the game, 2 kept (line: why), 3 not written (line: why)
    std::vector<Res> res(jobs.size());
    std::atomic<size_t> next{0};
    if (log) log->total += (int)jobs.size();
    // pieces: the scale of the biggest (output pixels a texel), 16 at most, 8192 pixels across at most
    auto scale_of = [](const Pix& p, const Target& t) {
        int S = 1;
        for (auto& q : t.parts) S = std::max(S, (int)std::ceil((q.sx1 - q.sx0) / (q.dx1 - q.dx0 + 1) - 0.01));
        S = std::clamp(S, 1, 16);
        while (S > 1 && (p.w * S > 8192 || p.h * S > 8192)) S--;
        return S;
    };
    // 08.12.2026 (S110): on every core too. A picture is read once for all its textures (they come one after another: their
    // threads wait for the one reading it) and kept while textures of it are to come, as long as half the free memory holds it
    // (the oldest no texture uses now goes first); a texture waits for its memory holding none (one bigger than all of it goes
    // alone). Each texture is made as before - the same files whatever the threads
    enum { P_NONE, P_LOADING, P_READY, P_FAILED };
    struct Slot { int state = 0; Img im; int refs = 0, left = 0; int64_t bytes = 0; uint64_t stamp = 0; };   // state: P_NONE
    std::vector<Slot> slots(pics.size());
    std::vector<std::vector<int>> need(jobs.size());   // the pictures of a texture's parts, the top one first
    std::vector<int64_t> out_mem(jobs.size());           // its pixels, PNG's rows and zlib, the file's bytes
    for (size_t j = 0; j < jobs.size(); j++) {
        const Pix& p = ix.pics[jobs[j].pix];
        const Target& t = *jobs[j].t;
        const Part& top = t.parts.back();
        need[j].push_back(top.img);
        for (auto& q : t.parts)
            if (std::find(need[j].begin(), need[j].end(), q.img) == need[j].end()) need[j].push_back(q.img);
        const Dim& dm = dims[top.img];
        const bool full_pic = t.parts.size() == 1 && top.dx0 == 0 && top.dy0 == 0 && top.dx1 == p.w - 1 && top.dy1 == p.h - 1 &&
                              !top.keep && top.sx0 == 0 && top.sy0 == 0 && top.sx1 == dm.w && top.sy1 == dm.h;
        const int S = scale_of(p, t);
        out_mem[j] = (full_pic ? (int64_t)dm.w * dm.h : (int64_t)p.w * S * p.h * S) * 16;
        for (int i : need[j]) slots[i].left++;
    }
    std::mutex cmu;
    std::condition_variable ccv;
    const int64_t ccap = work_memory();
    int64_t cused = 0;
    int in_flight = 0;
    uint64_t clock = 0;
    auto load_slot = [&](int i) {   // marked P_LOADING by this thread (its memory counted): read - ready or failed for all
        Img im;
        bool ok = false;
        try {
            ok = read_img(pics[i].path, im);
        } catch (...) {
            {
                std::lock_guard<std::mutex> lk(cmu);
                cused -= slots[i].bytes;
                slots[i].bytes = 0;
                slots[i].state = P_NONE;   // another texture reads it
            }
            ccv.notify_all();
            throw;
        }
        {
            std::lock_guard<std::mutex> lk(cmu);
            Slot& s = slots[i];
            cused -= s.bytes;
            s.state = ok ? P_READY : P_FAILED;
            if (ok) s.im = std::move(im);
            s.bytes = (int64_t)s.im.px.size();
            cused += s.bytes;
            s.stamp = ++clock;
        }
        ccv.notify_all();
    };
    // a texture's memory and its pictures (to read: mine); the pictures no texture uses now go, the oldest first, when it does
    // not fit; it waits holding none
    auto acquire = [&](size_t j, std::vector<int>& mine) {
        std::unique_lock<std::mutex> lk(cmu);
        for (;;) {
            int64_t want = out_mem[j];
            for (int i : need[j])
                if (slots[i].state == P_NONE) want += decode_mem(dims[i]);
            while (cused + want > ccap) {
                int old = -1;
                for (int i = 0; i < (int)slots.size(); i++) {
                    const Slot& s = slots[i];
                    if (s.state == P_READY && !s.refs && (old < 0 || s.stamp < slots[old].stamp) &&
                        std::find(need[j].begin(), need[j].end(), i) == need[j].end())
                        old = i;
                }
                if (old < 0) break;
                cused -= slots[old].bytes;
                slots[old].bytes = 0;
                slots[old].state = P_NONE;
                slots[old].im = Img();
            }
            if (cused + want <= ccap || !in_flight) break;
            ccv.wait(lk);
        }
        in_flight++;
        cused += out_mem[j];
        for (int i : need[j]) {
            Slot& s = slots[i];
            s.refs++;
            if (s.state == P_NONE) {
                s.state = P_LOADING;
                s.bytes = decode_mem(dims[i]);
                cused += s.bytes;
                mine.push_back(i);
            }
        }
    };
    // started - how many of mine it began to read (one that threw is none again already)
    auto release = [&](size_t j, const std::vector<int>& mine, size_t started) {
        {
            std::lock_guard<std::mutex> lk(cmu);
            for (size_t m = started; m < mine.size(); m++) {   // not read (a throw before it): another texture reads it
                Slot& s = slots[mine[m]];
                cused -= s.bytes;
                s.bytes = 0;
                s.state = P_NONE;
            }
            for (int i : need[j]) {
                Slot& s = slots[i];
                s.refs--;
                if (--s.left == 0 && !s.refs && s.state == P_READY) {   // no texture of it to come: its memory back
                    cused -= s.bytes;
                    s.bytes = 0;
                    s.state = P_NONE;
                    s.im = Img();
                }
            }
            cused -= out_mem[j];
            in_flight--;
        }
        ccv.notify_all();
    };
    auto img_of = [&](int i) -> const Img* {   // a picture of this texture's: read by now, or by another thread (waited for)
        std::unique_lock<std::mutex> lk(cmu);
        for (;;) {
            Slot& s = slots[i];
            if (s.state == P_READY) {
                s.stamp = ++clock;
                return &s.im;
            }
            if (s.state == P_FAILED) return nullptr;
            if (s.state == P_NONE) {   // its reader ran out of memory: read here
                s.state = P_LOADING;
                s.bytes = decode_mem(dims[i]);
                cused += s.bytes;
                lk.unlock();
                load_slot(i);
                lk.lock();
                continue;
            }
            ccv.wait(lk);
        }
    };
    auto write_one = [&](size_t j, Res& r) {
        const Pix& p = ix.pics[jobs[j].pix];
        const Target& t = *jobs[j].t;
        std::string dir;
        const Crop* at = nullptr;
        out_place(lib, ix, jobs[j].pix, t.file, t.crop, dir, at);
        TexCrop tc;
        tc.tpage = at->tpage; tc.clut = at->clut; tc.u0 = at->u0; tc.v0 = at->v0; tc.u1 = at->u1; tc.v1 = at->v1;
        const fs::path out = mods / u8path(dir) / u8path(tc.file_name());
        const std::string shown = dir + "/" + tc.file_name();
        if (log) {
            std::lock_guard<std::mutex> lk(log->mu);
            log->current = shown;
        }
        const Part& top = t.parts.back();
        const bool whole = top.dx0 == 0 && top.dy0 == 0 && top.dx1 == p.w - 1 && top.dy1 == p.h - 1;
        const Img* tim = img_of(top.img);
        if (!tim) { r.state = 3; r.line = pics[top.img].rel + ": " + cannot_read(pics[top.img].path); return; }
        const bool full_pic = whole && !top.keep && top.sx0 == 0 && top.sy0 == 0 && top.sx1 == tim->w && top.sy1 == tim->h;
        // the same as the game (a dump not made bigger): nothing to replace
        if (full_pic && tim->w == p.w && tim->h == p.h) {
            bool same = true;
            for (size_t q = 0; same && q < p.rgba.size(); q++) {
                const uint8_t* c = &tim->px[q * 4];
                const uint32_t g = p.rgba[q];
                if (!(g >> 24) && c[3] < 128) continue;
                same = c[0] == (g & 255) && c[1] == ((g >> 8) & 255) && c[2] == ((g >> 16) & 255) && (c[3] >= 128) == ((g >> 24) != 0);
            }
            if (same) { r.state = 1; return; }
        }
        std::error_code ec2;
        // 07.12.2026 (S108): a picture at the same place among the own files of mods (keep_in) stays too, replace or not
        const bool kept_there = (!replace && fs::exists(out, ec2)) ||
                                (!keep_in.empty() && fs::exists(keep_in / u8path(dir) / u8path(tc.file_name()), ec2));
        if (kept_there) {
            r.state = 2;
            r.line = shown + ": already in mods, kept (" + pics[top.img].rel + " left out)";
            return;
        }
        fs::create_directories(out.parent_path(), ec2);
        auto game_hole = [&](int x, int y, int ow, int oh) {   // texel of the game under an output pixel
            const int gx = std::min(p.w - 1, x * p.w / ow), gy = std::min(p.h - 1, y * p.h / oh);
            return !(p.rgba[(size_t)gy * p.w + gx] >> 24);
        };
        std::vector<uint32_t> px;
        int ow = 0, oh = 0;
        std::string from;
        if (full_pic) {
            // one picture covers the texture: it as it is (a PNG with holes of its own is copied byte for byte)
            const bool holes_ok = own_alpha(*tim) && !top.st;
            const std::string ext = lower_s(path_u8(pics[top.img].path.extension()));
            from = pics[top.img].rel;
            if (holes_ok && ext == ".png") {
                {
                    IoSlot slot(io);
                    fs::copy_file(pics[top.img].path, out, fs::copy_options::overwrite_existing, ec2);
                }
                if (ec2) { r.state = 3; r.line = shown + ": cannot write"; }
                else { r.state = 0; r.line = shown + " <- " + from; }
                return;
            }
            ow = tim->w; oh = tim->h;
            px.resize((size_t)ow * oh);
            memcpy(px.data(), tim->px.data(), px.size() * 4);
            if (!holes_ok && (p.holes || top.st))   // holes of the game (a JPG, a picture without alpha, an ST dump)
                for (int y = 0; y < oh; y++)
                    for (int x = 0; x < ow; x++) {
                        uint32_t& v = px[(size_t)y * ow + x];
                        v = game_hole(x, y, ow, oh) ? (v & 0x00FFFFFFu) : (v | 0xFF000000u);
                    }
        } else {
            // pieces: the scale of the biggest, the game's texels under what no piece covers (and where a piece has
            // another picture - keep); holes of its own - where the piece's rectangle of the picture has them (a page has
            // them for some textures, not for all)
            const int S = scale_of(p, t);
            ow = p.w * S; oh = p.h * S;
            px.resize((size_t)ow * oh);
            for (int y = 0; y < oh; y++)
                for (int x = 0; x < ow; x++) px[(size_t)y * ow + x] = p.rgba[(size_t)(y / S) * p.w + x / S];
            std::set<std::string> names;
            for (auto& q : t.parts) {
                const Img* im = img_of(q.img);
                if (!im) continue;
                names.insert(pics[q.img].rel);
                const bool holes_ok = own_alpha_in(*im, q.sx0, q.sy0, q.sx1, q.sy1) && !q.st;
                const int X0 = q.dx0 * S, X1 = (q.dx1 + 1) * S, Y0 = q.dy0 * S, Y1 = (q.dy1 + 1) * S;
                const double kx = (q.sx1 - q.sx0) / (X1 - X0), ky = (q.sy1 - q.sy0) / (Y1 - Y0);
                std::unique_ptr<Recolour> rc;
                if (q.recol && q.recol->size() == p.rgba.size()) {
                    rc.reset(new Recolour(p, *q.recol, *im, q.dx0, q.dy0, q.dx1, q.dy1, q.sx0, q.sy0, q.sx1, q.sy1, S));
                    r.recol = true;
                }
                const uint8_t* keep = q.keep && q.keep->size() == p.rgba.size() ? q.keep->data() : nullptr;
                if (keep) r.part = true;
                for (int y = Y0; y < Y1; y++)
                    for (int x = X0; x < X1; x++) {
                        if (keep && keep[(size_t)(y / S) * p.w + x / S]) continue;
                        uint32_t v = bilinear(*im, q.sx0 + (x - X0 + 0.5) * kx - 0.5, q.sy0 + (y - Y0 + 0.5) * ky - 0.5);
                        if (rc) v = rc->apply(v, x, y);
                        if (!holes_ok) v = game_hole(x, y, ow, oh) ? (v & 0x00FFFFFFu) : (v | 0xFF000000u);
                        px[(size_t)y * ow + x] = v;
                    }
            }
            for (auto& n : names) from += (from.empty() ? "" : ", ") + n;
            if (r.recol) from += " (in its palette)";
            if (r.part) from += " (parts of another picture left the game's)";
            r.pieced = t.parts.size() > 1;
        }
        // made in memory on this thread, written with a few files at once (write_png's bytes)
        Bytes png;
        bool ok = encode_png(ow, oh, px.data(), png);
        std::vector<uint32_t>().swap(px);
        if (ok) {
            IoSlot slot(io);
            ok = write_file(out, png.data(), png.size());
        }
        if (!ok) { r.state = 3; r.line = shown + ": cannot write"; return; }
        r.state = 0;
        r.line = shown + " <- " + from;
    };
    std::atomic<int> finished{0};
    std::atomic<bool> wstop{false};   // its threads not all started (no thread for it): those that are leave
    auto work = [&]() {
        work_thread_low();
        for (size_t j; !wstop && (j = next++) < jobs.size();) {
            if (log) {
                if (log->cancel) return;
                log->done++;
            }
            Res& r = res[j];
            std::vector<int> mine;
            bool held = false;
            size_t started = 0;
            try {
                mine.reserve(need[j].size());
                acquire(j, mine);
                held = true;
                while (started < mine.size()) load_slot(mine[started++]);
                write_one(j, r);
            } catch (...) {   // no memory for a huge picture: that texture is left out
                r.state = 3;
                r.line = pics[jobs[j].t->parts.back().img].rel + ": not enough memory";
            }
            if (held) release(j, mine, started);
            if (progress) progress->at(2, ++finished, (int)jobs.size(), pics[jobs[j].t->parts.back().img].path);
        }
    };
    {
        std::vector<std::thread> th;
        bool started = false;
        OnExit join_all{[&] {
            if (!started) wstop = true;
            for (auto& x : th)
                if (x.joinable()) x.join();
        }};
        for (int i = 0; i < std::min(threads, (int)jobs.size()); i++) th.emplace_back(work);
        started = true;
    }
    if (log && log->cancel) return;
    for (auto& r : res) {
        if (r.state == 0) {
            rep.written++;
            if (r.pieced) rep.pieced++;
            if (r.recol) rep.recoloured++;
            if (rep.done.size() < 100000) rep.done.push_back(r.line);
        } else if (r.state == 1) rep.same++;
        else if (r.state == 2) { rep.kept++; note(r.line); }
        else if (r.state == 3) { rep.errors++; note(r.line); }
    }
    rep.lines.push_back(strfmt("HD pack: %d pictures - by the studio's names %d, by page numbers %d, by DuckStation's hashes %d, "
                               "by the picture %d, not placed %d, not taken %d",
                               rep.images, rep.by_name, rep.by_page, rep.by_hash, rep.by_picture, rep.unmatched, rep.unsupported));
    rep.lines.push_back(strfmt("textures written %d (put together from pieces %d, turned into the game's palette %d), the same as "
                               "the game %d, kept in mods %d%s",
                               rep.written, rep.pieced, rep.recoloured, rep.same, rep.kept,
                               rep.errors ? strfmt(", errors %d", rep.errors).c_str() : ""));
    // 07.12.2026 (S108): the folder the pack went into as the game's mods has it (mods, or a package: mods\Texture Packs)
    std::string hd_into = path_u8(mods.filename());
    if (hd_into.empty()) hd_into = path_u8(mods.parent_path().filename());
    const std::string lists = _stricmp(hd_into.c_str(), "mods") ? "mods\\" + hd_into + "\\" : std::string("mods\\");
    if (rep.screens)
        rep.lines.push_back(strfmt("screens written %d (%sscreens\\<FILE>\\image.png: the game shows a bigger one at its own size)",
                                   rep.screens, lists.c_str()));
    if (page_off)
        rep.lines.push_back(strfmt("windows of rooms with another picture on their pages %d (on %d pages) - they keep the game's texels",
                                   page_off, page_off_pages));
    if (page_part)
        rep.lines.push_back(strfmt("windows with parts of another picture on their pages %d - those parts keep the game's texels",
                                   page_part));
    if (unsupported) {
        rep.unsupported += unsupported;
        rep.lines.push_back(strfmt("%d pictures in KTX (%s...) - save them as PNG", unsupported, unsupported_ex.c_str()));
    }
    if (rep.written || rep.screens)
        rep.lines.push_back(std::string("Rebuild mod lists them for the game (") + (rep.written ? lists + "textures\\index.txt" : "") +
                            (rep.written && rep.screens ? ", " : "") + (rep.screens ? lists + "screens\\index.txt" : "") + ")");
    for (auto& n : notes) rep.lines.push_back(n);
    for (auto& n : dbg) rep.lines.push_back(n);
}

}  // namespace

// 07.12.2026 (S109): a folder of pictures (hd_import_arc.cpp: archives too)
void hd_import_dir(Disc& d, const Library& lib, const fs::path& dir, const std::string& shown, const fs::path& mods, bool replace,
                   HdReport& rep, ExportLog* log, const fs::path& keep_in, Progress* progress, HdIndexShare* share) {
    import_dir(d, lib, dir, shown, mods, replace, rep, log, keep_in, progress, share);
}
}  // namespace dc
