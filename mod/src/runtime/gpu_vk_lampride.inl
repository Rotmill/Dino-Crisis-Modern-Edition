/* gpu_vk_lampride.inl - part of gpu_vk_raster.cpp (after the code of 23.12.2026: s_lmMv, lm_mover, lm_patch_lum).
 * ===== 25.12.2026: THE LAMPS OF THE ROOM RIDE WITH WHAT THEY HANG ON ================================================================================================
 * The player, of the lifts whose walls run past while the cabin stands (said to the studio's session): "I want that in such scenes, where the scenery goes and you stand, the lamps ride with this
 * scenery ... because lamps are drawn on it, and the real lamps, the ones I placed ... and respawn there"; "maybe you simply make the lift a dynamic object? That is, bake no light on the lifts
 * themselves, but count them as dynamic objects". The law is one with the studio - dc_lampride.h, the same file (its S193, S194). What was here since 23.12 (dc_lmst_ride_make): a lamp belonged to
 * a piece by the piece's box (the spots over the platform of ST60F rode away with the walls), its light on what stands stayed as baked, nothing of it in ST611 and ST612.
 * And of when it is known (the player, 25.12): "let all of this be learned when the game starts ... the data of the rooms, of the light, the maps, the meshes is read once, everything is ready ... then
 * it is simply put in ... no detecting in real time, no guessing what this room is and what is set up in it. All the settings are in the data of the rooms already". So:
 * THE START OF THE GAME (lr_cat_run, a thread, once for every room that has a light map of the studio) - from the files alone: which pieces the script of the room sends on their way and where it makes
 *   each of them (pt_renderer.c dc_room_script_made), the places of every group in the light map by its polygons (lr_places), the versions of a section, the place each polygon is brightest at, which
 *   piece each lamp of the lights file hangs on (dc_lamp_piece). A room where nothing rides has an empty record and costs nothing. A file changed since (the studio saved it) - that room is read again.
 * A TICK (dc_lampride_tick, once a walk of the room, by the table of its sections): only where those pieces are now - so where their lamps are and how lit (lr_lamps, dc_lamp_ring);
 *   - such a piece carries the light it was baked with while lamps are with it, else it is lit live all the way (dc_lampride_piece: the numbers of its polygons for this pass);
 *   - what stands keeps the light of the map times what the lamps give there now over what they give at home (dc_raster.frag rlFollow; lmmv[0].z - some lamp is not at home);
 *   - in the frames between two ticks the lamps go their share of the way, as the pieces do (lr_between).
 * A PIECE MADE ANEW (the studio's S195, dc_lamp_anew; ST60F on the way down to B3: half way the script takes the white walls and the platform away and puts the same ones painted yellow at their
 *   places; the player: "the light goes out half way and stays off, though they go on ... how do I turn it back on?"): which group is which made anew, and whose light its polygons take where the map
 *   has none of theirs, is known from the start (LrGroup::anew, lr_lend); in a tick a lamp hangs on the one of the two that is in the room (lr_hang).
 * THE LIGHT PAINTED ON THE WALL (the studio's S197; the player: "pin these lamps to the polygons with this very texture I marked as emissive ... let them move with these lamps"): a polygon an emissive
 *   area of the room glows on comes before the wall beside it (dc_relight_file_glow, from the files, at the start). And a version of a section takes the lamps only while it is seen: the script shows it and
 *   no other version is painted over all of it (dc_room_slot_covered; ST60F, the lift to 2F: the spare wall with the gates stands at the floor behind the walls that go by and took the lamps of two of
 *   them: "at the very start the lamps of the first two sections stick to the floor"). DC_LAMP_GLOW=0, DC_LAMP_SEEN=0 - as before
 * The picture of a tick is drawn by the table of the walk before (the "hist" of the walk), so two ticks are kept: [0] - the one in the picture, [1] - the one the game has now.
 * DC_LAMP_RIDE=0 - as on 23.12. DC_LAMP_RIDE_LOG=1 - what each lamp hangs on and a line a tick of a ride for the check against the studio's lists (2 - every tick) */
#include "dc_lampride.h"
enum { LR_SLOTS = 36, LR_PLACES = 8, LR_BODY = 1000000, LR_WAY = 90, LR_LAMPS = 32 };
static const float LR_HOME = 8.f;                      /* at its place */
/* ---- what is known of a room before it is entered */
struct LrCopy { int g = -1, turned = 0, n = 0, lit = 0, ord = LR_BODY; float at[3] = {}, M[9] = { 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f }, lo[3] = {}, hi[3] = {}; };   /* a group at a place of the map (lit - its polygons that were baked; none - a later version of the room), its box from that place, its number by the script */
struct LrAnew { int g = -1, to[LR_PLACES] = {}; };                                          /* the group made anew of this one: its place for each place of this one */
struct LrGroup {
    uint32_t gp = 0, tri = 0, quad = 0; int nt = 0, nq = 0, big = 0, rides = 0, nc = 0, ring = 0, best = -1; float lo[3] = {}, hi[3] = {};      /* ring - at how many places of the first version it is, unturned */
    int cp[LR_PLACES] = {}; std::vector<uint32_t> id; std::vector<uint8_t> top; std::vector<int> vers;   /* id: a polygon's number at each place; top: the place it is brightest at */
    std::vector<LrAnew> anew; int dark = 0, lent = 0;      /* dark: a bit for each place the map has no light of (a later version of the room); lent: such a place, or the light is another group's - asked for at rest too */
};
struct LrMade { int k = 0, g = -1, c = -1; float at[3] = {}; };                              /* a CREATE of the script: the entry of the table, the group, its place in the map */
struct LrBulb { float c[3] = {}, half = 0.f, dist = -1.f; int own = -1, key = 0, rule = -1, over = 0; };                    /* a lamp of the lights file: the place it hangs on (-1 - it stays) */
struct LrRoom {
    int room = 0, rides = 0, glow = 0; long long mt[2] = { -1, -1 }, sz[2] = { -1, -1 }; unsigned long long dat = 0;      /* the files it was read from: the map, the lights; the room's own (0 - the disc's) */
    std::vector<LrGroup> g; std::vector<LrCopy> c; std::vector<LrMade> made; std::vector<LrBulb> b;
};
/* ---- what it is in now */
struct LrSec { uint32_t gp = 0, made_n = 0; int g = -1, on = 0, shown = 0, big = 0, copy = -1, made = -1, way = 0, jumped = 0, fade = DC_LAMP_FADE; float p[3] = {}, lamp[3] = {}; };
struct LrLamp { float d[3] = {}, lit = 1.f; int in = 2; };                                    /* in: 2 - lit, 1 - its piece is there but not drawn, 0 - its piece is gone */
struct LrMarks { uint8_t slot[LR_SLOTS] = {}; int n = 0; uint32_t gp[128] = {}; int16_t at[128][3] = {}; };   /* what the walk drew */
struct LrGo { long moved = -1000000; DcLampSec ring[LR_SLOTS] = {}; };
static struct {
    const LrRoom* R = nullptr; const StLm* S = nullptr; long long mt = 0; uint32_t sc = 0; int room = -1, loads = -1, on = 0, was = 0, nl = 0, cut = 0, camOk = 0, marks = 0, vote[2] = {}, w = 0, btw = 0;
    unsigned lh = 0; long t = 0, pass = -1; float her[2][3] = {}, eye[3] = {}, fw[3] = {};
    std::vector<LrGo> go; float lc[LR_LAMPS][3] = {}; int over[LR_LAMPS] = {}, own[LR_LAMPS] = {}, hang[2][LR_LAMPS] = {};      /* own - by the file, hang - in the tick (the piece made anew) */
    LrSec s[2][LR_SLOTS]; LrLamp l[2][LR_LAMPS]; float step[LR_LAMPS][3] = {}; float bw[LR_LAMPS][4] = {}; LrMarks mk[2];
} s_lr;
static float s_lrBase[LR_LAMPS * 4];                    /* the lamps of the block as the tick in the picture has them */
extern "C" { unsigned g_dc_sec_made[36]; int16_t g_dc_sec_made_at[36][3]; int g_dc_sec_made_ld[36]; }      /* pt_renderer.c lr_made_note: how many times the script made a section in the slot, the place of the last one, the number of the loaded save it was after */
extern "C" {      /* pt_renderer.c, dc_mods.c */
typedef struct { uint32_t gp, pc; int16_t at[3]; uint8_t slot, cam; } DcRoomMade;
typedef struct { float c[3], ax[3], half; int key; unsigned gp; int at[3]; float size; } DcFileLamp;
int dc_room_script_made(const uint8_t* m, int room, DcRoomMade* out, int cap, uint8_t* moved);
int dc_relight_room_files(int room, char* lights, char* map, int cap);
int dc_relight_file_lamps(const char* path, DcFileLamp* out, int cap);
int dc_relight_file_glow(const char* path, const uint8_t* ram, const uint32_t* rec, const uint8_t* nv, int n, uint8_t* glow);
int dc_room_slot_covered(int k);
int dc_mods_room_codes(int* out, int cap);
void* dc_mods_iso_own(void);
unsigned long long dc_mods_room_stamp(int room);
uint32_t dc_mods_room_block(void* iso, int room, uint8_t* out);
void iso_close(void* handle);
}
static int lr_env(void) {
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("DC_LAMP_RIDE"); v = (e && *e == '0') ? 0 : 1;
        std::fprintf(stderr, "lamp ride: a lamp of the room's lights file belongs to the piece of the room whose polygons it stands nearest to and rides with it (a lift's walls, a tram, a boat), what stands "
                     "is lit by the lamps that go past: %s (DC_LAMP_RIDE=0 - by the piece's box, as on 23.12)%c", v ? "on" : "off", 10);
    }
    return v && lm_ride_env();
}
extern "C" int dc_lampride_on(void) { return lr_env(); }
extern "C" int dc_lampride_active(void) { return s_lr.S && s_lr.on; }
extern "C" int dc_lamp_out(int b) { return s_lr.S && s_lr.on && b >= 0 && b < s_lr.nl && s_lr.l[0][b].in == 0 && s_lr.l[0][b].lit <= 0.f && s_lr.hang[0][b] < 0; }      /* 26.12.2026: the lamp b of the map's row is out by the story */
/* 29.12.2026, night (his slot 20, ST600, Characters: "the light is on, but it should be out really"). In Characters the highlights of the materials, the haze and the shadows go by the table of lamps, where his lamps stand among the game's: a lamp the story
 * has put out burned there on. Now it is found by its place: dc_lamp_out_bits - which are out (0 - none), dc_lamp_out_at - the one that stands at p. DC_LAMP_OUT_TABLE=0 - as before */
static unsigned lr_out_bits(void); static int lr_out_at(const float* p);
extern "C" unsigned dc_lamp_out_bits(void) { return lr_out_bits(); }
extern "C" int dc_lamp_out_at(const float* p) { return lr_out_at(p); }
static int lr_seen_env(void) { static int v = -1; if (v < 0) { const char* e = getenv("DC_LAMP_SEEN"); v = (e && *e == '0') ? 0 : 1; } return v; }
static int lr_log(void) { static int v = -1; if (v < 0) { const char* e = getenv("DC_LAMP_RIDE_LOG"); v = e ? atoi(e) : 0; } return v; }
static inline uint32_t lr_u32(const uint8_t* r, uint32_t a) { uint32_t v; memcpy(&v, r + a, 4); return v; }
static inline int lr_s16(const uint8_t* r, uint32_t a) { int16_t v; memcpy(&v, r + a, 2); return v; }
static inline int lr_u16(const uint8_t* r, uint32_t a) { uint16_t v; memcpy(&v, r + a, 2); return v; }
static inline float lr_far(const float* a, const float* b) { return std::max(fabsf(a[0] - b[0]), std::max(fabsf(a[1] - b[1]), fabsf(a[2] - b[2]))); }
/* ===== 26.12.2026 (his slot 24, ST600: "there is a trigger, the generator is on or off. When it is off the lamp round the generator, the greenish one, naturally must not burn, and the two lamps at the passages must not burn either"): A LAMP THE
 * STORY SWITCHES. A lamp whose body (its radius and DC_LAMP_GAP) touches a glow - an additive see-through halo of the game or a polygon of an emissive area of the room - burns while any of the pieces with that glow is in the room. A piece no
 * shot of the room shows at the current flags of the story (dc_room_state_shows - the rule the room itself is put together by) takes the lamp with it: what stands keeps the light of the map less the part of that lamp (dc_raster.frag rlOut), the
 * characters, their shadows, the highlights and the haze go without it. Which glows a lamp has is found once for the room, from its files, on entering it. Over all the rooms it is ST600 and the far half of ST609 (WORK_2026-12-26_RUNCAM
 * tools lampsw.py). DC_LAMP_SWITCH=0 - as before */
extern "C" { int dc_room_body_looks(uint32_t* gp, int cap); int dc_room_piece_now(uint32_t gp); void dc_piece_axes(int rx, int ry, int rz, float* M); }
static struct { int room = -1, loads = -1, nl = 0, any = 0, said = -1, look = 0; long long mt = -1, sz = -1; long pass = -1; float c[LR_LAMPS][3] = {}, half[LR_LAMPS] = {}; int ng[LR_LAMPS] = {}; uint32_t gp[LR_LAMPS][4] = {}; uint8_t out[2][LR_LAMPS] = {}; } s_lsw;
static unsigned lr_out_bits(void) {
    static int on = -1; if (on < 0) { const char* e = getenv("DC_LAMP_OUT_TABLE"); on = (e && *e == '0') ? 0 : 1; }
    unsigned h = 0; if (on && s_lsw.any) for (int b = 0; b < s_lsw.nl; b++) if (s_lsw.out[0][b]) h = (h ^ (unsigned)(b + 1)) * 16777619u;
    return h;
}
static int lr_out_at(const float* p) {
    if (!lr_out_bits()) return 0;
    for (int b = 0; b < s_lsw.nl; b++) if (s_lsw.out[0][b] && fabsf(s_lsw.c[b][0] - p[0]) < 1.5f && fabsf(s_lsw.c[b][1] - p[1]) < 1.5f && fabsf(s_lsw.c[b][2] - p[2]) < 1.5f) return 1;
    return 0;
}
static int s_lrSwi[LR_LAMPS];                          /* the lamp of the map's row -> of s_lsw, -1 - none */
static const LrRoom s_lrNone;                          /* a room nothing rides in */
static void lr_switch_make(const uint8_t* ram, int room) {      /* the glows at each lamp */
    char lp[600], mp[600]; s_lsw.nl = 0; for (int& x : s_lsw.ng) x = 0; memset(s_lsw.out, 0, sizeof s_lsw.out);
    if (!dc_relight_room_files(room, lp, mp, (int)sizeof lp)) return;
    static DcFileLamp L[256]; const int nl = std::min(dc_relight_file_lamps(lp, L, 256), (int)LR_LAMPS); if (nl <= 0) return;
    static DcRoomMade M[528]; uint8_t moved[64]; int nm = dc_room_script_made(ram, room, M, 512, moved); uint32_t bl[16];
    s_lsw.look = dc_room_body_looks(bl, 16); for (int i = 0; i < s_lsw.look; i++) { DcRoomMade& q = M[nm++]; memset(&q, 0, sizeof q); q.gp = bl[i]; }      /* 29.12.2026: and the pieces of the studio's body the story takes away (pc 0 - at the room's zero) */
    std::vector<uint32_t> rec; std::vector<uint8_t> nv, glow; std::vector<int> own;
    for (int i = 0; i < nm; i++) {
        const uint32_t gp = M[i].gp; int had = 0; if (gp < 0x100000u || gp + 12u > 0x200000u) continue;
        for (int j = 0; j < i && !had; j++) had = M[j].gp == gp && !memcmp(M[j].at, M[i].at, sizeof M[i].at) && !memcmp(ram + M[j].pc + 18u, ram + M[i].pc + 18u, 6);
        if (had) continue;
        const uint32_t t = lr_u32(ram, gp) & 0x1FFFFFu, q = lr_u32(ram, gp + 4u) & 0x1FFFFFu; const int nt = lr_u16(ram, gp + 8u), nq = lr_u16(ram, gp + 10u);
        if (nt + nq < 1 || nt + nq > 8000 || (nt && (t < 0x100000u || t + (uint32_t)nt * 40u > 0x200000u)) || (nq && (q < 0x100000u || q + (uint32_t)nq * 52u > 0x200000u))) continue;
        for (int k = 0; k < nt + nq; k++) { rec.push_back(k < nt ? t + (uint32_t)k * 40u : q + (uint32_t)(k - nt) * 52u); nv.push_back(k < nt ? 3 : 4); own.push_back(i); }
    }
    glow.assign(rec.size() + 1u, (uint8_t)0); if (!rec.empty()) dc_relight_file_glow(lp, ram, rec.data(), nv.data(), (int)rec.size(), glow.data());
    s_lsw.nl = nl;
    for (int b = 0; b < nl; b++) { memcpy(s_lsw.c[b], L[b].c, sizeof L[b].c); s_lsw.half[b] = L[b].half; }
    for (size_t i = 0; i < rec.size(); i++) {
        const int q = nv[i] == 4; const uint32_t a = rec[i]; const int abr = (lr_u16(ram, a + (q ? 32u : 24u)) >> 5) & 3;
        if (!glow[i] && !((ram[a + (q ? 39u : 31u)] & 2) && (abr == 1 || abr == 3))) continue;      /* not a glow */
        const DcRoomMade& m = M[own[i]]; float A[9]; dc_piece_axes(m.pc ? lr_s16(ram, m.pc + 18u) : 0, m.pc ? lr_s16(ram, m.pc + 20u) : 0, m.pc ? lr_s16(ram, m.pc + 22u) : 0, A);
        DcLampPoly P; P.nv = nv[i]; P.piece = own[i]; P.rides = 0; P.copies = 1; P.glow = 1; static const int kStrip[4] = { 0, 1, 3, 2 };
        for (int e = 0; e < 4; e++) {
            const uint32_t v = a + 8u * (uint32_t)(q ? kStrip[e] : std::min(e, 2)); const float x[3] = { (float)lr_s16(ram, v), (float)lr_s16(ram, v + 2u), (float)lr_s16(ram, v + 4u) };
            for (int u = 0; u < 3; u++) P.v[e][u] = A[u * 3] * x[0] + A[u * 3 + 1] * x[1] + A[u * 3 + 2] * x[2] + (float)m.at[u];
        }
        for (int b = 0; b < nl; b++) {
            const float lim = L[b].size + DC_LAMP_GAP; float pts[DC_LAMP_PTS][3]; const int np = dc_lamp_points(L[b].c, L[b].ax, L[b].half, pts); int hit = 0;
            for (int j = 0; j < np && !hit; j++) hit = dc_lamp_poly_d(pts[j], &P, lim) <= lim;
            if (!hit) continue;
            int had = 0; for (int g = 0; g < std::min(s_lsw.ng[b], 4) && !had; g++) had = s_lsw.gp[b][g] == m.gp;
            if (had) continue;
            if (s_lsw.ng[b] < 4) s_lsw.gp[b][s_lsw.ng[b]] = m.gp;
            s_lsw.ng[b]++;                                 /* more than four - burns always */
        }
    }
}
/* once a walk: which lamps are out in the tick of the picture [0] and in the one the game has now [1] */
extern "C" int dc_lamp_glow_of(int room, unsigned gp) {      /* 26.12.2026: a lamp of the room stands at this piece; -1 - the lamps of the room are not known */
    if (!s_lsw.nl || s_lsw.room != room || s_lsw.mt == -2) return -1;      /* -2: lr_switch_unlit */
    for (int b = 0; b < s_lsw.nl; b++) for (int g = 0; g < std::min(s_lsw.ng[b], 4); g++) if (s_lsw.gp[b][g] == gp) return 1;
    return 0;
}
/* 29.12.2026: a lamp stands at this piece and is out by the story now: every piece with its glow is away. The model of the room and the walk let the piece go with it (pt_renderer.c). DC_LAMP_SWITCH_PIECE=0 - the piece as before */
extern "C" int dc_lamp_piece_out(int room, unsigned gp) {
    static int on = -1; if (on < 0) { const char* e = getenv("DC_LAMP_SWITCH_PIECE"); on = (e && *e == '0') ? 0 : 1; }
    if (!on || !s_lsw.nl || s_lsw.room != room) return 0;
    for (int b = 0; b < s_lsw.nl; b++) {
        int mine = 0, off = s_lsw.ng[b] > 0 && s_lsw.ng[b] <= 4; if (!off) continue;
        for (int g = 0; g < s_lsw.ng[b] && !mine; g++) mine = s_lsw.gp[b][g] == gp;
        for (int g = 0; g < s_lsw.ng[b] && mine && off; g++) off = !dc_room_piece_now(s_lsw.gp[b][g]);
        if (mine && off) return 1;
    }
    return 0;
}
static int lr_switch_env(void);
/* 29.12.2026: the game's own light is in the picture (Lighting: Original, Shadows Only) - no lamp of the room burns there, but the pieces they stand at are the same, for dc_lamp_piece_out */
static void lr_switch_unlit(const uint8_t* ram, int room, int loads) {
    uint32_t bl[16]; if (!lr_switch_env() || (room == s_lsw.room && s_lsw.mt == -2 && loads == s_lsw.loads && s_lsw.look == dc_room_body_looks(bl, 16))) return;
    s_lsw.room = room; s_lsw.mt = s_lsw.sz = -2; s_lsw.loads = loads; s_lsw.said = -1; s_lsw.pass = -1; s_lsw.any = 0;
    try { lr_switch_make(ram, room); } catch (...) { s_lsw.nl = 0; }
}
static int lr_switch_env(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_LAMP_SWITCH"); on = (e && *e == '0') ? 0 : 1;
                  std::fprintf(stderr, "lamp switch: a lamp that stands at a glow of a piece goes out while the story has put the piece away: %s (DC_LAMP_SWITCH=0 - it burns in the light map, as before)%c", on ? "on" : "off", 10); }
    return on;
}
static void lr_switch(const uint8_t* ram, const StLm* S, int room, int loads, long pass) {
    if (!lr_switch_env()) { s_lsw.any = 0; return; }
    uint32_t bl[16]; if (room != s_lsw.room || S->mt != s_lsw.mt || S->sz != s_lsw.sz || loads != s_lsw.loads || s_lsw.look != dc_room_body_looks(bl, 16)) {
        LARGE_INTEGER a, b, f; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
        s_lsw.room = room; s_lsw.mt = S->mt; s_lsw.sz = S->sz; s_lsw.loads = loads; s_lsw.said = -1; s_lsw.pass = -1; s_lsw.any = 0;
        try { lr_switch_make(ram, room); } catch (...) { s_lsw.nl = 0; }
        QueryPerformanceCounter(&b); int n = 0; for (int i = 0; i < s_lsw.nl; i++) n += s_lsw.ng[i] > 0;
        if (n) std::fprintf(stderr, "lamp switch: ST%03X - %d of its %d lamps stand at a glow (%.1f ms)%c", (unsigned)room, n, s_lsw.nl, (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart, 10);
    }
    if (pass == s_lsw.pass || !s_lsw.nl) return;
    const int first = s_lsw.pass < 0; s_lsw.pass = pass; memcpy(s_lsw.out[0], s_lsw.out[1], sizeof s_lsw.out[0]); int any = 0, now = 0;
    for (int b = 0; b < s_lsw.nl; b++) {
        int off = s_lsw.ng[b] > 0 && s_lsw.ng[b] <= 4;
        for (int g = 0; g < s_lsw.ng[b] && off; g++) off = !dc_room_piece_now(s_lsw.gp[b][g]);
        s_lsw.out[1][b] = (uint8_t)off; if (first) s_lsw.out[0][b] = (uint8_t)off; now += off; any |= off | s_lsw.out[0][b];
    }
    s_lsw.any = any;
    if (now != s_lsw.said) { s_lsw.said = now;
        char w[400]; int n = 0; w[0] = 0; for (int b = 0; b < s_lsw.nl && n < 340; b++) if (s_lsw.out[1][b]) n += snprintf(w + n, sizeof w - (size_t)n, " %d:%06X", b, (unsigned)s_lsw.gp[b][0]);
        std::fprintf(stderr, "lamp switch: ST%03X - %d lamp(s) out by the story%s%s (DC_LAMP_SWITCH=0 - as before)%c", (unsigned)room, now, now ? ":" : "", w, 10); }
}
/* ==== THE START OF THE GAME: ram - a memory with the room's block alone at its place */
static void lr_corner(const uint8_t* ram, const LrGroup& G, int i, int q, float* m) {
    const uint32_t a = (i < G.nt ? G.tri + (uint32_t)i * 40u : G.quad + (uint32_t)(i - G.nt) * 52u) + (uint32_t)q * 8u;
    for (int u = 0; u < 3; u++) m[u] = (float)lr_s16(ram, a + (uint32_t)u * 2u);
}
/* the axes of the corner a of a b c: b - a, its normal, the third - the columns of o; its area */
static float lr_axes(const float* a, const float* b, const float* c, double o[9]) {
    double x[3], y[3], z[3], lx = 0.0, lz = 0.0;
    for (int u = 0; u < 3; u++) { x[u] = (double)b[u] - a[u]; y[u] = (double)c[u] - a[u]; lx += x[u] * x[u]; }
    z[0] = x[1] * y[2] - x[2] * y[1]; z[1] = x[2] * y[0] - x[0] * y[2]; z[2] = x[0] * y[1] - x[1] * y[0];
    for (int u = 0; u < 3; u++) lz += z[u] * z[u];
    lx = sqrt(lx); lz = sqrt(lz); if (lx < 1.0 || lz < 1.0) return 0.f;
    for (int u = 0; u < 3; u++) { x[u] /= lx; z[u] /= lz; }
    y[0] = z[1] * x[2] - z[2] * x[1]; y[1] = z[2] * x[0] - z[0] * x[2]; y[2] = z[0] * x[1] - z[1] * x[0];
    for (int u = 0; u < 3; u++) { o[u * 3] = x[u]; o[u * 3 + 1] = y[u]; o[u * 3 + 2] = z[u]; }
    return (float)lz;
}
static void lr_put(const float* M, const float* at, const float* m, float* r) { for (int u = 0; u < 3; u++) r[u] = M[u * 3] * m[0] + M[u * 3 + 1] * m[1] + M[u * 3 + 2] * m[2] + at[u]; }
/* the places of the group in the light map: by the polygons it has there (the record of each in the memory, its corners in the room). First as it stands without a turn, what is left - by the turn its
 * widest polygon has there */
static void lr_places(LrRoom& R, const StLm* S, std::vector<int>& piece, const uint8_t* ram, int gi) {
    LrGroup& G = R.g[(size_t)gi]; const int n = G.nt + G.nq;
    struct Hit { uint32_t id; int i, c; }; std::vector<Hit> H; std::vector<LrCopy> C;
    for (int i = 0; i < n; i++) {
        const uint32_t rec = (i < G.nt ? G.tri + (uint32_t)i * 40u : G.quad + (uint32_t)(i - G.nt) * 52u) & 0x1FFFFFu; const int nv = i < G.nt ? 3 : 4;
        auto r = S->byRec.equal_range(rec);
        for (auto it = r.first; it != r.second; ++it) if (it->second - 1u < S->tot && S->nv[it->second - 1u] == nv) H.push_back({ it->second, i, -1 });
    }
    if (H.empty()) return;
    auto take = [&](Hit& h, const float* M, float tol) {   /* a polygon of a place already found, else (M) a new one */
        const float* v = &S->v12[(size_t)(h.id - 1u) * 12u]; float m[3][3], r[3];
        for (int q = 0; q < 3; q++) lr_corner(ram, G, h.i, q, m[q]);
        for (int c = 0; c < (int)C.size(); c++) {
            int ok = 1;
            for (int q = 0; q < 3 && ok; q++) { lr_put(C[(size_t)c].M, C[(size_t)c].at, m[q], r); if (lr_far(r, v + q * 3) > tol) ok = 0; }
            if (ok) { h.c = c; C[(size_t)c].n++; return; }
        }
        if (!M || C.size() >= LR_PLACES) return;
        LrCopy N; N.g = gi; memcpy(N.M, M, sizeof N.M);
        lr_put(M, N.at, m[0], r); for (int u = 0; u < 3; u++) N.at[u] = roundf(v[u] - r[u]);
        for (int q = 0; q < 3; q++) { lr_put(M, N.at, m[q], r); if (lr_far(r, v + q * 3) > tol) return; }
        N.n = 1; h.c = (int)C.size(); C.push_back(N);
    };
    static const float I9[9] = { 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };
    for (Hit& h : H) take(h, I9, 6.f);
    for (int again = 0; again < LR_PLACES; again++) {      /* turned: the widest polygon left */
        int left = 0, bi = -1; float ba = 0.f; double A[9], B[9];
        for (size_t k = 0; k < H.size(); k++) if (H[k].c < 0) {
            left++; float m[3][3]; for (int q = 0; q < 3; q++) lr_corner(ram, G, H[k].i, q, m[q]);
            const float a = lr_axes(m[0], m[1], m[2], A); if (a > ba) { ba = a; bi = (int)k; }
        }
        if (left < 2 || bi < 0 || C.size() >= LR_PLACES) break;
        float m[3][3], M[9]; for (int q = 0; q < 3; q++) lr_corner(ram, G, H[(size_t)bi].i, q, m[q]);
        const float* v = &S->v12[(size_t)(H[(size_t)bi].id - 1u) * 12u];
        if (!(lr_axes(m[0], m[1], m[2], A) > 0.f) || !(lr_axes(v, v + 3, v + 6, B) > 0.f)) break;
        for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) M[r * 3 + c] = (float)(B[r * 3] * A[c * 3] + B[r * 3 + 1] * A[c * 3 + 1] + B[r * 3 + 2] * A[c * 3 + 2]);
        const size_t was = C.size(); take(H[(size_t)bi], M, 8.f);
        if (C.size() == was) break;
        C.back().turned = 1; for (Hit& h : H) if (h.c < 0) take(h, nullptr, 8.f);
    }
    for (int c = 0; c < (int)C.size() && G.nc < LR_PLACES; c++) {
        LrCopy& N = C[(size_t)c]; const int ci = (int)R.c.size(); int first = 1;
        for (const Hit& h : H) if (h.c == c) {
            const float* v = &S->v12[(size_t)(h.id - 1u) * 12u]; piece[(size_t)h.id - 1u] = ci; const size_t to = (size_t)(h.id >> 8) * LM_TW * 4u + (size_t)(h.id & 255u) * 16u; N.lit += S->live[h.id - 1u] || (to + 16u <= S->T.size() && S->T[to + 3u] > 0.5f);
            for (int q = 0; q < 4; q++) for (int u = 0; u < 3; u++) { const float x = v[q * 3 + u] - N.at[u]; if (first || x < N.lo[u]) N.lo[u] = x; if (first || x > N.hi[u]) N.hi[u] = x; if (u == 2) first = 0; }
        }
        R.c.push_back(N); G.cp[G.nc++] = ci;
    }
    G.id.assign((size_t)n * (size_t)G.nc, 0u);
    for (const Hit& h : H) if (h.c >= 0 && h.c < G.nc) G.id[(size_t)h.c * (size_t)n + (size_t)h.i] = h.id;
}
/* a group of the room by its record in the memory, -1 - not one */
static int lr_group(LrRoom& R, const uint8_t* ram, uint32_t gp) {
    for (size_t i = 0; i < R.g.size(); i++) if (R.g[i].gp == gp) return (int)i;
    if (gp < 0x100000u || gp + 12u > 0x200000u || R.g.size() >= 256u) return -1;
    LrGroup G; G.gp = gp; G.tri = lr_u32(ram, gp) & 0x1FFFFFu; G.quad = lr_u32(ram, gp + 4u) & 0x1FFFFFu; G.nt = lr_u16(ram, gp + 8u); G.nq = lr_u16(ram, gp + 10u);
    const int n = G.nt + G.nq;
    if (n < 1 || n > 8000 || (G.nt && (G.tri < 0x100000u || G.tri + (uint32_t)G.nt * 40u > 0x200000u)) || (G.nq && (G.quad < 0x100000u || G.quad + (uint32_t)G.nq * 52u > 0x200000u))) return -1;
    for (int i = 0; i < n; i++) for (int q = 0; q < (i < G.nt ? 3 : 4); q++) {
        float m[3]; lr_corner(ram, G, i, q, m);
        for (int u = 0; u < 3; u++) { if ((!i && !q) || m[u] < G.lo[u]) G.lo[u] = m[u]; if ((!i && !q) || m[u] > G.hi[u]) G.hi[u] = m[u]; }
    }
    G.big = n >= 8 && G.hi[0] - G.lo[0] >= 2000.f && G.hi[1] - G.lo[1] >= 1500.f && G.hi[2] - G.lo[2] >= 2000.f;      /* else a door, a crate, a thing */
    R.g.push_back(std::move(G)); return (int)R.g.size() - 1;
}
static int lr_at_place(const LrRoom& R, const LrGroup& G, const float* p, float tol) { int h = -1; for (int j = 0; j < G.nc; j++) if (lr_far(R.c[(size_t)G.cp[j]].at, p) < tol) h = G.cp[j]; return h; }
/* a group with no light of its own anywhere in the map (the yellow platform): each of its polygons has the light of the polygon of the former piece at the same corners, turned the same way */
static void lr_lend(LrRoom& R, const StLm* S, const LrGroup& A, LrGroup& B, const LrAnew& N, const uint8_t* ram) {
    const int na = A.nt + A.nq, nb = B.nt + B.nq; std::vector<int> at((size_t)nb, -1);
    for (int i = 0; i < nb; i++) {
        const int nv = i < B.nt ? 3 : 4; float m[4][3]; double o[9]; for (int q = 0; q < nv; q++) lr_corner(ram, B, i, q, m[q]);
        if (!(lr_axes(m[0], m[1], m[2], o) > 0.f)) continue;
        for (int k = i < B.nt ? 0 : A.nt; k < (i < B.nt ? A.nt : na) && at[(size_t)i] < 0; k++) {
            float w[4][3]; double p[9]; int same = 1; for (int q = 0; q < nv; q++) lr_corner(ram, A, k, q, w[q]);
            for (int q = 0; q < nv && same; q++) { int hit = 0; for (int e = 0; e < nv && !hit; e++) hit = lr_far(m[q], w[e]) <= (float)DC_LAMP_HOME; same = hit; }
            if (same && lr_axes(w[0], w[1], w[2], p) > 0.f && o[2] * p[2] + o[5] * p[5] + o[8] * p[8] > 0.0) at[(size_t)i] = k;
        }
    }
    for (int j = 0; j < A.nc; j++) {
        const int b = N.to[j]; int lit = 0;
        for (int i = 0; i < nb; i++) {
            const uint32_t id = at[(size_t)i] >= 0 ? A.id[(size_t)j * na + (size_t)at[(size_t)i]] : 0u; const size_t t = (size_t)(id >> 8) * LM_TW * 4u + (size_t)(id & 255u) * 16u;
            if (id && t + 16u <= S->T.size() && S->T[t + 3u] > 0.5f) { B.id[(size_t)b * nb + (size_t)i] = id; lit++; }
        }
        R.c[(size_t)B.cp[b]].lit = lit; if (lit) B.lent = 1;
    }
}
/* which group is which one made anew: as many places, each of them the other's, the same box and turn */
static void lr_anew(LrRoom& R, const StLm* S, const uint8_t* ram) {
    for (size_t a = 0; a < R.g.size(); a++) for (size_t b = 0; b < R.g.size(); b++) {
        LrGroup &A = R.g[a], &B = R.g[b]; if (a == b || !A.nc || A.nc != B.nc) continue;
        int pa[LR_PLACES][3], pb[LR_PLACES][3], turn = 1; float ba[6], bb[6]; LrAnew N; N.g = (int)b;
        for (int j = 0; j < A.nc; j++) for (int u = 0; u < 3; u++) { pa[j][u] = (int)R.c[(size_t)A.cp[j]].at[u]; pb[j][u] = (int)R.c[(size_t)B.cp[j]].at[u]; }
        for (int u = 0; u < 3; u++) { ba[u] = A.lo[u]; ba[u + 3] = A.hi[u]; bb[u] = B.lo[u]; bb[u + 3] = B.hi[u]; }
        if (!dc_lamp_anew(pa, ba, pb, bb, A.nc, N.to)) continue;
        for (int j = 0; j < A.nc && turn; j++) for (int q = 0; q < 9; q++) if (fabsf(R.c[(size_t)A.cp[j]].M[q] - R.c[(size_t)B.cp[N.to[j]]].M[q]) > 0.004f) turn = 0;
        if (turn) A.anew.push_back(N);
    }
    for (LrGroup& A : R.g) for (const LrAnew& N : A.anew) {
        LrGroup& B = R.g[(size_t)N.g]; int la = 0, lb = 0; for (int j = 0; j < A.nc; j++) { la += R.c[(size_t)A.cp[j]].lit; lb += R.c[(size_t)B.cp[j]].lit; }
        if (la && !lb) lr_lend(R, S, A, B, N, ram);
    }
    for (LrGroup& G : R.g) {
        const int n = G.nt + G.nq; int any = 0;
        for (int j = 0; j < G.nc; j++) { int all = 0; for (int i = 0; i < n; i++) all += G.id[(size_t)j * n + (size_t)i] != 0u; if (R.c[(size_t)G.cp[j]].lit * 2 < all) G.dark |= 1 << j; else any = 1; }
        if (!any) G.dark = 0; else if (G.dark) G.lent = 1;
    }
}
/* the versions of the sections, the light of each riding piece at its places, what each lamp of the file hangs on */
static void lr_bind(LrRoom& R, const StLm* S, const std::vector<int>& piece, const DcFileLamp* L, int nl, const std::vector<uint8_t>& glow) {
    for (LrGroup& G : R.g) for (int j = 0; j < G.nc; j++) G.ring += !R.c[(size_t)G.cp[j]].turned && R.c[(size_t)G.cp[j]].lit > 0;
    { std::vector<int> was; for (const LrGroup& G : R.g) was.push_back(G.ring); for (size_t a = 0; a < R.g.size(); a++) for (const LrAnew& N : R.g[a].anew) R.g[(size_t)N.g].ring = std::max(R.g[(size_t)N.g].ring, was[a]); }      /* a ring made anew is a ring */
    for (size_t a = 0; a < R.g.size(); a++) {
        LrGroup& G = R.g[a]; const int n = G.nt + G.nq;
        if (!G.rides || !G.nc) continue;
        if (G.ring >= 2) for (size_t b = 0; b < R.g.size(); b++) {
            const LrGroup& V = R.g[b]; int same = 0;
            if (b == a || !V.rides) continue;
            for (int i = 0; i < G.nc && !same; i++) for (int j = 0; j < V.nc && !same; j++) {
                const LrCopy &x = R.c[(size_t)G.cp[i]], &y = R.c[(size_t)V.cp[j]];
                same = lr_far(x.at, y.at) <= LR_HOME && lr_far(x.lo, y.lo) <= 50.f && lr_far(x.hi, y.hi) <= 50.f;
            }
            if (same) G.vers.push_back((int)b);
        }
        std::vector<float> lum((size_t)n * (size_t)G.nc, 0.f); double top = -1.0; G.top.assign((size_t)n, (uint8_t)0);
        for (int j = 0; j < G.nc; j++) {
            double sum = 0.0; int cnt = 0, all = 0;
            for (int i = 0; i < n; i++) { const uint32_t id = G.id[(size_t)j * n + i]; if (!id) continue; all++; const float v = lm_patch_lum(S, id); if (v > 0.f) { sum += v; cnt++; } lum[(size_t)j * n + i] = v; }
            if (cnt * 2 < all || !cnt || R.c[(size_t)G.cp[j]].turned) continue;
            if (sum / cnt > top) { top = sum / cnt; G.best = j; }
        }
        if (G.best < 0) continue;
        for (int i = 0; i < n; i++) { int t = G.best; for (int j = 0; j < G.nc; j++) if (lum[(size_t)j * n + i] > lum[(size_t)t * n + i] * (t == G.best ? 1.15f : 1.f)) t = j; G.top[(size_t)i] = (uint8_t)t; }
    }
    std::vector<int> byOrd; for (const LrCopy& c : R.c) if (c.ord < LR_BODY && c.ord >= (int)byOrd.size()) byOrd.resize((size_t)c.ord + 1u, -1);
    for (size_t c = 0; c < R.c.size(); c++) if (R.c[c].ord < LR_BODY) byOrd[(size_t)R.c[c].ord] = (int)c;
    std::vector<DcLampPoly> P, Q;
    for (uint32_t i = 0; i < S->tot; i++) {
        const size_t o = (size_t)((i + 1u) >> 8) * LM_TW * 4u + (size_t)((i + 1u) & 255u) * 16u;
        if (!(S->live[i] || (o + 16u <= S->T.size() && S->T[o + 3u] > 0.5f))) continue;
        DcLampPoly q; const int c = piece[i]; static const int kStrip[4] = { 0, 1, 3, 2 }; const float* v = &S->v12[(size_t)i * 12u];
        q.nv = S->nv[i] == 4 ? 4 : 3; q.piece = c < (int)R.c.size() ? R.c[(size_t)c].ord : (int)LR_BODY;
        for (int e = 0; e < 4; e++) memcpy(q.v[e], v + 3 * (q.nv == 4 ? kStrip[e] : std::min(e, 2)), 3 * sizeof(float));
        const LrGroup* G = c < (int)R.c.size() ? &R.g[(size_t)R.c[(size_t)c].g] : nullptr;
        q.rides = G && G->rides ? 1 : 0; q.copies = q.rides ? std::max(G->ring, 1) : 1; q.glow = glow[i];
        P.push_back(q);
    }
    for (int b = 0; b < nl; b++) {
        LrBulb B; memcpy(B.c, L[b].c, sizeof B.c); B.half = L[b].half; B.key = L[b].key;
        if (L[b].key == 2) {                               /* he said himself what it hangs on */
            const float k3[3] = { (float)L[b].at[0], (float)L[b].at[1], (float)L[b].at[2] };
            for (size_t c = 0; c < R.c.size() && B.own < 0; c++) if (R.g[(size_t)R.c[c].g].gp == L[b].gp && lr_far(R.c[c].at, k3) <= LR_HOME) B.own = (int)c;
        }
        /* 29.12.2026: A LIGHT OVER A PIECE. A lamp is out while its piece is hidden, for it is drawn on that piece (a station of the tram, a gate). One hung on the piece by hand with nothing of it within DC_LAMP_REACH is drawn nowhere: a light that goes along with
         * it (the two of the boat of ST60C, 3 m over her head). The boat hidden in the scene of her death left the scene without a light. It stays where the piece is while the piece is in the room. All the other 42 lamps that ride are 10..330 mm from theirs.
         * DC_LAMP_OVER=0 - as before */
        if (L[b].key == 2 && B.own >= 0) {
            static int over = -1; if (over < 0) { const char* e = getenv("DC_LAMP_OVER"); over = (e && *e == '0') ? 0 : 1; }
            float pts[DC_LAMP_PTS][3]; const int np = dc_lamp_points(L[b].c, L[b].ax, L[b].half, pts), ord = R.c[(size_t)B.own].ord; B.over = over;
            for (size_t i = 0; i < P.size() && B.over; i++) if (P[i].piece == ord) for (int j = 0; j < np && B.over; j++) if (dc_lamp_poly_d(pts[j], &P[i], DC_LAMP_REACH) <= DC_LAMP_REACH) B.over = 0;
        }
        if ((L[b].key != 1 && B.own < 0) || lr_log()) {        /* (in the log of a check - also what the rule says of a lamp he set himself) */
            float pts[DC_LAMP_PTS][3], lo[3], hi[3]; const int np = dc_lamp_points(L[b].c, L[b].ax, L[b].half, pts);
            for (int u = 0; u < 3; u++) { lo[u] = hi[u] = pts[0][u]; for (int i = 1; i < np; i++) { lo[u] = std::min(lo[u], pts[i][u]); hi[u] = std::max(hi[u], pts[i][u]); } }
            Q.clear();                                     /* the polygons within DC_LAMP_FAR of its body: the others change nothing in the law */
            for (const DcLampPoly& q : P) {
                int in = 1;
                for (int u = 0; u < 3 && in; u++) { float a = q.v[0][u], z = a; for (int e = 1; e < q.nv; e++) { a = std::min(a, q.v[e][u]); z = std::max(z, q.v[e][u]); } if (z < lo[u] - DC_LAMP_FAR || a > hi[u] + DC_LAMP_FAR) in = 0; }
                if (in) Q.push_back(q);
            }
            const int c = Q.empty() ? -1 : dc_lamp_piece(pts, np, L[b].size, Q.data(), (int)Q.size(), &B.dist);
            B.rule = c >= 0 && c < (int)byOrd.size() ? byOrd[(size_t)c] : -1;
            if (L[b].key != 1 && B.own < 0) B.own = B.rule;
        }
        R.b.push_back(B);
    }
}
static void lr_stamps(int room, const char* lp, const char* mp, long long mt[2], long long sz[2], unsigned long long* dat) {
    for (int i = 0; i < 2; i++) { mt[i] = sz[i] = -1; if (!lmst_stat(i ? lp : mp, &mt[i], &sz[i])) mt[i] = sz[i] = -1; }
    *dat = dc_mods_room_stamp(room);
}
/* everything of the ride of a room, from its files; vr - 2 MB. nullptr - the room has no light of its own */
static LrRoom* lr_make(int room, void* iso, std::vector<uint8_t>& vr) {
    char lp[600], mp[600]; if (!dc_relight_room_files(room, lp, mp, (int)sizeof lp)) return nullptr;
    LrRoom* R = new LrRoom; R->room = room; lr_stamps(room, lp, mp, R->mt, R->sz, &R->dat);
    if (R->mt[0] < 0) return R;
    uint8_t* const ram = vr.data(); memset(ram + 0x100000, 0, 0x100000);
    const uint32_t n = dc_mods_room_block(iso, room, ram + 0x100000); if (!n) return R;
    static thread_local DcRoomMade M[512]; uint8_t moved[64]; const int nm = dc_room_script_made(ram, room, M, 512, moved);
    int any = 0; std::vector<uint32_t> go;
    for (int i = 0; i < nm; i++) {                         /* a big group the script itself (not a camera of the room) makes in a slot it moves */
        if (M[i].cam || M[i].slot >= 64 || !moved[M[i].slot]) continue;
        const int g = lr_group(*R, ram, M[i].gp); if (g >= 0 && R->g[(size_t)g].big) { any = 1; go.push_back(M[i].gp); }
    }
    R->g.clear(); if (!any) return R;                      /* nothing rides here */
    std::string why; StLm* S = nullptr;
    try { S = lmst_read(mp, R->mt[0], R->sz[0], why, 3); } catch (...) { S = nullptr; }
    if (!S) return R;
    if (S->tot <= 4095u) {
        std::vector<int> piece((size_t)S->tot, (int)LR_BODY);
        for (int i = 0; i < nm; i++) {                     /* the groups in the order the script makes them, each at all of its places in the map */
            LrMade q; q.k = M[i].slot; q.g = lr_group(*R, ram, M[i].gp); if (q.g < 0) continue;
            for (int u = 0; u < 3; u++) q.at[u] = (float)M[i].at[u];
            R->made.push_back(q);
        }
        for (size_t g = 0; g < R->g.size(); g++) { R->g[g].rides = std::find(go.begin(), go.end(), R->g[g].gp) != go.end(); lr_places(*R, S, piece, ram, (int)g); }
        int ord = 0;
        for (LrMade& q : R->made) { q.c = lr_at_place(*R, R->g[(size_t)q.g], q.at, LR_HOME); if (q.c >= 0 && R->c[(size_t)q.c].ord == LR_BODY) R->c[(size_t)q.c].ord = ord++; }
        for (LrCopy& c : R->c) if (c.ord == LR_BODY) c.ord = ord++;
        static thread_local DcFileLamp L[256]; const int nl = dc_relight_file_lamps(lp, L, 256);
        std::vector<uint8_t> glow((size_t)S->tot + 1u, (uint8_t)0); R->glow = dc_relight_file_glow(lp, ram, S->rec.data(), S->nv.data(), (int)S->tot, glow.data());
        lr_anew(*R, S, ram);
        lr_bind(*R, S, piece, L, nl, glow);
        for (const LrGroup& G : R->g) R->rides += G.rides && G.nc;
    }
    delete S;
    return R;
}
static std::mutex s_lrMx; static std::condition_variable s_lrCv; static std::unordered_map<int, LrRoom*> s_lrCat; static int s_lrRun = 0;      /* 1 - the thread reads, 2 - all are read (under s_lrMx) */
static void lr_tell(const LrRoom& R) {
    int on = 0, ng = 0; for (const LrBulb& q : R.b) on += q.own >= 0 && R.g[(size_t)R.c[(size_t)q.own].g].rides; for (const LrGroup& G : R.g) ng += G.rides && G.nc;
    std::fprintf(stderr, "lamp ride: ST%03X - %d group(s) of the room ride, %d of its %d lamps hang on them, %d of its polygons glow%c", (unsigned)R.room, ng, on, (int)R.b.size(), R.glow, 10);
    if (!lr_log()) return;
    for (size_t b = 0; b < R.b.size(); b++) if (R.b[b].own >= 0) {
        const LrCopy& C = R.c[(size_t)R.b[b].own]; const LrGroup& G = R.g[(size_t)C.g];
        std::fprintf(stderr, "lamp ride: ST%03X - lamp %d at %.0f %.0f %.0f hangs on %06X at %.0f %.0f %.0f (%.0f mm)%s, %d place(s)%c", (unsigned)R.room, (int)b, R.b[b].c[0], R.b[b].c[1], R.b[b].c[2],
                     (unsigned)G.gp, C.at[0], C.at[1], C.at[2], R.b[b].dist, !G.rides ? "" : R.b[b].over ? ", it rides, a light over it: burns while the piece is hidden" : ", it rides", G.nc, 10);
        if (R.b[b].key) std::fprintf(stderr, "lamp ride: ST%03X - lamp %d was set by hand; the rule alone says %06X%s%c", (unsigned)R.room, (int)b, R.b[b].rule >= 0 ? (unsigned)R.g[(size_t)R.c[(size_t)R.b[b].rule].g].gp : 0u, R.b[b].rule == R.b[b].own ? ", the same" : " - ANOTHER", 10);
    }
    for (const LrGroup& A : R.g) for (const LrAnew& N : A.anew) std::fprintf(stderr, "lamp ride: ST%03X - %06X and %06X are one piece made anew (%d place(s))%s%c", (unsigned)R.room, (unsigned)A.gp, (unsigned)R.g[(size_t)N.g].gp, A.nc,
                                                              R.g[(size_t)N.g].lent ? ", where the map has no light of the second it takes that of the first or of its brightest place" : "", 10);
    for (const LrMade& q : R.made) if (R.g[(size_t)q.g].rides) std::fprintf(stderr, "lamp ride: ST%03X - k%d: the script makes %06X at %.0f %.0f %.0f%s%c", (unsigned)R.room, q.k, (unsigned)R.g[(size_t)q.g].gp, q.at[0], q.at[1], q.at[2], q.c < 0 ? " (not in the map)" : "", 10);
}
static void lr_cat_run(void) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    const double t0 = lmst_now(); int codes[512], n = dc_mods_room_codes(codes, 512), light = 0; std::vector<const LrRoom*> go;
    void* iso = dc_mods_iso_own(); std::vector<uint8_t> vr(0x200000);
    for (int i = 0; i < n; i++) {
        LrRoom* R = nullptr; try { R = lr_make(codes[i], iso, vr); } catch (...) { R = nullptr; }
        if (R) { light++; if (R->rides) go.push_back(R); }
        { std::lock_guard<std::mutex> lk(s_lrMx); s_lrCat[codes[i]] = R; }
        s_lrCv.notify_all();
    }
    if (iso) iso_close(iso);
    const double ms = (lmst_now() - t0) * 1000.0;
    { std::lock_guard<std::mutex> lk(s_lrMx); s_lrRun = 2; }
    s_lrCv.notify_all();
    std::fprintf(stderr, "lamp ride: read once at the start of the game, in the background, %.0f ms: %d rooms, %d with a light of their own, the scenery rides in %d of them%c", ms, n, light, (int)go.size(), 10);
    for (const LrRoom* R : go) lr_tell(*R);
}
/* the start of the game (main.cpp, with the rest of what is read before play) */
extern "C" void dc_lampride_preload(void) {
    if (!lr_env()) return;
    { std::lock_guard<std::mutex> lk(s_lrMx); if (s_lrRun) return; s_lrRun = 1; }
    try { std::thread(lr_cat_run).detach(); } catch (...) { std::lock_guard<std::mutex> lk(s_lrMx); s_lrRun = 2; }
}
/* what is known of the room; its files are not those any more (saved in the studio, a package of mods switched) - read again */
static const LrRoom* lr_room(int room) {
    dc_lampride_preload(); LrRoom* R = nullptr;
    { std::unique_lock<std::mutex> lk(s_lrMx); s_lrCv.wait_for(lk, std::chrono::milliseconds(8000), [&] { return s_lrRun == 2 || s_lrCat.count(room) != 0; }); auto it = s_lrCat.find(room); if (it != s_lrCat.end()) R = it->second; }
    char lp[600], mp[600]; const int have = dc_relight_room_files(room, lp, mp, (int)sizeof lp); long long mt[2] = { -1, -1 }, sz[2] = { -1, -1 }; unsigned long long dat = 0;
    if (have) lr_stamps(room, lp, mp, mt, sz, &dat);
    if (have ? (R && R->mt[0] == mt[0] && R->sz[0] == sz[0] && R->mt[1] == mt[1] && R->sz[1] == sz[1] && R->dat == dat) : !R) return R;
    const double t0 = lmst_now(); void* iso = dc_mods_iso_own(); std::vector<uint8_t> vr(0x200000);
    LrRoom* N = nullptr; try { N = lr_make(room, iso, vr); } catch (...) { N = nullptr; }
    if (iso) iso_close(iso);
    { std::lock_guard<std::mutex> lk(s_lrMx); s_lrCat[room] = N; }      /* the one before stays in the memory: a pointer to it may be in use this tick */
    if ((N && N->rides) || (R && R->rides)) { std::fprintf(stderr, "lamp ride: ST%03X - its files changed since the start of the game, read again, %.0f ms%c", (unsigned)room, (lmst_now() - t0) * 1000.0, 10); if (N && N->rides) lr_tell(*N); }
    return N;
}
/* ==== A TICK */
/* the camera of the game by a piece of the table that has no turn of its own */
static int lr_cam(const uint8_t* ram, uint32_t sc, float* eye, float* fw) {
    for (int k = 0; k < LR_SLOTS; k++) {
        const uint32_t e = sc + 0x7CDCu + 136u * (uint32_t)k, ob = lr_u32(ram, e + 64u) & 0x1FFFFFFFu;
        if ((lr_u32(ram, e + 48u) & 3u) != 3u || ram[e + 46u] != 0 || (ob && ob != ((sc + 180u) & 0x1FFFFFFFu)) || (lr_u16(ram, e + 40u) | lr_u16(ram, e + 42u) | lr_u16(ram, e + 44u))) continue;
        if ((lr_u32(ram, e + 60u) & 0x1FFFFFu) < 0x100000u) continue;
        float R[9], T[3];
        for (int i = 0; i < 9; i++) R[i] = (float)lr_s16(ram, e + (uint32_t)i * 2u) / 4096.f;
        const float n0 = R[0] * R[0] + R[1] * R[1] + R[2] * R[2]; if (n0 < 0.85f || n0 > 1.15f) continue;
        for (int u = 0; u < 3; u++) T[u] = (float)(int32_t)lr_u32(ram, e + 20u + (uint32_t)u * 4u);
        if (fabsf(T[0]) > 1e6f || fabsf(T[1]) > 1e6f || fabsf(T[2]) > 1e6f) continue;
        for (int u = 0; u < 3; u++) { eye[u] = (float)lr_s16(ram, e + 32u + (uint32_t)u * 2u) - (R[u] * T[0] + R[3 + u] * T[1] + R[6 + u] * T[2]); fw[u] = R[6 + u]; }
        return 1;
    }
    return 0;
}
static int lr_find(uint32_t gp) { if (s_lr.R) for (size_t i = 0; i < s_lr.R->g.size(); i++) if (s_lr.R->g[i].gp == gp) return (int)i; return -1; }
/* the section stands in the room by itself: it has no parent, or its parent is not driven about by the script (the boat of ST610 is a child of its water); a part of a riding piece goes with it */
static int lr_free(const uint8_t* ram, uint32_t sc, uint32_t ob) {
    if (!ob || ob == ((sc + 180u) & 0x1FFFFFFFu)) return 1;
    const uint32_t t = (sc + 0x7CDCu) & 0x1FFFFFFFu; if (ob < t || (ob - t) % 136u || (ob - t) / 136u >= (uint32_t)LR_SLOTS) return 0;
    const int g = lr_find(lr_u32(ram, ob + 60u) & 0x1FFFFFu); return g < 0 || !s_lr.R->g[(size_t)g].rides;
}
/* 29.12.2026, night: the tick after a cut - the walk before drew the old shot: it says nothing of the new one (ST614, the tram's stop: the lamps of the new station out for a tick, those of the old one lit for a tick more) */
static int s_lrCut1 = 0;
static int lr_drawn(int k, const LrSec& q, int done) {     /* done - this walk is over */
    if (s_lr.marks < 2 || ((s_lr.cut || s_lrCut1) && !done)) return q.shown;
    for (int m = 0; m < 2; m++) {                          /* this walk, else the one before it: a piece the walk leaves out for one pass is not gone. A new picture - this walk alone */
        const LrMarks& K = s_lr.mk[m];
        if (K.slot[k]) return 1;
        for (int i = 0; i < K.n; i++) if (K.gp[i] == q.gp && abs(K.at[i][0] - (int)q.p[0]) <= 8 && abs(K.at[i][1] - (int)q.p[1]) <= 8 && abs(K.at[i][2] - (int)q.p[2]) <= 8) return 1;
        if (s_lr.cut || s_lrCut1) break;
    }
    return 0;
}
static int lr_there(int w, uint32_t gp) {
    if (s_lr.marks < 2) return 1;
    for (int k = 0; k < LR_SLOTS; k++) if (s_lr.s[w][k].on && s_lr.s[w][k].gp == gp) return 1;
    for (int m = 0; m < (s_lrCut1 ? 1 : 2); m++) for (int i = 0; i < s_lr.mk[m].n; i++) if (s_lr.mk[m].gp[i] == gp) return 1;      /* the whole room keeps what the game's camera left out of the table */
    return 0;
}
/* the place the lamp hangs on in the tick w: its own piece while a section of it is in the room, else the one made anew of it (all of its sections are there) */
static int lr_hang(int w, int c) {
    const LrRoom& R = *s_lr.R; const LrGroup& G = R.g[(size_t)R.c[(size_t)c].g]; if (G.anew.empty()) return c;
    int mine = 0; for (int k = 0; k < LR_SLOTS; k++) mine += s_lr.s[w][k].on && s_lr.s[w][k].gp == G.gp;
    if (mine) return c;
    for (const LrAnew& N : G.anew) {
        int n = 0; for (int k = 0; k < LR_SLOTS; k++) n += s_lr.s[w][k].on && s_lr.s[w][k].g == N.g;
        if (n != G.nc) continue;
        for (int j = 0; j < G.nc; j++) if (G.cp[j] == c) return R.g[(size_t)N.g].cp[N.to[j]];
    }
    return c;
}
/* where each lamp is in the tick w and how much of it is lit */
static void lr_lamps(int w, int done) {
    const LrRoom& R = *s_lr.R;
    for (int b = 0; b < s_lr.nl; b++) {
        LrLamp& L = s_lr.l[w][b]; L = LrLamp();
        if (s_lrSwi[b] >= 0 && s_lsw.out[w][s_lrSwi[b]]) { L.in = 0; L.lit = 0.f; s_lr.hang[w][b] = -1; continue; }      /* 26.12.2026: the story has put it out */
        const int c = s_lr.own[b] < 0 ? -1 : lr_hang(w, s_lr.own[b]); s_lr.hang[w][b] = c;
        if (c < 0) continue;                               /* it stays */
        const LrCopy& C = R.c[(size_t)c]; const LrGroup& G = R.g[(size_t)C.g];
        if (!G.rides) { if (!lr_there(w, G.gp)) { L.in = 0; L.lit = 0.f; } continue; }
        L.in = 0; L.lit = 0.f;
        for (int k = 0; k < LR_SLOTS; k++) {
            const LrSec& q = s_lr.s[w][k];
            if (!q.on || !q.big || q.g != C.g || q.copy != c) continue;
            for (int u = 0; u < 3; u++) L.d[u] = q.lamp[u] - C.at[u];
            const float y = s_lr.lc[b][1];
            L.in = 2; L.lit = (float)q.fade / (float)DC_LAMP_FADE * dc_lamp_floor(s_lr.her[w][1], y, y + L.d[1]);
            if (G.ring < 2 && !s_lr.over[b] && !lr_drawn(k, q, done)) { L.in = 1; L.lit = 0.f; }
            break;
        }
    }
}
/* does the riding piece keep the light it was baked with: 1 - lamps that ride are with it, 0 - none (lit live on its way), -1 - they went with their piece (live at its place as well) */
static int lr_carries(int w, const LrCopy& C) {
    const LrRoom& R = *s_lr.R; int gone = 0, here = 0;
    for (int b = 0; b < s_lr.nl; b++) {
        const int c = s_lr.hang[w][b]; if (c < 0 || !R.g[(size_t)R.c[(size_t)c].g].rides) continue;
        if (R.c[(size_t)c].g == C.g) return 1;
        int in = 1; for (int u = 0; u < 3; u++) { const float x = s_lr.lc[b][u] - C.at[u]; if (x < C.lo[u] - 150.f || x > C.hi[u] + 150.f) in = 0; }
        if (!in) continue;
        if (s_lr.l[w][b].in == 2) return 1;
        if (s_lr.l[w][b].in) here = 1; else gone = 1;
    }
    return gone && !here ? -1 : 0;
}
static void lr_reset(const LrRoom* R, const StLm* S, int room, uint32_t sc, int loads) {
    s_lr.R = R && R->rides ? R : nullptr; s_lr.S = S; s_lr.mt = S ? S->mt : 0; s_lr.room = room; s_lr.sc = sc; s_lr.loads = loads;
    s_lr.on = s_lr.was = 0; s_lr.nl = 0; s_lr.lh = 0u; s_lr.marks = 0; s_lr.camOk = 0; s_lr.cut = 0; s_lr.btw = 0;
    s_lr.go.assign(s_lr.R ? s_lr.R->g.size() : 0u, LrGo());
    for (int w = 0; w < 2; w++) { for (LrSec& q : s_lr.s[w]) q = LrSec(); for (LrLamp& q : s_lr.l[w]) q = LrLamp(); s_lr.mk[w] = LrMarks(); }
    memset(s_lr.step, 0, sizeof s_lr.step);
}
static void lr_bulbs(void) {                               /* the lamps of the map's row, in its order: what each hangs on is in the record of the room */
    static float lamps[RL_MAX * RL_STRIDE]; float amb[3], dir[12]; int st = -1, nd = 0; unsigned lh = 0u;
    int n = dc_relight_lights(&st, amb, dir, &nd, lamps, RL_MAX, &lh); if (n < 0 || st != s_lr.room) n = 0; if (n > LR_LAMPS) n = LR_LAMPS;
    if (lh == s_lr.lh && n == s_lr.nl) return;
    s_lr.lh = lh; s_lr.nl = n;
    for (int b = 0; b < n; b++) {
        const float* o = lamps + (size_t)b * RL_STRIDE; const float half = (int)(o[7] + 0.5f) == 1 ? o[9] : 0.f;
        memcpy(s_lr.lc[b], o, sizeof s_lr.lc[b]); s_lr.own[b] = -1; s_lr.over[b] = 0;
        s_lrSwi[b] = -1; for (int i = 0; i < s_lsw.nl && s_lrSwi[b] < 0; i++) if (s_lsw.ng[i] > 0 && lr_far(s_lsw.c[i], o) < 0.6f && fabsf(s_lsw.half[i] - half) < 0.6f) s_lrSwi[b] = i;      /* 26.12.2026 */
        for (const LrBulb& q : s_lr.R->b) if (lr_far(q.c, o) < 0.6f && fabsf(q.half - half) < 0.6f) { s_lr.own[b] = q.own; s_lr.over[b] = q.over; break; }
    }
}
/* the place the script made the section at: its CREATE of this group in this slot; more than one - the one that ran, else the nearest */
static int lr_made(int k, int g, const float* p, int loads) {
    int best = -1; float bd = 1e9f; const int ran = g_dc_sec_made[k] && g_dc_sec_made_ld[k] == loads;
    const float at[3] = { (float)g_dc_sec_made_at[k][0], (float)g_dc_sec_made_at[k][1], (float)g_dc_sec_made_at[k][2] };
    for (const LrMade& q : s_lr.R->made) if (q.k == k && q.g == g && q.c >= 0) { const float d = ran ? dc_lamp_way(q.at, at) : dc_lamp_way(q.at, p); if (d < bd) { bd = d; best = q.c; } }
    return best;
}
/* once a walk of the room, before it (pt_renderer.c rl_emit_walk): the table of the sections as the game has it now. ourCam - our camera is in the picture, a cut of the game's is not seen */
extern "C" void dc_lampride_tick(const uint8_t* ram, uint32_t sc, int room, long pass, int loads, int ourCam) {
    if (!lr_env()) return;
    const StLm* S = (const StLm*)dc_lmst_pick(room);
    if (!S && s_chlCur && dc_light_chl()) S = (const StLm*)s_chlCur->stm;      /* Lighting: Characters - the lamps that light them ride too */
    if (!S || S->room < 0 || !ram || sc < 0x10000u || sc + 0x7CDCu + 136u * LR_SLOTS > 0x200000u) {
        if (s_lr.S) lr_reset(nullptr, nullptr, -1, 0u, -1);
        if (!S && ram && sc >= 0x10000u && sc + 0x7CDCu + 136u * LR_SLOTS <= 0x200000u) lr_switch_unlit(ram, room, loads);      /* 29.12.2026 */
        return;
    }
    if (S != s_lr.S || S->mt != s_lr.mt || room != s_lr.room || sc != s_lr.sc || loads != s_lr.loads) lr_reset(lr_room(room), S, room, sc, loads);
    lr_switch(ram, S, room, loads, pass);                  /* 26.12.2026: the lamps the story puts out */
    if (!s_lr.R && s_lsw.any) { s_lr.R = &s_lrNone; s_lr.nl = 0; s_lr.lh = 0u; }
    else if (s_lr.R == &s_lrNone && !s_lsw.any && !s_lr.on) s_lr.R = nullptr;
    if (!s_lr.R || pass == s_lr.pass) return;              /* nothing rides in this room */
    const LrRoom& R = *s_lr.R; s_lr.pass = pass; s_lr.t++;
    s_lr.mk[1] = s_lr.mk[0]; s_lr.mk[0] = LrMarks(); if (s_lr.marks < 2) s_lr.marks++;
    for (int k = 0; k < LR_SLOTS; k++) s_lr.s[0][k] = s_lr.s[1][k];
    memcpy(s_lr.her[0], s_lr.her[1], sizeof s_lr.her[0]); s_lr.vote[0] = s_lr.vote[1] = 0;
    for (int u = 0; u < 3; u++) s_lr.her[1][u] = (float)lr_s16(ram, 0xB92ACu + (uint32_t)u * 2u);
    { float eye[3], fw[3]; const int ok = lr_cam(ram, sc, eye, fw); s_lrCut1 = s_lr.cut; s_lr.cut = 0;
      if (ok) {
          if (s_lr.camOk && !ourCam) {
              const float d2 = (eye[0] - s_lr.eye[0]) * (eye[0] - s_lr.eye[0]) + (eye[1] - s_lr.eye[1]) * (eye[1] - s_lr.eye[1]) + (eye[2] - s_lr.eye[2]) * (eye[2] - s_lr.eye[2]);
              s_lr.cut = d2 > 600.f * 600.f || fw[0] * s_lr.fw[0] + fw[1] * s_lr.fw[1] + fw[2] * s_lr.fw[2] < 0.978f;
          }
          memcpy(s_lr.eye, eye, sizeof eye); memcpy(s_lr.fw, fw, sizeof fw); s_lr.camOk = 1;
      } }
    float jump[LR_SLOTS] = {}; int home[LR_SLOTS];
    for (int k = 0; k < LR_SLOTS; k++) {
        const uint32_t e = sc + 0x7CDCu + 136u * (uint32_t)k, fl = lr_u32(ram, e + 48u), gp = lr_u32(ram, e + 60u) & 0x1FFFFFu, ob = lr_u32(ram, e + 64u) & 0x1FFFFFFFu;
        const LrSec& was = s_lr.s[0][k]; LrSec q; home[k] = -1;
        if ((fl & 1u) && gp >= 0x100000u && gp + 12u < 0x200000u) {
            const float p[3] = { (float)lr_s16(ram, e + 32u), (float)lr_s16(ram, e + 34u), (float)lr_s16(ram, e + 36u) };
            const int same = was.on && was.gp == gp && was.made_n == g_dc_sec_made[k];
            if (same) q = was;
            q.on = 1; q.gp = gp; q.made_n = g_dc_sec_made[k]; q.shown = (fl & 3u) == 3u; memcpy(q.p, p, sizeof p);
            if (!same) q.g = lr_find(gp);
            q.big = q.g >= 0 && R.g[(size_t)q.g].rides && R.g[(size_t)q.g].nc && lr_free(ram, sc, ob);
            if (q.big) {
                const LrGroup& G = R.g[(size_t)q.g];
                home[k] = lr_at_place(R, G, p, LR_HOME);
                if (same) jump[k] = dc_lamp_way(p, was.p);
                else { q.made = lr_made(k, q.g, p, loads); q.jumped = home[k] < 0 && !(g_dc_sec_made[k] && g_dc_sec_made_ld[k] == loads); }      /* met off its places (a save made on the way): it may have been put to the other end */
                if (home[k] < 0) s_lr.go[(size_t)q.g].moved = s_lr.t;
            }
        }
        s_lr.s[1][k] = q;
    }
    lr_bulbs();
    for (int k = 0; k < LR_SLOTS; k++) {
        LrSec& q = s_lr.s[1][k]; if (!q.on || !q.big) continue;
        q.way = s_lr.t - s_lr.go[(size_t)q.g].moved <= LR_WAY; q.fade = DC_LAMP_FADE; memcpy(q.lamp, q.p, sizeof q.lamp);
        if (!q.way && home[k] >= 0) { q.copy = home[k]; q.jumped = 0; continue; }
        if (q.copy < 0) q.copy = q.made >= 0 ? q.made : home[k];                 /* on its way: the section the script made here */
        if (jump[k] > DC_LAMP_JUMP) q.jumped = 1;
    }
    for (size_t g = 0; g < R.g.size(); g++) {
        const LrGroup& G = R.g[g]; if (!G.rides || !G.nc) continue;
        const LrCopy& C = R.c[(size_t)G.cp[0]]; const float mid[3] = { (C.lo[0] + C.hi[0]) * 0.5f, (C.lo[1] + C.hi[1]) * 0.5f, (C.lo[2] + C.hi[2]) * 0.5f }; DcLampSec* const ring = s_lr.go[g].ring;
        for (int k = 0; k < LR_SLOTS; k++) {
            const LrSec& q = s_lr.s[1][k]; DcLampSec& d = ring[k]; d.on = 0;
            if (!q.on || !q.big) continue;
            d.on = q.g == (int)g ? 1 : (q.shown && std::find(G.vers.begin(), G.vers.end(), q.g) != G.vers.end() && !(lr_seen_env() && dc_room_slot_covered(k))) ? 2 : 0;
            memcpy(d.at, q.p, sizeof d.at);
        }
        dc_lamp_ring(ring, LR_SLOTS, mid, s_lr.her[1], s_lr.cut);
        for (int k = 0; k < LR_SLOTS; k++) if (s_lr.s[1][k].on && s_lr.s[1][k].big && s_lr.s[1][k].g == (int)g) { s_lr.s[1][k].fade = ring[k].fade; memcpy(s_lr.s[1][k].lamp, ring[k].p, sizeof ring[k].p); }
    }
    lr_lamps(0, 0); lr_lamps(1, 0);                        /* the light the pieces of this walk carry (lr_carries); by what the walk before drew */
    int now = 0;                                           /* is anything on its way or any lamp not as it is at rest: else the room is drawn as any other */
    for (int k = 0; k < LR_SLOTS; k++) { const LrSec& q = s_lr.s[1][k]; now |= q.on && ((q.big && q.way) || (q.g >= 0 && R.g[(size_t)q.g].lent)); }
    for (int b = 0; b < s_lr.nl; b++) { const LrLamp& L = s_lr.l[1][b]; now |= L.lit < 0.999f || fabsf(L.d[0]) + fabsf(L.d[1]) + fabsf(L.d[2]) > 0.5f; }
    s_lr.on = now || s_lr.was; s_lr.was = now;             /* the picture is of the tick before */
    if (lr_log() > (s_lr.on ? 0 : 1)) {
        std::fprintf(stderr, "lampride-t: ST%03X t %ld pass %ld her %.0f %.0f %.0f cut %d", (unsigned)room, s_lr.t, pass, s_lr.her[1][0], s_lr.her[1][1], s_lr.her[1][2], s_lr.cut);
        for (int k = 0; k < LR_SLOTS; k++) { const LrSec& q = s_lr.s[1][k]; if (q.on && q.big) std::fprintf(stderr, " | k%d %06X %.0f %.0f %.0f %s w%d j%d f%d c%.0f,%.0f,%.0f L%.0f,%.0f,%.0f", k, (unsigned)q.gp, q.p[0], q.p[1], q.p[2],
            q.shown ? "s" : "h", q.way, q.jumped, q.fade, q.copy >= 0 ? R.c[(size_t)q.copy].at[0] : 9e9f, q.copy >= 0 ? R.c[(size_t)q.copy].at[1] : 9e9f, q.copy >= 0 ? R.c[(size_t)q.copy].at[2] : 9e9f, q.lamp[0], q.lamp[1], q.lamp[2]); }
        std::fprintf(stderr, " || lamps");
        for (int b = 0; b < s_lr.nl; b++) std::fprintf(stderr, " %d:%.0f,%.0f,%.0f,%.2f,%d", b, s_lr.l[1][b].d[0], s_lr.l[1][b].d[1], s_lr.l[1][b].d[2], s_lr.l[1][b].lit, s_lr.l[1][b].in);
        std::fprintf(stderr, "%c", 10);
    }
}
/* the walk or the room's model drew the group gp at the place at (k - its entry of the table, -1 - none) */
extern "C" void dc_lampride_drawn(int k, uint32_t gp, const float* at) {
    if (!s_lr.R) return;
    LrMarks& K = s_lr.mk[0];
    if (k >= 0 && k < LR_SLOTS) K.slot[k] = 1;
    if (K.n < 128 && at) { K.gp[K.n] = gp & 0x1FFFFFu; for (int u = 0; u < 3; u++) K.at[K.n][u] = (int16_t)std::max(-32768.f, std::min(32767.f, at[u])); K.n++; }
}
/* the light of a piece the walk draws now: k - its entry of the table (-1 - the model of the room draws it at its place), at - where its zero stands in the picture, M - its turn. 0 - it does not ride:
 * as before; else ids - for each of its polygons (the triangles, then the quads) the number in the map with the number of its move, 65535 - lit by the lamps live */
/* 26.12.2026 (his slot 43, the lift ST50A - ST509: "super yellow ... and when the lift stops it becomes normal"): the platform went lit by the lamps live, and the tone the studio's map has for its polygons at home came on with
 * the stop. One law of light: a polygon the map knows takes its tone along (0xF000 | its number), the rest - its paint (DC_ROOM_LIGHT_LAW=0 - as before) */
extern "C" { int dc_rl_law_piece(void); int dc_lmst_known(const void* h, uint32_t rec, int nv, const float* c0, const float* c2, int go); }
static void lr_tones(const void* h, const LrGroup& G, const float* at, const float* M, std::vector<uint32_t>& out) {
    const int law = dc_rl_law_piece(); const uint8_t* ram = memory_get_ram_ptr(); if (!law || !ram) return;
    for (int i = 0; i < G.nt + G.nq; i++) {
        float m[2][3], w[2][3]; lr_corner(ram, G, i, 0, m[0]); lr_corner(ram, G, i, 2, m[1]);
        for (int q = 0; q < 2; q++) for (int r = 0; r < 3; r++) w[q][r] = (M ? M[r * 3] * m[q][0] + M[r * 3 + 1] * m[q][1] + M[r * 3 + 2] * m[q][2] : m[q][r]) + at[r];
        const int kn = dc_lmst_known(h, (i < G.nt ? G.tri + (uint32_t)i * 40u : G.quad + (uint32_t)(i - G.nt) * 52u) & 0x1FFFFFu, i < G.nt ? 3 : 4, w[0], w[1], law == 2);
        if (kn > 0) out[(size_t)i] = 0xF000u | (uint32_t)kn;
    }
}
extern "C" int dc_lampride_piece(const void* h, int k, uint32_t gp, const float* at, const float* M, const uint32_t** ids) {
    if (!h || h != (const void*)s_lr.S || !s_lr.R || !s_lr.on || !lr_env()) return 0;
    const LrRoom& R = *s_lr.R; const int g = lr_find(gp & 0x1FFFFFu);
    if (g < 0 || !(R.g[(size_t)g].rides || R.g[(size_t)g].lent) || !R.g[(size_t)g].nc) return 0;
    const LrGroup& G = R.g[(size_t)g]; const int n = G.nt + G.nq; int w = 0; const LrSec* q = nullptr; float p[3] = { at[0], at[1], at[2] };
    if (k >= 0 && k < LR_SLOTS) {
        const LrSec &a = s_lr.s[0][k], &b = s_lr.s[1][k];
        const float da = a.on && a.g == g ? dc_lamp_way(at, a.p) : 1e9f, db = b.on && b.g == g ? dc_lamp_way(at, b.p) : 1e9f;
        if (da < 1e8f || db < 1e8f) { w = db < da ? 1 : 0; q = w ? &b : &a; if (da != db) s_lr.vote[w]++; if (std::min(da, db) < 24.f) memcpy(p, q->p, sizeof p); }
    }
    int copy = q ? q->copy : lr_at_place(R, G, p, LR_HOME), c0 = q && q->made >= 0 ? q->made : copy; const int way = q ? q->way : 0, jumped = q ? q->jumped : 0;
    static std::vector<uint32_t> out; out.assign((size_t)n, 65535u); lr_tones(h, G, at, M, out);
    if (ids) *ids = out.data();
    if (!G.rides) {                                        /* it stands, made anew with the light of the former one */
        const int h = lr_at_place(R, G, p, LR_HOME); int j = -1; for (int q = 0; q < G.nc; q++) if (G.cp[q] == h) j = q;
        if (j < 0) return 0;
        if (M) for (int i = 0; i < 9; i++) if (fabsf(M[i] - R.c[(size_t)h].M[i]) > 0.004f) return 0;
        for (int i = 0; i < n; i++) if (G.id[(size_t)j * n + i]) out[(size_t)i] = G.id[(size_t)j * n + i];
        return 1;
    }
    if (c0 < 0) return 1;
    const LrCopy& C = R.c[(size_t)c0]; int rot = 0;
    if (M) for (int i = 0; i < 9; i++) if (fabsf(M[i] - C.M[i]) > 0.004f) rot = 1;
    const float tau = s_lr.S->tau > 1.f ? s_lr.S->tau : 48.f; const int away = rot || lr_far(p, C.at) > tau;
    const int homec = C.turned || rot ? -1 : copy, car = lr_carries(w, C), lit = G.best >= 0 && car > 0; int hj = -1, cj = -1;
    for (int j = 0; j < G.nc; j++) { if (G.cp[j] == homec) hj = j; if (G.cp[j] == c0) cj = j; }
    const int own = lit && hj >= 0 && hj == G.best && !jumped, dim = hj >= 0 && ((G.dark >> hj) & 1) && G.best >= 0; int mv[LR_PLACES]; for (int& m : mv) m = -1;
    /* 26.12.2026 (his slot 51): on its way and its lamps are not with it - live in every tick, in the one it stands at a place of the map too: there it took the map's light for that tick alone, a flash every ten ticks */
    if ((way && !lit) || ((hj < 0 || car < 0) && (away || hj >= 0))) return 1;
    for (int i = 0; i < n; i++) {
        int j = hj < 0 ? cj : (way && !own && lit) || dim ? (int)G.top[(size_t)i] : hj;      /* dim: the map has no light of this place - that of the brightest one */
        if (j < 0) continue;
        if (!G.id[(size_t)j * n + i] && way) for (int x = 0; x < G.nc; x++) if (G.id[(size_t)x * n + i]) { j = x; break; }
        const uint32_t id = G.id[(size_t)j * n + i]; if (!id) continue;
        if (mv[j] < 0) { const float* a = R.c[(size_t)G.cp[j]].at; const float d[3] = { p[0] - a[0], p[1] - a[1], p[2] - a[2] }; mv[j] = lm_mover(d, !way && j == hj ? 2.f : 1.f, p); }
        if (mv[j]) out[(size_t)i] = id | ((uint32_t)mv[j] << 12);
    }
    return 1;
}
/* 29.12.2026 (his words of ST600 and ST900: "with the light off it is too bright there now, make it darker then, by a third or by half ... with the light on - all as I set it"): WHAT NO BURNING LAMP GIVES, WHILE LAMPS ARE OUT BY THE STORY. The map of the light
 * keeps what the walls throw back, of the lamps that are out too, and the ambient is set for the room with its lamps on. Both go down to DC_LAMP_OUT_LEVEL (0.5) by the share of the room's lamps that is out (their light by the square of their reach): all out - to it,
 * a plate over a door - next to nothing. What burns keeps its light. The room (dc_raster.frag rlOut, rlLeft), the characters. Path Tracing Full counts no light of the lamps that are out and is twice as dark then by itself: there it goes down by a third, to
 * DC_LAMP_OUT_LEVEL_RT (0.67; dc_raster.frag rlLeftRt). 1 - as before. The share of the lamps that is out:
 * 30.12.2026. His words (slot 20, the power off, Path Tracing): "make it a little lighter there"; "simply raise the ambient light a little when all the other light is off". The rays take no ambient where the lamps of a room give enough, and with the lamps out nothing at
 * all came to the far corners. Now the share of the lamps that is out gives the room and the bodies in it DC_LAMP_OUT_AMBIENT_RT of the ambient of the room (dc_raster.frag rlFillRt). With the lamps on - nothing. 0 - as before */
static int rtf_part(void);      /* gpu_vk_rt_full.inl: Partial - the characters are lit by the rays, the room by the map */
static float lr_level(const char* n, float d) { const char* e = getenv(n); return e ? std::max(0.f, std::min(1.f, (float)atof(e))) : d; }
static float lr_share(const LmMap* J, int w) {
    double all = 0.0, out = 0.0; if (!s_lsw.any) return 0.f;
    for (int b = 0; b < s_lr.nl && b < J->nb && b < LR_LAMPS; b++) {
        const LmFix& F = J->fx[b]; if (lr_far(F.c, s_lr.lc[b]) > 1.f) continue;
        const double p = (double)(0.299f * F.N[0] + 0.587f * F.N[1] + 0.114f * F.N[2]) * F.R * F.R;
        all += p; if (s_lrSwi[b] >= 0 && s_lsw.out[w][s_lrSwi[b]]) out += p;
    }
    return all > 0.0 ? (float)(out / all) : 0.f;
}
/* 29.12.2026: the lamp b is put to the other end in the next tick; way - how it goes on till then. Whose lamp takes its place: one that is put to the other end in the same tick and burns there, the nearest to where b goes on to, nearer than half
 * of DC_LAMP_JUMP; -1 - none. DC_LAMP_RIDE_HEIR=0 - b goes out between the ticks, as before */
static int lr_heir(int b, const LrLamp& A, const float* way) {
    static int on = -1; if (on < 0) { const char* e = getenv("DC_LAMP_RIDE_HEIR"); on = (e && *e == '0') ? 0 : 1; }
    if (!on || A.lit <= 0.f) return -1;
    int best = -1; float bd = DC_LAMP_JUMP * 0.5f, to[3]; for (int u = 0; u < 3; u++) to[u] = s_lr.lc[b][u] + A.d[u] + way[u];
    for (int c = 0; c < s_lr.nl && c < LR_LAMPS; c++) {
        const LrLamp &P = s_lr.l[s_lr.w][c], &N = s_lr.l[1][c];
        if (c == b || N.lit <= 0.f || fabsf(N.d[0] - P.d[0]) + fabsf(N.d[1] - P.d[1]) + fabsf(N.d[2] - P.d[2]) <= DC_LAMP_JUMP) continue;
        const float q[3] = { s_lr.lc[c][0] + N.d[0], s_lr.lc[c][1] + N.d[1], s_lr.lc[c][2] + N.d[2] }, d = lr_far(q, to);
        if (d < bd) { bd = d; best = c; }
    }
    return best;
}
/* the block of the frame: the moves of the pieces, the lamps where the picture has them; and the way each of them goes till the next tick */
static void lr_ubo(void) {
    float* U = s_shUboMap + SH_UBO_LMMV; float* W = s_shUboMap + SH_UBO_LMLM; const LmMap* J = lm_cur_map(); int off = 0;
    float paint = 0.f, fill = 0.f; s_lmMv[0][0] = s_lmMv[0][1] = s_lmMv[0][2] = 0.f; s_lmMv[0][3] = s_lmMvN > 0 ? 1.f : 0.f; s_lr.btw = 0;
    for (int b = 0; b < 32; b++) { W[b * 4] = W[b * 4 + 1] = W[b * 4 + 2] = 0.f; W[b * 4 + 3] = 1.f; }
    static float lev = -1.f, levR = 1.f; if (lev < 0.f) { levR = lr_level("DC_LAMP_OUT_LEVEL_RT", 0.67f); lev = lr_level("DC_LAMP_OUT_LEVEL", 0.5f); }
    if (!J && s_chlCur && dc_light_chl()) J = s_chlCur;
    if (s_lr.R && s_lr.on && J && J->stm == (const void*)s_lr.S) {
        lr_lamps(0, 1); lr_lamps(1, 1); s_lr.w = s_lr.vote[1] > s_lr.vote[0] ? 1 : 0;
        if (lm_cur_map()) { const float x = lr_share(J, s_lr.w); s_lmMv[0][0] = (1.f - lev) * x; s_lmMv[0][1] = rtf_part() ? s_lmMv[0][0] : (1.f - levR) * x;      /* 29.12.2026: the room itself is under his light; in Characters it is the game's */
            static float levF = -1.f; if (levF < 0.f) levF = lr_level("DC_LAMP_OUT_AMBIENT_RT", 0.55f); fill = rtf_part() ? 0.f : levF * x; }
        /* 29.12.2026, evening. His words (slot 20, ST600, the power is off, Lighting: Characters): "the light is on, but it should be out really. You see, it is bright in the room". The game has one paint of the room for both: the power on and off. In Characters
         * the share of the lamps that is out is taken from that paint too (dc_raster.frag, lmmv_[0].z = 3), down to DC_LAMP_OUT_PAINT (0.5) of it with all of them out; the bodies are under the lamps themselves, theirs are out already. 1 - as before */
        else if (dc_light_chl()) { static float levP = -1.f; if (levP < 0.f) levP = lr_level("DC_LAMP_OUT_PAINT", 0.5f); paint = (1.f - levP) * lr_share(J, s_lr.w); }
        for (int b = 0; b < s_lr.nl && b < J->nb && b < LR_LAMPS; b++) {
            if (lr_far(J->fx[b].c, s_lr.lc[b]) > 1.f) continue;                /* the row on the screen is still of the lights file as it was */
            const LrLamp &A = s_lr.l[s_lr.w][b], &N = s_lr.l[1][b]; float d[3], dl = N.lit - A.lit;
            for (int u = 0; u < 3; u++) d[u] = N.d[u] - A.d[u];
            const int sw = s_lrSwi[b] >= 0 && s_lsw.out[0][s_lrSwi[b]] != s_lsw.out[1][s_lrSwi[b]];      /* 29.12.2026: switched by the story in the next tick - at the tick, as the piece it stands at */
            if ((s_lr.cut || sw) && !s_lr.w) { d[0] = d[1] = d[2] = 0.f; dl = 0.f; }    /* another picture comes with the next tick: as they are till then */
            else if (fabsf(d[0]) + fabsf(d[1]) + fabsf(d[2]) > DC_LAMP_JUMP) {                      /* put to the other end in the next tick: on as it went, out - or into the one that takes its place */
                memcpy(d, s_lr.step[b], sizeof d); dl = -A.lit; const int c = lr_heir(b, A, d);
                if (c >= 0) { for (int u = 0; u < 3; u++) d[u] = s_lr.lc[c][u] + s_lr.l[1][c].d[u] - s_lr.lc[b][u] - A.d[u]; dl = s_lr.l[1][c].lit - A.lit; }
            }
            else if (!s_lr.w) memcpy(s_lr.step[b], d, sizeof d);
            for (int u = 0; u < 3; u++) { W[b * 4 + u] = A.d[u]; s_lr.bw[b][u] = d[u]; }
            W[b * 4 + 3] = A.lit; s_lr.bw[b][3] = dl;
            if (fabsf(A.d[0]) + fabsf(A.d[1]) + fabsf(A.d[2]) > 0.5f || A.lit < 0.999f) off = 1;
            if (fabsf(d[0]) + fabsf(d[1]) + fabsf(d[2]) > 0.01f || fabsf(dl) > 0.001f) { s_lr.btw = 1; off = 1; }
        }
        for (int b = std::min(std::min(s_lr.nl, J->nb), (int)LR_LAMPS); b < LR_LAMPS; b++) memset(s_lr.bw[b], 0, sizeof s_lr.bw[b]);
    }
    static int follow = -1; if (follow < 0) { const char* e = getenv("DC_LAMP_RIDE_FOLLOW"); follow = (e && *e == '0') ? 0 : 1; }
    s_lmMv[0][2] = off && follow ? (s_lr.R && s_lr.on && s_lsw.any ? 2.f : 1.f) : 0.f; if (s_lmMv[0][2] > 1.5f && paint > 0.f) { s_lmMv[0][2] = 3.f; s_lmMv[0][0] = paint; } else if (s_lmMv[0][2] > 1.5f) s_lmMv[0][2] = 2.f + 0.4f * fill;      /* 26.12.2026: 2 - a lamp is out by the story (dc_raster.frag rlOut) */
    memcpy(U, s_lmMv, sizeof s_lmMv); memcpy(s_lrBase, W, sizeof s_lrBase);
}
/* a frame between two ticks: base - the lamps of the tick in the picture (32 x 4), way - how they go till the next one, a - the share of the way */
static void lr_between(const float* base, const float* way, float a) {
    if (!s_shUboMap) return;
    float* W = s_shUboMap + SH_UBO_LMLM; a = a < 0.f ? 0.f : a > 1.f ? 1.f : a;
    for (int b = 0; b < LR_LAMPS; b++) {
        for (int u = 0; u < 3; u++) W[b * 4 + u] = base[b * 4 + u] + a * way[b * 4 + u];
        const float l = base[b * 4 + 3] + a * way[b * 4 + 3]; W[b * 4 + 3] = l < 0.f ? 0.f : l > 1.f ? 1.f : l;
    }
}
