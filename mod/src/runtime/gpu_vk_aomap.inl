/* gpu_vk_aomap.inl - 25.12.2026: THE CONTACT SHADOWS OF THE ROOMS ARE MADE BEFORE THE GAME, ONE FILE A ROOM (gpu_vk_raster.cpp includes it after ao_smooth).
 * The player: "the game must not bake when a room is entered", "the data is static ... read once, everything is ready at once"; and of what is static: "by dynamic I mean the pieces that change in
 * the course of a script, of the story as a whole - some crates, a lift that goes". Before: a map belonged to the numbers of ALL the polygons of the model and to the list of its places. A piece an
 * event put, a door that moved - other numbers, another map, and it was baked there and then, a second or two in the background; a room nobody had entered yet had none at all.
 * Now. In a map there is only what no command of the room's script touches once the room is entered (pt_renderer.c dc_ao_still): not made, taken away, shown, hidden, moved or turned by any
 * routine, not animated. A polygon is known by its corners in the room and not by a number, so its shade is found whatever the story has put beside it, by whatever door, in either mode, on any
 * version of the disc. What the entry itself puts by the story (31 pieces in 15 rooms) - the room has a map for each such state in the same file; none fits exactly (a scene shows a part of the
 * room, the studio moved something since) - the nearest one, and the polygons it does not know stay with the screen pass, as all that moves.
 * The file is read in the background from the first sector of the room the game reads and is there before its first frame. Nothing is baked in the game: DC_AO_BAKE_LIVE=1 is for the tool that makes
 * the files (WORK_2026-12-25_LAMPRIDE\tools\bakeall.py). DC_AO_BAKE=0 - the screen pass alone.
 * 26.12.2026: THE STUDIO'S FIRST. The player: "in the studio I bake all the static" - with the light of a room (light.dclm) the studio bakes its shade from the very same polygons (dc_aobake.h: shade.dcao beside it, beside
 * RoomBake\lights\STxxx.dclm - STxxx.dcao). A wall he changed has its shade ready with its light, what stood by the old place of the wall is baked anew too. A polygon is found there by its record of the room and its
 * corners 0 and 2 to 8 mm, as in the light map. What is dynamic - by the rules of Bake lights: the map itself says it (what moves, comes or goes is not in it), not the
 * list of the game below: 13000 polygons of 109 rooms more take their shade ready. A file saved while the game runs is taken at once (dc_store_gen). Below - the maps for the rooms that have none. DC_AO_STUDIO=0 - those alone.
 * File: <DC_AO_BAKE_DIR or RoomBake\ao>\STxxx.dcao - "DCAOMAP2", 1, room, maps, 0 0 0; a map: 16 numbers (key 2, flags, polygons, rows, W, H, rays, occluders, constant, texel, side, 0 ..), the corners
 * of every polygon (64 bits each), the rows (polygon, area, 16 numbers of the table), the shade W x H x 2. */
#include <memory>
#include <unordered_map>
extern "C" int dc_ao_still(int* idx, int cap, unsigned* geo, unsigned* num, int* ndyn);
extern "C" int dc_room_stcode(void);
extern "C" int dc_ao_subst_on(void);                                 /* 26.12.2026: a room drawn by the model of another one (DC_ROOM_SUBST) takes the maps of that model */
extern "C" int dc_ao_subst_geo(float* v12, unsigned char* meta, uint32_t* recs, int cap);
extern "C" int dc_ao_all(int* idx, int cap, unsigned* geo, unsigned* num);
extern "C" const void* dc_lmst_pick(int room);
extern "C" int dc_lmst_find(const void* h, uint32_t rec, int nv, const float* c0, const float* c2);
extern "C" int dc_lmst_at(const void* h, int nv, const float* v12);
extern "C" int dc_lmst_poly(const void* h, int i, const float** v12, uint32_t* rec);
extern "C" int dc_lm_model_recs(uint32_t* rec, int cap);
extern "C" int dc_relight_room_files(int r, char* lights, char* map, int cap);
extern "C" int dc_room_subst_map_src(int st);
static int ao_model(float* v12, unsigned char* meta, int cap, uint32_t* recs = nullptr) {
    if (dc_lm_model_borrowed()) return dc_ao_subst_geo(v12, meta, recs, cap);
    if (recs && dc_lm_model_recs(recs, cap) > cap) return 0;
    return dc_lm_model(v12, meta, cap, nullptr, nullptr, nullptr);
}
#ifndef DCME_RELEASE
extern "C" void dc_ao_places(char* o, int cap);
#endif
static double lmst_now(void);
struct AoRow { uint32_t i; float area; float t[16]; };                 /* a polygon with a shade: its number in ph, its area, its line of the table */
struct AoLit {
    uint64_t key = 0u; unsigned fl = 0u;                               /* what stands in the room: its corners; hidden, seen through, two-sided (only the tool looks at it) */
    int room = -1, W = 0, H = 0, rays = 0, nocc = 0, nconst = 0; float tau = 48.f, sg = 1.f;
    std::vector<uint64_t> ph; std::vector<AoRow> row; std::vector<unsigned char> A;
    std::unordered_map<uint64_t, int> at;                              /* corners -> the row + 1; 0 - a polygon of the map with no shade of its own (seen through, hidden) */
    int st = 0;                                                        /* 26.12.2026: 1 - the studio's: its polygons by their records too */
    std::vector<float> c02; std::vector<unsigned char> nv; std::vector<int> ro; std::unordered_multimap<uint32_t, int> byRec;      /* corners 0 and 2; 3 or 4 corners, 0 - a half of a quad alone; its row + 1 or 0; record -> polygon */
};
typedef std::shared_ptr<AoLit> AoLitP;
struct AoRoom { int room = -1, ready = 0, use = 0; double ms = 0.0; long long bytes = 0; std::vector<AoLitP> m; std::string sp; long long smt = -1, ssz = -1; };      /* sp .. - the studio's file: its path, time and size (-1 - none) */
static std::mutex s_aoMx;
static std::condition_variable s_aoCv;
static std::vector<std::shared_ptr<AoRoom>> s_aoRooms;                 /* under s_aoMx: this room and the ones before it */
static int s_aoUse = 0, s_aoAgain = 0;                                 /* s_aoAgain: 1 - the file of a room has been changed, the pick is to be made anew */

static uint64_t ao_ph(const float* v) {                                /* the corners in the room, to a quarter of a millimetre */
    uint64_t h = 1469598103934665603ull;
    for (int q = 0; q < 12; q++) { h ^= (uint64_t)(uint32_t)(int32_t)lrintf(v[q] * 4.f); h *= 1099511628211ull; h ^= h >> 29; }
    return h ? h : 1ull;
}
static uint64_t ao_mix(uint64_t x) { x ^= x >> 33; x *= 0xff51afd7ed558ccdull; x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ull; x ^= x >> 33; return x; }
static uint64_t ao_key(const std::vector<uint64_t>& ph) {              /* of the set: the order means nothing */
    uint64_t k = (uint64_t)ph.size() * 0x9E3779B97F4A7C15ull;
    for (uint64_t p : ph) k += ao_mix(p);
    return k ? k : 1ull;
}
static unsigned ao_flags(const std::vector<uint64_t>& ph, const std::vector<unsigned char>& m) {
    uint64_t k = 0u;
    for (size_t i = 0; i < ph.size() && i < m.size(); i++) k += ao_mix(ph[i] ^ ((uint64_t)(m[i] & (4u | 8u | 32u | 64u)) << 40));
    return (unsigned)(k ^ (k >> 32));
}
static void ao_index(AoLit& L) {
    L.at.clear(); L.at.reserve(L.ph.size() * 2u);
    for (uint64_t p : L.ph) L.at.emplace(p, 0);
    for (size_t r = 0; r < L.row.size(); r++) if (L.row[r].i < L.ph.size()) L.at[L.ph[L.row[r].i]] = (int)r + 1;
}
static bool ao_read(int room, std::vector<AoLitP>& out, long long& bytes) {
    char path[700];
    ao_path(room, path, sizeof path, 0);
    DcSF* f = dc_sf_open(path, "rb");                                  /* 28.12.2026: through the store of the rooms' data - in a release the map lies in the program */
    if (!f) return false;
    uint32_t h[8];
    bool ok = dc_sf_read(h, 4, 8, f) == 8 && !memcmp(h, "DCAOMAP2", 8) && h[2] == 1u && h[3] == (uint32_t)room && h[4] <= 64u;
    bytes += 32;
    for (uint32_t k = 0; ok && k < h[4]; k++) {
        uint32_t q[16];
        ok = dc_sf_read(q, 4, 16, f) == 16 && q[3] > 0u && q[3] <= 200000u && q[4] <= q[3] && q[5] >= 1u && q[5] <= 2048u && q[6] >= 1u && q[6] <= 4096u;
        if (!ok) break;
        AoLitP L = std::make_shared<AoLit>();
        L->room = room; L->key = (uint64_t)q[0] | ((uint64_t)q[1] << 32); L->fl = q[2]; L->W = (int)q[5]; L->H = (int)q[6]; L->rays = (int)q[7]; L->nocc = (int)q[8]; L->nconst = (int)q[9];
        memcpy(&L->tau, &q[10], 4); memcpy(&L->sg, &q[11], 4);
        L->ph.resize(q[3]); L->row.resize(q[4]); L->A.resize((size_t)q[5] * q[6] * 2u);
        ok = dc_sf_read(L->ph.data(), 8, L->ph.size(), f) == L->ph.size() && dc_sf_read(L->row.data(), sizeof(AoRow), L->row.size(), f) == L->row.size() && dc_sf_read(L->A.data(), 1, L->A.size(), f) == L->A.size();
        if (!ok) break;
        bytes += 64 + (long long)(L->ph.size() * 8u + L->row.size() * sizeof(AoRow) + L->A.size());
        ao_index(*L);
        out.push_back(L);
    }
    dc_sf_close(f);
    if (!ok) std::fprintf(stderr, "aobake: %s cannot be read to its end - %d map(s) taken%c", path, (int)out.size(), 10);
    return ok;
}
/* ---- the studio's map ---- */
static int ao_st_env(void) {
    static int v = -1;
    if (v < 0) { const char* e = getenv("DC_AO_STUDIO"); v = (e && *e == '0') ? 0 : 1;
                 std::fprintf(stderr, "aobake: the contact shadows the studio baked with the light of a room (shade.dcao beside light.dclm) are taken first: %s (DC_AO_STUDIO=0 - only the maps of RoomBake\\ao)%c", v ? "on" : "off", 10); }
    return v;
}
static std::string ao_st_path(int room) {                              /* beside the light map the room has now; DC_AO_STUDIO_DIR - a check: a folder with STxxx.dcao */
    if (!ao_st_env()) return std::string();
    static const char* dir = getenv("DC_AO_STUDIO_DIR");
    char l[700], m[700];
    if (dir && *dir) { snprintf(m, sizeof m, "%s\\ST%03X.dcao", dir, (unsigned)room); return m; }
    if (!dc_relight_room_files(room, l, m, (int)sizeof m)) return std::string();
    const std::string p = m; const size_t s = p.find_last_of("\\/"), d = p.find_last_of('.');
    if (s != std::string::npos && p.compare(s + 1, std::string::npos, "light.dclm") == 0) return p.substr(0, s + 1) + "shade.dcao";
    return d == std::string::npos ? std::string() : p.substr(0, d) + ".dcao";
}
static AoLitP ao_st_read(const std::string& path, int room, long long& bytes) {      /* a thread */
    DcSF* f = path.empty() ? nullptr : dc_sf_open(path.c_str(), "rb");
    if (!f) return nullptr;
    std::vector<uint8_t> b; dc_sf_seek(f, 0, SEEK_END); const long n = dc_sf_tell(f); dc_sf_seek(f, 0, SEEK_SET);
    if (n > 0 && n < (256l << 20)) { b.resize((size_t)n); if (dc_sf_read(b.data(), 1, b.size(), f) != b.size()) b.clear(); }
    dc_sf_close(f);
    dcao::File F; std::string why;
    if (!dcao::unpack(b.data(), b.size(), F, why) || F.room != room) { std::fprintf(stderr, "aobake: ST%03X - the studio's map %s is not taken: %s%c", (unsigned)room, path.c_str(), why.empty() ? "it is of another room" : why.c_str(), 10); return nullptr; }
    AoLitP L = std::make_shared<AoLit>(); const size_t tot = (size_t)F.tot;
    L->st = 1; L->room = room; L->key = F.geo; L->W = F.W; L->H = F.H; L->rays = F.rays; L->nconst = F.nconst; L->tau = F.tau; L->sg = F.sg; L->A.swap(F.A);
    L->ph.resize(tot); L->c02.resize(tot * 6u); L->nv.resize(tot); L->ro.assign(tot, 0); L->byRec.reserve(tot);
    for (size_t i = 0; i < tot; i++) {
        const float* v = &F.v12[i * 12u]; const float* t = &F.T[(((i + 1) / 256u) * LM_TW + ((i + 1) % 256u) * 4u) * 4u];
        L->ph[i] = ao_ph(v); L->nv[i] = F.half[i] ? 0 : (F.meta[i] & 4u) ? 4 : 3;
        memcpy(&L->c02[i * 6u], v, 12); memcpy(&L->c02[i * 6u + 3u], v + 6, 12);
        if (L->nv[i] && F.rec[i]) L->byRec.emplace(F.rec[i] & 0x1FFFFFu, (int)i);
        if (t[3] == 0.f) continue;
        double ar = 0.0;
        for (int k = 0; k < 2; k++) {
            const float *a = v + (k ? 3 : 0), *b2 = v + (k ? 9 : 3), *c = v + 6; const float p[3] = { b2[0] - a[0], b2[1] - a[1], b2[2] - a[2] }, q[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
            const float x = p[1] * q[2] - p[2] * q[1], y = p[2] * q[0] - p[0] * q[2], z = p[0] * q[1] - p[1] * q[0]; ar += 0.5 * sqrt((double)(x * x + y * y + z * z));
        }
        AoRow r; r.i = (uint32_t)i; r.area = (float)ar; memcpy(r.t, t, 64); L->row.push_back(r); L->ro[i] = (int)L->row.size();
    }
    ao_index(*L); bytes += (long long)b.size();
    return L;
}
/* what the map says of a polygon of the room (h - its corners, rec, nv - its record, how many corners): -1 - it does not know it, 0 - it has no shade of its own there, else its row + 1 */
static int ao_find(const AoLit& L, uint64_t h, uint32_t rec, int nv, const float* v) {
    if (L.st && rec) {
        auto r = L.byRec.equal_range(rec);
        for (auto it = r.first; it != r.second; ++it) {
            const size_t i = (size_t)it->second; if (L.nv[i] != nv) continue;
            const float* c = &L.c02[i * 6u]; float d0 = 0.f, d2 = 0.f;
            for (int q = 0; q < 3; q++) { const float a = c[q] - v[q], b = c[3 + q] - v[6 + q]; d0 += a * a; d2 += b * b; }
            if (d0 <= 64.f && d2 <= 64.f) return L.ro[i];              /* 8 mm, as dc_lmst_find */
        }
    }
    auto it = L.at.find(h); return it == L.at.end() ? -1 : it->second;
}
static bool ao_write(int room, const std::vector<AoLitP>& m) {         /* the whole file anew, put in its place at once: another copy of the game may be reading it */
    char dir[600], path[700], tmp[720];
    ao_path(room, dir, sizeof dir, 1); ao_path(room, path, sizeof path, 0); snprintf(tmp, sizeof tmp, "%s.new", path);
    CreateDirectoryA(dir, nullptr);
    FILE* f = fopen(tmp, "wb");
    if (!f) return false;
    uint32_t h[8] = {}; memcpy(h, "DCAOMAP2", 8); h[2] = 1u; h[3] = (uint32_t)room; h[4] = (uint32_t)m.size();
    bool ok = fwrite(h, 4, 8, f) == 8;
    for (const AoLitP& L : m) {
        uint32_t q[16] = {};
        q[0] = (uint32_t)L->key; q[1] = (uint32_t)(L->key >> 32); q[2] = L->fl; q[3] = (uint32_t)L->ph.size(); q[4] = (uint32_t)L->row.size(); q[5] = (uint32_t)L->W; q[6] = (uint32_t)L->H;
        q[7] = (uint32_t)L->rays; q[8] = (uint32_t)L->nocc; q[9] = (uint32_t)L->nconst; memcpy(&q[10], &L->tau, 4); memcpy(&q[11], &L->sg, 4);
        ok = ok && fwrite(q, 4, 16, f) == 16 && fwrite(L->ph.data(), 8, L->ph.size(), f) == L->ph.size() && fwrite(L->row.data(), sizeof(AoRow), L->row.size(), f) == L->row.size()
           && fwrite(L->A.data(), 1, L->A.size(), f) == L->A.size();
    }
    if (fclose(f)) ok = false;
    if (ok) ok = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
    if (!ok) remove(tmp);
    return ok;
}
/* the file of the room - to a thread of its own, once; it stays in the memory with those of the rooms before it */
static std::shared_ptr<AoRoom> ao_want(int room) {
    std::lock_guard<std::mutex> lk(s_aoMx);
    for (auto& R : s_aoRooms) if (R->room == room) { R->use = ++s_aoUse; return R; }
    auto R = std::make_shared<AoRoom>(); R->room = room; R->use = ++s_aoUse;
    while (s_aoRooms.size() >= 3) {
        size_t old = 0;
        for (size_t i = 1; i < s_aoRooms.size(); i++) if (s_aoRooms[i]->use < s_aoRooms[old]->use) old = i;
        s_aoRooms.erase(s_aoRooms.begin() + (ptrdiff_t)old);
    }
    R->sp = ao_st_path(room);
    if (!R->sp.empty()) (void)dc_store_stat(R->sp.c_str(), &R->smt, &R->ssz);
    s_aoRooms.push_back(R);
    auto run = [R]() {
        const double t0 = lmst_now();
        std::vector<AoLitP> m; long long by = 0;
        try { if (R->ssz > 0) { AoLitP S = ao_st_read(R->sp, R->room, by); if (S) m.push_back(S); } (void)ao_read(R->room, m, by); } catch (...) { m.clear(); }
        { std::lock_guard<std::mutex> l2(s_aoMx); R->m.swap(m); R->bytes = by; R->ms = (lmst_now() - t0) * 1000.0; R->ready = 1; }
        s_aoCv.notify_all();
    };
    try { std::thread(run).detach(); } catch (...) { R->ready = 1; }
    return R;
}
extern "C" void dc_ao_room_hint(void) {                                /* pt_renderer.c: the game began to read a room from the disc, or a save says which one it is */
    if (!ao_bake_avail() || !s_ppInit || !ao_room_want()) return;
    const int st = dc_room_stcode();
    if (st > 0) (void)ao_want(st);
    const int ss = st > 0 && !g_dc_orig_mode && dc_ao_subst_on() ? dc_room_subst_map_src(st) : -1;
    if (ss > 0) (void)ao_want(ss);
}

static void ao_st_news(void) {                                         /* 26.12.2026: a file of the rooms has changed (the studio saved it, a package of mods was switched): a room whose studio's map is another one now is read again */
    static unsigned g0 = 0u; const unsigned g = dc_store_gen();
    if (g == g0) return;
    g0 = g;
    std::vector<std::shared_ptr<AoRoom>> R; { std::lock_guard<std::mutex> lk(s_aoMx); R = s_aoRooms; }
    for (auto& r : R) {
        const std::string p = ao_st_path(r->room); long long mt = -1, sz = -1;
        if (!p.empty()) (void)dc_store_stat(p.c_str(), &mt, &sz);
        if (p == r->sp && mt == r->smt && sz == r->ssz) continue;
        if (p != r->sp && sz <= 0 && r->ssz <= 0) { r->sp = p; continue; }
        { std::lock_guard<std::mutex> lk(s_aoMx); s_aoRooms.erase(std::remove(s_aoRooms.begin(), s_aoRooms.end(), r), s_aoRooms.end()); }
        std::fprintf(stderr, "aobake: ST%03X - the studio's map of the contact shadows is another one now (%s): read again%c", (unsigned)r->room, sz > 0 ? p.c_str() : "none", 10);
        s_aoAgain = 1;
    }
}

/* ---- the map of what stands in the room now ---- */
struct AoPick { int room = -1, n = 0, exact = 0, hit = 0, all = 0, orig = 0; unsigned geo = 0u, num = 0u; uint64_t key = 0u; unsigned fl = 0u; AoLitP m; std::vector<int> idx, row; };
static AoPick s_aoP;
static int s_aoGpuTab0 = 0;                                            /* 1 - the map on the graphics card is of the file as it was */
static int s_aoLive = 0, s_aoNdyn = 0;                                 /* the model of this tick has a part that stands for good; how many pieces the script touches */
static int s_aoStable = 0;
static void ao_still_arrays(int room, std::vector<float>& V, std::vector<unsigned char>& M, std::vector<int>& idx, int n, std::vector<uint32_t>* RC = nullptr, int all = 0) {      /* its polygons: corners, marks, records; all - every one drawn (dc_ao_all) */
    static std::vector<float> fv; static std::vector<unsigned char> fm; static std::vector<uint32_t> fr;
    V.clear(); M.clear(); if (RC) RC->clear();
    const int tot = dc_lm_model(nullptr, nullptr, 0, nullptr, nullptr, nullptr);
    if (tot <= 0) return;
    fv.resize((size_t)tot * 12u); fm.resize((size_t)tot); idx.resize((size_t)n); if (RC) fr.assign((size_t)tot, 0u);
    if (ao_model(fv.data(), fm.data(), tot, RC ? fr.data() : nullptr) != tot || (all ? dc_ao_all(idx.data(), n, nullptr, nullptr) : dc_ao_still(idx.data(), n, nullptr, nullptr, nullptr)) != n) return;
    V.resize((size_t)n * 12u); M.resize((size_t)n);
    for (int i = 0; i < n; i++) { const size_t k = (size_t)idx[(size_t)i]; if (k >= (size_t)tot) { V.clear(); M.clear(); return; } memcpy(&V[(size_t)i * 12u], &fv[k * 12u], 48); M[(size_t)i] = fm[k]; }
    if (RC) { RC->resize((size_t)n); for (int i = 0; i < n; i++) (*RC)[(size_t)i] = fr[(size_t)idx[(size_t)i]]; }
    (void)room;
}
static void ao_pick(void) {
    s_aoLive = 0;
    if (!ao_bake_avail() || !ao_room_want()) return;
    int room = -1; if (dc_lm_model(nullptr, nullptr, 0, nullptr, nullptr, &room) <= 0 || room < 0) return;
    ao_st_news(); if (s_aoAgain) { s_aoAgain = 0; s_aoP.room = -1; s_aoGpuTab0 = 1; }
    unsigned geo = 0u, num = 0u; int nd = 0, n = 0;
    auto count = [&](int all) { geo = num = 0u; nd = 0; n = all ? dc_ao_all(nullptr, 0, &geo, &num) : dc_ao_still(nullptr, 0, &geo, &num, &nd); return n; };      /* what stands: all that is drawn - for the studio's map, else what the script never touches */
    if (s_aoP.room == room && s_aoP.orig == g_dc_orig_mode) {
        if (count(s_aoP.all) <= 0) return;
        s_aoNdyn = nd;
        if (s_aoP.geo == geo && s_aoP.n == n) {
            if (s_aoP.num != num) { if ((s_aoP.all ? dc_ao_all(s_aoP.idx.data(), n, nullptr, nullptr) : dc_ao_still(s_aoP.idx.data(), n, nullptr, nullptr, nullptr)) != n) return; s_aoP.num = num; }      /* the story put or took a piece: the same map, other numbers */
            if (s_aoStable < 1000000) s_aoStable++;
            s_aoLive = 1;
            return;
        }
    }
    const double t0 = lmst_now();
    std::shared_ptr<AoRoom> R = ao_want(room);
    double tw = 0.0;
    { std::unique_lock<std::mutex> lk(s_aoMx); if (!R->ready) { s_aoCv.wait_for(lk, std::chrono::milliseconds(700), [&] { return R->ready != 0; }); tw = (lmst_now() - t0) * 1000.0; } if (!R->ready) return; }
    std::vector<AoLitP> m; { std::lock_guard<std::mutex> lk(s_aoMx); m = R->m; }
    static std::vector<float> V; static std::vector<unsigned char> M; static std::vector<uint64_t> ph; static std::vector<uint32_t> RC;
    AoPick P; int lit = 0;
    for (int all = !m.empty() && m[0]->st && !g_dc_orig_mode ? 1 : 0; all >= 0; all--) {      /* the studio's first; it is of another room by its walls - the others */
        if (count(all) <= 0) { if (all) continue; return; }
        P = AoPick(); P.room = room; P.geo = geo; P.num = num; P.n = n; P.all = all; P.orig = g_dc_orig_mode;
        ao_still_arrays(room, V, M, P.idx, n, &RC, all);
        if (V.empty()) return;
        ph.resize((size_t)n);
        for (int i = 0; i < n; i++) ph[(size_t)i] = ao_ph(&V[(size_t)i * 12u]);
        P.key = ao_key(ph); P.fl = ao_flags(ph, M);
        auto find = [&](const AoLit& L, int i) { return ao_find(L, ph[(size_t)i], (size_t)i < RC.size() ? RC[(size_t)i] : 0u, (M[(size_t)i] & 4u) ? 4 : 3, &V[(size_t)i * 12u]); };
        auto known = [&](const AoLit& L) { int c = 0; for (int i = 0; i < n; i++) c += find(L, i) >= 0 ? 1 : 0; return c; };
        if (all) { P.m = m[0]; P.hit = known(*m[0]); P.exact = P.hit == n ? 1 : 0; }
        else {
            for (const AoLitP& L : m) if (!L->st && L->key == P.key) { P.m = L; P.exact = 1; P.hit = n; break; }
            if (!P.exact) for (const AoLitP& L : m) {
                const int c = known(*L);
                if (c > P.hit || (c == P.hit && P.m && L->ph.size() < P.m->ph.size())) { P.hit = c; P.m = L; }
            }
        }
        if (P.m && P.hit * 5 < n * 3) { P.m.reset(); if (all) continue; }      /* another room by its walls (a mod's): the shade would be of things that are not there */
        lit = 0; P.row.assign((size_t)n, -1);
        if (P.m) for (int i = 0; i < n; i++) if (!(M[(size_t)i] & (8u | 64u))) { const int r = find(*P.m, i); if (r > 0) { P.row[(size_t)i] = r - 1; lit++; } }
        break;
    }
    s_aoNdyn = nd;
#ifndef DCME_RELEASE
    {   static int lg = -1; if (lg < 0) { const char* e = getenv("DC_AO_LOG"); lg = (e && *e == '1') ? 1 : 0; }
        if (lg) { static char pl[6000]; dc_ao_places(pl, (int)sizeof pl); std::fprintf(stderr, "aoplaces: ST%03X %d %016llX:%s%c", (unsigned)room, n, (unsigned long long)P.key, pl, 10); } }
    {   static int ll = -1; if (ll < 0) { const char* e = getenv("DC_LM_LOST"); ll = (e && *e == '1') ? 1 : 0; }      /* 26.12.2026: the visible polygons without a number of the studio's light map */
        const void* h = ll ? dc_lmst_pick(room) : nullptr;
        if (h && P.all) {
            int vis = 0, no = 0, at = 0; double ar = 0.0, aa = 0.0; std::string s;
            for (int i = 0; i < n; i++) {
                const unsigned mk = M[(size_t)i]; if (mk & (8u | 64u)) continue;
                const float* v = &V[(size_t)i * 12u]; const int nv = (mk & 4u) ? 4 : 3; double x = 0.0;
                for (int k = 0; k < (nv == 4 ? 2 : 1); k++) { const float *a = v + (k ? 3 : 0), *b = v + (k ? 9 : 3), *c = v + 6; const float p[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, q[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
                    const float X = p[1] * q[2] - p[2] * q[1], Y = p[2] * q[0] - p[0] * q[2], Z = p[0] * q[1] - p[1] * q[0]; x += 0.5e-6 * sqrt((double)(X * X + Y * Y + Z * Z)); }
                vis++; aa += x;
                if (dc_lmst_find(h, RC[(size_t)i] & 0x1FFFFFu, nv, v, v + 6) > 0) continue;
                const int id = dc_lmst_at(h, nv, v); if (id > 0) { at++; ar += x; } else no++;
                if (id > 0 && s.size() < 400) { char b[40]; snprintf(b, sizeof b, " %X>%d", RC[(size_t)i], id); s += b; }
            }
            std::fprintf(stderr, "lightlost: ST%03X - of %d visible polygons (%.1f m2) %d have no record in the studio's light map but stand there by their place (%.1f m2), %d are not in it:%s%c", (unsigned)room, vis, aa, at, ar, no, s.c_str(), 10);
        }
    }
#endif
    s_aoP = std::move(P); s_aoStable = 0; s_aoLive = 1;
    const int bst = dc_lm_model_borrowed_room(); char of[200] = ""; snprintf(of, sizeof of, "%s", s_aoP.m && s_aoP.m->st ? " (the studio's, baked with the light of the room; what it does not know moves, comes or goes)" : "");
    if (bst >= 0) { const size_t k = strlen(of); snprintf(of + k, sizeof of - k, " (drawn by the model of ST%03X)", (unsigned)room); }
    std::fprintf(stderr, "aobake: ST%03X - %s%s: %d polygons stand for good, %d of them with a shade of the map, %d it does not know (%d pieces the script touches are left to the screen pass); the file %.1f ms in the background, %lld KB, "
                             "%d map(s)%s, found in %.2f ms (key %016llX)%c", (unsigned)(bst >= 0 ? bst : room),
                     s_aoP.exact || (s_aoP.m && s_aoP.m->st) ? "its map of the contact shadows is ready" : s_aoP.m && s_aoP.hit == n ? "its map of the contact shadows is ready (a part of what it knows stands now)" : s_aoP.m ? "no map of exactly what stands now - the nearest one" : m.empty() ? "there is no map of this room - the screen pass" : "no map fits - the screen pass", of,
                     n, lit, s_aoP.m ? n - s_aoP.hit : n, nd, R->ms, R->bytes / 1024, (int)m.size(), tw > 0.05 ? " (waited for)" : "", (lmst_now() - t0) * 1000.0 - tw, (unsigned long long)s_aoP.key, 10);
}

/* ---- the graphics card ---- */
static AoMap* s_aoJob = nullptr;                                       /* the tool: being baked (a thread) */
static uint64_t s_aoGpuTab = 0u, s_aoBadTab = 0u;                      /* what lies there: the map, the numbers its table is laid by */
static VkImage s_aobImg[2] = { VK_NULL_HANDLE, VK_NULL_HANDLE };
static VkDeviceMemory s_aobMem[2] = { VK_NULL_HANDLE, VK_NULL_HANDLE };
static VkImageView s_aobView[2] = { VK_NULL_HANDLE, VK_NULL_HANDLE };
static VkSampler s_aoSampL = VK_NULL_HANDLE, s_aoSampN = VK_NULL_HANDLE;
static VkBuffer s_aoStage = VK_NULL_HANDLE;
static VkDeviceMemory s_aoStageMem = VK_NULL_HANDLE;
static VkDeviceSize s_aoOff[2] = { 0, 0 };
static int s_aoUpW[2] = { 0, 0 }, s_aoUpH[2] = { 0, 0 };
static int s_aoUp = 0, s_aoGpuOk = 0, s_aoWasOn = 0;
static VkDescriptorSet s_aoDsetFor = VK_NULL_HANDLE;
static float s_aoK = 0.f;
static uint64_t ao_tab_key(void) {                                     /* 0 - the vertices of this tick have numbers no table can be laid by */
    unsigned sk = 0u;
    const int sn = dc_ao_sid(nullptr, &sk);
    if (sn < 0 || !s_aoP.m) return 0u;
    return ao_mix(s_aoP.m->key ^ ((uint64_t)s_aoP.geo << 32) ^ ((uint64_t)s_aoP.num * 0x9E3779B1u) ^ ((uint64_t)sk << 17) ^ (uint64_t)(sn ? 1 : 0)) | 1u;
}
static void ao_bind(void) {
    if (!C || !s_dset) return;
    const int real = s_aobImg[0] && s_aobImg[1] && s_aobView[0] && s_aobView[1] && s_aoSampL && s_aoSampN;
    VkDescriptorImageInfo ii[2] = {
        { real ? s_aoSampL : s_fontSamp, real ? s_aobView[0] : s_fontView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
        { real ? s_aoSampN : s_fontSamp, real ? s_aobView[1] : s_fontView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL } };
    if (!ii[0].sampler || !ii[0].imageView || !ii[1].sampler || !ii[1].imageView) return;
    VkWriteDescriptorSet w[2]{};
    for (int i = 0; i < 2; i++) {
        w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[i].dstSet = s_dset; w[i].dstBinding = (uint32_t)(14 + i); w[i].descriptorCount = 1;
        w[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w[i].pImageInfo = &ii[i];
    }
    vkUpdateDescriptorSets(C->device, 2, w, 0, nullptr);
    s_aoDsetFor = s_dset;
}
static void ao_free_gpu(void) {
    for (int k = 0; k < 2; k++) pp_freeImage(&s_aobImg[k], &s_aobMem[k], &s_aobView[k]);
    s_aoGpuOk = 0; s_aoUp = 0; s_aoGpuTab = 0u;
}
/* a frame of the tick, before its commands: the map of what stands in the room - to the graphics card, its table by the numbers the vertices of this tick have */
static void ao_poll(void);
static void ao_frame_prepare(void) {
    if (!C || !s_dset) return;
    ao_poll();
    ao_pick();
    auto dropStage = [&]() {
        if (s_aoStage) { vkDestroyBuffer(C->device, s_aoStage, nullptr); s_aoStage = VK_NULL_HANDLE; }
        if (s_aoStageMem) { vkFreeMemory(C->device, s_aoStageMem, nullptr); s_aoStageMem = VK_NULL_HANDLE; }
    };
    if (!s_aoUp) dropStage();
    int rebind = s_aoDsetFor != s_dset;
    if (s_aoLive && !s_aoP.m && (s_aobImg[0] || s_aobImg[1])) { rebind = 1; ao_free_gpu(); dropStage(); }
    if (s_aoGpuTab0) { s_aoGpuTab0 = 0; s_aoGpuTab = 0u; s_aoBadTab = 0u; }
    const uint64_t tab = s_aoLive && s_aoP.m ? ao_tab_key() : 0u;
    if (tab && tab != s_aoGpuTab && tab != s_aoBadTab) {
        const AoLit& L = *s_aoP.m;
        rebind = 1; ao_free_gpu(); dropStage();
        if (!s_aoSampL) {
            VkSamplerCreateInfo si{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
            si.magFilter = si.minFilter = VK_FILTER_LINEAR; si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
            si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            si.maxLod = 0.f;
            if (vkCreateSampler(C->device, &si, nullptr, &s_aoSampL) != VK_SUCCESS) s_aoSampL = VK_NULL_HANDLE;
            si.magFilter = si.minFilter = VK_FILTER_NEAREST;
            if (vkCreateSampler(C->device, &si, nullptr, &s_aoSampN) != VK_SUCCESS) s_aoSampN = VK_NULL_HANDLE;
        }
        const uint16_t* ids = nullptr; unsigned sk = 0u; const int sn = dc_ao_sid(&ids, &sk);      /* the studio's numbers (Full), else the game's own */
        static std::vector<float> T; int top = 0;
        auto num = [&](int i) { const int k = s_aoP.idx[(size_t)i]; return sn > 0 ? (ids && k < sn ? (int)ids[k] : 0) : k + 1; };
        for (int i = 0; i < s_aoP.n; i++) if (s_aoP.row[(size_t)i] >= 0) { const int id = num(i); if (id > top && id < 65535) top = id; }
        static std::vector<int> own; own.clear();                      /* 26.12.2026: the pieces on their own path (pt_renderer.c rlobj_still) have numbers of the studio's light map and are not in the model: what its shade knows of all that map */
        const void* SM = sn > 0 && L.st && !dc_lm_model_borrowed() ? dc_lmst_pick(s_aoP.room) : nullptr; const float* pv = nullptr; uint32_t pr = 0u;
        for (int i = 0, pn = 0; SM && i < 65534 && (pn = dc_lmst_poly(SM, i, &pv, &pr)) >= 0; i++) { own.push_back(pn ? ao_find(L, ao_ph(pv), pr, pn, pv) : 0); if (own.back() > 0 && i + 1 > top) top = i + 1; }
        const int TH = (top + 1 + 255) / 256;
        T.assign((size_t)LM_TW * (size_t)TH * 4u, 0.f);
        for (int i = 0; i < s_aoP.n; i++) {
            const int r = s_aoP.row[(size_t)i], id = r >= 0 ? num(i) : 0;
            if (id > 0 && id < 65535) memcpy(&T[((size_t)(id / 256) * LM_TW + (size_t)(id % 256) * 4u) * 4u], L.row[(size_t)r].t, 64);
        }
        for (size_t i = 0; i < own.size(); i++) if (own[i] > 0) memcpy(&T[(((i + 1) / 256u) * LM_TW + ((i + 1) % 256u) * 4u) * 4u], L.row[(size_t)own[i] - 1u].t, 64);
        const VkImageUsageFlags use = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        const VkDeviceSize szT = (VkDeviceSize)T.size() * 4u, szA = (VkDeviceSize)L.A.size();
        void* map = nullptr;
        const bool ok = s_aoSampL && s_aoSampN && L.W > 0 && L.H > 0 && TH > 0 && szA == (VkDeviceSize)L.W * L.H * 2u
               && pp_mkImage(VK_FORMAT_R8G8_UNORM, VK_SAMPLE_COUNT_1_BIT, use, VK_IMAGE_ASPECT_COLOR_BIT, L.W, L.H, &s_aobImg[0], &s_aobMem[0], &s_aobView[0])
               && pp_mkImage(VK_FORMAT_R32G32B32A32_SFLOAT, VK_SAMPLE_COUNT_1_BIT, use, VK_IMAGE_ASPECT_COLOR_BIT, LM_TW, TH, &s_aobImg[1], &s_aobMem[1], &s_aobView[1])
               && makeBuf(szT + szA, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &s_aoStage, &s_aoStageMem, &map) && map;
        if (ok) {
            memcpy(map, T.data(), (size_t)szT);
            memcpy((char*)map + szT, L.A.data(), (size_t)szA);
            s_aoOff[0] = szT; s_aoOff[1] = 0;
            s_aoUpW[0] = L.W; s_aoUpH[0] = L.H; s_aoUpW[1] = LM_TW; s_aoUpH[1] = TH;
            s_aoUp = 1; s_aoGpuTab = tab;
        } else {
            std::fprintf(stderr, "aobake: ST%03X - the map did not fit into the graphics card (%dx%d) - the screen pass%c", (unsigned)L.room, L.W, L.H, 10);
            ao_free_gpu(); dropStage(); s_aoBadTab = tab;
        }
    }
    if (rebind) ao_bind();
}
static void ao_frame_upload(VkCommandBuffer cmd) {
    if (!s_aoUp || !s_aoStage) return;
    VkImageMemoryBarrier b[2];
    for (int k = 0; k < 2; k++) {
        b[k] = VkImageMemoryBarrier{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        b[k].image = s_aobImg[k]; b[k].srcQueueFamilyIndex = b[k].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b[k].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; b[k].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b[k].srcAccessMask = 0; b[k].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b[k].subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    }
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2, b);
    for (int k = 0; k < 2; k++) {
        VkBufferImageCopy bic{};
        bic.bufferOffset = s_aoOff[k];
        bic.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        bic.imageExtent = { (uint32_t)s_aoUpW[k], (uint32_t)s_aoUpH[k], 1 };
        vkCmdCopyBufferToImage(cmd, s_aoStage, s_aobImg[k], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
    }
    for (int k = 0; k < 2; k++) {
        b[k].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b[k].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        b[k].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b[k].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    }
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, nullptr, 0, nullptr, 2, b);
    s_aoUp = 0; s_aoGpuOk = 1;
}

/* ---- the tool (DC_AO_BAKE_LIVE=1): the map of what stands in the room now is baked and put into the room's file ---- */
static uint64_t s_aoBad[AO_BAD_MAX]; static int s_aoBadN = 0;
static AoLitP s_aoDone;                                                /* from the thread, under s_aoState */
static AoLitP ao_lit(const AoMap& J) {
    AoLitP L = std::make_shared<AoLit>();
    L->room = J.room; L->W = J.W; L->H = J.H; L->rays = J.rays; L->nocc = J.nocc; L->nconst = J.nconst; L->tau = J.tau; L->sg = J.sg;
    L->ph.resize((size_t)J.tot);
    for (int i = 0; i < J.tot; i++) {
        const float* v = &J.v12[(size_t)i * 12u]; const float* t = &J.T[((size_t)((i + 1) / 256) * LM_TW + (size_t)((i + 1) % 256) * 4u) * 4u];
        L->ph[(size_t)i] = ao_ph(v);
        if (t[3] == 0.f) continue;
        double ar = 0.0;
        for (int k = 0; k < 2; k++) {
            const float *a = v + (k ? 3 : 0), *b = v + (k ? 9 : 3), *c = v + 6; const float p[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, q[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
            const float x = p[1] * q[2] - p[2] * q[1], y = p[2] * q[0] - p[0] * q[2], z = p[0] * q[1] - p[1] * q[0]; ar += 0.5 * sqrt((double)(x * x + y * y + z * z));
        }
        AoRow r; r.i = (uint32_t)i; r.area = (float)ar; memcpy(r.t, t, 64); L->row.push_back(r);
    }
    L->A = J.A; L->key = ao_key(L->ph); L->fl = ao_flags(L->ph, J.meta); ao_index(*L);
    return L;
}
static void ao_worker(AoMap* J) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    const double t0 = lmst_now();
    int ok = 0; AoLitP L;
    try {
        ok = ao_bake(*J);
        if (ok && !J->sn.empty() && !s_aoCancel.load()) (void)ao_smooth(*J);
        if (ok && !s_aoCancel.load()) {
            L = ao_lit(*J);
            std::vector<AoLitP> m; long long by = 0; (void)ao_read(J->room, m, by);
            size_t at = 0; while (at < m.size() && m[at]->key != L->key) at++;
            if (at < m.size()) m[at] = L; else m.push_back(L);
            if (!ao_write(J->room, m)) std::fprintf(stderr, "aobake: ST%03X - the file could not be written%c", (unsigned)J->room, 10);
        }
    } catch (...) { ok = 0; }
    J->ms = (lmst_now() - t0) * 1000.0;
    if (ok && L && !s_aoCancel.load()) { s_aoDone = L; s_aoState.store(2); } else s_aoState.store(3);
}
static void ao_poll(void) {
    const int js = s_aoState.load();
    if (js != 2 && js != 3) return;
    AoMap* J = s_aoJob; s_aoJob = nullptr;
    if (js == 2 && J && s_aoDone) {
        std::fprintf(stderr, "aobake: ST%03X - baked in %.0f ms: %d patches (%d constant, kept out of the atlas), %lld texels %dx%d, step %.0f, %d triangles occlude, %lld rays (%lld texels far from everything, %lld inside "
                             "the geometry), %d threads (key %016llX)%c", (unsigned)J->room, J->ms, J->npatch, J->nconst, J->ntex, J->W, J->H, J->tau, J->nocc, J->nray, J->nskip, J->ninv, J->thr,
                     (unsigned long long)s_aoDone->key, 10);
        std::lock_guard<std::mutex> lk(s_aoMx);
        for (auto& R : s_aoRooms) if (R->room == J->room && R->ready) {
            size_t at = 0; while (at < R->m.size() && R->m[at]->key != s_aoDone->key) at++;
            if (at < R->m.size()) R->m[at] = s_aoDone; else R->m.push_back(s_aoDone);
        }
        s_aoP.room = -1; s_aoGpuTab = 0u;
    } else if (J) {
        const int cancelled = s_aoCancel.load();
        std::fprintf(stderr, "aobake: ST%03X - %s after %.0f ms (key %016llX)%c", (unsigned)J->room, cancelled ? "baking cancelled (what stands in the room changed)" : "baking failed - the screen pass", J->ms,
                     (unsigned long long)J->pkey, 10);
        if (!cancelled) s_aoBad[s_aoBadN++ % AO_BAD_MAX] = J->pkey;
    }
    delete J;
    s_aoDone.reset(); s_aoCancel.store(0); s_aoState.store(0);
}
static void ao_tool_frame(void) {
    if (!ao_bake_live() || !s_aoLive || g_dc_orig_mode || dc_lm_model_borrowed()) return;
    const int js = s_aoState.load();
    if (js == 1 && s_aoJob && (s_aoJob->room != s_aoP.room || s_aoJob->pkey != s_aoP.key)) { s_aoCancel.store(1); return; }
    if (js != 0 || s_aoStable < 24 || (s_aoP.m && s_aoP.m->st) || (s_aoP.exact && s_aoP.m && s_aoP.m->fl == s_aoP.fl)) return;
    if (ao_bake_live() == 1 && !s_aoP.exact && s_aoP.m && s_aoP.hit == s_aoP.n) return;      /* a part of what a map knows: a scene hides the rest (2 - the tool knows it is a state of the story) */
    for (int i = 0; i < AO_BAD_MAX; i++) if (s_aoBad[i] == s_aoP.key) return;
    if (!(s_shUboMap[259] > 0.5f)) return;
    AoMap* J = new AoMap();
    J->room = s_aoP.room; J->tot = s_aoP.n; J->pkey = s_aoP.key; J->ndyn = s_aoNdyn; J->tau = ao_bake_texel(); J->rays = ao_bake_rays();
    const float* V2R = s_shUboMap + 260;
    const float det = V2R[0] * (V2R[5] * V2R[10] - V2R[6] * V2R[9]) - V2R[1] * (V2R[4] * V2R[10] - V2R[6] * V2R[8]) + V2R[2] * (V2R[4] * V2R[9] - V2R[5] * V2R[8]);
    J->sg = det < 0.f ? -1.f : 1.f;
    std::vector<int> idx;
    ao_still_arrays(J->room, J->v12, J->meta, idx, J->tot);
    if (J->v12.empty()) { delete J; return; }
    J->dyn.assign((size_t)J->tot, (unsigned char)0);
    const int tot = dc_lm_model(nullptr, nullptr, 0, nullptr, nullptr, nullptr);
    if (ao_smooth_env() && dc_lm_model_sn(nullptr, 0, nullptr) > 0) {
        std::vector<float> sn((size_t)tot * 12u);
        if (dc_lm_model_sn(sn.data(), tot, nullptr) > 0) { J->sn.resize((size_t)J->tot * 12u); for (int i = 0; i < J->tot; i++) memcpy(&J->sn[(size_t)i * 12u], &sn[(size_t)idx[(size_t)i] * 12u], 48); }
    }
    s_aoJob = J; s_aoCancel.store(0); s_aoState.store(1);
    std::fprintf(stderr, "aobake: ST%03X - asked: %d polygons (key %016llX)%c", (unsigned)J->room, J->tot, (unsigned long long)J->pkey, 10);
    try { std::thread(ao_worker, J).detach(); } catch (...) { s_aoState.store(3); }
}
/* a frame of the tick, after the light: the map goes on in the common block. aoFrame - this frame has the shade of the room (the world is on the screen; ao_room_want) */
static void ao_room_frame(int aoFrame) {
    if (!s_shUboMap) return;
    s_shUboMap[285] = 0.f; s_shUboMap[286] = 0.f; s_shUboMap[287] = 0.f;
    static LARGE_INTEGER qf = {}, ql = {};
    LARGE_INTEGER qn; QueryPerformanceCounter(&qn);
    if (!qf.QuadPart) QueryPerformanceFrequency(&qf);
    double dt = ql.QuadPart ? (double)(qn.QuadPart - ql.QuadPart) / (double)qf.QuadPart : 0.0;
    ql = qn;
    if (dt < 0.0) dt = 0.0;
    if (dt > 0.1) dt = 0.1;
    if (!ao_bake_avail() || !s_aoLive) return;
    ao_tool_frame();
    static int lroom = -1, shown = 0;                                  /* the frames of the room with the shade on the screen */
    if (lroom != s_aoP.room) { lroom = s_aoP.room; shown = 0; }
    const bool world = aoFrame && s_shUboMap[259] > 0.5f;
    if (world && shown < 1000) shown++;
    if (!(s_aoP.m && s_aoGpuOk && s_aoGpuTab == ao_tab_key())) {
        s_aoK = 0.f; s_aoKc = 0.f;
        if (s_aoWasOn) { s_aoWasOn = 0; std::fprintf(stderr, "aobake: the baked map is off%c", 10); }
        return;
    }
    if (!world) return;
    if (shown <= 2) s_aoK = s_aoKc = 1.f;                              /* there with the first picture of the room */
    s_aoK += (float)(dt / 0.5);
    if (s_aoK > 1.f) s_aoK = 1.f;
    if (s_aoK >= 0.999f) { s_aoKc += (float)(dt / 0.3); if (s_aoKc > 1.f) s_aoKc = 1.f; } else s_aoKc = 0.f;   /* the contact comes after it */
    float rk = (s_pp[PP_RADIUS] - AO_R0) / (AO_R1 - AO_R0);
    if (rk < 0.f) rk = 0.f;
    if (rk > 1.f) rk = 1.f;
    s_shUboMap[285] = s_aoK;
    s_shUboMap[286] = s_pp[PP_STRENGTH] * ao_bake_k();
    s_shUboMap[287] = rk;
    if (s_aoWasOn != s_aoP.room + 1) {
        s_aoWasOn = s_aoP.room + 1;
        std::fprintf(stderr, "aobake: ST%03X - the baked map is on in frame %d of the room (strength %.2f, radius share %.2f)%c", (unsigned)s_aoP.room, shown, s_shUboMap[286], rk, 10);
    }
}
