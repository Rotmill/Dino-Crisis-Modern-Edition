/* ================================================================================================================================
 * 25.12.2026 - THE ROOM AS READY MESHES (pt_room_mesh.inl, included by pt_renderer.c; DC_STATIC_MESH).
 * His words: "one time everything is read - the rooms, the light, the maps, the meshes - and is ready"; "the polygons of one mesh, whole, read one by one
 * in real time"; "a room has still geometry and moving geometry: the pieces a script changes, the crates, a lift that rides".
 *
 * A PIECE is a group of polygons of the room's data. What a piece is - its corners, texture, colours, flags, the marks of the bake, the class of its texture, its
 * number in the tables - is read once, when the room is loaded (rm_prebuild: every group the bake, the table and the script know), into one mesh. On a tick
 * nothing of it is read again: the corners go through the matrix of the camera, four at a time, and into the stream. The still geometry stands at its place, a
 * moving piece comes with its own matrix - for both it is the same mesh and the same code, in play, in a cutscene and in Original.
 *
 * What is asked on a tick is only what a tick decides: where the piece stands, is it shown, how bright a blinking lamp is, which side of a polygon the camera
 * sees, what a camera or a cutscene of the bake hides (decided for the whole piece when that changes), who lies on whom (zc_*), and, where the bake has no
 * decisions of the Studio, which of the versions of a face is the camera's one. The data is watched as a whole: the records of a piece (one memcmp a tick) and
 * its places of the video memory (their versions); a polygon the game repaints is read again, alone.
 *
 * By themselves, by rl_emit_poly as before, go: a halo that turns to the camera, a grate that waits for the chain-link over it, a thing of DC_SMOOTH_EDGES,
 * a polygon moved by hand in F8, a screen of a strobe piece, and in Original the pieces the bake does not have.
 *
 * DC_STATIC_MESH=0 - every polygon by rl_emit_poly on every tick; =2 - the check: each polygon by both ways, number by number (the picture is the old one).
 * DC_STATIC_MESH_LOG=1 - the counts, DC_STATIC_MESH_LOG_N - once in so many ticks.
 * ================================================================================================================================ */
#if defined(__clang__) || defined(__GNUC__)
#include <x86intrin.h>
#else
#include <intrin.h>
#endif
typedef char rm_vf_chk[(RR_VF == 13) ? 1 : -1];
typedef struct DcStaticRun { float *v; uint32_t *pv; int cap, seq, seq_top; float xymax; } DcStaticRun;     /* the same in gpu_vk_raster.cpp */
extern int  dcvk_static_begin(DcStaticRun *r);
extern void dcvk_static_end(const DcStaticRun *r, int ntri, float y0, float y1);
extern int  dcvk_static_seq0(void);
extern int  dcvk_static_tail(int from, const float **v, const float **rv, const uint32_t **pv, int *ndraws, int *seq);
extern void dc_camfb_add_n(const float *m9, int n);
extern int  dc_camfb_wn(void);

/* ---- what a polygon is (never changes while the data stands) ---- */
#define RMF_BK     0x00000001u   /* of a group of the bake */
#define RMF_STILL  0x00000002u   /* ... whose decisions are the Studio's: the rules of the walk are silent */
#define RMF_LIVE   0x00000004u   /* the rules that choose between the versions of a face are asked (the bake has no decisions, or a piece of the plot) */
#define RMF_BKD    0x00000008u   /* a piece of the plot the Studio moved: the step of the order is not added */
#define RMF_SH     0x00000010u   /* a plane the Studio moved, twin_lose: rm_shift */
#define RMF_DKEY   0x00000020u   /* in the list of the decals (F8) */
#define RMF_SI     0x00000040u   /* in the player's list of the Z-fight (F8) */
#define RMF_GLF    0x00000080u   /* a triangle of a light fixture (glfix_drawn) */
#define RMF_NRM    0x00000100u   /* the normals of its corners come from the bake */
#define RMF_GREEN  0x00000200u   /* chain-link: a grate behind it is not drawn (mt_flush) */
#define RMF_SEE    0x00000400u   /* see-through by its command */
#define RMF_GEN    0x00000800u   /* not for the straight way into the stream: see-through, normals, a grate, blood, a 15 bit page */
#define RMF_GLOW   0x00001000u   /* may be the glow of a ceiling lamp (rl_lamp_glow) */
#define RMF_SMIX   0x00002000u   /* a screen: of a strobe piece - by itself */
#define RMF_DTH1   0x00004000u   /* a grate drawn as chain-link: its map's place in the flags */
#define RMF_DTH2   0x00008000u   /* a checkered grate: its map's place in the palette */
#define RMF_ALPHA  0x00010000u   /* the texture has holes */
#define RMF_ZKEEP  0x00020000u   /* what is left of a pair of grates */
#define RMF_GS     0x00040000u   /* glows by itself while the game does not animate its colours (gs_anim) */
#define RMF_RB     0x00080000u   /* may carry the mark "reflected with the creatures" */
#define RMF_SELF   0x00100000u   /* by rl_emit_poly always */
#define RMF_MT2    0x00200000u   /* a grate: waits for the end of the walk (mt_flush) - by rl_emit_poly */
#define RMF_LIT    0x00400000u   /* a light in the mirror of the floor: glows, adds */
#define RMF_ASKB   0x00800000u   /* one of a back to back pair: is the other one in play */
#define RMF_SKY    0x01000000u   /* the dome of the sky, without the light of the room */
#define RMF_SKYR   0x02000000u   /* the dome of the sky */
enum { RMR_HID, RMR_DRAW, RMR_CUT, RMR_NOTE, RMR_SELF };                /* the answer for the state of the walk: not there; drawn; only the pairs know of it; only the notes; by itself */
enum { RMB_DRAW = 1, RMB_GONE = 2, RMB_LIST = 3, RMB_PAIR = 4, RMB_ASK = 8 };   /* its back: drawn; put away; drawn by the player's list; the twin shows it; ask the twin */
enum { RMG_CUT = 1, RMG_SL = 2, RMG_CON = 4 };                          /* cut at the eye; cut by the camera the game's one leaves; the console's rule; g4m << 4 */
typedef struct RmPk {
    float    mx[4], my[4], mz[4];                 /* the corners; the fourth of a triangle repeats its last one */
    uint32_t rec, fl, hit_gp, dkey;
    int32_t  zs, cam, hit_g, hit_i;               /* its slot of the twins' table; its first triangle of the camera list; its place in the bake */
    int8_t   semi; uint8_t nv, ntri, run, g4;
    uint8_t  bk[2];                               /* the back side: without a twin in the walk, with it */
    uint8_t  fre;                                 /* 26.12.2026: holes and nothing solid right behind it (dc_room_free_sync): 0 - not asked, 1 - no, 2 - yes */
} RmPk;
typedef struct RmPx {                             /* what is needed seldom */
    float    mv[3], zv[3];                        /* the Studio's move, the move of twin_lose */
    float    u[4], v[4], c[4][3];
    int      f0, f1, hi[3], pg;                   /* the flags before the marks and with them; the additions to the page and the palette; the class of the texture in the page */
    uint32_t zkey;
    int32_t  si, sie, sm_i;
    int16_t  tc;                                  /* the class of the texture, -1 - not asked */
    uint16_t tp, cl;
    uint8_t  cmd, bkb, one, own2, nod;            /* nod: of the bake and still - the offsets of F8 do not move it */
    uint8_t  psk, sdk, mvk;                       /* the depth of the moved plane: 1 mv, 2 zv, 3 the usual step; the side of the painter's number is told; the move: 1 in 3D, 2 by depth */
    uint8_t  zhid;                                /* in the table "hide" of the Z-fight */
    uint8_t  gs;                                  /* the mark "glows by itself" now */
    uint8_t  b[8];                                /* the blocks of the video memory: texture x0 x1 y0 y1, palette x0 x1 y, - */
} RmPx;
typedef struct RmPiece {
    const uint8_t *mem; uint32_t tri, quad; int nt, nq, world;
    unsigned gen, wgen;                           /* the data it was read from; the state of the walk it was decided for */
    int      n, ok, next;
    RmPk *k; RmPx *x; float *tv, *cam; uint8_t *snap; void *block;
    float    lo[3], hi[3];                        /* the bounds of what is not hidden */
    long     walk; unsigned vg; uint64_t blk[8];
    float    dim;                                 /* the brightness gs_anim was told */
    long     seen;                                /* 26.12.2026: the walk that has drawn it (dc_room_solid_on) */
    int      ngs, nsee, ckey, cocut, ckeep, hull;
    unsigned glf; uint32_t glf_sig; int glf_src;
    uint8_t  leaf; float leaf_lo[3], leaf_hi[3];      /* 28.12.2026 (rm_leaf_between): 1 - not a leaf of a door, 2..4 - one, its thin side 0..2; its bounds */
    uint8_t  thin, thin_s; float thin_at[12];      /* 28.12.2026 (rm_thin_own): a piece with a turn of its own: 1 - not thin, 2 - rods, 3 - a plate; at this place: 1 - the collision holds it, 2 - it does not */
} RmPiece;
#define RM_HN 1024
static RmPiece *s_rm_p = NULL; static int s_rm_n = 0, s_rm_pcap = 0; static int s_rm_hash[RM_HN];
static int      s_rm_mode = -1, s_rm_ok = 0, s_rm_bk = 0, s_rm_mod = 0, s_rm_f8 = 0;      /* s_rm_f8: the list of the small polygons is wanted - the window of F8 shows it, or the player has moved some */
static unsigned s_rm_gen = 1, s_rm_wgen = 1;
static uint64_t s_rm_sig = 0, s_rm_room = 0; static long s_rm_walk = -1;
typedef struct RmWs {                             /* what of the walk decides the hiding and the sides: when it changes, the pieces decide again */
    uint64_t hid, one, dcl;
    uint32_t ocm, slm;
    int32_t  orig, sor, one_co, ccp, ccpb, gc2, g4, oc, ts, tsc1, tsa, scene, shape, zfs2, con, play, ocop, nocon, opairs, obm;
} RmWs;
static RmWs s_rm_w;
#define RM_NPART 11
static uint64_t s_rm_part[RM_NPART];
static const char *const s_rm_partn[RM_NPART] = { "class-lists", "room", "room-table", "switches", "bake-state", "bake-groups", "bake-counts", "dynamic-list", "zfight", "zfight-user", "pairs" };
static struct {
    long fast, gen, hid, self, tri, gtri, build, built_p, ram, vram, state, walks, ok, sig, st, prep, why; double bms, pms;
    long partc[RM_NPART], chk, bad, pieces, nochk;
} s_rm_st;
static double rm_ms(void) { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return (double)c.QuadPart * 1000.0 / (double)f.QuadPart; }
static void rm_env(void) {
    if (s_rm_mode >= 0) return;
    const char *e = getenv("DC_STATIC_MESH");
    s_rm_mode = e ? atoi(e) : 1; if (s_rm_mode < 0 || s_rm_mode > 2) s_rm_mode = 1;
    fprintf(stderr, "room mesh: every piece of the room, still or moving, is read once, when the room is loaded, into a ready mesh; a tick only moves it by its matrix - %s (DC_STATIC_MESH=0 - polygon by "
                    "polygon on every tick, 2 - both ways, number by number)%c", s_rm_mode == 1 ? "on" : s_rm_mode == 2 ? "check" : "off", 10);
}
static int rm_debug(void) {                       /* the switches of the measurements look at a polygon on its old way */
    static int v = -1;
    if (v < 0) {
        static const char *const one[] = { "DC_LAMP_DBG", "DC_PAIR_RECT_DBG", "DC_OC_DBG", "DC_ROOM_ZBIAS_MAX_OURS", "DC_SBU_DBG", "DC_SCENE_WIDE_DBG", "DC_ORIG_DROP_DBG", "DC_RL_UNLIT_DBG", "DC_ORIG_NEAR_CLIP" };
        v = 0;
        for (int i = 0; i < (int)(sizeof one / sizeof one[0]); i++) { const char *e = getenv(one[i]); if (e && *e && *e != '0') v = 1; }
    }
    return v;
}
/* the name of the data: while it is the same, the pieces stand as they were read */
static uint64_t rm_signature(uint64_t part[RM_NPART]) {
    extern unsigned dc_tex_class_gens(void);
    uint64_t h;
#define RM_B() (h = 1469598103934665603ull)
#define RM_H(x) do { h ^= (uint64_t)(x); h *= 1099511628211ull; } while (0)
    RM_B(); RM_H(dc_tex_class_gens()); part[0] = h;
    RM_B(); RM_H(dc_room_stcode()); RM_H(dc_room_effective()); RM_H(s_room_by_lba); part[1] = h;
    RM_B(); RM_H(s_rrm_sig); RM_H((uintptr_t)s_rsub_mem); RM_H(s_rsub_len); part[2] = h;
    RM_B(); RM_H(g_dc_orig_mode); RM_H(bsm_relight_keep()); RM_H(g_dc_blood_orig); RM_H(dc_sky_lit()); RM_H(rl_semi_fade_on()); RM_H(gs_on()); part[3] = h;
    RM_B(); RM_H(s_bk_gen); RM_H(s_bk_st); RM_H(s_bk_gn); RM_H(s_rm_bk); RM_H(s_bk_rules_live); RM_H(s_bk_tw_dirty); part[4] = h;
    RM_B();
    for (int i = 0; i < s_bk_gn && i < BK_GMAX; i++) {
        const BkGroup *g = &s_bk_g[i];
        RM_H(g->gp); RM_H(g->ok | (g->never ? 2 : 0) | (g->lift ? 4 : 0) | (g->force ? 8 : 0)); RM_H(g->fk); RM_H(g->ntw);
        RM_H((uintptr_t)g->tw); RM_H((uintptr_t)g->mk); RM_H((uintptr_t)g->mv); RM_H((uintptr_t)g->one); RM_H((uintptr_t)g->sm);
    }
    part[5] = h;
    RM_B(); RM_H(s_bk_ttn); RM_H(s_bk_otn); RM_H(s_bk_none); RM_H(s_bk_ntwz); RM_H(s_bk_nown2); RM_H(s_bk_smn); RM_H(s_bk_xl_nr); RM_H(s_bksm_nrm); RM_H(s_bk_nlh); part[6] = h;
    RM_B(); RM_H(s_dyn_sig); RM_H(s_dyn_sig == s_ss_sig); RM_H(s_dyn_n); for (int i = 0; i < s_dyn_n && i < DYN_MAX; i++) RM_H(s_dyn_gp[i]); part[7] = h;
    RM_B(); RM_H(s_smx_zfx); RM_H(s_zc_on); RM_H(s_zc_twin_on); for (int i = 0; i < 32; i++) if (s_subst[i].valid) { RM_H(i); RM_H(s_subst[i].cl); RM_H(s_subst[i].wu); RM_H(s_subst[i].wv); RM_H(s_subst[i].scale4); } part[8] = h;
    RM_B(); RM_H(s_zfs_n); RM_H(s_zfs_gen); for (int i = 0; i < s_zfs_n && i < ZFS_MAX; i++) { RM_H(s_zfs[i].key); RM_H(s_zfs[i].off); RM_H(s_zfs[i].hide); } part[9] = h;
    RM_B(); RM_H(s_b2b_n); RM_H(s_uvn_n); RM_H(s_po_room); RM_H(s_po_lo); RM_H(s_po_hi); part[10] = h;
    RM_B(); for (int i = 0; i < RM_NPART; i++) RM_H(part[i]);
#undef RM_H
#undef RM_B
    return h;
}
/* ---- reading a polygon: once ---- */
static uint32_t rm_decal_key(const int mm[4][3], int nv) {        /* the plane and the place of a small face: its cluster in the list of the decals (as in rl_emit_poly) */
    static int smax = -1;
    if (smax < 0) { const char *e = getenv("DC_SIGN_MAX"); smax = e ? atoi(e) : 900; }
    if (smax <= 0) return 0u;
    int mn[3] = { mm[0][0], mm[0][1], mm[0][2] }, mx[3] = { mm[0][0], mm[0][1], mm[0][2] };
    for (int k = 1; k < nv; k++) for (int a = 0; a < 3; a++) { if (mm[k][a] < mn[a]) mn[a] = mm[k][a]; if (mm[k][a] > mx[a]) mx[a] = mm[k][a]; }
    int big = mx[0] - mn[0];
    if (mx[1] - mn[1] > big) big = mx[1] - mn[1];
    if (mx[2] - mn[2] > big) big = mx[2] - mn[2];
    if (big <= 0 || big > smax) return 0u;
    const float e1x = (float)(mm[1][0] - mm[0][0]), e1y = (float)(mm[1][1] - mm[0][1]), e1z = (float)(mm[1][2] - mm[0][2]);
    const float e2x = (float)(mm[2][0] - mm[0][0]), e2y = (float)(mm[2][1] - mm[0][1]), e2z = (float)(mm[2][2] - mm[0][2]);
    float nx = e1y*e2z - e1z*e2y, ny = e1z*e2x - e1x*e2z, nz = e1x*e2y - e1y*e2x;
    const float nl = sqrtf(nx*nx + ny*ny + nz*nz);
    if (!(nl > 1e-4f)) return 0u;
    nx /= nl; ny /= nl; nz /= nl;
    const float cx = (float)(mn[0] + mx[0]) * 0.5f, cy = (float)(mn[1] + mx[1]) * 0.5f, cz = (float)(mn[2] + mx[2]) * 0.5f;
    if (nz < 0.f || (nz == 0.f && (ny < 0.f || (ny == 0.f && nx < 0.f)))) { nx = -nx; ny = -ny; nz = -nz; }
    const int qx = (int)lroundf(nx * 8.f), qy = (int)lroundf(ny * 8.f), qz = (int)lroundf(nz * 8.f);
    const float dpl = nx*cx + ny*cy + nz*cz;
    const int qd = (int)floorf(dpl / 96.f), px = (int)floorf(cx / 768.f), py = (int)floorf(cy / 768.f), pz = (int)floorf(cz / 768.f);
    uint32_t key = ((uint32_t)(qx + 16)) ^ ((uint32_t)(qy + 16) << 6) ^ ((uint32_t)(qz + 16) << 12) ^ ((uint32_t)qd * 2654435761u)
                 ^ ((uint32_t)px * 40503u) ^ ((uint32_t)py * 131071u) ^ ((uint32_t)pz * 524287u);
    return key ? key : 1u;
}
static int rm_in_b2b(uint32_t rec) {
    rec &= 0x1FFFFFu;
    int lo = 0, hi = s_b2b_n;
    while (lo < hi) { const int m = (lo + hi) >> 1; if (s_b2b_rec[m] < rec) lo = m + 1; else hi = m; }
    return lo < s_b2b_n && s_b2b_rec[lo] == rec;
}
static void rm_gs(RmPiece *P, int i) {           /* does the game animate the colours of a glowing polygon: its colours and brightness now (gs_anim) */
    RmPk *k = &P->k[i]; RmPx *x = &P->x[i];
    const uint32_t coff = (k->nv == 3) ? (k->rec + 28u) : (k->rec + 36u);
    uint32_t sig = 2166136261u;
    for (int q = 0; q < k->nv; q++) { sig ^= rrm_u32(P->mem, coff + (uint32_t)q * 4u) & 0xFFFFFFu; sig *= 16777619u; }
    sig ^= (uint32_t)(P->dim * 4096.f); sig *= 16777619u;
    x->gs = gs_anim(s_bk_st, k->rec, sig) ? 0 : 1;
    for (int t = 0; t < 2; t++) for (int j = 0; j < 3; j++) P->tv[(size_t)i * 78u + (size_t)(t * 39 + j * RR_VF + 11)] = (float)(x->f1 + (x->gs ? 65536 : 0));
}
static uint32_t s_rm_fbit[16384];                 /* 26.12.2026: the polygons that are cut near the lens (RmPk.fre 2), by their address from 0x100000 on, 4 bytes a bit; cleared with the data of the room */
static void rm_fre_set(uint32_t rec) { const uint32_t a = (rec - 0x100000u) >> 2; if (rec >= 0x100000u && a < 16384u * 32u) s_rm_fbit[a >> 5] |= 1u << (a & 31u); }
static int rm_fre_is(uint32_t rec) { const uint32_t a = (rec - 0x100000u) >> 2; return rec >= 0x100000u && a < 16384u * 32u && ((s_rm_fbit[a >> 5] >> (a & 31u)) & 1u); }
static void rm_fact(RmPiece *P, int i) {
    static const int T3[2][3] = { { 0, 1, 2 }, { 1, 3, 2 } };
    static int dith_on = -1;
    if (dith_on < 0) { const char *e = getenv("DC_DEDITHER"); dith_on = (e && *e == '0') ? 0 : 1; }
    extern int dc_tex_has_alpha_pub(uint16_t tpage, uint16_t cl, const int *u, const int *v, int n);
    extern int dc_tex_class_pub(uint16_t tpage, uint16_t cl, const int *u, const int *v, int n);
    extern int dc_tex_dither_pub2(uint16_t tpage, uint16_t cl, const int *u, const int *v, int n, float *rgb, int *phase, unsigned *zone15);
    extern int dc_mesh_subst_get(uint16_t tpage, int *wu, int *wv, uint16_t *cl, int *scale4);
    const uint8_t *ram = P->mem;
    RmPk *k = &P->k[i]; RmPx *x = &P->x[i];
    const int nv = i < P->nt ? 3 : 4, cam = k->cam;
    const uint32_t rec = nv == 3 ? P->tri + (uint32_t)i * 40u : P->quad + (uint32_t)(i - P->nt) * 52u;
    memset(k, 0, sizeof *k); memset(x, 0, sizeof *x);
    k->rec = rec; k->nv = (uint8_t)nv; k->ntri = (uint8_t)(nv == 4 ? 2 : 1); k->zs = -1; k->cam = cam; k->hit_g = k->hit_i = -1; k->semi = -1; k->fre = rm_fre_is(rec) ? 2 : 0;
    x->si = x->sie = x->sm_i = -1; x->tc = -1;
    const uint32_t coff = (nv == 3) ? (rec + 28u) : (rec + 36u);
    const uint16_t tp = rrm_u16(ram, (nv == 3) ? rec + 24u : rec + 32u), cl = rrm_u16(ram, (nv == 3) ? rec + 26u : rec + 34u);
    const uint32_t cmd = rrm_u32(ram, coff) >> 24;
    uint32_t fl = 0;
    /* the bake */
    uint8_t bkb = 0; const float *bkmv = NULL;
    const int bk = s_rm_bk && bk_poly(rec, nv, &bkb, &bkmv);
    const int dyn = bk && md_dyn(s_bk_hit_gp), still = !s_bk_rules_live && (bk ? !dyn : (s_rm_bk && sk_own_rec(rec)));      /* 26.12.2026: the studio's own piece too (sk_own_rec) */
    const float *mv3 = NULL;
    if (bk) {
        k->hit_gp = s_bk_hit_gp; k->hit_g = s_bk_hit_g; k->hit_i = s_bk_hit_i;
        const int g = k->hit_g, gi = k->hit_i;
        const int rmv = bkmv && bk_rmv_of(g, gi) && bk_rule_move_depth_on(), tz = bk_twz_of(g, gi), bkd = !still && !s_bk_rules_live && bkmv && bk_dyn_depth_on();
        mv3 = rmv ? NULL : bkmv;
        fl |= RMF_BK | (still ? RMF_STILL : 0u) | (bkd ? RMF_BKD : 0u);
        x->one = (uint8_t)(bk_one_of(g, gi) ? 1 : 0); x->own2 = (uint8_t)(bk_own_two_of(g, gi) ? 1 : 0); x->bkb = bkb; x->nod = (uint8_t)(dyn ? 0 : 1);
        if (bkmv) { x->mvk = rmv ? 2 : 1; memcpy(x->mv, bkmv, sizeof x->mv); }
        if (P->world) {
            if (rmv && (still || bkd)) x->psk = 1;
            else if (tz) { const float *zm = bk_zmv_of(g, gi); x->psk = zm ? 2 : 3; if (zm) memcpy(x->zv, zm, sizeof x->zv); }
            x->sdk = (still || bkd || tz) ? 1 : 0;
            if (x->psk || (x->sdk && x->mvk == 1)) fl |= RMF_SH;
        }
    }
    if (!still) fl |= RMF_LIVE; else fl |= RMF_STILL;
    /* the corners */
    int mm[4][3], uu[4], vv[4];
    for (int q = 0; q < nv; q++) {
        const uint32_t vo = rec + (uint32_t)q * 8u;
        float mx = (float)rrm_s16(ram, vo), my = (float)rrm_s16(ram, vo + 2), mz = (float)rrm_s16(ram, vo + 4);
        if (mv3) { mx += mv3[0]; my += mv3[1]; mz += mv3[2]; }
        k->mx[q] = mx; k->my[q] = my; k->mz[q] = mz;
        mm[q][0] = (int)mx; mm[q][1] = (int)my; mm[q][2] = (int)mz;
        uu[q] = ram[vo + 6]; vv[q] = ram[vo + 7];
    }
    for (int q = nv; q < 4; q++) { k->mx[q] = k->mx[nv - 1]; k->my[q] = k->my[nv - 1]; k->mz[q] = k->mz[nv - 1]; mm[q][0] = mm[nv - 1][0]; mm[q][1] = mm[nv - 1][1]; mm[q][2] = mm[nv - 1][2]; uu[q] = uu[nv - 1]; vv[q] = vv[nv - 1]; }
    for (int t = 0; t < k->ntri; t++) for (int j = 0; j < 3; j++) { float *m = P->cam + (size_t)(cam + t) * 9u + j * 3; const int c = T3[t][j]; m[0] = (float)mm[c][0]; m[1] = (float)mm[c][1]; m[2] = (float)mm[c][2]; }
    /* the colours */
    const BkSmooth *bsm = bk ? bk_smooth_of(k->hit_g, k->hit_i, nv, ram, coff) : NULL;
    const int sm_r = bsm ? -1 : sm_find(ram, rec, nv, tp, cl), po_op = po_find(ram, rec, nv);
    for (int q = 0; q < nv; q++) {
        RRVert w; memset(&w, 0, sizeof w);
        const uint32_t c = rrm_u32(ram, coff + (uint32_t)q * 4u);
        w.r = (float)(c & 255); w.g = (float)((c >> 8) & 255); w.b = (float)((c >> 16) & 255);
        if (bsm) { w.r = (float)bsm->rgb[q][0]; w.g = (float)bsm->rgb[q][1]; w.b = (float)bsm->rgb[q][2]; }
        rl_blood_red(c, &w);
        rl_blood_decal(ram, coff, &w);
        x->u[q] = (float)uu[q]; x->v[q] = (float)vv[q]; x->c[q][0] = w.r; x->c[q][1] = w.g; x->c[q][2] = w.b;
    }
    x->tp = tp; x->cl = cl; x->cmd = (uint8_t)cmd;
    /* the texture: see-through, holes, what it is made of */
    const int semi = (cmd & 0x02u) ? (int)((tp >> 5) & 3u) : -1;
    int flags = semi >= 0 ? 3 : 1, dth = 0;
    k->semi = (int8_t)semi;
    if (semi >= 0) fl |= RMF_SEE;
    const int onesided = rl_room_onesided(), alpha = onesided && dc_tex_has_alpha_pub(tp, cl, uu, vv, nv), tc = dc_tex_class_pub(tp, cl, uu, vv, nv);
    if (alpha) fl |= RMF_ALPHA;
    if (semi < 0 && (tc & 3) == 3 && (tc & 8)) fl |= RMF_SMIX;
    if ((semi >= 0 && P->n <= smx_bb_max()) || (semi >= 0 && ga_on() && ga_is_glow((const int (*)[3])mm, nv, semi, P->n)) || sm_r >= 0) fl |= RMF_SELF;
    if (alpha || !onesided || !still) {
        const uint8_t *mvp = zf_vptr(rec, nv); const int mc = mvp ? mt_class(mvp, nv) : 0;
        if (mc == 1 && (alpha || !onesided)) fl |= RMF_GREEN;
        if (mc == 2 && !still) fl |= RMF_MT2;
    }
    if (dith_on) {
        float drgb[3] = { 0.f, 0.f, 0.f }; int dph = 0, swu = 0, swv = 0, ssc4 = 4; unsigned dz15 = 0; uint16_t scl = 0;
        const int dval = dc_tex_dither_pub2(tp, cl, uu, vv, nv, drgb, &dph, &dz15);
        if (dval >= 1 && dc_mesh_subst_get(tp, &swu, &swv, &scl, &ssc4) && (scl & 0x3F) >= 48 && ((scl >> 6) & 0x1FF) >= 496 && swu <= 240 && swv <= 240 && !(swu & 15) && !(swv & 15)) {
            if (ssc4 < 1 || ssc4 > 31) ssc4 = 4;
            flags += 256 + 1024 + (ssc4 << 11); dth = 1; fl |= RMF_DTH1;
            x->hi[0] = ((swu >> 4) << 16) | ((swv >> 4) << 20); x->hi[1] = ((scl & 0x3F) - 48) << 20; x->hi[2] = (((scl >> 6) & 0x1FF) - 496) << 20;
        } else if (dval == 1) {
            const int z12 = (int)((dz15 >> 1) & 15u) | ((int)((dz15 >> 6) & 15u) << 4) | ((int)((dz15 >> 11) & 15u) << 8);
            flags += 256 + 512 + (dph ? 4194304 : 0) + (z12 << 10); dth = 2; fl |= RMF_DTH2;
        }
    }
    if ((semi == 1 || semi == 3) && !(flags & (256 | 512 | 1024 | 131072))) fl |= RMF_GLOW;
    int roomed = 0;
    if (!(flags & 1024) && !x->hi[0]) {
        x->tc = (int16_t)tc;
        x->pg = ((tc & 3) << 21) | ((tc & 4) ? (1 << 23) : 0);
        if ((tc & 8) && ((tp >> 7) & 3) != 2) x->pg |= 1 << 20;
        if ((tc & 16) && ((tp >> 7) & 3) != 2) x->pg |= 1 << 19;
        if ((tc & 64) && ((tp >> 7) & 3) != 2) x->pg |= 1 << 18;      /* 29.12.2026: water */
        roomed = (tc & 32) != 0;
    }
    if ((x->tc >= 0 && (x->tc & 4)) || semi == 1 || semi == 3) fl |= RMF_LIT;
    x->f0 = flags;
    const int sky = sky_rec(ram, rec);
    if (sky) fl |= RMF_SKYR | (dc_sky_lit() ? 0u : RMF_SKY);
    if ((x->pg & (1 << 23)) && !roomed && !(flags & (256 | 512 | 1024 | 8192)) && gs_on()) fl |= RMF_GS;
    if (bsm && s_bksm_nrm && semi < 0 && !(flags & (256 | 512 | 1024 | 4096)) && !bsm_relight_keep()) { fl |= RMF_NRM; x->sm_i = (int)(bsm - s_bk_sm); }
    if (po_op && !(flags & (256 | 512 | 1024 | 16384))) flags += 16384;
    if (semi >= 0 && !(flags & (256 | 512 | 1024 | 262144)) && rl_semi_fade_on()) flags += 262144;
    if ((fl & RMF_SKY) && !(flags & (256 | 512 | 1024 | 2048 | 8192))) flags += 2048;
    if (bdec_any() && bdec_kind(tp, cl, (int)cmd) && !(flags & 32768)) flags += 32768;
    if (!(flags & (256 | 512 | 1024 | 8192 | 32768 | 1048576))) fl |= RMF_RB;
    x->f1 = flags;
    if (semi >= 0 || dth || (fl & RMF_NRM) || (flags & (2 | 8 | 16 | 64 | 128 | 8192 | 32768 | 8388608)) || ((flags & 1) && ((tp >> 7) & 3) == 2)) fl |= RMF_GEN;
    for (int t = 0; t < 2; t++) for (int j = 0; j < 3; j++) {
        const int c = T3[t][j]; float *o = P->tv + (size_t)i * 78u + (size_t)(t * 39 + j * RR_VF);
        o[0] = o[1] = o[7] = o[12] = 0.f; o[2] = x->u[c]; o[3] = x->v[c]; o[4] = x->c[c][0]; o[5] = x->c[c][1]; o[6] = x->c[c][2];
        o[8] = (float)(tp | x->hi[0] | x->pg); o[9] = (float)(((cl & 0x3F) * 16) | x->hi[1]); o[10] = (float)(((cl >> 6) & 0x1FF) | x->hi[2]); o[11] = (float)flags;
    }
    /* the lists of the room it is in */
    if (P->world) {
        k->dkey = rm_decal_key((const int (*)[3])mm, nv); if (k->dkey) fl |= RMF_DKEY;
        x->zkey = zf_rec_key(ram, rec, nv);
        if (x->zkey) {
            x->zhid = (uint8_t)(s_zf_hide_n > 0 && zf_hidden(x->zkey) ? 1 : 0);
            if (zf_keep_on() && zf_keep_has(x->zkey)) fl |= RMF_ZKEEP;
            if (s_zfs_n > 0) x->si = zfs_find(x->zkey);
            if (x->si >= 0) fl |= RMF_SI;
            x->sie = (bk && !dyn) ? -1 : x->si;
        }
    }
    if (s_b2b_n > 0 && rm_in_b2b(rec)) fl |= RMF_ASKB;
    /* its places in the video memory */
    {   int u0 = 255, u1 = 0, v0 = 255, v1 = 0;
        for (int q = 0; q < nv; q++) { if (uu[q] < u0) u0 = uu[q]; if (uu[q] > u1) u1 = uu[q]; if (vv[q] < v0) v0 = vv[q]; if (vv[q] > v1) v1 = vv[q]; }
        const int md = (tp >> 7) & 3, sh = md == 0 ? 2 : md == 1 ? 1 : 0, px = (tp & 15) * 64, py = ((tp >> 4) & 1) * 256, cx = (cl & 0x3F) * 16, cy = (cl >> 6) & 0x1FF;
        int x1 = (px + (u1 >> sh)) >> 6, c1 = (cx + (md == 0 ? 15 : 255)) >> 6; if (x1 > 15) x1 = 15; if (c1 > 15) c1 = 15;
        x->b[0] = (uint8_t)((px + (u0 >> sh)) >> 6); x->b[1] = (uint8_t)x1; x->b[2] = (uint8_t)((py + v0) >> 4); x->b[3] = (uint8_t)((py + v1) >> 4);
        x->b[4] = (uint8_t)(cx >> 6); x->b[5] = (uint8_t)(md >= 2 ? (cx >> 6) : c1); x->b[6] = (uint8_t)(cy >> 4);
        if (dth == 1) { x->b[0] = (uint8_t)(px >> 6); x->b[1] = (uint8_t)((px + 63) >> 6); x->b[2] = (uint8_t)(py >> 4); x->b[3] = (uint8_t)((py + 255) >> 4); }      /* the chain-link stands elsewhere on the page */
        for (int by = x->b[2]; by <= x->b[3]; by++) for (int bx = x->b[0]; bx <= x->b[1]; bx++) P->blk[(by * 16 + bx) >> 6] |= 1ull << ((by * 16 + bx) & 63);
        for (int bx = x->b[4]; bx <= x->b[5]; bx++) P->blk[(x->b[6] * 16 + bx) >> 6] |= 1ull << ((x->b[6] * 16 + bx) & 63);
    }
    k->fl = fl;
    if (fl & RMF_GS) rm_gs(P, i);
    s_rm_st.build++;
}
/* ---- the walk decides for a whole piece: what is hidden, which backs are drawn ---- */
static void rm_ws_take(void) {
    extern int dc_twosided_scene_off(void), dc_scene_cull_as_play(void), dc_orig_play(void);
    static int ncull = -1;
    if (ncull < 0) { const char *e = getenv("DC_NATIVE_CAM_CULL"); ncull = (e && *e == '0') ? 0 : 1; }
    RmWs w; memset(&w, 0, sizeof w);
    w.orig = g_dc_orig_mode ? 1 : 0; w.sor = rl_sor() ? 1 : 0; w.one_co = rl_cut_orig_onesided() ? 1 : 0;
    const int off = dc_twosided_scene_off(), as = dc_scene_cull_as_play();
    w.ccpb = ncull && ((w.sor && !as) || off); w.ccp = ncull && (w.orig || (w.sor && !as) || off);
    w.gc2 = rl_gamecam_twosided_ok() ? 1 : 0;
    if (s_g4_fr.live) {
        w.g4 = 1; w.hid = s_g4_fr.hid; w.one = s_g4_fr.one; w.oc = s_g4_fr.oc >= 0; w.ocm = w.oc ? s_g4_fr.ocm : 0u; w.slm = g4sl_mask();
        w.scene = s_g4_fr.scene ? 1 : 0; w.shape = s_g4_fr.shape ? 1 : 0; w.nocon = g4_on_nocon(); w.opairs = g4_on_opairs();
    }
    w.ts = s_g4_fr.ts; w.tsc1 = s_g4_fr.tsc1; w.tsa = s_g4_fr.tsa;
    w.obm = ob_modern_on() ? 1 : 0; w.con = (w.orig || w.sor) ? 1 : 0; w.play = w.orig && dc_orig_play(); w.ocop = (s_oc_on || s_op_ready) ? 1 : 0;
    for (int i = 0; i < s_zfs_n && i < ZFS_MAX; i++) if (s_zfs[i].hide == 2) { w.zfs2 = 1 + zfs_hide_now(i); break; }
    dclov_load(); for (int i = 0; i < s_dclov_n; i++) w.dcl += ((uint64_t)s_dclov[i].key * 0x9E3779B97F4A7C15ull) ^ (uint64_t)(int64_t)s_dclov[i].off;
    if (memcmp(&w, &s_rm_w, sizeof w)) { s_rm_w = w; if (!++s_rm_wgen) s_rm_wgen = 1u; }
}
static uint8_t rm_back(const RmPk *k, const RmPx *x, int twin, int tsd, int g4one, int bkm) {      /* the chain of rl_emit_poly, once for the state of the walk */
    extern int dc_tex_hazard_pub(uint16_t tpage, uint16_t cl, const int *u, const int *v, int n);
    extern int dc_tex_twosided_pub(uint16_t tpage, uint16_t cl, const int *u, const int *v, int n);
    static int st2 = -1, hz = -1;
    if (st2 < 0) { const char *e = getenv("DC_SEMI_TWOSIDED"); st2 = (e && *e == '0') ? 0 : 1; e = getenv("DC_HAZARD_TWOSIDED"); hz = (e && *e == '0') ? 0 : 1; }
    const RmWs *W = &s_rm_w; const int bk = (k->fl & RMF_BK) != 0, zkeep = (k->fl & RMF_ZKEEP) != 0;
    if (g4one || tsd == 1) return RMB_GONE;
    if (bk && x->one && tsd != 2) return RMB_GONE;
    if (tsd != 2 && !(bk && x->own2) && bk_tex_one(x->tp, x->cl, x->cmd)) return RMB_GONE;
    if (!rl_room_onesided()) return RMB_DRAW;
    const uint8_t ask = ((k->fl & RMF_ASKB) && !zkeep) ? RMB_ASK : 0;
    const int con = (W->one_co || (bkm ? W->ccpb : W->ccp)) && !zkeep, alpha = (k->fl & RMF_ALPHA) != 0;
    if (con || twin || (!alpha && !(st2 && k->semi >= 0))) {
        int uu[4], vv[4]; for (int q = 0; q < k->nv; q++) { uu[q] = (int)x->u[q]; vv[q] = (int)x->v[q]; }
        int keep = bk && (x->bkb & (W->orig ? BK_TWO_O : BK_TWO_M)), list = 0;
        if (!keep && !twin && bk_tex_two(x->tp, x->cl, x->cmd)) keep = 1;
        if (!keep && hz && ((bkm && !W->one_co) || W->gc2)) keep = dc_tex_hazard_pub(x->tp, x->cl, uu, vv, k->nv);
        if (!keep && !twin) keep = list = dc_tex_twosided_pub(x->tp, x->cl, uu, vv, k->nv);
        if (!keep && !twin && rl_disc_has(k->rec)) keep = 1;      /* 29.12.2026: the blades of a fan */
        if (!keep && tsd == 2 && !twin) keep = 1;
        if (!keep) return (uint8_t)(RMB_GONE | ask);
        if (list) return (uint8_t)(RMB_LIST | ask);
    }
    return (uint8_t)(RMB_DRAW | ask);
}
static void rm_decide(RmPiece *P, int i) {
    const RmWs *W = &s_rm_w;
    RmPk *k = &P->k[i]; const RmPx *x = &P->x[i]; const uint32_t fl = k->fl; const int bk = (fl & RMF_BK) != 0;
    k->run = RMR_DRAW; k->g4 = 0; k->bk[0] = k->bk[1] = RMB_DRAW;
    if (bk && (x->bkb & (W->orig ? BK_HIDE_O : BK_HIDE_M))) { k->run = RMR_HID; return; }
    int g4one = 0, g4cs = 0, g4m = 0, g4 = 0;
    if (bk && W->g4) {
        const BkGroup *G = &s_bk_g[k->hit_g]; const int gi = k->hit_i;
        const uint32_t oc = G->ocm ? G->ocm[gi] : 0u, ok = G->okm ? G->okm[gi] : 0u;
        const uint64_t gm = G->gm ? G->gm[gi] : 0ull;
        if (gm & W->hid) { k->run = RMR_HID; P->ckey++; return; }
        if (((oc & W->ocm) && !(ok & W->ocm)) || ((oc & W->slm) && !(ok & W->slm))) { k->run = (P->world && W->opairs) ? RMR_CUT : RMR_HID; P->cocut++; return; }
        g4one = (gm & W->one) != 0;
        if (W->oc) {
            const uint32_t om = W->ocm | W->slm, d1 = G->o1m ? (G->o1m[gi] & om) : 0u, d2 = G->o2m ? (G->o2m[gi] & om) : 0u;
            if (d1 && (!d2 || (d1 & (0u - d1)) <= (d2 & (0u - d2)))) g4cs = 1; else if (d2) g4cs = 2;
            if (g4cs == 1) g4one = 1; else if (g4cs == 2) g4one = 0;
        }
        const int keep = (ok & W->ocm) != 0;
        if (keep) P->ckeep++; else g4 |= RMG_CUT;
        if (W->slm && !(ok & W->slm)) g4 |= RMG_SL;
        if (W->nocon) g4m = keep ? 1 : (W->scene && W->shape) ? 1 : W->scene ? 2 : W->orig ? 3 : 0;
    }
    const int bkm = bk && W->orig && !W->sor && W->obm;
    if (W->con && g4m != 1 && !bkm) g4 |= RMG_CON;
    k->g4 = (uint8_t)(g4 | (g4m << 4));
    /* by itself */
    if ((fl & (RMF_SELF | RMF_MT2)) || (W->ocop && !bkm) || (W->play && !bkm) ||
        (x->sie >= 0 && s_zfs[x->sie].off) || (k->dkey && !x->nod && dclov_get(k->dkey))) { k->run = RMR_SELF; return; }
    if (P->world && (x->zhid || zfs_hide_now(x->sie)) && !(bk && (x->bkb & (W->orig ? BK_KEEP_O : BK_KEEP_M)))) k->run = RMR_NOTE;
    const int tsd = g4cs == 2 ? 2 : W->ts ? g4_tex_side(x->tp, x->cl, x->cmd) : 0;
    k->bk[0] = rm_back(k, x, 0, tsd, g4one, bkm); k->bk[1] = rm_back(k, x, 1, tsd, g4one, bkm);
}
static void rm_bounds(RmPiece *P, const RmPk *k) {
    for (int c = 0; c < k->nv; c++) {
        const float w[3] = { (float)(int)k->mx[c], (float)(int)k->my[c], (float)(int)k->mz[c] };
        for (int q = 0; q < 3; q++) { if (w[q] < P->lo[q]) P->lo[q] = w[q]; if (w[q] > P->hi[q]) P->hi[q] = w[q]; }
    }
}
static void rm_state(RmPiece *P) {
    P->ckey = P->cocut = P->ckeep = P->hull = 0;
    for (int q = 0; q < 3; q++) { P->lo[q] = 1e30f; P->hi[q] = -1e30f; }
    for (int i = 0; i < P->n; i++) {
        rm_decide(P, i);
        const RmPk *k = &P->k[i];
        if (k->run == RMR_DRAW || k->run == RMR_NOTE) { P->hull += k->nv; rm_bounds(P, k); }
    }
    P->wgen = s_rm_wgen; s_rm_st.state++;
}
/* ---- the pieces ---- */
static void rm_free_all(void) {
    for (int i = 0; i < s_rm_n; i++) free(s_rm_p[i].block);
    s_rm_n = 0; memset(s_rm_hash, 0, sizeof s_rm_hash);
}
static int rm_read(RmPiece *P) {                  /* the whole piece, once */
    const size_t n = (size_t)P->n, snapn = (size_t)P->nt * 40u + (size_t)P->nq * 52u;
    if (!P->block) {
        P->block = malloc(n * (sizeof(RmPk) + sizeof(RmPx) + 78u * sizeof(float)) + (size_t)(P->nt + 2 * P->nq) * 9u * sizeof(float) + snapn + 64u);
        if (!P->block) { P->ok = 0; return 0; }
        uint8_t *m = (uint8_t *)P->block;
        P->k = (RmPk *)m; m += n * sizeof(RmPk); P->x = (RmPx *)m; m += n * sizeof(RmPx); P->tv = (float *)m; m += n * 78u * sizeof(float);
        P->cam = (float *)m; m += (size_t)(P->nt + 2 * P->nq) * 9u * sizeof(float); P->snap = m;
    }
    if (P->nt) memcpy(P->snap, P->mem + P->tri, (size_t)P->nt * 40u);
    if (P->nq) memcpy(P->snap + (size_t)P->nt * 40u, P->mem + P->quad, (size_t)P->nq * 52u);
    memset(P->blk, 0, sizeof P->blk); P->ngs = P->nsee = 0; P->dim = s_rl_dim; P->glf = 0u;
    { extern unsigned dc_vg_now(void); P->vg = dc_vg_now(); }
    for (int i = 0; i < P->n; i++) {
        P->k[i].cam = i < P->nt ? i : P->nt + 2 * (i - P->nt); P->k[i].fre = 0;
        rm_fact(P, i);
        if (P->k[i].fl & RMF_GS) P->ngs++;
        if (P->k[i].fl & RMF_SEE) P->nsee++;
    }
    P->gen = s_rm_gen; P->wgen = 0u; P->walk = s_rl_walkseq; P->ok = 1; s_rm_st.built_p++; P->thin = P->thin_s = P->leaf = 0;
    return 1;
}
static int s_zfr_ask;                             /* the overlaps of the room are to be worked out again (zf_room_data) */
static uint64_t s_rm_chg[8]; static unsigned s_rm_vg0 = 0u, s_rm_vg1 = 0u;      /* the blocks of the video memory changed since the last walk: (vg0, vg1] */
static void rm_again(RmPiece *P, int i) {         /* the game repainted this polygon: it alone is read again */
    const uint32_t was = P->k[i].fl;
    rm_fact(P, i);
    if ((P->k[i].fl ^ was) & RMF_GS) P->ngs += (P->k[i].fl & RMF_GS) ? 1 : -1;
    if ((P->k[i].fl ^ was) & RMF_SEE) P->nsee += (P->k[i].fl & RMF_SEE) ? 1 : -1;
    if ((P->k[i].fl ^ was) & (RMF_ALPHA | RMF_DTH1 | RMF_DTH2)) s_zfr_ask = 1;
    P->glf = 0u;
    if (P->wgen == s_rm_wgen) { const int a = P->ckey, b = P->cocut, c = P->ckeep; rm_decide(P, i); P->ckey = a; P->cocut = b; P->ckeep = c; if (P->k[i].run == RMR_DRAW) rm_bounds(P, &P->k[i]); }
}
static void rm_watch(RmPiece *P) {                /* once a walk: is the data the same */
    extern const unsigned *dc_vg_blocks(void);
    P->walk = s_rl_walkseq;
    const size_t lt = (size_t)P->nt * 40u, lq = (size_t)P->nq * 52u;
    if (lt && memcmp(P->mem + P->tri, P->snap, lt)) {
        for (int i = 0; i < P->nt; i++) { const uint8_t *a = P->mem + P->tri + (size_t)i * 40u; uint8_t *b = P->snap + (size_t)i * 40u; if (memcmp(a, b, 40u)) { memcpy(b, a, 40u); rm_again(P, i); s_rm_st.ram++; } }
    }
    if (lq && memcmp(P->mem + P->quad, P->snap + lt, lq)) {
        for (int i = 0; i < P->nq; i++) { const uint8_t *a = P->mem + P->quad + (size_t)i * 52u; uint8_t *b = P->snap + lt + (size_t)i * 52u; if (memcmp(a, b, 52u)) { memcpy(b, a, 52u); rm_again(P, P->nt + i); s_rm_st.ram++; } }
    }
    if (P->vg != s_rm_vg1) {
        const unsigned *vb = dc_vg_blocks(); int hit = 0;
        if (P->vg == s_rm_vg0) { for (int w = 0; w < 8; w++) if (P->blk[w] & s_rm_chg[w]) hit = 1; }
        else for (int b = 0; b < 512 && !hit; b++) if (((P->blk[b >> 6] >> (b & 63)) & 1ull) && vb[b] > P->vg) hit = 1;
        if (hit) for (int i = 0; i < P->n; i++) {
            const uint8_t *q = P->x[i].b; int h = 0;
            for (int bx = q[4]; bx <= q[5]; bx++) if (vb[q[6] * 16 + bx] > P->vg) h = 1;
            for (int by = q[2]; by <= q[3] && !h; by++) for (int bx = q[0]; bx <= q[1]; bx++) if (vb[by * 16 + bx] > P->vg) h = 1;
            if (h) { rm_again(P, i); s_rm_st.vram++; }
        }
        P->vg = s_rm_vg1;
    }
}
static RmPiece *rm_get(const uint8_t *mem, uint32_t tri, int nt, uint32_t quad, int nq, int world) {
    if (nt < 0 || nq < 0 || nt + nq <= 0 || nt > 8000 || nq > 8000) return NULL;
    const uint32_t top = mem == s_rsub_mem ? RSUB_BASE + s_rsub_len : 0x200000u;
    if (!nt) tri = 0u;
    if (!nq) quad = 0u;
    if ((nt && tri + (uint32_t)nt * 40u > top) || (nq && quad + (uint32_t)nq * 52u > top)) return NULL;
    uint32_t h = ((tri ^ (quad * 31u) ^ ((uint32_t)nt << 20) ^ ((uint32_t)nq << 9) ^ (uint32_t)world) * 2654435761u) >> 22;
    int at = s_rm_hash[h];
    while (at) { RmPiece *P = &s_rm_p[at - 1]; if (P->mem == mem && P->tri == tri && P->quad == quad && P->nt == nt && P->nq == nq && P->world == world) break; at = P->next; }
    if (!at) {
        if (s_rm_n >= s_rm_pcap) {
            const int c = s_rm_pcap ? s_rm_pcap * 2 : 256; RmPiece *p = (RmPiece *)realloc(s_rm_p, (size_t)c * sizeof *p);
            if (!p) return NULL;
            s_rm_p = p; s_rm_pcap = c;
        }
        RmPiece *P = &s_rm_p[s_rm_n]; memset(P, 0, sizeof *P);
        P->mem = mem; P->tri = tri; P->quad = quad; P->nt = nt; P->nq = nq; P->world = world; P->n = nt + nq;
        P->next = s_rm_hash[h]; at = s_rm_hash[h] = ++s_rm_n;
    }
    RmPiece *P = &s_rm_p[at - 1];
    if (P->gen != s_rm_gen) { if (!rm_read(P)) return NULL; }
    else if (P->walk != s_rl_walkseq) rm_watch(P);
    if (P->wgen != s_rm_wgen) rm_state(P);
    return P->ok ? P : NULL;
}
static void rm_group(const uint8_t *ram, uint32_t gp) {           /* a group of the room's data: its mesh */
    gp &= 0x1FFFFFu;
    if (gp < 0x100000u || gp + 12u >= 0x200000u) return;
    const uint32_t tri = rrm_u32(ram, gp) & 0x1FFFFFFFu, quad = rrm_u32(ram, gp + 4u) & 0x1FFFFFFFu; const int nt = rrm_u16(ram, gp + 8u), nq = rrm_u16(ram, gp + 10u);
    if (nt > 8000 || nq > 8000 || tri < 0x100000u || tri >= 0x200000u || (nq && (quad < 0x100000u || quad >= 0x200000u))) return;
    (void)rm_get(ram, tri, nt, quad, nq, 1);
}
/* the room is loaded (or its data has changed): every group the bake, the table of the game and the script know - now, not when it comes into the picture */
static void rm_prebuild(const uint8_t *ram) {
    const double t0 = rm_ms(); const long p0 = s_rm_st.built_p, b0 = s_rm_st.build;
    for (int i = 0; i < s_bk_gn && i < BK_GMAX; i++) {
        const BkGroup *g = &s_bk_g[i];
        if (!g->ok || g->nt < 0 || g->nq < 0) continue;
        const int src = s_rsub_mem && (g->nt ? g->tri : g->quad) >= RSUB_BASE;
        (void)rm_get(src ? s_rsub_mem : ram, g->tri, g->nt, g->quad, g->nq, 1);
    }
    for (int k = 0; k < 36; k++) { const uint32_t e = 0xB7850u + 0x7CDCu + 136u * (uint32_t)k; if (rrm_u32(ram, e + 48u) & 1u) rm_group(ram, rrm_u32(ram, e + 60u)); }
    for (int i = 0; i < s_build_n_fwd(); i++) rm_group(ram, s_build_gp_fwd(i));
    s_rm_st.prep++; const double ms = rm_ms() - t0; s_rm_st.pms += ms;
    static int said = 0; static uint64_t room = 0;
    if (s_rm_room != room) { room = s_rm_room; said = 0; }
    if (said++ < 3) fprintf(stderr, "room mesh: ST%03X is read - %ld pieces, %ld polygons, %.1f ms%c", (unsigned)dc_room_stcode(), s_rm_st.built_p - p0, s_rm_st.build - b0, ms, 10);
}
/* the overlaps of the room (zf_*: which grate is a coarse copy of another one, what is left of a pair, the chain-link of a page of textures) - from its data, before the first of its polygons is
 * drawn: every group the table of the game, the bake and the script know. Again only when the data is another one (a room, a branch of the plot) or its textures have come later. */
static uint64_t s_zfr_key = 0;
static void zf_room_group(const uint8_t *ram, uint32_t gp, int piece) {
    gp &= 0x1FFFFFu;
    if (gp < 0x100000u || gp + 12u >= 0x200000u) return;
    const uint32_t tri = rrm_u32(ram, gp) & 0x1FFFFFFFu, quad = rrm_u32(ram, gp + 4u) & 0x1FFFFFFFu; const int nt = rrm_u16(ram, gp + 8u), nq = rrm_u16(ram, gp + 10u);
    if (nt > 8000 || nq > 8000 || tri < 0x100000u || tri >= 0x200000u) return;
    s_zf_gp_now = gp;
    for (int k = 0; k < nt; k++) zf_add_poly(zf_vptr(tri + (uint32_t)k * 40u, 3), 3, piece);
    for (int k = 0; k < nq; k++) zf_add_poly(zf_vptr(quad + (uint32_t)k * 52u, 4), 4, piece);
}
static void zf_room_data(const uint8_t *ram) {
    extern int dc_room_current(void);
    if (!zf_static_on()) return;
    const int nb = s_build_n_fwd(), room = dc_room_current();
    if (nb <= 0 && s_bk_gn <= 0) return;                       /* the data of the room is not known: by what is drawn, as before */
    uint64_t h = 1469598103934665603ull;
#define RM_H(x) do { h ^= (uint64_t)(x); h *= 1099511628211ull; } while (0)
    RM_H(room); RM_H(s_rrm_sig); RM_H(nb); for (int i = 0; i < nb; i++) RM_H(s_build_gp_fwd(i)); RM_H(s_bk_st); RM_H(s_bk_gn); for (int i = 0; i < s_bk_gn && i < BK_GMAX; i++) { RM_H(s_bk_g[i].gp); RM_H(s_bk_g[i].ok); }
#undef RM_H
    if (h == s_zfr_key && s_zfr_ok && room == s_zf_room_id && !s_zfr_ask) return;
    const double t0 = rm_ms();
    if (room != s_zf_room_id) { zf_reset_all(); s_zf_room_id = room; zb_room_enter(room); }
    memset(s_zf_seen, 0, sizeof s_zf_seen); s_zfp_n = 0;       /* the set anew; its decisions stand till they are worked out again */
    s_zfr_key = h; s_zfr_ask = 0; s_zfr_ok = 1;
    /* what stands at the zero of the room is compared with one another; a piece with a place or a parent of its own (a door, a lift, a piece of the tunnel of ST612 that rides by) and a group no one
     * has put anywhere yet - only with itself: its corners are in its own axes */
    for (int k = 0; k < 36; k++) {
        const uint32_t e = 0xB7850u + 0x7CDCu + 136u * (uint32_t)k, up = rrm_u32(ram, e + 64u) & 0x1FFFFFFFu; int own = up && up != ((0xB7850u + 180u) & 0x1FFFFFFFu);
        for (int q = 0; q < 3; q++) if (rrm_u16(ram, e + 32u + 2u * (uint32_t)q) || rrm_u16(ram, e + 40u + 2u * (uint32_t)q)) own = 1;
        if (rrm_u32(ram, e + 48u) & 1u) zf_room_group(ram, rrm_u32(ram, e + 60u), own ? k + 1 : 0);
    }
    for (int i = 0; i < nb; i++) zf_room_group(ram, s_build_gp_fwd(i), 0);
    for (int i = 0; i < s_bk_gn && i < BK_GMAX; i++) if (s_bk_g[i].ok && !s_bk_g[i].never) zf_room_group(ram, s_bk_g[i].gp, 100 + i);
    zf_analyze(); s_zf_dirty = 0; s_rs_zf_pass = 0;             /* its answer is in this very walk: the picture need not wait for it */
    static int said = 0; if (said++ < 400) fprintf(stderr, "zfight: the overlaps of ST%03X from its data - %d polygons, %.1f ms%c", (unsigned)dc_room_stcode(), s_zfp_n, rm_ms() - t0, 10);
}
static uint64_t rm_quick(void) {                  /* what the walk itself may put up anew after its first piece: the list of the pieces of the plot, the tables of the pairs */
    uint64_t h = 1469598103934665603ull;
#define RM_H(x) do { h ^= (uint64_t)(x); h *= 1099511628211ull; } while (0)
    RM_H(s_dyn_sig); RM_H(s_ss_sig); RM_H(s_dyn_n); RM_H(s_bk_gen); RM_H(s_bk_live); RM_H(s_bk_rules_live); RM_H(s_bk_st); RM_H(s_bk_tw_dirty); RM_H(s_smx_zfx); RM_H(s_b2b_n); RM_H(s_uvn_n); RM_H(s_po_room);
    RM_H((uintptr_t)s_rsub_mem); RM_H(s_rrm_sig); RM_H(s_build_n_fwd()); RM_H(s_zfr_ask); RM_H(s_sk_own_gen);
#undef RM_H
    return h;
}
static uint64_t s_rm_quick = 0;
static void rm_data(const uint8_t *ram) {
    uint64_t part[RM_NPART]; int again = 0;
    zf_room_data(ram);
    s_rm_quick = rm_quick();
    s_rm_bk = s_bk_live && (s_bk_orig || !g_dc_orig_mode);
    const uint64_t sig = rm_signature(part), room = part[1] ^ (part[2] * 31ull);
    if (sig != s_rm_sig) {
        for (int i = 0; i < RM_NPART; i++) if (part[i] != s_rm_part[i]) s_rm_st.partc[i]++;
        memcpy(s_rm_part, part, sizeof part); s_rm_sig = sig; s_rm_st.sig++;
        if (!++s_rm_gen) s_rm_gen = 1u;
        memset(s_rm_fbit, 0, sizeof s_rm_fbit);
        if (room != s_rm_room) { s_rm_room = room; rm_free_all(); }
        again = 1;
    }
    rm_ws_take();
    { extern void rm_code_set(int); rm_code_set((int)dc_room_stcode()); }
    if (again) rm_prebuild(ram);
}
static void rm_walk_begin(void) {
    extern unsigned dc_vg_now(void); extern const unsigned *dc_vg_blocks(void);
    extern int dc_meshrep_room_any(const uint8_t *ram);
    const uint8_t *ram = memory_get_ram_ptr();
    s_rm_walk = s_rl_walkseq; s_rm_st.walks++;
    zf_env();
    unsigned w = 0;
    if (!ram || s_rl_target != 1 || !s_rl_in_walk) w |= 1u;
    if (g_dc_calc_on) w |= 2u;
    if (!bk_phys_on() || !bk_pure_on() || !bk_nodecal_on() || !bk_nogpick_on()) w |= 4u;
    if (s_zfd_armed == 2 || s_zf_pick_req || s_zf_show || s_zf_ping_left > 0 || s_dcl_ping_left > 0) w |= 8u;
    if (ga_dbg() || rm_debug()) w |= 16u;
    if (lib_votes_wanted()) w |= 32u;             /* the room is not known yet: its polygons tell which one it is, as before */
    s_rm_ok = !w; s_rm_st.why |= (long)w;
    if (w) return;
    s_rm_st.ok++;
    s_rm_mod = dc_meshrep_room_any(ram);
    { extern unsigned int SDL_GetTicks(void); dclov_load(); s_rm_f8 = s_dclov_n > 0 || (s_f8_ask && SDL_GetTicks() - s_f8_ask < 1500u); }
    s_rm_vg0 = s_rm_vg1; s_rm_vg1 = dc_vg_now();
    if (s_rm_vg1 != s_rm_vg0) { const unsigned *vb = dc_vg_blocks(); memset(s_rm_chg, 0, sizeof s_rm_chg); for (int b = 0; b < 512; b++) if (vb[b] > s_rm_vg0) s_rm_chg[b >> 6] |= 1ull << (b & 63); }
    rm_data(ram);
}
/* the marks "a triangle of a light fixture" - for the table of this moment (glfix_drawn) */
static void rm_glf(RmPiece *P) {
    if (P->glf == s_glf_gen + 1u && P->glf_sig == s_glh_sig && P->glf_src == s_gm.src) return;
    P->glf = s_glf_gen + 1u; P->glf_sig = s_glh_sig; P->glf_src = s_gm.src;
    for (int i = 0; i < P->n; i++) {
        RmPk *k = &P->k[i]; k->fl &= ~RMF_GLF;
        if (!s_glh_sig) continue;
        const uint32_t r = k->rec & (s_gm.src ? 0x3FFFFFu : 0x1FFFFFu);
        unsigned h = glh_slot(r);
        for (int q = 0; q < GLH_N && s_glh_rec[h]; q++, h = (h + 1) & (GLH_N - 1)) if (s_glh_rec[h] == r) { k->fl |= RMF_GLF; break; }
    }
}
static int rm_map_ep(void) { extern int dc_light_epoch(void); extern unsigned dc_lm_sid_gen(void); return dc_light_epoch() * 4096 + (int)(dc_lm_sid_gen() & 4095u); }      /* the map of the light has been put up anew */
static void rm_ids_chk(const char *who, uint32_t tri, const uint32_t *id, const uint32_t *now, int n) {      /* DC_STATIC_MESH=2: the numbers kept for the place against the numbers of this tick */
    static long nc = 0, nb = 0; int b = 0;
    for (int i = 0; i < n; i++) if (id[i] != now[i]) b++;
    nc++; if (b) { if (++nb <= 40) fprintf(stderr, "room mesh: LIGHT NUMBERS - ST%03X %s %06X: %d of %d differ (kept %u, now %u)%c", (unsigned)dc_room_stcode(), who, tri & 0xFFFFFFu, b, n, id[0], now[0], 10); }
    if (nc % 500 == 0) fprintf(stderr, "room mesh: light numbers compared %ld times, differ %ld%c", nc, nb, 10);
}
#ifndef DCME_RELEASE
static void rm_ids_say(const char *who, uint32_t tri, uint32_t quad, const uint32_t *id, int n) {      /* DC_LM_LOST=1: a piece has been given its numbers of the studio's light map */
    static int on = -1; if (on < 0) { const char *e = getenv("DC_LM_LOST"); on = (e && *e == '1') ? 1 : 0; }
    if (!on) return;
    int m = 0, l = 0; for (int i = 0; i < n; i++) if (id[i] == 65535u) l++; else if (id[i]) m++;
    fprintf(stderr, "lightpiece: ST%03X - %s %06X %06X: of %d polygons %d take the map, %d the lamps live%c", (unsigned)dc_room_stcode(), who, tri & 0xFFFFFFu, quad & 0xFFFFFFu, n, m, l, 10);
}
#else
#define rm_ids_say(who, tri, quad, id, n) ((void)0)
#endif
/* the light numbers of a piece the walk draws beside the model (rlbody_lmid): its corners stand in the axes of the room - once for the map */
static const uint32_t *rm_ids_body(const uint8_t *ram, const void *map, uint32_t tri, int nt, uint32_t quad, int nq) {
    typedef struct { const void *map; uint32_t tri, quad; int nt, nq, st, ep, cap; unsigned gen; uint32_t *id; long use; } Ent;
    static Ent e[64];
    if (nt + nq <= 0) return NULL;
    int o = 0;
    for (int i = 0; i < 64; i++) {
        if (e[i].id && e[i].map == map && e[i].tri == tri && e[i].quad == quad && e[i].nt == nt && e[i].nq == nq && e[i].st == s_bk_st && e[i].ep == rm_map_ep() && e[i].gen == s_rm_gen) {
            e[i].use = s_rl_walkseq;
            if (s_rm_mode == 2) { static uint32_t now[8192]; for (int q = 0; q < nt && q < 8192; q++) now[q] = rlbody_lmid(ram, map, tri + (uint32_t)q * 40u, 3); for (int q = 0; q < nq && nt + q < 8192; q++) now[nt + q] = rlbody_lmid(ram, map, quad + (uint32_t)q * 52u, 4); rm_ids_chk("body", tri, e[i].id, now, nt + nq); }
            return e[i].id;
        }
        if (e[i].use < e[o].use || !e[i].id) o = i;
    }
    Ent *q = &e[o];
    if (q->cap < nt + nq) { free(q->id); q->id = (uint32_t *)malloc((size_t)(nt + nq) * 4u); q->cap = q->id ? nt + nq : 0; }
    if (!q->id) return NULL;
    for (int i = 0; i < nt; i++) q->id[i] = rlbody_lmid(ram, map, tri + (uint32_t)i * 40u, 3);
    for (int i = 0; i < nq; i++) q->id[nt + i] = rlbody_lmid(ram, map, quad + (uint32_t)i * 52u, 4);
    q->map = map; q->tri = tri; q->quad = quad; q->nt = nt; q->nq = nq; q->st = s_bk_st; q->ep = rm_map_ep(); q->gen = s_rm_gen; q->use = s_rl_walkseq;
    rm_ids_say("beside the model", tri, quad, q->id, nt + nq);
    return q->id;
}
/* the same of a piece on its own path (rlobj_lmid): once for the place it stands at - its zero and its axes in the room */
extern int dc_mon_frame_now(void);
static const uint32_t *rm_ids_obj(const uint8_t *ram, const void *map, uint32_t tri, int nt, uint32_t quad, int nq, const float *R, const float *TR, int plate, const float *zero) {
    typedef struct { const void *map; uint32_t tri, quad; int nt, nq, st, ep, cap, plate, mv; unsigned gen; float at[12]; uint32_t *id; long use; } Ent;
    static Ent e[64];
    if (!map || nt + nq <= 0) return NULL;
    float at[12]; memset(at, 0, sizeof at);
    if (zero || (s_rl_law && s_rlobj_at)) {      /* 26.12.2026: the law asks where it stands too */
        if (s_rlobj_at) { for (int r = 0; r < 3; r++) { at[r] = s_rlobj_o[r]; for (int a = 0; a < 3; a++) at[3 + a * 3 + r] = s_rlobj_o[r] + s_rlobj_M[r * 3 + a] * 1000.f; } }      /* 26.12.2026: by its record (rlobj_place) */
        else {
        float v[3]; zc_world(TR, at);
        for (int a = 0; a < 3; a++) { for (int r = 0; r < 3; r++) v[r] = TR[r] + R[r * 3 + a] * 1000.f; zc_world(v, at + 3 + a * 3); }
        for (int q = 0; q < 12; q++) at[q] -= zero[q % 3];
        }
    }
    const int mv = ((dc_relight_moving_on() && (!pw_room_on() || dc_lampride_on())) ? 1 : 0) + (s_rl_law ? 2 : 0) + (s_rl_ever ? 4 : 0) + (s_rl_rest ? 8 : 0) + (dc_mon_frame_now() ? 16 : 0) + (dc_rl_law_rays() ? 32 : 0);
    int o = 0;
    for (int i = 0; i < 64; i++) {
        Ent *q = &e[i];
        if (q->id && q->map == map && q->tri == tri && q->quad == quad && q->nt == nt && q->nq == nq && q->st == s_bk_st && q->ep == rm_map_ep() && q->gen == s_rm_gen && q->plate == (zero ? plate : plate + 2) + 4 * s_rlobj_stl && q->mv == mv) {
            int same = 1; for (int c = 0; c < 12 && same; c++) if (fabsf(q->at[c] - at[c]) > (c < 3 ? 1.f : 2.f)) same = 0;
            if (same) {
                q->use = s_rl_walkseq;
                if (s_rm_mode == 2) { static uint32_t now[8192]; for (int c = 0; c < nt && c < 8192; c++) now[c] = rlobj_lmid(ram, map, tri + (uint32_t)c * 40u, 3, R, TR, plate, zero); for (int c = 0; c < nq && nt + c < 8192; c++) now[nt + c] = rlobj_lmid(ram, map, quad + (uint32_t)c * 52u, 4, R, TR, plate, zero); rm_ids_chk(zero ? "obj at its place" : "obj", tri, q->id, now, nt + nq); }
                return q->id;
            }
        }
        if (e[i].use < e[o].use || !e[i].id) o = i;
    }
    Ent *q = &e[o];
    if (q->cap < nt + nq) { free(q->id); q->id = (uint32_t *)malloc((size_t)(nt + nq) * 4u); q->cap = q->id ? nt + nq : 0; }
    if (!q->id) return NULL;
    for (int i = 0; i < nt; i++) q->id[i] = rlobj_lmid(ram, map, tri + (uint32_t)i * 40u, 3, R, TR, plate, zero);
    for (int i = 0; i < nq; i++) q->id[nt + i] = rlobj_lmid(ram, map, quad + (uint32_t)i * 52u, 4, R, TR, plate, zero);
    q->map = map; q->tri = tri; q->quad = quad; q->nt = nt; q->nq = nq; q->st = s_bk_st; q->ep = rm_map_ep(); q->gen = s_rm_gen; q->plate = (zero ? plate : plate + 2) + 4 * s_rlobj_stl; q->mv = mv; q->use = s_rl_walkseq;
    memcpy(q->at, at, sizeof at);
    rm_ids_say(s_rlobj_stl ? "stands for good" : zero ? "on its own path, by its place" : "on its own path", tri, quad, q->id, nt + nq);
    return q->id;
}
/* ---- a tick ---- */
typedef struct RmTapT { float v[3 * RR_VF]; uint32_t tag[3]; int semi, side, near_; float dk; } RmTapT;
typedef struct RmTap { int n, nf, self, twice; RmTapT t[16]; float f[2][3 * RR_VF]; uint32_t ftag[2]; long back, two, pair, tris; int cam, hull, ga, green, seq, seq_top; } RmTap;
static RmTap *s_rm_tap = NULL;                    /* the check: what the new way would send, nothing is sent */
static void rm_cap_push(const float *vv, int semi, uint32_t tag, const uint32_t *oct) {      /* ... and what rl_emit_poly sends (rl_push_tagged, its list of the see-through) */
    extern int g_dcvk_room_near, g_dcvk_room_seq_side; extern float g_dcvk_room_dk;
    RmTap *c = s_rm_cap;
    if (c->n >= 16) { c->n++; return; }
    RmTapT *t = &c->t[c->n++];
    memcpy(t->v, vv, sizeof t->v); t->semi = semi; t->side = g_dcvk_room_seq_side; t->near_ = g_dcvk_room_near; t->dk = g_dcvk_room_dk;
    for (int j = 0; j < 3; j++) t->tag[j] = oct ? ((tag & 0xFFFFu) | (oct[j] << 16)) : tag;
}
static void rm_push(const float *vv, int semi, uint32_t tag, const uint32_t *oct, int side, int near_, float dk) {
    extern int g_dcvk_room_near, g_dcvk_room_seq_side; extern float g_dcvk_room_dk;
    if (s_rm_tap) {
        RmTap *c = s_rm_tap; if (c->n >= 16) { c->n++; return; }
        RmTapT *t = &c->t[c->n++];
        memcpy(t->v, vv, sizeof t->v); t->semi = semi; t->side = side; t->near_ = near_; t->dk = dk;
        for (int j = 0; j < 3; j++) t->tag[j] = oct ? ((tag & 0xFFFFu) | (oct[j] << 16)) : tag;
        return;
    }
    if (semi >= 0 && s_rl_semi_n < RL_MAXSEMI) {
        memcpy(s_rl_semi_v[s_rl_semi_n], vv, 3u * RR_VF * sizeof(float));
        s_rl_semi_m[s_rl_semi_n] = semi; s_rl_semi_tag[s_rl_semi_n] = tag; s_rl_semi_side[s_rl_semi_n] = (int8_t)side; s_rl_semi_dk[s_rl_semi_n] = dk;
        s_rl_semi_n++;
    } else {
        g_dcvk_room_near = near_; g_dcvk_room_seq_side = side; g_dcvk_room_dk = dk;
        if (oct) rl_push_tagged_n(vv, semi, tag, oct); else rl_push_tagged(vv, semi, tag);
        g_dcvk_room_near = 0; g_dcvk_room_seq_side = 0; g_dcvk_room_dk = 1.f;
    }
    s_rl_tris++; s_rl_tris_r++; s_rm_st.gtri++;
}
typedef struct RmRun {                            /* a polygon on this tick */
    const RmCall *A; const RmPiece *P; const RmPk *k; const RmPx *x; int i;
    float X[4], Y[4], Z[4];                       /* the corners in the view of the picture */
    float ps, zrel, mk, mk2, sbu, dpk; int side, dup, va, zi, mt, twin, edge, near_, rb;
    uint32_t lmid; int fadd, hi1;                 /* the glow's mark; the grate's place in the palette */
} RmRun;
static float s_rm_zb = -1.f, s_rm_zbmax = 8.f, s_rm_vp = 1.015f, s_rm_su = 16.f;
static void rm_depth_env(void) {                  /* the same as in rl_emit_poly */
    if (s_rm_zb >= 0.f) return;
    const char *e = getenv("DC_ROOM_ZBIAS"); s_rm_zb = e ? (float)atof(e) : 1.005f; if (s_rm_zb < 0.f) s_rm_zb = 0.f;
    e = getenv("DC_ROOM_ZBIAS_MAX"); s_rm_zbmax = e ? (float)atof(e) : 8.f; if (s_rm_zbmax < 0.f) s_rm_zbmax = 0.f;
    e = getenv("DC_VARIANT_AUTH_PUSH"); s_rm_vp = e ? (float)atof(e) : 1.015f; if (s_rm_vp < 1.f) s_rm_vp = 1.f;
    e = getenv("DC_VARIANT_ZONE_SOFTPUSH"); s_rm_su = e ? (float)atof(e) : 16.f; if (s_rm_su < 0.f) s_rm_su = 0.f;
}
static float rm_depth(const RmRun *u, float zr) { /* the depth of a corner for the test, as in rl_emit_poly */
    float z = zr > 1.0f ? zr : 1.0f, o;
    const int still = (u->k->fl & RMF_STILL) != 0, cls = u->A->cls;
    if (u->ps != 1.f) z *= u->ps;
    if (cls == 2 && !still) { o = z - s_cur_plate_pull_units; if (o < 2.0f) o = 2.0f; }
    else if (cls && !still) o = z;
    else { o = z * s_rm_zb; if (s_rm_zbmax > 0.f && o - z > s_rm_zbmax) o = z + s_rm_zbmax; }
    if (u->sbu != 1.f) o *= u->sbu;
    if (u->dup) o *= rl_dup_push();
    if (u->va == 2) o *= s_rm_vp; else if (u->va == 3) o += s_rm_su;
    if (u->zrel > 0.f && u->va != 2 && u->va != 3) { o *= 1.0f - u->zrel; if (o < 2.0f) o = 2.0f; }
    if (u->mt == 1) { const float c = z * u->mk; if (o > c) o = c > 2.0f ? c : 2.0f; }
    else if (u->mt == 2) { const float c = z * u->mk; if (o < c) o = c; }
    else if (u->mt == 3) { const float lo = z * u->mk, hi = z * u->mk2; if (o < lo) o = lo; else if (o > hi) o = hi; }
    if (u->zi >= 0 && z > 1.f) {
        if (!s_rm_tap) mvo_note_q(u->zi, o / z);
        const float lm = mvo_lay_k(u->zi, s_rl_live_k);
        if (lm > 1.f) o *= lm;
    }
    if (u->dpk != 1.f) o /= u->dpk;
    return o;
}
static int rm_flags(const RmRun *u, int marked, int nrm) {
    if (!marked) return u->x->f0 + u->fadd;
    return u->x->f1 + u->fadd + ((u->k->fl & RMF_GS) && u->x->gs ? 65536 : 0) + (nrm ? 4096 : 0) + (u->rb ? 1048576 : 0);
}
/* put away with its back to us: a light, or a solid polygon that closes the lights, whose face looks into the mirror of the floor (RFB_TRY) */
static void rm_tail(const RmRun *u, const RRVert *p, int n, int marked, int nrm) {
    if (!s_rfb_ok || !dc_refl_room_back_on() || !rfb_faces_mirror(p, n)) return;
    int tc = u->x->tc;
    s_rl_lmid = u->lmid;
    (void)rfb_emit(p, n, u->A->h, u->A->wsx, &tc, u->x->tp, u->x->cl, u->x->hi[0], u->x->hi[1] | u->hi1, u->x->hi[2], (float)rm_flags(u, marked, nrm), 0, u->k->semi, NULL, 0, RL_TAG_NOW());
}
static int rm_side(const RmRun *u, int back) {    /* 1 - this side is drawn */
    if (!back) return 1;
    int c = u->k->bk[u->twin];
    if (c & RMB_ASK) c = uvn_b2b_covered(u->P->mem, u->k->rec) ? RMB_PAIR : (c & 7);
    if (c == RMB_LIST) { if (s_rm_tap) s_rm_tap->two++; else s_rl_twosided++; return 1; }
    if (c == RMB_DRAW) return 1;
    if (s_rm_tap) { s_rm_tap->back++; if (c == RMB_PAIR) s_rm_tap->pair++; } else { s_rl_backcull++; if (c == RMB_PAIR) s_rl_b2bcull++; }
    return c == RMB_PAIR ? -1 : 0;
}
/* 26.12.2026 (his words: "garbage frames before my eyes ... out of nowhere, even without any collision"): the lens goes through what has no collision - of 306 ticks of his day with a polygon over 3 percent of the picture nearer than 150, 185 were grilles,
 * railings, hatches and glass (WORKS\WORK_2026-12-26_RUNCAM\tools\between.py, nearwho.py). A grille of small cells is cut near the lens since 11.11 (fence_near_z), in every room since today; the rest with holes - a railing, a hatch, a frame with bars - was not
 * known as a grille (dc_tex_is_mesh asks for holes in every part of the picture). Now a polygon of the room with holes that stands free, nothing solid within 60 of it, is cut the same way; a sign or a stain on a wall is not one. Found once, when the pieces of
 * the room are read. DC_FENCE_NEAR_FREE=0 - the small cells alone, as before */
typedef struct { float lo[3], hi[3]; const float *w; } RmSol;
static RmSol *s_rm_sol = NULL; static int s_rm_solcap = 0;
static int rm_free_solids(void) {
    int n = 0;
    for (int i = 0; i < s_rm_n; i++) {
        const RmPiece *Q = &s_rm_p[i];
        if (!Q->ok || !Q->world || Q->gen != s_rm_gen) continue;
        for (int q = 0; q < Q->n; q++) {
            const RmPk *o = &Q->k[q];
            if ((o->fl & (RMF_SEE | RMF_ALPHA | RMF_DTH1 | RMF_DTH2 | RMF_MT2 | RMF_GREEN | RMF_SKY | RMF_SKYR)) || o->run == RMR_HID) continue;
            for (int u = 0; u < o->ntri; u++) {
                if (n >= s_rm_solcap) { const int c = s_rm_solcap ? s_rm_solcap * 2 : 4096; RmSol *p = (RmSol *)realloc(s_rm_sol, (size_t)c * sizeof *p); if (!p) return n; s_rm_sol = p; s_rm_solcap = c; }
                RmSol *s = &s_rm_sol[n++]; s->w = Q->cam + (size_t)(o->cam + u) * 9u;
                for (int a = 0; a < 3; a++) { const float x = s->w[a], y = s->w[3 + a], z = s->w[6 + a]; s->lo[a] = x < y ? (x < z ? x : z) : (y < z ? y : z); s->hi[a] = x > y ? (x > z ? x : z) : (y > z ? y : z); }
            }
        }
    }
    return n;
}
static int rm_free_hit(const float *p, const float *n, const float *w) {      /* a point of the grille, its normal, a solid triangle: is it within 60 along the normal, not edge-on */
    const float f1[3] = { w[3] - w[0], w[4] - w[1], w[5] - w[2] }, f2[3] = { w[6] - w[0], w[7] - w[1], w[8] - w[2] };
    const float h[3] = { n[1] * f2[2] - n[2] * f2[1], n[2] * f2[0] - n[0] * f2[2], n[0] * f2[1] - n[1] * f2[0] }, det = f1[0] * h[0] + f1[1] * h[1] + f1[2] * h[2];
    const float m[3] = { f1[1] * f2[2] - f1[2] * f2[1], f1[2] * f2[0] - f1[0] * f2[2], f1[0] * f2[1] - f1[1] * f2[0] }, m2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2];
    if (!(m2 > 1.f) || det * det < 0.81f * m2) return 0;
    const float r[3] = { p[0] - w[0], p[1] - w[1], p[2] - w[2] }, a1 = (r[0] * h[0] + r[1] * h[1] + r[2] * h[2]) / det;
    if (a1 < 0.f || a1 > 1.f) return 0;
    const float b[3] = { r[1] * f1[2] - r[2] * f1[1], r[2] * f1[0] - r[0] * f1[2], r[0] * f1[1] - r[1] * f1[0] }, a2 = (n[0] * b[0] + n[1] * b[1] + n[2] * b[2]) / det;
    if (a2 < 0.f || a1 + a2 > 1.f) return 0;
    const float t = (f2[0] * b[0] + f2[1] * b[1] + f2[2] * b[2]) / det;
    return t > -60.f && t < 60.f;
}
static void rm_free_one(const RmPiece *P, RmPk *k, int ns) {
    static const float S[5][2] = { { 1.f / 3.f, 1.f / 3.f }, { 0.12f, 0.12f }, { 0.76f, 0.12f }, { 0.12f, 0.76f }, { 0.44f, 0.44f } };
    static int cand[4096];
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f }; int nc = 0, cov = 0, all = 0;
    k->fre = 1;
    for (int t = 0; t < k->ntri; t++) { const float *v = P->cam + (size_t)(k->cam + t) * 9u; for (int c = 0; c < 9; c++) { if (v[c] < lo[c % 3]) lo[c % 3] = v[c]; if (v[c] > hi[c % 3]) hi[c % 3] = v[c]; } }
    for (int i = 0; i < ns && nc < 4096; i++) {
        const RmSol *s = &s_rm_sol[i];
        if (s->lo[0] <= hi[0] + 62.f && s->hi[0] >= lo[0] - 62.f && s->lo[1] <= hi[1] + 62.f && s->hi[1] >= lo[1] - 62.f && s->lo[2] <= hi[2] + 62.f && s->hi[2] >= lo[2] - 62.f) cand[nc++] = i;
    }
    for (int t = 0; t < k->ntri; t++) {
        const float *v = P->cam + (size_t)(k->cam + t) * 9u; const float e1[3] = { v[3] - v[0], v[4] - v[1], v[5] - v[2] }, e2[3] = { v[6] - v[0], v[7] - v[1], v[8] - v[2] };
        float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] }; const float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (!(l > 200.f)) continue;
        for (int a = 0; a < 3; a++) n[a] /= l;
        for (int s = 0; s < 5; s++) {
            float p[3]; for (int a = 0; a < 3; a++) p[a] = v[a] + e1[a] * S[s][0] + e2[a] * S[s][1];
            all++;
            for (int c = 0; c < nc; c++) if (rm_free_hit(p, n, s_rm_sol[cand[c]].w)) { cov++; break; }
        }
    }
    if (all > 0 && cov * 5 < all * 2) { k->fre = 2; rm_fre_set(k->rec); }                                /* less than two fifths of it lie on something */
}
static int rm_free_env(void) { static int v = -1; if (v < 0) { const char *e = getenv("DC_FENCE_NEAR_FREE"); v = (e && *e == '0') ? 0 : 1; } return v; }
/* 28.12.2026 (the bot at a run, ST30D and ST406: up to eight pictures of nothing but a grey or a brown plane): the rule above is for things with holes. A cable under the ceiling, a rail, a post, the leaf of a door that stands
 * open have none, and where the camera's collision does not hold them the lens goes through them as well. Now a THIN thing of the room - polygons joined at their corners, none of them wider than 200, or a plate not thicker than
 * 130 with both its faces - is cut near the lens the same way when the collision does not hold it: a fifth of a rod, three fifths of a plate are farther than 150 from it. Walls, ceilings, big things: as before. The pieces of the
 * room are asked once, when they have been read; a piece with a turn of its own (the leaf) - at the place it stands at. DC_THIN_NEAR=0 - the things with holes alone, as before */
#define TN_W 200.f
#define TN_T 130.f
#define TN_R 150.f
typedef struct { RmPk *k; float c[4][3], wid, lo[3], hi[3], mw; int up, next, last, cnt; } TnPoly;
static int rm_thin_env(void) { static int v = -1; if (v < 0) { const char *e = getenv("DC_THIN_NEAR"); v = (e && *e == '0') ? 0 : 1; } return v; }
static int tn_solid(const RmPk *k) { return !(k->fl & (RMF_SEE | RMF_ALPHA | RMF_DTH1 | RMF_DTH2 | RMF_MT2 | RMF_GREEN | RMF_SKY | RMF_SKYR)) && k->run != RMR_HID && k->ntri > 0; }
static float tn_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float tn_d2(const float *p, const float *t) {                          /* a point and a triangle: the square of the distance */
    float ab[3], ac[3], ap[3], bp[3], cp[3], q[3];
    for (int a = 0; a < 3; a++) { ab[a] = t[3 + a] - t[a]; ac[a] = t[6 + a] - t[a]; ap[a] = p[a] - t[a]; bp[a] = p[a] - t[3 + a]; cp[a] = p[a] - t[6 + a]; }
    const float d1 = tn_dot(ab, ap), d2 = tn_dot(ac, ap); if (d1 <= 0.f && d2 <= 0.f) return tn_dot(ap, ap);
    const float d3 = tn_dot(ab, bp), d4 = tn_dot(ac, bp); if (d3 >= 0.f && d4 <= d3) return tn_dot(bp, bp);
    const float d5 = tn_dot(ab, cp), d6 = tn_dot(ac, cp); if (d6 >= 0.f && d5 <= d6) return tn_dot(cp, cp);
    if (d1 * d4 - d3 * d2 <= 0.f && d1 >= 0.f && d3 <= 0.f) { const float w = d1 - d3 > 0.f ? d1 / (d1 - d3) : 0.f; for (int a = 0; a < 3; a++) q[a] = ap[a] - w * ab[a]; return tn_dot(q, q); }
    if (d5 * d2 - d1 * d6 <= 0.f && d2 >= 0.f && d6 <= 0.f) { const float w = d2 - d6 > 0.f ? d2 / (d2 - d6) : 0.f; for (int a = 0; a < 3; a++) q[a] = ap[a] - w * ac[a]; return tn_dot(q, q); }
    if (d3 * d6 - d5 * d4 <= 0.f && d4 - d3 >= 0.f && d5 - d6 >= 0.f) { const float s = (d4 - d3) + (d5 - d6), w = s > 0.f ? (d4 - d3) / s : 0.f; for (int a = 0; a < 3; a++) q[a] = bp[a] - w * (ac[a] - ab[a]); return tn_dot(q, q); }
    const float n[3] = { ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0] }, m = tn_dot(n, n), d = tn_dot(n, ap);
    return m > 0.f ? d * d / m : tn_dot(ap, ap);
}
static void tn_poly(TnPoly *o, RmPk *k) {                                     /* its corners, its width: the area over the longest side */
    o->k = k; o->next = -1; o->cnt = 1;
    for (int c = 0; c < 4; c++) { o->c[c][0] = k->mx[c]; o->c[c][1] = k->my[c]; o->c[c][2] = k->mz[c]; }
    static const int T[2][3] = { { 0, 1, 2 }, { 1, 3, 2 } }; float ar = 0.f, lm = 1.f;
    for (int t = 0; t < k->ntri; t++) {
        const float *p = o->c[T[t][0]], *q = o->c[T[t][1]], *r = o->c[T[t][2]]; float u[3], v[3], w[3]; for (int a = 0; a < 3; a++) { u[a] = q[a] - p[a]; v[a] = r[a] - p[a]; w[a] = r[a] - q[a]; }
        const float n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] }; ar += 0.5f * sqrtf(tn_dot(n, n));
        const float l = sqrtf(fmaxf(tn_dot(u, u), fmaxf(tn_dot(v, v), tn_dot(w, w)))); if (l > lm) lm = l;
    }
    o->wid = o->mw = ar / lm * (k->ntri == 1 ? 2.f : 1.f);
    for (int a = 0; a < 3; a++) { o->lo[a] = fminf(fminf(o->c[0][a], o->c[1][a]), fminf(o->c[2][a], o->c[3][a])); o->hi[a] = fmaxf(fmaxf(o->c[0][a], o->c[1][a]), fmaxf(o->c[2][a], o->c[3][a])); }
}
static int tn_kind(const TnPoly *L, int r) {                                  /* a thing: 1 - not thin, 2 - rods, 3 - a plate with both its faces */
    const TnPoly *o = &L[r]; if (o->mw <= TN_W) return 2;
    int a = 0, up = 0, dn = 0; for (int q = 1; q < 3; q++) if (o->hi[q] - o->lo[q] < o->hi[a] - o->lo[a]) a = q;
    if (o->hi[a] - o->lo[a] > TN_T) return 1;
    for (int i = r; i >= 0; i = L[i].next) {
        const float *p = L[i].c[0], *q = L[i].c[1], *s = L[i].c[2]; float u[3], v[3]; for (int x = 0; x < 3; x++) { u[x] = q[x] - p[x]; v[x] = s[x] - p[x]; }
        const float n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] }, l = sqrtf(tn_dot(n, n)); if (!(l > 0.f)) continue;
        if (n[a] > 0.9f * l) up = 1; else if (n[a] < -0.9f * l) dn = 1;
    }
    return up && dn ? 3 : 1;
}
static int tn_held(const TnPoly *L, int r, const float *M) {                  /* 1 - the camera's collision holds the thing; M: its zero and its axes in the room, 1000 long (NULL - the room's own) */
    extern int dc_camcoll_get(const float **tris);
    static int cand[4096]; const float *C; const int nc = dc_camcoll_get(&C), kind = tn_kind(L, r); int m = 0, all = 0, cov = 0;
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
#define TN_AT(s, o) do { if (M) for (int a_ = 0; a_ < 3; a_++) (o)[a_] = M[a_] + ((s)[0] * (M[3 + a_] - M[a_]) + (s)[1] * (M[6 + a_] - M[a_]) + (s)[2] * (M[9 + a_] - M[a_])) * 0.001f; else { (o)[0] = (s)[0]; (o)[1] = (s)[1]; (o)[2] = (s)[2]; } } while (0)
    for (int i = r; i >= 0; i = L[i].next) for (int c = 0; c < 4; c++) { float w[3]; TN_AT(L[i].c[c], w); for (int a = 0; a < 3; a++) { if (w[a] < lo[a]) lo[a] = w[a]; if (w[a] > hi[a]) hi[a] = w[a]; } }
    for (int i = 0; i < nc && m < 4096; i++) {
        const float *t = C + (size_t)i * 9u; int in = 1;
        for (int a = 0; a < 3 && in; a++) in = fminf(t[a], fminf(t[3 + a], t[6 + a])) <= hi[a] + TN_R && fmaxf(t[a], fmaxf(t[3 + a], t[6 + a])) >= lo[a] - TN_R;
        if (in) cand[m++] = i;
    }
    for (int i = r; i >= 0; i = L[i].next) {
        const float (*c)[3] = L[i].c; float e1 = 0.f, e2 = 0.f;
        for (int s = 0; s < 2; s++) { float u[3], v[3]; for (int a = 0; a < 3; a++) { u[a] = c[s * 2 + 1][a] - c[s * 2][a]; v[a] = c[2 + s][a] - c[s][a]; } e1 = fmaxf(e1, tn_dot(u, u)); e2 = fmaxf(e2, tn_dot(v, v)); }
        int n1 = (int)(sqrtf(e1) / 150.f) + 1, n2 = (int)(sqrtf(e2) / 150.f) + 1; if (n1 > 48) n1 = 48; if (n2 > 48) n2 = 48;
        for (int x = 0; x < n1; x++) for (int y = 0; y < n2; y++) {
            const float u = ((float)x + 0.5f) / (float)n1, v = ((float)y + 0.5f) / (float)n2; float s[3], w[3];
            for (int a = 0; a < 3; a++) s[a] = (c[0][a] * (1.f - u) + c[1][a] * u) * (1.f - v) + (c[2][a] * (1.f - u) + c[3][a] * u) * v;
            TN_AT(s, w); all++;
            for (int q = 0; q < m; q++) if (tn_d2(w, C + (size_t)cand[q] * 9u) < TN_R * TN_R) { cov++; break; }
        }
    }
#undef TN_AT
    return kind == 3 ? cov * 5 >= all * 2 : !(all - cov >= 2 && (all - cov) * 5 >= all);
}
static int tn_root(TnPoly *L, int i) { while (L[i].up != i) { L[i].up = L[L[i].up].up; i = L[i].up; } return i; }
static void rm_thin_room(void) {                                              /* the pieces that stand in the axes of the room */
    extern int dc_camcoll_get(const float **tris);
    static TnPoly *L = NULL; static int cap = 0, *H = NULL, hcap = 0; const float *C; int n = 0, things = 0, polys = 0; const double t0 = rm_ms();
    if (!rm_thin_env() || dc_camcoll_get(&C) <= 0) return;
    for (int i = 0; i < s_rm_n; i++) {
        RmPiece *P = &s_rm_p[i]; if (!P->ok || !P->world || P->gen != s_rm_gen) continue;
        for (int q = 0; q < P->n; q++) {
            if (!tn_solid(&P->k[q])) continue;
            if (n >= cap) { const int c = cap ? cap * 2 : 4096; TnPoly *p = (TnPoly *)realloc(L, (size_t)c * sizeof *p); if (!p) return; L = p; cap = c; }
            tn_poly(&L[n], &P->k[q]); L[n].up = L[n].last = n; n++;
        }
    }
    if (!n) return;
    int hn = 1024; while (hn < n * 8) hn <<= 1;
    if (hn > hcap) { int *p = (int *)realloc(H, (size_t)hn * sizeof *p); if (!p) return; H = p; hcap = hn; }
    memset(H, 0, (size_t)hn * sizeof *H);
    for (int i = 0; i < n; i++) for (int c = 0; c < 4; c++) {                   /* joined at the corners */
        const int x = (int)L[i].c[c][0], y = (int)L[i].c[c][1], z = (int)L[i].c[c][2]; uint32_t h = ((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u) & (uint32_t)(hn - 1);
        for (; H[h]; h = (h + 1u) & (uint32_t)(hn - 1)) { const float *v = L[(H[h] - 1) >> 2].c[(H[h] - 1) & 3]; if ((int)v[0] == x && (int)v[1] == y && (int)v[2] == z) break; }
        if (!H[h]) { H[h] = i * 4 + c + 1; continue; }
        const int a = tn_root(L, (H[h] - 1) >> 2), b = tn_root(L, i); if (a != b) { if (a < b) L[b].up = a; else L[a].up = b; }
    }
    for (int i = 0; i < n; i++) {                                             /* the first polygon of a thing leads it */
        const int r = tn_root(L, i); if (r == i) continue;
        TnPoly *o = &L[r]; L[o->last].next = i; o->last = i; o->cnt++; if (L[i].wid > o->mw) o->mw = L[i].wid;
        for (int a = 0; a < 3; a++) { if (L[i].lo[a] < o->lo[a]) o->lo[a] = L[i].lo[a]; if (L[i].hi[a] > o->hi[a]) o->hi[a] = L[i].hi[a]; }
    }
    for (int i = 0; i < n; i++) {
        if (L[i].up != i || L[i].cnt > 1024 || tn_kind(L, i) < 2 || tn_held(L, i, NULL)) continue;
        things++; for (int j = i; j >= 0; j = L[j].next) { L[j].k->fre = 2; rm_fre_set(L[j].k->rec); polys++; }
    }
    static int said = 0; if (said++ < 300) fprintf(stderr, "lens: ST%03X - %d thin things (%d of %d polygons: rods, rails, plates) the camera's collision does not hold: cut near the lens as a grille, %.1f ms (DC_THIN_NEAR=0 - drawn, as before)%c", (unsigned)dc_room_stcode(), things, polys, n, rm_ms() - t0, 10);
}
static void rm_own_at(const RmCall *A, float *at) {                         /* a piece on its own path: its zero and the ends of its axes (1000 long) in the room */
    float z[3], v[3]; zc_world(s_ga_cwv ? s_ga_cwT : s_rl_best_Cw, z);         /* the room's zero in this view, as in the queue of the objects */
    zc_world(A->TR, at); for (int r = 0; r < 3; r++) at[r] -= z[r];
    for (int a = 0; a < 3; a++) { for (int r = 0; r < 3; r++) v[r] = A->TR[r] + A->R[r * 3 + a] * 1000.f; zc_world(v, at + 3 + a * 3); for (int r = 0; r < 3; r++) at[3 + a * 3 + r] -= z[r]; }
}
static int rm_thin_own(RmPiece *P, const RmCall *A) {                         /* a piece with a turn of its own: 1 - thin and not held where it stands now */
    static TnPoly L[256]; int n = 0;
    if (!rm_thin_env() || P->thin == 1) return 0;
    if (P->n > 256) { P->thin = 1; return 0; }
    for (int q = 0; q < P->n; q++) if (tn_solid(&P->k[q])) {
        tn_poly(&L[n], &P->k[q]); if (n) { L[n - 1].next = n; if (L[n].wid > L[0].mw) L[0].mw = L[n].wid; for (int a = 0; a < 3; a++) { if (L[n].lo[a] < L[0].lo[a]) L[0].lo[a] = L[n].lo[a]; if (L[n].hi[a] > L[0].hi[a]) L[0].hi[a] = L[n].hi[a]; } } n++;
    }
    if (!P->thin) P->thin = (uint8_t)(n ? tn_kind(L, 0) : 1);
    if (P->thin < 2 || !n) return 0;
    extern int dc_camcoll_get(const float **tris); const float *C; if (dc_camcoll_get(&C) <= 0) return 0;
    if (s_rl_best_w <= 0) return P->thin_s == 2;
    float at[12]; rm_own_at(A, at);
    int same = P->thin_s != 0; for (int c = 0; c < 12 && same; c++) if (fabsf(at[c] - P->thin_at[c]) > 6.f) same = 0;
    if (!same) {
        P->thin_s = (uint8_t)(tn_held(L, 0, at) ? 1 : 2); memcpy(P->thin_at, at, sizeof at);
        static int said = 0; if (said++ < 60) fprintf(stderr, "lens: ST%03X - a thin piece with a turn of its own (%d polygons) at %.0f,%.0f,%.0f: the camera's collision %s%c", (unsigned)dc_room_stcode(), n, at[0], at[1], at[2], P->thin_s == 2 ? "does not hold it - cut near the lens" : "holds it - drawn whole", 10);
    }
    return P->thin_s == 2;
}
/* 28.12.2026 (the bot, ST406: the sliding door shuts by itself as soon as she has left the doorway; the camera is still on the other side - she stood there and the player saw nothing but the door till she moved on).
 * The doors of ST503, ST506, ST607 and ST609 wait for the camera since 28.11 (DC_DOOR_OURS). Now any leaf does: a piece with a turn of its own that is an upright plate - both its faces, not thicker than 130, at least 600 by 1500 -
 * is not drawn while the straight way from the eye to her goes through its plane, at the leaf itself or no farther than its own width beside it (a leaf that slides aside). With the eye on her side of it the door is there again. In
 * play alone: not in a scene, not in Original. The camera and its collision are not touched. DC_LEAF_BETWEEN=0 - drawn, as before */
static int rm_leaf_between(RmPiece *P, const RmCall *A) {
    extern float g_dc_cam_eye[3], g_dc_cam_tgt[3]; extern int dc_scene_our_room(void); extern int dc_cut_camera(void);
    static int on = -1; if (on < 0) { const char *e = getenv("DC_LEAF_BETWEEN"); on = (e && *e == '0') ? 0 : 1; }
    if (!on || P->thin == 1 || P->n > 256 || s_rl_best_w <= 0 || fence_near_z() <= 0.f || dc_scene_our_room() || dc_cut_camera()) return 0;
    if (!P->thin || !P->leaf) {                                               /* by its own data, once */
        static TnPoly L[256]; int n = 0;
        for (int q = 0; q < P->n; q++) if (tn_solid(&P->k[q])) {
            tn_poly(&L[n], &P->k[q]); if (n) { L[n - 1].next = n; if (L[n].wid > L[0].mw) L[0].mw = L[n].wid; for (int a = 0; a < 3; a++) { if (L[n].lo[a] < L[0].lo[a]) L[0].lo[a] = L[n].lo[a]; if (L[n].hi[a] > L[0].hi[a]) L[0].hi[a] = L[n].hi[a]; } } n++;
        }
        if (!P->thin) P->thin = (uint8_t)(n ? tn_kind(L, 0) : 1);
        P->leaf = 1;
        if (P->thin == 3) {
            int t = 0; for (int a = 1; a < 3; a++) if (L[0].hi[a] - L[0].lo[a] < L[0].hi[t] - L[0].lo[t]) t = a;
            const float s1 = L[0].hi[(t + 1) % 3] - L[0].lo[(t + 1) % 3], s2 = L[0].hi[(t + 2) % 3] - L[0].lo[(t + 2) % 3];
            if (fminf(s1, s2) >= 600.f && fmaxf(s1, s2) >= 1500.f) { P->leaf = (uint8_t)(2 + t); memcpy(P->leaf_lo, L[0].lo, sizeof P->leaf_lo); memcpy(P->leaf_hi, L[0].hi, sizeof P->leaf_hi); }
        }
        if (P->thin == 1) return 0;
    }
    if (P->leaf < 2) return 0;
    const int t = P->leaf - 2, u = (t + 1) % 3, w = (t + 2) % 3; float at[12], *o = at, ax[3][3], c[3];
    rm_own_at(A, at); for (int a = 0; a < 3; a++) for (int r = 0; r < 3; r++) ax[a][r] = (at[3 + a * 3 + r] - o[r]) * 0.001f;
    if (fabsf(ax[t][1]) > 0.2f) return 0;                                      /* it does not stand upright: a hatch, a lid */
    for (int r = 0; r < 3; r++) c[r] = o[r] + ax[0][r] * 0.5f * (P->leaf_lo[0] + P->leaf_hi[0]) + ax[1][r] * 0.5f * (P->leaf_lo[1] + P->leaf_hi[1]) + ax[2][r] * 0.5f * (P->leaf_lo[2] + P->leaf_hi[2]);
    float e[3], h[3]; for (int r = 0; r < 3; r++) { e[r] = g_dc_cam_eye[r] - c[r]; h[r] = g_dc_cam_tgt[r] - c[r]; }
    const float a1 = tn_dot(e, ax[t]), a2 = tn_dot(h, ax[t]);
    if (!(a1 * a2 < 0.f)) return 0;                                            /* both on one side of it */
    float q[3]; for (int r = 0; r < 3; r++) q[r] = e[r] + (h[r] - e[r]) * (a1 / (a1 - a2));
    if (fabsf(tn_dot(q, ax[u])) > 1.5f * (P->leaf_hi[u] - P->leaf_lo[u]) || fabsf(tn_dot(q, ax[w])) > 1.5f * (P->leaf_hi[w] - P->leaf_lo[w])) return 0;
    static const RmPiece *was = NULL; static int said = 0; if (was != P && said++ < 60) fprintf(stderr, "door: ST%03X - a leaf %.0f x %.0f at %.0f,%.0f,%.0f stands between the camera and her: not drawn till the camera has passed (DC_LEAF_BETWEEN=0 - drawn)%c", (unsigned)dc_room_stcode(), P->leaf_hi[u] - P->leaf_lo[u], P->leaf_hi[w] - P->leaf_lo[w], c[0], c[1], c[2], 10);
    was = P;
    return 1;
}
static unsigned s_rm_fgen = 0u; static int s_rm_fn = 0, s_rm_flast = -1, s_rm_fwait = 0;
unsigned dc_room_solid_gen(void);
void dc_room_free_sync(void) {                    /* on a step of the camera: the pieces of a room have been read - which of its polygons with holes stand free; once, when no more pieces come */
    const unsigned g = rm_free_env() ? dc_room_solid_gen() : 0u;
    if (!g || (g == s_rm_fgen && s_rm_fn == s_rm_n)) return;
    if (s_rm_flast != s_rm_n) { s_rm_flast = s_rm_n; s_rm_fwait = 0; return; }
    if (++s_rm_fwait < 6) return;
    const int first = g != s_rm_fgen; s_rm_fgen = g; s_rm_fn = s_rm_n;
    const int ns = rm_free_solids(); int n = 0, f = 0;
    for (int i = 0; i < s_rm_n; i++) {
        RmPiece *P = &s_rm_p[i];
        if (!P->ok || !P->world || P->gen != s_rm_gen) continue;
        for (int q = 0; q < P->n; q++) { RmPk *k = &P->k[q]; if (!(k->fl & RMF_ALPHA) || (k->fl & (RMF_SEE | RMF_SKY | RMF_SKYR)) || k->ntri < 1) continue; rm_free_one(P, k, ns); n++; f += k->fre == 2; }
    }
    rm_thin_room();                               /* 28.12.2026: and the thin things without holes */
    static int said = 0; if (first && said++ < 300) fprintf(stderr, "fence near: ST%03X - %d polygons with holes, %d of them stand free: cut near the lens as a grille (DC_FENCE_NEAR_FREE=0 - the grilles of small cells alone)%c", (unsigned)dc_room_stcode(), n, f, 10);
}
/* the general way of a polygon: cut by the near plane, see-through, with normals, a grate, a gloss, a piece of the tunnel, the side bands of a wide picture */
static void rm_general(const RmRun *u) {
    static const int T3[2][3] = { { 0, 1, 2 }, { 1, 3, 2 } };
    extern int dc_tex_is_mesh_pub(uint16_t tpage, uint16_t cl, const int *u, const int *v, int n);
    const RmCall *A = u->A; const RmPk *k = u->k; const RmPx *x = u->x; const int nv = k->nv, semi = k->semi;
    const float h = A->h, wsx = A->wsx, dim = s_rl_dim, zn = RR_ZNEAR;
    RRVert v[4]; memset(v, 0, sizeof v);
    for (int q = 0; q < nv; q++) {
        v[q].x = u->X[q]; v[q].y = u->Y[q]; v[q].zr = v[q].zo = u->Z[q]; v[q].u = x->u[q]; v[q].v = x->v[q]; v[q].r = x->c[q][0]; v[q].g = x->c[q][1]; v[q].b = x->c[q][2];
        if (dim != 1.f) { v[q].r *= dim; v[q].g *= dim; v[q].b *= dim; }
        if (s_rl_fd.on) { const float fd = rl_fd(k->mx[q], k->my[q], k->mz[q]); rl_fd_put(&v[q].r, &v[q].g, &v[q].b, fd); }      /* 26.12.2026 (pt_belt.inl) */
    }
    const int nrm = (k->fl & RMF_NRM) && x->sm_i < s_bk_smn ? bk_smooth_nrm(&s_bk_sm[x->sm_i], nv, A->R, A->D, h, wsx, u->P->mem, k->rec, v) : 0;
    float fn = 0.f;
    { const float fz = fence_near_z();
      if (fz > 0.f) {
          int nearp = 0, front = 0;
          for (int q = 0; q < nv; q++) { if (v[q].zo < fz) nearp = 1; if (v[q].zo > zn) front = 1; }
          if (nearp && front) { int uu[4], vv[4]; for (int q = 0; q < nv; q++) { uu[q] = (int)x->u[q]; vv[q] = (int)x->v[q]; } if (k->fre == 2 || dc_tex_is_mesh_pub(x->tp, x->cl, uu, vv, nv) || (A->cls > 0 && rm_thin_own((RmPiece *)u->P, A))) fn = fz; }
      } }
    const int rk = semi < 0 ? 0 : semi == 1 ? 1 : semi == 3 ? 2 : 3, tagk = s_rl_ptag && s_rl_prow < 0 && rl_pdk_on(), adt = rl_dpo_on() == 2 && !(A->cls == 2 && !(k->fl & RMF_STILL));      /* 27.12.2026: every push - in the depth test alone */
    const float i8 = (float)(x->tp | x->hi[0] | x->pg), i9 = (float)(((x->cl & 0x3F) * 16) | x->hi[1] | u->hi1), i10 = (float)(((x->cl >> 6) & 0x1FF) | x->hi[2]);
    int marked = 0;
    s_rl_lmid = u->lmid;
    for (int t = 0; t < k->ntri; t++) {
        RRVert tri[3], pc[4]; int n0;
        for (int j = 0; j < 3; j++) tri[j] = v[T3[t][j]];
        if (fn > 0.f && (tri[0].zo < fn || tri[1].zo < fn || tri[2].zo < fn) && (tri[0].zo > zn || tri[1].zo > zn || tri[2].zo > zn)) { n0 = rr_clip_near_at(tri, pc, fn); if (!s_rm_tap) fence_near_note(n0); }
        else n0 = rr_clip_near(tri, pc);
        if ((tri[0].zo < zn || tri[1].zo < zn || tri[2].zo < zn) && dc_refl_behind_on() &&
            ((k->fl & RMF_LIT) || (semi < 0 && dc_refl_behind_on() == 1 && s_rfx_n < RFM_ROOM && rfm_sees_v(tri, 3, h, wsx)))) {
            const float inf[4] = { i8, i9, i10, (float)rm_flags(u, marked, nrm) };
            rfx_add(tri, zn, h, wsx, inf, rk, RL_TAG_NOW());
        }
        if (n0 < 3) continue;
        RRVert ocp[8][4]; int ocn[8], nc = 0;
        if (u->edge) {                            /* only its parts beside the console's frame */
            const float oa = g_pt_proj_ofx / h;
            for (int s = 0; s < 2; s++) {
                RRVert w[8]; const int m = oc_clip_side(pc, n0, s ? 1.f : -1.f, oa, w);
                for (int q = 1; m >= 3 && q + 1 < m && nc < 8; q += 2) {
                    const int c = (q + 2 < m) ? 4 : 3;
                    ocp[nc][0] = w[0]; ocp[nc][1] = w[q]; ocp[nc][2] = w[q + 1]; if (c == 4) ocp[nc][3] = w[q + 2];
                    ocn[nc++] = c;
                }
            }
        } else { memcpy(ocp[0], pc, (size_t)n0 * sizeof(RRVert)); ocn[0] = n0; nc = 1; }
        for (int pi = 0; pi < nc; pi++) {
            const RRVert *p = ocp[pi]; const int n = ocn[pi]; float sx[4], sy[4];
            for (int q = 0; q < n; q++) { const float z = p[q].zo; sx[q] = A->ofx + h * p[q].x / z * wsx; sy[q] = A->ofy + h * p[q].y / z; }
            const float ar0 = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
            const int d = rm_side(u, ar0 < -2.f);
            if (d <= 0) { if (!d) rm_tail(u, p, n, marked, nrm); continue; }
            marked = 1;
            const float fl = (float)rm_flags(u, 1, nrm);
            for (int q = 1; q + 1 < n; q++) {
                const int ix[3] = { 0, q, q + 1 }; float vv[3 * RR_VF], zd3[3];
                for (int j = 0; j < 3; j++) {
                    const RRVert *s = &p[ix[j]]; float *o = &vv[j * RR_VF];
                    o[0] = sx[ix[j]]; o[1] = sy[ix[j]]; o[2] = s->u; o[3] = s->v; o[4] = s->r; o[5] = s->g; o[6] = s->b;
                    o[7] = s_rl_glint ? rl_glint_at(s->x, s->y) : s_rl_prow >= 0 ? 64.f + (float)s_rl_prow : s_rl_item ? 24.0f : 0.0f;
                    o[8] = i8; o[9] = i9; o[10] = i10; o[11] = fl;
                    zd3[j] = (s->zo > 1.0f ? s->zo : 1.0f);
                    o[12] = rm_depth(u, s->zr);
                }
                uint32_t tag = RL_TAG_NOW(); float dk = u->dpk;
                if (adt || tagk) {
                    float inv = 0.f; int ok = 1;
                    for (int j = 0; j < 3; j++) { const float w = vv[j * RR_VF + 12]; if (!(w > 0.f)) { ok = 0; break; } inv += zd3[j] / w; }
                    if (ok && inv > 0.f) { const float kf = 3.f / inv; if (fabsf(kf - 1.f) > 0.005f) { if (adt) { for (int j = 0; j < 3; j++) vv[j * RR_VF + 12] /= kf; dk *= kf; } else tag = rl_ptag_depth(s_rl_ptag, kf) | (s_rl_lmid << 16); } }
                }
                if (nrm) { uint32_t oc[3]; for (int j = 0; j < 3; j++) { const RRVert *s = &p[ix[j]]; oc[j] = rl_oct16(s->nx, s->ny, s->nz); } rm_push(vv, semi, tag, oc, u->side, u->near_, dk); }
                else rm_push(vv, semi, tag, NULL, u->side, u->near_, dk);
            }
        }
    }
}
/* the console's rule at a camera of the game (rl_emit_poly): 0 - drawn, 1 - put away, 2 - drawn beside the console's frame only */
static int rm_console(const RmRun *u, int g4m) {
    static int cws = -1, swk = 1, edge = 0, bpr = 1; static float nr = 600.f;
    if (cws < 0) {
        const char *e = getenv("DC_CONSOLE_CULL_WS"); cws = (e && *e == '0') ? 0 : 1; e = getenv("DC_SCENE_WIDE_KEEP"); swk = (e && *e == '0') ? 0 : 1;
        e = getenv("DC_SCENE_WIDE_NEAR"); if (e) { nr = (float)atof(e); if (nr < 0.f) nr = 0.f; } e = getenv("DC_SCENE_WIDE_EDGE"); edge = (e && *e == '1') ? 1 : 0;
        e = getenv("DC_GAMECAM_BIGPRIM"); bpr = (e && *e == '0') ? 0 : 1;
    }
    const float h = u->A->h, wsx = u->A->wsx, wsc = cws ? 1.0f : wsx; const int nv = u->k->nv;
    if (!(h > 0.0f)) return 0;
    float zn = h * 0.5f, gx[4], gy[4];
    if (g4m == 3 && s_g4_fr.has_zn) zn = s_g4_fr.zn;
    int why = -1;
    for (int q = 0; q < nv; q++) {
        const float z = u->Z[q];
        if (z <= zn || z > 65535.0f) { why = 0; break; }
        if (fabsf(u->X[q]) > 32767.0f || fabsf(u->Y[q]) > 32767.0f) { why = 1; break; }
        const float sx = g_pt_proj_ofx + h * u->X[q] / z * wsc, sy = g_pt_proj_ofy + h * u->Y[q] / z;
        if (sx < g_pt_proj_ofx - (g_pt_proj_ofx + 1024.0f) || sx > g_pt_proj_ofx + (1023.0f - g_pt_proj_ofx) || sy < -1024.0f || sy > 1023.0f) { why = 2; break; }
        gx[q] = sx; gy[q] = sy;
    }
    if (why < 0 && bpr && cws) {
#define RM_BIG3(a, b, c) (fmaxf(fmaxf(gx[a], gx[b]), gx[c]) - fminf(fminf(gx[a], gx[b]), gx[c]) > 1023.0f || fmaxf(fmaxf(gy[a], gy[b]), gy[c]) - fminf(fminf(gy[a], gy[b]), gy[c]) > 511.0f)
        if (nv == 4 ? (RM_BIG3(0, 1, 2) && RM_BIG3(1, 2, 3)) : RM_BIG3(0, 1, 2)) why = 3;
#undef RM_BIG3
    }
    if (why < 0) return 0;
    RRVert v[4]; memset(v, 0, sizeof v);
    for (int q = 0; q < nv; q++) { v[q].x = u->X[q]; v[q].y = u->Y[q]; v[q].zo = v[q].zr = u->Z[q]; }
    const float dn = rl_eye_dist(v, nv);
    if (g4m >= 2) {
        int con = 0;
        if (g4m == 3) for (int q = 0; q < nv; q++) if (u->Z[q] <= zn) { con = 1; break; }
        if (!con) {
            if (dn >= nr) { if (!s_rm_tap) s_g4_cnt[G4C_WHOLE]++; return 0; }
            if (g4m == 2) { if (!s_rm_tap) { s_g4_cnt[G4C_NEAR]++; s_rl_orig_nearrej++; s_rl_orig_rej[why]++; } return 1; }
        }
    }
    if (swk && wsx < 0.999f && s_rm_w.sor && !s_rm_w.play) {
        if (dn >= nr) {
            const float m = 4.0f, xl = g_pt_proj_ofx + m, yt = g_pt_proj_ofy + m; unsigned oc = 31u;
            for (int q = 0; q < nv && oc; q++) {
                const float X = u->X[q], Y = u->Y[q], Z = u->Z[q]; unsigned c = 0u;
                if (h * X + xl * Z < 0.0f) c |= 1u;
                if (h * X - xl * Z > 0.0f) c |= 2u;
                if (h * Y + yt * Z < 0.0f) c |= 4u;
                if (h * Y - yt * Z > 0.0f) c |= 8u;
                if (Z <= 0.0f) c |= 16u;
                oc &= c;
            }
            if (!s_rm_tap) { if (oc) s_rl_scw_out++; else s_rl_scw_keep++; }
            return (oc || edge) ? 0 : 2;
        }
        if (!s_rm_tap) s_rl_scw_drop++;
    }
    if (!s_rm_tap) { s_rl_orig_nearrej++; s_rl_orig_rej[why]++; }
    return 1;
}
/* the rules that choose between the versions of a face by the camera (rl_emit_poly): -1 - put away; else 0, or 2 and 3 - another version is the camera's one, pushed back */
static int rm_live(const RmPk *k, const RmCall *A, int con) {      /* con: a piece of the console's set (Original) */
    if (uvn_wide(A->mem, k->rec)) return -1;
    const int keep = uvn_narrow(k->rec);
    if (!keep && !con) {
        if (op_live_shown()) { if (s_vz_n > 0 && s_vz_live && vz_has(k->rec)) s_op_vzkept++; }
        else if (vz_skip_poly(k->rec)) return -1;
        if (vs_skip(A->mem, k->rec, k->nv, A->h)) return -1;
    }
    if (rv_skip(k->rec, s_rl_ot_order)) return -1;
    if (lift_arrival_jamb(A->mem, k->rec, k->nv, A->R, A->TR, A->D, A->T)) return -1;
    return (keep || con) ? 0 : va_check(A->mem, k->rec, k->nv);
}
/* the plane of a polygon the Studio moved: its depth and the side of the painter's number (bk_ps, bk_side of rl_emit_poly) */
static void rm_shift(const RmPx *x, const float *R, const float *D, const float *X, const float *Y, const float *Z, int nv, float *ps, int *side) {
    RRVert v[3]; memset(v, 0, sizeof v);
    for (int q = 0; q < 3; q++) { v[q].x = X[q]; v[q].y = Y[q]; v[q].zr = v[q].zo = Z[q]; }
    float k = 1.f;
    if (x->psk == 1) k = bk_plane_k(x->mv, R, D, v, nv, 0);
    else if (x->psk) k = bk_plane_k(x->psk == 2 ? x->zv : NULL, R, D, v, nv, 1);
    *ps = k; *side = 0;
    if (x->sdk && bk_order_side_on()) {
        if (k == 1.f && x->mvk == 1) k = bk_plane_k(x->mv, R, D, v, nv, 0);
        *side = k < 1.f ? 1 : (k > 1.f ? -1 : 0);
    }
}
static uint32_t rm_lmid(const RmCall *A, int q, uint32_t fl) {
    if (fl & RMF_SKY) return 0u;
    const uint32_t v = A->ids ? A->ids[q] : A->lmb == -2 ? 65535u : A->lmb >= 0 ? md_lmid(A->lmb + q) : A->lm1;
    return v ? v : s_rl_law ? 65535u : 0u;               /* 26.12.2026: one law of light */
}
/* the polygons [a, b) of a piece at the place of this call. tap - the check: only what would be sent */
static void rm_run(RmPiece *P, const RmCall *A, int a, int b, RmTap *tap) {
    static const int T3[2][3] = { { 0, 1, 2 }, { 1, 3, 2 } };
    extern int g_dcvk_room_near, g_dcvk_room_seq_side, g_dc_scap_k; extern float g_dcvk_room_dk;
    extern void dc_camfb_add_semi(const float a[3], const float b[3], const float c[3]);
    static int camroom = -1;
    if (camroom < 0) { const char *e = getenv("DC_CAM_MESH_ROOM"); camroom = (e && *e == '0') ? 0 : 1; }
    rm_depth_env();
    s_rm_tap = tap;
    const float *R = A->R, *TR = A->TR, *D = A->D, *T = A->T; const float zn = RR_ZNEAR, fz = fence_near_z(), dim = s_rl_dim;
#define SPL(x) _mm_set1_ps(x)
    const __m128 r0 = SPL(R[0]), r1 = SPL(R[1]), r2 = SPL(R[2]), r3 = SPL(R[3]), r4 = SPL(R[4]), r5 = SPL(R[5]), r6 = SPL(R[6]), r7 = SPL(R[7]), r8 = SPL(R[8]);
    const __m128 t0 = SPL(TR[0]), t1 = SPL(TR[1]), t2 = SPL(TR[2]);
    const __m128 d0 = SPL(D[0]), d1 = SPL(D[1]), d2 = SPL(D[2]), d3 = SPL(D[3]), d4 = SPL(D[4]), d5 = SPL(D[5]), d6 = SPL(D[6]), d7 = SPL(D[7]), d8 = SPL(D[8]);
    const __m128 e0 = SPL(T[0]), e1 = SPL(T[1]), e2 = SPL(T[2]);
    const __m128 H = SPL(A->h), OX = SPL(A->ofx), OY = SPL(A->ofy), WX = SPL(A->wsx), ZN = SPL(zn), ONE = SPL(1.f), Z0 = _mm_setzero_ps(), TWO = SPL(2.f);
    const __m128 ZB = SPL(s_rm_zb), ZM = SPL(s_rm_zbmax), PULL = SPL(s_cur_plate_pull_units), DUP = SPL(rl_dup_push());
    const __m128 XYM = _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF));
    const int world = A->world, fart = s_rl_belt == 2, stable = zc_stable(), zcon = world && !fart && (s_zc_on || s_zc_twin_on), lay = s_mvo_lay_pass >= s_rl_passno - 1;
    const int tagk = s_rl_ptag && s_rl_prow < 0 && rl_pdk_on(), gaon = !fart && ga_on(), nseq0 = dcvk_static_seq0();
    const uint32_t ptag0 = s_rl_ptag, skip = s_md_skip_gp;
    const float sbu = rl_sbu_push(NULL, NULL, 0), dpk = (sbu != 1.f && rl_dpo_on()) ? sbu : 1.f;
    const int behind_on = dc_refl_behind_on(), rback = s_rfb_ok ? dc_refl_room_back_on() : 0, lampd = P->nsee && dc_refl_lamp_drop() > 0;
    const int camgeo = world && !fart && camroom && pt_camgeo_enabled() && camgeo_wanted(), camfb = world && !s_rl_no_camfb;
    const int strobe = s_rl_live_k >= 0 && s_rl_live_k < 90 && s_strobe_on[s_rl_live_k] && strobe_mix_on();
    const int rays = g_dc_gfx_rt && !s_rtx_model && world && !fart, capk = g_dc_scap_k;
    static int scn = -1; if (scn < 0) { const char *e = getenv("DC_SCENE_CAPTURE_NEAR"); scn = (e && *e == '0') ? 0 : 1; }
    const int gen = s_rl_glint || s_rl_item || s_rl_prow >= 0 || dpk != 1.f || (scn && capk >= 0);
    const uint8_t two_b = (uint8_t)(g_dc_orig_mode ? BK_TWO_O : BK_TWO_M);
    const int occon = s_oc_on && oc_console();
    int rbp = 0;
    if (s_rb_n > 0 && P->mem == s_rb_ram) {
        const uint32_t a0 = P->tri & 0x1FFFFFu, a1 = a0 + (uint32_t)P->nt * 40u, b0 = P->quad & 0x1FFFFFu, b1 = b0 + (uint32_t)P->nq * 52u;
        for (int q = 0; q < s_rb_n; q++) if ((P->nt && ((a0 < s_rb_lt1[q] && a1 > s_rb_lt0[q]) || (a0 < s_rb_lq1[q] && a1 > s_rb_lq0[q]))) || (P->nq && ((b0 < s_rb_lt1[q] && b1 > s_rb_lt0[q]) || (b0 < s_rb_lq1[q] && b1 > s_rb_lq0[q])))) rbp = 1;
    }
    GaPoly *gaL = NULL; GaSig *gaS = NULL;
    DcStaticRun run; int open = 0, nout = 0; float ylo = 1e30f, yhi = -1e30f; int camA = -1, camB = -1;
    memset(&run, 0, sizeof run);
    if (tap) { run.seq = tap->seq; run.seq_top = tap->seq_top; }
#define RM_CLOSE() do { if (open) { dcvk_static_end(&run, nout, ylo, yhi); open = 0; nout = 0; ylo = 1e30f; yhi = -1e30f; } } while (0)
#define RM_CAM()   do { if (camB > camA) dc_camfb_add_n(P->cam + (size_t)camA * 9u, camB - camA); camA = camB = -1; } while (0)
    for (int i = a; i < b; i++) {
        RmPk *k = &P->k[i]; const uint32_t fl = k->fl; const int run_ = k->run;
        if (run_ == RMR_HID && (!A->twm || !(fl & RMF_SEE))) continue;
        if (A->twm && (fl & RMF_SEE) && md_semi_twin(A->twm, k->rec - A->two, k->nv)) continue;
        if (run_ == RMR_HID) continue;
        if (skip && (fl & RMF_BK) && k->hit_gp == skip) continue;
        const uint32_t lmid = rm_lmid(A, i, fl);
        if (run_ == RMR_SELF || (strobe && (fl & RMF_SMIX))) {
            if (tap) { tap->self = 1; continue; }
            RM_CLOSE(); RM_CAM(); s_rl_lmid = lmid; s_rm_st.self++;
            rl_emit_poly(A->mem, k->rec, k->nv, R, TR, D, T, A->h, A->ofx, A->ofy, A->wsx, world, A->cls);
            continue;
        }
        const RmPx *x = &P->x[i];
        if (run_ == RMR_CUT) { if (!tap) g4_ocut_pair_note(A->mem, k->rec, k->nv, R, TR, A->cls, x->mvk == 1 ? x->mv : NULL); continue; }
        RmRun u;
        u.A = A; u.P = P; u.k = k; u.x = x; u.i = i; u.ps = 1.f; u.zrel = u.mk = u.mk2 = 0.f; u.sbu = sbu; u.dpk = dpk; u.side = u.dup = u.va = 0; u.zi = -1; u.mt = u.twin = u.edge = u.near_ = u.rb = 0; u.lmid = lmid; u.fadd = u.hi1 = 0;
        if ((fl & RMF_LIVE) && (u.va = rm_live(k, A, occon)) < 0) continue;
        if (rays && !(fl & RMF_SKYR) && !tap) { s_rl_lmid = lmid; rtx_note(A->mem, k->rec, k->nv, R, TR, D, T, x->mvk == 1 ? x->mv : NULL, (fl & RMF_BK) && (x->bkb & two_b), (fl & RMF_BK) ? k->hit_gp : 0u); }
        /* the corners */
        const __m128 X = _mm_loadu_ps(k->mx), Y = _mm_loadu_ps(k->my), Z = _mm_loadu_ps(k->mz);
        const __m128 vx = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(r0, X), _mm_mul_ps(r1, Y)), _mm_mul_ps(r2, Z)), t0);
        const __m128 vy = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(r3, X), _mm_mul_ps(r4, Y)), _mm_mul_ps(r5, Z)), t1);
        const __m128 vz = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(r6, X), _mm_mul_ps(r7, Y)), _mm_mul_ps(r8, Z)), t2);
        const __m128 px = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(d0, vx), _mm_mul_ps(d1, vy)), _mm_mul_ps(d2, vz)), e0);
        const __m128 py = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(d3, vx), _mm_mul_ps(d4, vy)), _mm_mul_ps(d5, vz)), e1);
        const __m128 pz = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(d6, vx), _mm_mul_ps(d7, vy)), _mm_mul_ps(d8, vz)), e2);
        const int front = _mm_movemask_ps(_mm_cmpge_ps(_mm_sub_ps(pz, ZN), Z0));
        _mm_storeu_ps(u.X, px); _mm_storeu_ps(u.Y, py); _mm_storeu_ps(u.Z, pz);
        float v3[4][3]; int hv = 0;
#define RM_V3() do { if (!hv) { float q_[3][4]; _mm_storeu_ps(q_[0], vx); _mm_storeu_ps(q_[1], vy); _mm_storeu_ps(q_[2], vz); for (int c_ = 0; c_ < 4; c_++) for (int w_ = 0; w_ < 3; w_++) v3[c_][w_] = q_[w_][c_]; hv = 1; } } while (0)
        if (tap) { tap->hull += world ? k->nv : 0; if (gaon && !(fl & RMF_SEE)) tap->ga++; }
        else if (gaon && !(fl & RMF_SEE)) {        /* the surfaces the glows of the lamps sit on (ga_collect) */
            if (!gaS) {
                GaSig *S = s_ga_sig[s_ga_cur]; int f = -1;
                for (int q = 0; q < s_ga_sign[s_ga_cur]; q++)
                    if (fabsf(S[q].m[0] - R[0]) + fabsf(S[q].m[2] - R[2]) + fabsf(S[q].m[4] - R[4]) + fabsf(S[q].m[8] - R[8]) < 2e-3f &&
                        fabsf(S[q].m[9] - TR[0]) + fabsf(S[q].m[10] - TR[1]) + fabsf(S[q].m[11] - TR[2]) < 1.5f) { f = q; break; }
                if (f < 0) { RM_V3(); ga_collect((const float (*)[3])v3, k->nv, k->rec, R, TR); }
                else { gaS = &S[f]; gaL = s_ga_l[s_ga_cur]; }
            }
            if (gaS) {
                gaS->n++;
                if (s_ga_cwv && !gaS->cv) { for (int q = 0; q < 9; q++) gaS->c[q] = R[q]; for (int q = 0; q < 3; q++) gaS->c[9 + q] = s_ga_cwT[q]; gaS->cv = 1; }
                if (gaL && s_ga_n[s_ga_cur] < GA_MAXP) { RM_V3(); GaPoly *g = &gaL[s_ga_n[s_ga_cur]++]; for (int c = 0; c < k->nv; c++) { g->p[c][0] = v3[c][0]; g->p[c][1] = v3[c][1]; g->p[c][2] = v3[c][2]; } g->nv = k->nv; g->rec = k->rec; }
            }
        }
        /* what a camera or a cutscene of the bake cuts before the eye */
        if (k->g4 & (RMG_CUT | RMG_SL)) {
            int cut = 0;
            if (k->g4 & RMG_CUT) {
                if (s_g4_fr.oc >= 0 && (s_g4_fr.r2 > 0.f || s_g4_fr.has_zn)) { RM_V3(); for (int c = 0; c < k->nv && !cut; c++) { const float dd = v3[c][0] * v3[c][0] + v3[c][1] * v3[c][1] + v3[c][2] * v3[c][2]; if ((s_g4_fr.r2 > 0.f && dd < s_g4_fr.r2) || (s_g4_fr.has_zn && v3[c][2] < s_g4_fr.zn)) cut = 1; } }
                if (!cut && s_g4_fr.shape) { RM_V3(); if (g4_shape_cuts(s_g4_fr.shape, (const float (*)[3])v3, k->nv)) cut = 2; }
                for (int s = 0; !cut && s < s_g4_fr.nshx; s++) { RM_V3(); if (g4_shape_cuts(s_g4_fr.shx[s], (const float (*)[3])v3, k->nv)) cut = 2; }
            }
            if (!cut && (k->g4 & RMG_SL) && (s_g4sl.has_zn || s_g4sl.r2 > 0.f || s_g4sl.nsh > 0) && g4sl_has(g4sl_key(k->hit_g, k->hit_i))) {
                RM_V3();
                for (int c = 0; c < k->nv && !cut; c++) { const float dd = v3[c][0] * v3[c][0] + v3[c][1] * v3[c][1] + v3[c][2] * v3[c][2]; if ((s_g4sl.r2 > 0.f && dd < s_g4sl.r2) || (s_g4sl.has_zn && v3[c][2] < s_g4sl.zn)) cut = 3; }
                for (int s = 0; !cut && s < s_g4sl.nsh; s++) if (g4_shape_cuts(s_g4sl.sh[s], (const float (*)[3])v3, k->nv)) cut = 3;
                if (cut && !tap) s_g4sl.kept++;
            }
            if (cut) { if (!tap) { s_g4_cnt[cut == 2 ? G4C_SHAPE : G4C_OCUT]++; g4sl_note_cut(k->hit_g, k->hit_i); } continue; }
        }
        if (fl & RMF_LIVE) { RM_V3(); u.dup = rl_dup_lose((const float (*)[3])v3, k->nv, TR, k->rec, (fl & RMF_SEE) ? 2 : 0); if (tap) { s_smx_dl_on = 1; s_smx_dl_rec = k->rec; s_smx_dl_val = u.dup; } }
        if ((k->g4 & RMG_CON) && !fart) { const int c = rm_console(&u, k->g4 >> 4); if (c == 1) continue; u.edge = c == 2; }
        else if (s_slw.on && s_rl_target == 1 && !fart && (fl & RMF_BK) && (k->g4 >> 4) != 1 && slw_drop(u.X, u.Y, u.Z, k->nv, A->h, A->wsx)) continue;      /* 29.12.2026: the game's camera on its way to the next shot */
        /* the lists of the walk */
        int zf = 0;
        if (world) {
            if ((fl & RMF_DKEY) && s_rm_f8 && !tap) { const int offs = dcl_register(k->dkey); if (offs != 0 && x->nod) bk_nodecal_note(k->dkey, offs); }
            if ((fl & RMF_SI) && !tap) zfs_note_room(x->si);
            if (zcon) {                           /* the pairs on one plane and the console's order: only a member has something to tell */
                const int zs = k->zs;
                if (A->cls || zs < 0 || s_zc_hid[zs] != k->rec || !s_zc_hash[zs] || ((s_zc_flags[zs] & 0x80) && stable)) {
                    int mm[4][3]; RM_V3();
                    for (int c = 0; c < k->nv; c++) { mm[c][0] = (int)k->mx[c]; mm[c][1] = (int)k->my[c]; mm[c][2] = (int)k->mz[c]; }
                    s_zc_mvd = (fl & RMF_SH) != 0; zf = zc_note(A->mem, k->rec, k->nv, (const int (*)[3])mm, (const float (*)[3])v3, R, TR, A->cls, k->semi >= 0, x->tp, x->cl, (k->nv == 3) ? (k->rec + 28u) : (k->rec + 36u));
                    s_zc_mvd = 0; k->zs = A->cls ? -1 : zc_slot(k->rec);
                } else { zf = s_zc_flags[zs] & 0x7F; s_zc_cur = s_zc_hash[zs] - 1; s_zc_hl = s_zc_hol[zs]; }
                u.zi = s_zc_cur;
            } else { s_zc_cur = -1; s_zc_hl = 0; }
            u.twin = (s_zc_twin_on && ((zf >> 4) & 1)) ? 1 : 0;
            if (!(fl & RMF_STILL)) {
                if (s_zc_on && ((zf >> 5) & 1)) u.dup = 1;
                const int lv = zf & 15;
                if (fl & RMF_BKD) { if (!tap) bk_dyn_depth_note(k->hit_gp); }
                else if (s_zc_on && lv) { u.zrel = (float)lv * (s_zc_rel + (((zf >> 6) & 1) ? 0.0055f : 0.f)); if (u.zrel > 0.05f) u.zrel = 0.05f; }
            } else if (s_zc_hl && s_zc_on && !(fl & RMF_SH)) u.zrel = (float)s_zc_hl * s_zc_rel;      /* 27.12.2026: zc_holed_on */
            if (camgeo && !tap) { RM_V3(); pt_camgeo_add_world(v3[0], v3[1], v3[2]); if (k->nv == 4) pt_camgeo_add_world(v3[1], v3[3], v3[2]); }
            if (camfb) {
                const int cn = k->ntri;
                if (tap) tap->cam += cn;
                else if (fl & RMF_SEE) for (int c = 0; c < cn; c++) { const float *m = P->cam + (size_t)(k->cam + c) * 9u; dc_camfb_add_semi(m, m + 3, m + 6); }
                else if (camB == k->cam) camB += cn; else { RM_CAM(); camA = k->cam; camB = k->cam + cn; }
            }
        }
        if (run_ == RMR_NOTE) continue;
        if ((fl & RMF_GLF) && !tap) glfix_drawn(k->rec);
        if ((fl & RMF_GREEN) && s_mt_walking) { if (tap) tap->green++; else { RM_V3(); mt_green_add(v3, k->nv, k->rec); } }
        if (!front && !(behind_on && ((fl & RMF_LIT) || (behind_on == 1 && k->semi < 0)))) { s_rm_st.fast++; continue; }      /* behind the camera */
        if ((fl & RMF_SH) && front) rm_shift(x, R, D, u.X, u.Y, u.Z, k->nv, &u.ps, &u.side);
        if ((fl & RMF_GLOW) && lampd) { RM_V3(); if (rl_lamp_glow((const float (*)[3])v3, k->nv, world ? R : s_rl_best_R)) u.fadd = 131072; }
        if (fl & (RMF_DTH1 | RMF_DTH2)) {
            int uu[4], vv[4]; for (int c = 0; c < k->nv; c++) { uu[c] = (int)x->u[c]; vv[c] = (int)x->v[c]; }
            const int sl = dithc_slot(x->tp, x->cl, uu, vv, k->nv); if (fl & RMF_DTH1) u.fadd += sl << 16; else u.hi1 = sl << 20;
            if (!tap) s_rl_dither++;
        }
        u.rb = rbp && (fl & RMF_RB) && rb_marked(k->rec);
        if (s_mvo_set && k->semi < 0) u.mt = mvo_poly(k->rec, &u.mk, &u.mk2);
        if (capk >= 0 && scn) { RM_V3(); u.near_ = (int)(rl_ot_prio((const float (*)[3])v3, k->nv, TR, k->rec) >> 40) < capk; }
        int slow = gen || (fl & RMF_GEN) || front != 15 || u.edge;
        if (!slow && fz > 0.f && _mm_movemask_ps(_mm_cmpge_ps(pz, SPL(fz))) != 15) slow = 1;
        float sx[4], sy[4];
        if (!slow) {
            const __m128 SX = _mm_add_ps(OX, _mm_mul_ps(_mm_div_ps(_mm_mul_ps(H, px), pz), WX)), SY = _mm_add_ps(OY, _mm_div_ps(_mm_mul_ps(H, py), pz));
            _mm_storeu_ps(sx, SX); _mm_storeu_ps(sy, SY);
            if (_mm_movemask_ps(_mm_cmplt_ps(_mm_max_ps(_mm_and_ps(SX, XYM), _mm_and_ps(SY, XYM)), SPL(run.xymax > 0.f ? run.xymax : 32768.f))) != 15) slow = 1;      /* far off the screen */
        }
        if (slow) { RM_CLOSE(); rm_general(&u); if (!tap) s_rm_st.gen++; continue; }
        /* the straight way: a solid polygon wholly before the camera */
        const __m128 zov = _mm_max_ps(pz, ONE); __m128 zdv = zov, ov;
        const int still = (fl & RMF_STILL) != 0;
        if (u.ps != 1.f) zdv = _mm_mul_ps(zdv, SPL(u.ps));
        if (still || !A->cls) { ov = _mm_mul_ps(zdv, ZB); if (s_rm_zbmax > 0.f) { const __m128 m = _mm_cmpgt_ps(_mm_sub_ps(ov, zdv), ZM); ov = _mm_or_ps(_mm_and_ps(m, _mm_add_ps(zdv, ZM)), _mm_andnot_ps(m, ov)); } }
        else if (A->cls == 2) ov = _mm_max_ps(_mm_sub_ps(zdv, PULL), TWO);
        else ov = zdv;
        if (sbu != 1.f) ov = _mm_mul_ps(ov, SPL(sbu));
        if (u.dup) ov = _mm_mul_ps(ov, DUP);
        if (u.va == 2) ov = _mm_mul_ps(ov, SPL(s_rm_vp)); else if (u.va == 3) ov = _mm_add_ps(ov, SPL(s_rm_su));
        else if (u.zrel > 0.f) ov = _mm_max_ps(_mm_mul_ps(ov, SPL(1.0f - u.zrel)), TWO);
        float zd[4], zo[4], zp[4], fr[4], qz[4];
        _mm_storeu_ps(zd, zdv); _mm_storeu_ps(zo, zov); _mm_storeu_ps(zp, ov);
        if (u.mt) for (int c = 0; c < 4; c++) {
            if (u.mt == 1) { const float w = zd[c] * u.mk; if (zp[c] > w) zp[c] = w > 2.0f ? w : 2.0f; }
            else if (u.mt == 2) { const float w = zd[c] * u.mk; if (zp[c] < w) zp[c] = w; }
            else { const float lo = zd[c] * u.mk, hi = zd[c] * u.mk2; if (zp[c] < lo) zp[c] = lo; else if (zp[c] > hi) zp[c] = hi; }
        }
        for (int c = 0; c < 4; c++) fr[c] = zp[c] / zd[c];
        if (lay && u.zi >= 0) { const float lm = mvo_lay_k(u.zi, s_rl_live_k); if (lm > 1.f) for (int c = 0; c < 4; c++) if (zd[c] > 1.f) zp[c] *= lm; }
        for (int c = 0; c < 4; c++) qz[c] = zo[c] / zp[c];
        float nlo = 1e30f, nhi = 0.f; int marked = 0;
        for (int t = 0; t < k->ntri; t++) {
            const int *c = T3[t];
            const float ar0 = (sx[c[1]] - sx[c[0]]) * (sy[c[2]] - sy[c[0]]) - (sx[c[2]] - sx[c[0]]) * (sy[c[1]] - sy[c[0]]);
            const int d = rm_side(&u, ar0 < -2.f);
            if (d <= 0) {
                if (!d && rback && ((fl & RMF_LIT) || (rback == 1 && s_rfx_n < RFM_ROOM))) {
                    RRVert p[3]; memset(p, 0, sizeof p);
                    for (int j = 0; j < 3; j++) { const int q = c[j]; p[j].x = u.X[q]; p[j].y = u.Y[q]; p[j].zr = p[j].zo = u.Z[q]; p[j].u = x->u[q]; p[j].v = x->v[q]; p[j].r = x->c[q][0]; p[j].g = x->c[q][1]; p[j].b = x->c[q][2];
                        if (dim != 1.f) { p[j].r *= dim; p[j].g *= dim; p[j].b *= dim; }
                        if (s_rl_fd.on) { const float fd = rl_fd(k->mx[q], k->my[q], k->mz[q]); rl_fd_put(&p[j].r, &p[j].g, &p[j].b, fd); } }
                    rm_tail(&u, p, 3, marked, 0);
                }
                continue;
            }
            marked = 1;
            uint32_t tag = ptag0 | (lmid << 16); float dk = 1.f;
            const int adt = rl_dpo_on() == 2 && !(A->cls == 2 && !still);      /* 27.12.2026: every push - in the depth test alone (pt_renderer.c rl_dpo_on) */
            if (adt || tagk) {
                const float inv = ((0.f + qz[c[0]]) + qz[c[1]]) + qz[c[2]];
                if (zp[c[0]] > 0.f && zp[c[1]] > 0.f && zp[c[2]] > 0.f && inv > 0.f) { const float kf = 3.f / inv; if (fabsf(kf - 1.f) > 0.005f) { if (adt) dk = kf; else tag = rl_ptag_depth(ptag0, kf) | (lmid << 16); } }
            }
            for (int j = 0; j < 3; j++) if (zd[c[j]] > 1.f) { if (fr[c[j]] < nlo) nlo = fr[c[j]]; if (fr[c[j]] > nhi) nhi = fr[c[j]]; }
            float *o; uint32_t *pv; float gv[3 * RR_VF]; uint32_t gp3[3]; const float *tv = P->tv + (size_t)i * 78u + (size_t)t * 39u;
            int straight = 1;
            if (tap) { o = tap->nf < 2 ? tap->f[tap->nf] : gv; pv = gp3; if (tap->nf < 2) tap->ftag[tap->nf] = tag; tap->nf++; }
            else {
                if (!open || nout >= run.cap) { RM_CLOSE(); g_dcvk_room_near = 0; g_dcvk_room_seq_side = 0; if (dcvk_static_begin(&run)) open = 1; else straight = 0; }
                if (straight) { o = run.v + (size_t)nout * 3u * RR_VF; pv = run.pv ? run.pv + (size_t)nout * 3u : NULL; nout++; } else { o = gv; pv = gp3; }
            }
            memcpy(o, tv, 3u * RR_VF * sizeof(float));
            float seq = !straight ? 0.f : u.side > 0 ? (float)(nseq0 + run.seq_top) : u.side < 0 ? (float)nseq0 : (float)(nseq0 + run.seq);      /* a move of the Studio - as the room's last or first */
            if (straight && run.seq < run.seq_top) run.seq++;
            if (straight && dk != 1.f) seq = (float)(((1.0 + (double)seq * 2e-7) / (double)dk - 1.0) / 2e-7);      /* as gpu_vk_raster.cpp g_dcvk_room_dk */
            for (int j = 0; j < 3; j++) {
                float *q = o + j * RR_VF;
                q[0] = sx[c[j]]; q[1] = sy[c[j]]; q[7] = seq; q[12] = dk != 1.f ? zp[c[j]] / dk : zp[c[j]];
                if (dim != 1.f) { q[4] *= dim; q[5] *= dim; q[6] *= dim; }
                if (s_rl_fd.on) { const float fd = rl_fd(k->mx[c[j]], k->my[c[j]], k->mz[c[j]]); rl_fd_put(&q[4], &q[5], &q[6], fd); }
                if (u.rb) q[11] += 1048576.0f;
                if (straight) { if (q[1] < ylo) ylo = q[1]; if (q[1] > yhi) yhi = q[1]; }
            }
            if (pv) pv[0] = pv[1] = pv[2] = tag;
            if (tap) { float w[3 * RR_VF]; memcpy(w, o, sizeof w); w[7] = w[RR_VF + 7] = w[2 * RR_VF + 7] = 0.f; rm_push(w, -1, tag, NULL, u.side, 0, dk); continue; }
            if (!straight) { rm_push(o, -1, tag, NULL, u.side, 0, dk); continue; }      /* not into the stream now (a captured scene): by the general door */
            s_rl_tris++; s_rl_tris_r++; s_rm_st.tri++;
        }
        if (!tap) { if (u.zi >= 0 && nhi > 0.f) { mvo_note_q(u.zi, nlo); mvo_note_q(u.zi, nhi); } s_rm_st.fast++; }
    }
    RM_CLOSE(); RM_CAM();
    s_rm_tap = NULL;
#undef RM_CLOSE
#undef RM_CAM
#undef RM_V3
#undef SPL
}
/* the check: each polygon by both ways (the picture is the old one) */
static void rm_check(RmPiece *P, const RmCall *A) {
    static float (*rt)[3][13] = NULL; static uint32_t *rg = NULL; static uint8_t *rk = NULL; static int said = 0;
    if (!rt) { rt = malloc((size_t)RFX_MAXTRI * sizeof *rt); rg = (uint32_t *)malloc((size_t)RFX_MAXTRI * 4u); rk = (uint8_t *)malloc(RFX_MAXTRI); if (!rt || !rg || !rk) return; }
    RmCall B = *A; B.twm = NULL;
    for (int i = 0; i < P->n; i++) {
        const RmPk *k = &P->k[i];
        if (A->twm && (k->fl & RMF_SEE) && md_semi_twin(A->twm, k->rec - A->two, k->nv)) continue;
        static RmTap n, o; memset(&n, 0, sizeof n); memset(&o, 0, sizeof o);
        DcStaticRun sr; memset(&sr, 0, sizeof sr); extern int g_dcvk_room_near, g_dcvk_room_seq_side; g_dcvk_room_near = g_dcvk_room_seq_side = 0;
        const int can = dcvk_static_begin(&sr); n.seq = sr.seq; n.seq_top = sr.seq_top;
        const int rf0 = s_rfx_n; const long rb0 = s_rfb_n;
        rm_run(P, &B, i, i + 1, &n);
        const int nr = s_rfx_n - rf0;
        if (nr > 0) { memcpy(rt, s_rfx_v[rf0], (size_t)nr * sizeof rt[0]); memcpy(rg, &s_rfx_tag[rf0], (size_t)nr * 4u); memcpy(rk, &s_rfx_kind[rf0], (size_t)nr); }
        s_rfx_n = rf0; s_rfb_n = rb0;
        const long bc = s_rl_backcull, ts = s_rl_twosided, bb = s_rl_b2bcull, hu = s_rl_hull; const int cw = dc_camfb_wn(), ga = s_ga_n[s_ga_cur], gn = s_mt_gn, sv = dcvk_static_tail(-1, NULL, NULL, NULL, NULL, NULL);
        s_rm_cap = &o; s_rl_lmid = rm_lmid(A, i, 0u);
        rl_emit_poly(A->mem, k->rec, k->nv, A->R, A->TR, A->D, A->T, A->h, A->ofx, A->ofy, A->wsx, A->world, A->cls);
        s_rm_cap = NULL;
        if (n.self) { s_rm_st.nochk++; continue; }
        s_rm_st.chk++;
        const char *what = NULL; int at = 0;
        if (n.n != o.n) what = "triangles";
        for (int t = 0; t < n.n && t < 16 && !what; t++) {
            if (memcmp(n.t[t].v, o.t[t].v, sizeof n.t[t].v)) { what = "numbers"; at = t * 100; for (int q = 0; q < 39; q++) if (memcmp(&n.t[t].v[q], &o.t[t].v[q], 4)) { at += q; break; } }
            else if (memcmp(n.t[t].tag, o.t[t].tag, sizeof n.t[t].tag)) { what = "label"; at = t; }
            else if (n.t[t].semi != o.t[t].semi || (n.t[t].near_ != o.t[t].near_ && n.t[t].semi < 0) || (n.t[t].dk != o.t[t].dk && n.t[t].semi < 0)) { what = "list"; at = t; }
            else if (n.t[t].side != o.t[t].side) { what = "side"; at = t; }
        }
        if (!what && (s_rfx_n - rf0 != nr || (nr > 0 && (memcmp(rt, s_rfx_v[rf0], (size_t)nr * sizeof rt[0]) || memcmp(rg, &s_rfx_tag[rf0], (size_t)nr * 4u) || memcmp(rk, &s_rfx_kind[rf0], (size_t)nr))))) { what = "tail of the reflection"; at = s_rfx_n - rf0 - nr; }
        if (!what && (s_rl_backcull - bc != n.back || s_rl_twosided - ts != n.two || s_rl_b2bcull - bb != n.pair)) what = "count of the backs";
        if (!what && A->world && !s_rl_no_camfb && dc_camfb_wn() - cw != n.cam) { what = "camera triangles"; at = dc_camfb_wn() - cw - n.cam; }
        if (!what && s_rl_hull - hu != n.hull) { what = "hull"; at = (int)(s_rl_hull - hu) - n.hull; }
        if (!what && s_ga_n[s_ga_cur] < GA_MAXP && s_ga_n[s_ga_cur] - ga != n.ga) { what = "glow surfaces"; at = s_ga_n[s_ga_cur] - ga - n.ga; }
        if (!what && s_mt_gn < MT_GMAX && gn + n.green < MT_GMAX && s_mt_gn > gn + n.green) { what = "chain-link"; at = s_mt_gn - gn - n.green; }
        if (!what && can && n.nf && n.nf == n.n) {        /* the numbers the straight way writes into the stream against what the general door wrote there */
            const float *v = NULL; const uint32_t *pv = NULL; const int s1 = dcvk_static_tail(sv, &v, NULL, &pv, NULL, NULL);
            if (s1 - sv != n.nf * 3) { what = "stream"; at = (s1 - sv) / 3 - n.nf; }
            else for (int t = 0; t < n.nf && !what; t++) { if (memcmp(v + (size_t)t * 39u, n.f[t], 39u * 4u)) { what = "stream numbers"; for (at = 0; at < 39 && !memcmp(v + (size_t)t * 39u + at, &n.f[t][at], 4); at++) {} } else if (pv && (pv[t * 3] != n.ftag[t] || pv[t * 3 + 1] != n.ftag[t] || pv[t * 3 + 2] != n.ftag[t])) what = "stream label"; }
        }
        if (what) {
            s_rm_st.bad++;
            static struct { const char *what, *src; int room, n; } kd[256]; static int kn = 0; int q0 = 0; const int st = dc_room_stcode();      /* three lines of a kind in a room */
            while (q0 < kn && !(kd[q0].what == what && kd[q0].src == s_rl_emit_src && kd[q0].room == st)) q0++;
            if (q0 == kn && kn < 256) { kd[kn].what = what; kd[kn].src = s_rl_emit_src; kd[kn].room = st; kd[kn].n = 0; kn++; }
            if (q0 < 256 && kd[q0].n++ < 3 && said++ < 600) {
                fprintf(stderr, "room mesh: DIFFERS - ST%03X %s %06X (%d corners, class %d, flags %08X, run %d, back %d/%d, g4 %02X, see-through %d): %s %d; new %d triangles, old %d", (unsigned)dc_room_stcode(), s_rl_emit_src ? s_rl_emit_src : "?",
                        k->rec & 0xFFFFFFu, k->nv, A->cls, k->fl, k->run, k->bk[0], k->bk[1], k->g4, k->semi, what, at, n.n, o.n);
                if (!strcmp(what, "numbers")) { const int t = at / 100, q = at % 100; fprintf(stderr, "; corner %d number %d: new %.9g, old %.9g", q / 13, q % 13, n.t[t].v[q], o.t[t].v[q]); }
                if (!strcmp(what, "label")) fprintf(stderr, "; new %08X, old %08X", n.t[at].tag[0], o.t[at].tag[0]);
                if (!strcmp(what, "side")) fprintf(stderr, "; new %d, old %d", n.t[at].side, o.t[at].side);
                fprintf(stderr, "%c", 10);
            }
        }
    }
}
/* one door for every loop of the walk: 1 - the piece is drawn, 0 - polygon by polygon, as before */
static int rm_piece(const RmCall *A) {
    extern int dc_meshrep_room_covers(uint32_t lo, uint32_t hi);
    rm_env();
    if (!s_rm_mode || !s_rl_in_walk || s_rl_target != 1) return 0;
    if (s_rm_walk != s_rl_walkseq) rm_walk_begin();
    if (!s_rm_ok || s_emit_dbg_on) return 0;
    if (rm_quick() != s_rm_quick) rm_data(memory_get_ram_ptr());
    if (s_rm_w.ocop != ((s_oc_on || s_op_ready) ? 1 : 0)) rm_ws_take();
    if (s_rm_mod && A->mem != s_rsub_mem && ((A->nt && dc_meshrep_room_covers(A->tri, A->tri + (uint32_t)A->nt * 40u)) || (A->nq && dc_meshrep_room_covers(A->quad, A->quad + (uint32_t)A->nq * 52u)))) return 0;      /* a mod draws this piece */
    RmPiece *P = rm_get(A->mem, A->tri, A->nt, A->quad, A->nq, A->world);
    if (!P) return A->nt + A->nq <= 0;
    if (A->cls == 0) P->seen = s_rl_walkseq;
    if (P->ngs && P->dim != s_rl_dim) { P->dim = s_rl_dim; for (int i = 0; i < P->n; i++) if (P->k[i].fl & RMF_GS) rm_gs(P, i); }
    s_rm_st.pieces++;
    if (s_rm_mode == 2) { rm_check(P, A); return 1; }
    if (s_glf_wseen != s_rl_walkseq) { s_glf_wseen = s_rl_walkseq; s_glf_dseq++; }                 /* glfix_drawn of the first polygon */
    rm_glf(P);
    if (A->world && P->hull) {                    /* the bounds of the walk */
        s_rl_hull += P->hull;
        for (int q = 0; q < 3; q++) { if (P->lo[q] < s_rl_mn[q]) s_rl_mn[q] = P->lo[q]; if (P->hi[q] > s_rl_mx[q]) s_rl_mx[q] = P->hi[q]; }
    }
    s_g4_cnt[G4C_KEY] += P->ckey; s_g4_cnt[G4C_OCUT] += P->cocut; s_g4_cnt[G4C_OKEEP] += P->ckeep;
    if (A->cls > 0 && rm_leaf_between(P, A)) return 1;                          /* 28.12.2026: a door that has closed between the camera and her */
    rm_run(P, A, 0, P->n, NULL);
    return 1;
}
/* 26.12.2026 (memory.c, camskin_*): the solid surfaces of the room for its camera - of every group in the axes of the room, as it was read when the room was loaded: not see-through, without holes, not a grate, not the sky, not
 * hidden by the bake. piece - the number of the group, for dc_room_solid_on */
int dc_room_solid(float (*out)[9], int *piece, int max) {
    int n = 0;
    for (int i = 0; i < s_rm_n; i++) {
        const RmPiece *P = &s_rm_p[i];
        if (!P->ok || !P->world || P->gen != s_rm_gen) continue;
        for (int q = 0; q < P->n; q++) {
            const RmPk *k = &P->k[q];
            if ((k->fl & (RMF_SEE | RMF_ALPHA | RMF_DTH1 | RMF_DTH2 | RMF_MT2 | RMF_GREEN | RMF_SKY | RMF_SKYR)) || k->run == RMR_HID) continue;
            for (int t = 0; t < k->ntri && n < max; t++, n++) { memcpy(out[n], P->cam + (size_t)(k->cam + t) * 9u, 9u * sizeof(float)); piece[n] = i; }
        }
    }
    return n;
}
static int s_rm_code = -1;                        /* the room the pieces were read for */
void rm_code_set(int c) { s_rm_code = c; }
unsigned dc_room_solid_gen(void) { return s_rm_n > 0 && s_rm_code == (int)dc_room_stcode() ? s_rm_gen : 0u; }
int dc_room_solid_on(int i) { return i >= 0 && i < s_rm_n && s_rm_p[i].seen && s_rl_walkseq - s_rm_p[i].seen <= 1; }      /* the last walk has drawn it */
static void rm_stat_print(int nticks) {
    if (s_rm_mode < 0 || !s_rm_log) return;
    const double n = nticks > 0 ? (double)nticks : 1.0;
    char sb[400] = ""; int so = 0; long all = 0;
    for (int i = 0; i < 24 && s_rm_by[i].src && so < 340; i++) { all += s_rm_by[i].n; so += snprintf(sb + so, sizeof sb - (size_t)so, " %s %.0f", s_rm_by[i].src, s_rm_by[i].n / n); }
    char pb[300] = ""; int po = 0;
    for (int i = 0; i < RM_NPART && po < 260; i++) if (s_rm_st.partc[i]) po += snprintf(pb + po, sizeof pb - (size_t)po, " %s:%ld", s_rm_partn[i], s_rm_st.partc[i]);
    fprintf(stderr, "static mesh: ST%03X - polygons a tick one by one %.0f (%s ), from the ready mesh %.0f, the walk %.3f ms%c", (unsigned)dc_room_stcode(), all / n, sb, (s_rm_st.fast + s_rm_st.gen) / n, s_rm_bms / n, 10);
    fprintf(stderr, "room mesh: a tick - pieces %.0f, straight %.0f (triangles %.0f), general %.0f (triangles %.0f), by themselves %.0f; pieces kept %d; read %ld polygons in %ld pieces, again for the game's paint %ld, for the video memory %ld; "
                    "decided %ld times; walks %ld of %ld by the mesh (why %lX); the data changed %ld times (%s ), prepared %ld times in %.1f ms; checked %ld, differ %ld, not compared %ld%c",
            s_rm_st.pieces / n, s_rm_st.fast / n, s_rm_st.tri / n, s_rm_st.gen / n, s_rm_st.gtri / n, s_rm_st.self / n, s_rm_n, s_rm_st.build, s_rm_st.built_p, s_rm_st.ram, s_rm_st.vram, s_rm_st.state,
            s_rm_st.ok, s_rm_st.walks, (unsigned long)s_rm_st.why, s_rm_st.sig, pb, s_rm_st.prep, s_rm_st.pms, s_rm_st.chk, s_rm_st.bad, s_rm_st.nochk, 10);
    memset(s_rm_by, 0, sizeof s_rm_by); memset(&s_rm_st, 0, sizeof s_rm_st); s_rm_bms = 0.0;
}
