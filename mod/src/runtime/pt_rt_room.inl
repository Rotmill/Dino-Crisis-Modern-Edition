/* pt_rt_room.inl - included at the end of pt_renderer.c. 23.12.2026 (rays for what is alive, gpu_vk_rt.inl; the player: "is it possible now to add path tracing
 * as an option? ... clean, without the noise as before"): THE ROOM AS IT STANDS NOW, AS TRIANGLES IN THE ROOM'S AXES. Every polygon of the places the room model
 * has drawn in this walk (the story's swaps, doors, lifts and the pieces the bake hides are already decided there - nothing is decided here a second time), with
 * the shifts of the bake, its texture, colours and its number in the light map. The ones with empty texels and the see-through ones that add light (a lamp's halo) go
 * after the solid ones: the ray looks into their texture, light goes through them. Nothing here changes what the game draws */
typedef struct DcRtTri { float p[9]; uint32_t a[8]; } DcRtTri;   /* corners; a: 0..2 u | v << 8 (0 - and how much of bare polished steel its picture is, 0..255 << 16, the mean brightness of the whole picture << 24), 3 page | clut << 16 (all ones - no texture), 4..6 colours, the top byte - the mean colour of its texture r, g, b, 7 the number in the light map | bits << 16 (1 - both sides, 2 - empty texels, 4 - glows, 8 - see-through: 16 - it adds its colour, 32 - a quarter of it, 64 - as painted, no map; 256 x its material) */
/* 27.12.2026: the triangles of the pieces drawn beside the model, piece by piece: k - 0 the solid ones, 1 the ones with empty texels, first and n - in that array; tag - the pair that leads the piece in the pictures between two ticks */
typedef struct DcRtRun { uint32_t tag, key; int k, first, n, g, row; } DcRtRun;      /* row (29.12.2026) - the row that leads it under our camera (240 + its entry), -1 - none */
static DcRtRun s_rtm[1408]; static int s_rtm_n = 0;
int dc_rt_room_runs(const DcRtRun **out) { *out = s_rtm; return s_rtm_n; }
/* ... the pieces that let the light through though they are solid (gpu_vk_rt.inl rt_swept - what swings through the place of a lamp), by their keys: their triangles stand with the ones that have empty texels */
static uint32_t s_rtr_thru[64]; static int s_rtr_thru_n = 0, s_rtr_pass = 0;
void dc_rt_room_thru(const uint32_t *k, int n) { if (n > 64) n = 64; s_rtr_thru_n = n; for (int i = 0; i < n; i++) s_rtr_thru[i] = k[i]; }
static int rtr_thru(uint32_t k) { for (int i = 0; i < s_rtr_thru_n; i++) if (s_rtr_thru[i] == k) return 1; return 0; }
static DcRtTri *s_rtr[2] = { NULL, NULL };                       /* the solid ones, the ones with empty texels */
static int      s_rtr_n[2] = { 0, 0 }, s_rtr_cap[2] = { 0, 0 };
static uint32_t s_rtr_sig = 0u, s_rtr_key = 0u;
static long     s_rtr_walk = -1;
static int      s_rtr_age = 0;
static float    s_rtr_alb = 0.35f;                               /* the mean brightness of the room's textures, by area (0..1) */
float dc_rt_room_albedo(void) { return s_rtr_alb; }
/* WHICH METAL IS BARE POLISHED STEEL (gpu.c dc_tex_steel_pub) is asked of a whole picture, not of a polygon: several polygons carry parts of one picture - their
 * windows overlap or meet along an edge. Otherwise the reflection would change at the border of two polygons in the middle of one sheet */
typedef struct { uint32_t tc, w; int16_t up; uint8_t st, lum, met; } RtWin;   /* page | clut << 16; u0 | v0 << 8 | u1 << 16 | v1 << 24; the one it is joined to; the answers: steel, the mean brightness; a metal */
static RtWin   s_rtw[2048];
static int     s_rtw_n = 0;
static int16_t s_rtw_at[4096];
static int rtw_get(uint32_t tc, const uint32_t *uv, int nv) {
    unsigned u0 = 255u, v0 = 255u, u1 = 0u, v1 = 0u;
    for (int i = 0; i < nv; i++) { const unsigned u = uv[i] & 255u, v = (uv[i] >> 8) & 255u; if (u < u0) u0 = u; if (u > u1) u1 = u; if (v < v0) v0 = v; if (v > v1) v1 = v; }
    const uint32_t w = u0 | (v0 << 8) | (u1 << 16) | (v1 << 24);
    uint32_t h = (tc * 2654435761u) ^ (w * 2246822519u); h ^= h >> 15;
    for (uint32_t k = 0; k < 64u; k++) {
        int16_t *s = &s_rtw_at[(h + k) & 4095u];
        if (*s >= 0) { if (s_rtw[*s].tc == tc && s_rtw[*s].w == w) return *s; continue; }
        if (s_rtw_n >= 2048) return -1;
        RtWin *q = &s_rtw[s_rtw_n]; q->tc = tc; q->w = w; q->up = (int16_t)s_rtw_n; q->st = q->lum = q->met = 0; *s = (int16_t)s_rtw_n;
        return s_rtw_n++;
    }
    return -1;
}
static int rtw_top(int i) { while (s_rtw[i].up != i) i = s_rtw[i].up = s_rtw[s_rtw[i].up].up; return i; }
static void rtw_ask(void) {
    extern int dc_tex_steel_pub(uint16_t tpage, uint16_t cl, int u0, int v0, int u1, int v1, int *work);
    extern int dc_tex_seam_pub(uint16_t tpage, uint16_t cl, int along, int at, int a0, int a1); extern unsigned dc_tex_epoch_pub(void);
    static uint8_t b[2048][4], kept[2048], keptl[2048]; static uint32_t sig = 0u; static int more = 1;
    uint32_t h = 2166136261u ^ (uint32_t)s_rtw_n ^ (dc_tex_epoch_pub() * 2654435761u);
    for (int i = 0; i < s_rtw_n; i++) { h = (h ^ s_rtw[i].tc) * 16777619u; h = (h ^ s_rtw[i].w) * 16777619u; h ^= h >> 15; }
    if (h == sig && !more) { for (int i = 0; i < s_rtw_n; i++) { s_rtw[i].st = kept[i]; s_rtw[i].lum = keptl[i]; } return; }      /* the same pictures: the same answers */
#define RTW4(w) (int)((w) & 255u), (int)(((w) >> 8) & 255u), (int)(((w) >> 16) & 255u), (int)((w) >> 24)
    for (int i = 0; i < s_rtw_n; i++) for (int j = 0; j < i; j++) {
        if (s_rtw[i].tc != s_rtw[j].tc || s_rtw[i].met != s_rtw[j].met) continue;
        const int a[4] = { RTW4(s_rtw[i].w) }, c[4] = { RTW4(s_rtw[j].w) };
        const int ow = (a[2] < c[2] ? a[2] : c[2]) - (a[0] > c[0] ? a[0] : c[0]) + 1, oh = (a[3] < c[3] ? a[3] : c[3]) - (a[1] > c[1] ? a[1] : c[1]) + 1;
        if (ow <= 0 || oh <= 0) continue;
        const int mw = (a[2] - a[0] < c[2] - c[0] ? a[2] - a[0] : c[2] - c[0]) + 1, mh = (a[3] - a[1] < c[3] - c[1] ? a[3] - a[1] : c[3] - c[1]) + 1;
        const int p = rtw_top(i), q = rtw_top(j); if (p == q) continue;
        if (ow * oh * 10 < mw * mh * 3) {                             /* they only meet: along an edge, and the picture goes on across it - else another one of the sheet */
            const int col = ow < oh, at = col ? (a[0] > c[0] ? a[0] : c[0]) : (a[1] > c[1] ? a[1] : c[1]);
            if (!(col ? ow <= 3 && oh * 10 >= mh * 7 : oh <= 3 && ow * 10 >= mw * 7)) continue;
            const int f = col ? (a[1] > c[1] ? a[1] : c[1]) : (a[0] > c[0] ? a[0] : c[0]);
            if (!dc_tex_seam_pub((uint16_t)(s_rtw[i].tc & 0xFFFFu), (uint16_t)(s_rtw[i].tc >> 16), col, at, f, f + (col ? oh : ow) - 1)) continue;
        }
        s_rtw[p < q ? q : p].up = (int16_t)(p < q ? p : q);
    }
    for (int i = 0; i < s_rtw_n; i++) { const int a[4] = { RTW4(s_rtw[i].w) }; for (int q = 0; q < 4; q++) b[i][q] = (uint8_t)a[q]; }
#undef RTW4
    for (int i = 0; i < s_rtw_n; i++) { const int t = rtw_top(i); if (t != i) for (int q = 0; q < 4; q++) if (q < 2 ? b[i][q] < b[t][q] : b[i][q] > b[t][q]) b[t][q] = b[i][q]; }
    for (int i = 0; i < s_rtw_n; i++) if (rtw_top(i) == i) {
        extern void dc_tex_mean_pub(uint16_t tpage, uint16_t cl, const int *u, const int *v, int n, unsigned char rgb[3]);
        const int uu[2] = { b[i][0], b[i][2] }, vv[2] = { b[i][1], b[i][3] }; unsigned char c[3];
        dc_tex_mean_pub((uint16_t)(s_rtw[i].tc & 0xFFFFu), (uint16_t)(s_rtw[i].tc >> 16), uu, vv, 2, c);
        const int l = (299 * c[0] + 587 * c[1] + 114 * c[2]) / 1000; s_rtw[i].lum = (uint8_t)(l < 1 ? 1 : l);
    }
    int work = 60000;                                                 /* texels measured in one call; a room is done within several */
    for (int i = 0; i < s_rtw_n; i++) if (rtw_top(i) == i && s_rtw[i].met) s_rtw[i].st = (uint8_t)dc_tex_steel_pub((uint16_t)(s_rtw[i].tc & 0xFFFFu), (uint16_t)(s_rtw[i].tc >> 16), b[i][0], b[i][1], b[i][2], b[i][3], &work);
    for (int i = 0; i < s_rtw_n; i++) { kept[i] = s_rtw[i].st = s_rtw[rtw_top(i)].st; keptl[i] = s_rtw[i].lum = s_rtw[rtw_top(i)].lum; }
    sig = h; more = work <= 0;
}
static DcRtTri *rtr_add(int k) {
    if (s_rtr_n[k] >= s_rtr_cap[k]) {
        const int nc = s_rtr_cap[k] ? s_rtr_cap[k] * 2 : 4096;
        DcRtTri *q = (DcRtTri *)realloc(s_rtr[k], (size_t)nc * sizeof *q);
        if (!q) return NULL;
        s_rtr[k] = q; s_rtr_cap[k] = nc;
    }
    return &s_rtr[k][s_rtr_n[k]++];
}
static uint32_t rtr_fnv(uint32_t h, const void *p, size_t n) {
    const uint32_t *w = (const uint32_t *)p;
    for (size_t i = 0; i < n / 4u; i++) { h ^= w[i]; h *= 16777619u; h ^= h >> 15; }
    return h;
}
/* THE SKY of the rooms under it (sky_rec) is not here: no ray meets it, the light of the lamps and of the moon goes as if it was not there. What a mirror sees past everything the room has is its mean tone: the
 * mean colour of its texture by the mean of the colours of its corners, by area */
static int s_rtr_dome; static float s_rtr_sky[3];
static void rtr_dome(const uint8_t *ram) {
    extern void dc_tex_mean_pub(uint16_t tpage, uint16_t cl, const int *u, const int *v, int n, unsigned char rgb[3]);
    double sa = 0.0, sc[3] = { 0.0, 0.0, 0.0 };
    for (int w = 0; w < 2 && !(sa > 0.0); w++) for (int i = 0; i < s_sky[w].n; i++) {
        const SkyRange *r = &s_sky[w].r[i]; const uint8_t *mem = w ? s_rsub_mem : ram; if (!mem) break;
        for (int j = 0; j < r->nt + r->nq; j++) {
            const int isq = j >= r->nt, nv = isq ? 4 : 3; const uint32_t rec = isq ? r->a + (uint32_t)r->nt * 40u + (uint32_t)(j - r->nt) * 52u : r->a + (uint32_t)j * 40u;
            float p[4][3]; int uu[4], vv[4]; double col[3] = { 0.0, 0.0, 0.0 }, ar = 0.0; unsigned char mc[3] = { 255, 255, 255 };
            for (int q = 0; q < nv; q++) {
                const uint32_t vo = rec + (uint32_t)q * 8u, cw = rrm_u32(mem, rec + (isq ? 36u : 28u) + (uint32_t)q * 4u);
                for (int c = 0; c < 3; c++) { p[q][c] = (float)rrm_s16(mem, vo + 2u * (uint32_t)c); col[c] += (double)((cw >> (8 * c)) & 255u) / (128.0 * nv); }
                uu[q] = mem[vo + 6u]; vv[q] = mem[vo + 7u];
            }
            if (mem[rec + (isq ? 39u : 31u)] & 4u) dc_tex_mean_pub(rrm_u16(mem, rec + (isq ? 32u : 24u)), rrm_u16(mem, rec + (isq ? 34u : 26u)), uu, vv, nv, mc); else for (int c = 0; c < 3; c++) col[c] *= 128.0 / 255.0;
            for (int h = 0; h < nv - 2; h++) {
                const float *A = p[h ? 1 : 0], *B = p[h ? 3 : 1], *C = p[2], e1[3] = { B[0] - A[0], B[1] - A[1], B[2] - A[2] }, e2[3] = { C[0] - A[0], C[1] - A[1], C[2] - A[2] };
                const double x = (double)e1[1] * e2[2] - (double)e1[2] * e2[1], y = (double)e1[2] * e2[0] - (double)e1[0] * e2[2], z = (double)e1[0] * e2[1] - (double)e1[1] * e2[0]; ar += sqrt(x * x + y * y + z * z);
            }
            sa += ar; for (int c = 0; c < 3; c++) sc[c] += ar * col[c] * mc[c] / 255.0;
        }
    }
    s_rtr_dome = sa > 0.0; for (int c = 0; c < 3; c++) s_rtr_sky[c] = s_rtr_dome ? (float)fmin(sc[c] / sa, 1.0) : 0.f;
}
/* a polygon of the room with its corners already in the room: its texture, colours, material and number in the light map (id); two - seen from both sides by the bake */
static double s_rtr_aa = 0.0, s_rtr_ab = 0.0;                    /* the mean brightness of the textures: the area, area x brightness */
static int rtr_poly(const uint8_t *mem, uint32_t rec, int nv, float c[4][3], uint32_t id, int two) {      /* 1 - the ways of the light meet it, 0 - it is see-through (27.12.2026) */
    extern int dc_tex_class_pub(uint16_t tpage, uint16_t cl, const int *u, const int *v, int n);
    extern void dc_tex_mean_pub(uint16_t tpage, uint16_t cl, const int *u, const int *v, int n, unsigned char rgb[3]);
    const int isq = nv == 4; const uint8_t code = mem[rec + (isq ? 39u : 31u)];
    const int semi = (code & 2u) != 0;                                /* see-through: only what adds its colour to the picture (a halo, a beam) */
    if (semi && !(code & 4u)) return 0;
    uint32_t uv[4], col[4], tp = 0xFFFFFFFFu, fl = 0u; int win = -1;
    const uint32_t coff = rec + (isq ? 36u : 28u);
    for (int q = 0; q < nv; q++) {
        const uint32_t vo = rec + (uint32_t)q * 8u;
        uv[q] = (uint32_t)mem[vo + 6u] | ((uint32_t)mem[vo + 7u] << 8);
        const uint32_t cw = rrm_u32(mem, coff + (uint32_t)q * 4u);
        RRVert t; memset(&t, 0, sizeof t);
        t.r = (float)(cw & 255u); t.g = (float)((cw >> 8) & 255u); t.b = (float)((cw >> 16) & 255u);
        rl_blood_red(cw, &t);
        col[q] = (uint32_t)(t.r > 255.f ? 255.f : t.r) | ((uint32_t)(t.g > 255.f ? 255.f : t.g) << 8) | ((uint32_t)(t.b > 255.f ? 255.f : t.b) << 16);
    }
    if (code & 4u) {
        const uint16_t pg = rrm_u16(mem, rec + (isq ? 32u : 24u)), cl = rrm_u16(mem, rec + (isq ? 34u : 26u));
        int uu[4], vv[4];
        for (int q = 0; q < nv; q++) { uu[q] = (int)(uv[q] & 255u); vv[q] = (int)(uv[q] >> 8); }
        tp = (uint32_t)pg | ((uint32_t)cl << 16);
        if (semi) { const int abr = (pg >> 5) & 3; if (abr != 1 && abr != 3) return 0; fl |= 2u | 8u | (abr == 3 ? 32u : 16u); }
        else if (dc_tex_has_alpha_pub(pg, cl, uu, vv, nv)) fl |= 2u;
        const int cls = dc_tex_class_pub(pg, cl, uu, vv, nv);
        if (cls & 4) fl |= 4u;
        fl |= (uint32_t)((cls & 3) | ((cls & 8) >> 1)) << 8;                              /* its material, as the picture has it (dc_raster.frag texMat) */
        if ((cls & 4) || (cls & 11) == 11 || (code & 1u)) fl |= 64u;                       /* drawn as the game has painted it, not by the light map (dc_raster.frag) */
        const int mt = cls & 11;                                                          /* 1 tile, 2 metal, 3 glossy, 10 liquid */
        if ((mt == 1 || mt == 2 || mt == 3 || mt == 10) && !semi && (win = rtw_get((uint32_t)(pg & 0x9FFu) | ((uint32_t)cl << 16), uv, nv)) >= 0 && mt == 2) s_rtw[win].met = 1;
        if (bk_tex_two(pg, cl, code)) fl |= 1u;
    }
    if (two) fl |= 1u;
    if (s_rtr_pass && tp != 0xFFFFFFFFu) fl |= 2u;            /* 27.12.2026: it lets the light through */
    unsigned char mc[3];                                      /* the mean colour: of the texture's window, else of the corners */
    if (tp != 0xFFFFFFFFu) {
        int uu[4], vv[4];
        for (int q = 0; q < nv; q++) { uu[q] = (int)(uv[q] & 255u); vv[q] = (int)(uv[q] >> 8); }
        dc_tex_mean_pub((uint16_t)(tp & 0xFFFFu), (uint16_t)(tp >> 16), uu, vv, nv, mc);
    } else for (int r = 0; r < 3; r++) { unsigned m = 0; for (int q = 0; q < nv; q++) m += (col[q] >> (8 * r)) & 255u; mc[r] = (unsigned char)(m / (unsigned)nv); }
    for (int h = 0; h < nv - 2; h++) {                        /* a quad of the game: 0 1 2 and 1 3 2, as the bake has it (lm_occ_add) */
        const int k[3] = { h, h ? 3 : 1, 2 };
        DcRtTri *o = rtr_add((fl & 2u) ? 1 : 0);
        if (!o) break;
        for (int q = 0; q < 3; q++) { for (int r = 0; r < 3; r++) o->p[q * 3 + r] = c[k[q]][r]; o->a[q] = uv[k[q]]; o->a[4 + q] = col[k[q]]; }
        for (int r = 0; r < 3; r++) o->a[4 + r] |= (uint32_t)mc[r] << 24;
        o->a[3] = tp; o->a[7] = (id & 0xFFFFu) | ((fl | (h ? 4096u : 0u)) << 16); o->a[0] |= (uint32_t)(win + 1) << 16;      /* 27.12.2026: 4096 - the second half of a quad (1 3 2) */
        {   const float *A = o->p, e1[3] = { A[3] - A[0], A[4] - A[1], A[5] - A[2] }, e2[3] = { A[6] - A[0], A[7] - A[1], A[8] - A[2] };
            const float n0 = e1[1] * e2[2] - e1[2] * e2[1], n1 = e1[2] * e2[0] - e1[0] * e2[2], n2 = e1[0] * e2[1] - e1[1] * e2[0];
            const double ar = sqrt((double)n0 * n0 + (double)n1 * n1 + (double)n2 * n2);
            s_rtr_aa += ar; s_rtr_ab += ar * (0.299 * mc[0] + 0.587 * mc[1] + 0.114 * mc[2]) / 255.0; }
    }
    return !semi;
}
/* 27.12.2026. His words (slot 4, ST102): "some light spots have appeared on the wall". The two laser fences of that room are drawn in turn, one tick this pair of beams, the next tick the other: each time the light of the room was told that a
 * piece of 2.5 m had come and gone, was counted anew in every tick by the few coarse ways and never became exact. A beam, a halo, a pane are see-through: no way of the light meets them (dc_rt_full.glsl), so the light has nothing to hear of
 * them - a piece counts by what of it is not see-through. DC_RT_BEAMS_HEARD=1 - they count too, as before */
static int rtr_beams_heard(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("DC_RT_BEAMS_HEARD"); on = (e && *e == '1') ? 1 : 0; fprintf(stderr, "rt: a see-through piece that comes and goes makes the light of the room be counted anew: %s (DC_RT_BEAMS_HEARD=1 - yes, as before)%c", on ? "yes" : "no", 10); }
    return on;
}
/* what the walk drew beside the model (rtx_note): the camera of the picture turns its matrix into the axes of the room. The game rounds its matrices - a piece that stands keeps the place it had while
 * its corners are within 6 mm of it */
typedef struct { uint32_t key; float M[9], p[3]; long seen; } RtxHold;
static RtxHold s_rtx_h[RTX_G]; static float s_rtx_v2r[12]; static int s_rtx_v2r_ok = 0; static uint32_t s_rtr_soft = 0u; static long s_rtx_no = 0;
void dc_rt_room_view(const float *v2r12) { s_rtx_v2r_ok = v2r12 != NULL; if (v2r12) memcpy(s_rtx_v2r, v2r12, sizeof s_rtx_v2r); }
unsigned dc_rt_room_soft(void) { return s_rtr_soft; }
int dc_rt_room_sky(float *rgb) { for (int c = 0; c < 3; c++) rgb[c] = s_rtr_sky[c]; return s_rtr_dome; }
static void rtx_at(const float *M, const float *p, const int16_t *m, float *o) { for (int r = 0; r < 3; r++) o[r] = M[r * 3] * (float)m[0] + M[r * 3 + 1] * (float)m[1] + M[r * 3 + 2] * (float)m[2] + p[r]; }
static uint32_t rtx_place(uint32_t key, RtxHold **at) {              /* the pieces of this walk in the room; at - by their number; the key grows by where they stand */
    int k = 0; s_rtx_no++; if (!s_rtx_v2r_ok) { s_rtx_np = 0; s_rtx_ng = 0; }
    for (int g = 0; g < s_rtx_ng; g++) {
        const RtxGrp *G = &s_rtx_g[g]; float V[9], t[3], M[9], p[3]; const int a = k; while (k < s_rtx_np && s_rtx_p[k].g == g) k++;
        at[g] = NULL; if (k <= a) continue;
        for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) V[r * 3 + c] = G->D[r * 3] * G->R[c] + G->D[r * 3 + 1] * G->R[3 + c] + G->D[r * 3 + 2] * G->R[6 + c]; t[r] = G->D[r * 3] * G->TR[0] + G->D[r * 3 + 1] * G->TR[1] + G->D[r * 3 + 2] * G->TR[2] + G->T[r]; }
        for (int r = 0; r < 3; r++) { const float *q = s_rtx_v2r + r * 4; for (int c = 0; c < 3; c++) M[r * 3 + c] = q[0] * V[c] + q[1] * V[3 + c] + q[2] * V[6 + c]; p[r] = q[0] * t[0] + q[1] * t[1] + q[2] * t[2] + q[3]; }
        const int16_t *m4[4] = { s_rtx_p[a].m[0], s_rtx_p[a].m[2], s_rtx_p[k - 1].m[0], s_rtx_p[(a + k) / 2].m[1] }; RtxHold *h = NULL, *f = NULL; float best = 1e30f;
        for (int i = 0; i < RTX_G; i++) {
            RtxHold *H = &s_rtx_h[i]; if (H->key != G->key || !H->seen || H->seen == s_rtx_no) { if (!f || H->seen < f->seen) f = H; continue; }
            float dm = 0.f; for (int q = 0; q < 4; q++) { float x[3], y[3]; rtx_at(M, p, m4[q], x); rtx_at(H->M, H->p, m4[q], y); for (int c = 0; c < 3; c++) dm = fmaxf(dm, fabsf(x[c] - y[c])); }
            if (dm < best) { best = dm; h = H; }
        }
        if (!h || best > 3000.f) { h = f; h->key = G->key; best = 1e9f; }
        h->seen = s_rtx_no;
        if (best > 6.f) { memcpy(h->M, M, sizeof M); memcpy(h->p, p, sizeof p); }
        at[g] = h; key = rtr_fnv(key ^ G->key, h->M, sizeof h->M); key = rtr_fnv(key ^ (uint32_t)(k - a), h->p, sizeof h->p);
    }
    return key;
}
/* WHERE THE PIECES STAND, for the light of the room (Full): it hears of a piece of half a metre or more when it comes, goes or has moved 40 mm - whether the model draws it or the walk beside
 * it, in any order (ST408: a machine that trembles by 5 mm goes from one to the other every few ticks) */
typedef struct { uint32_t key; float M[9], p[3]; long seen; } RtsHold;
static RtsHold s_rts[RTX_G]; static long s_rts_no = 0;
static uint32_t rts_piece(uint32_t key, const float *M, const float *p, const float *lo, const float *hi) {
    if (fmaxf(hi[0] - lo[0], fmaxf(hi[1] - lo[1], hi[2] - lo[2])) < 500.f) return 0u;
    const float m4[4][3] = { { lo[0], lo[1], lo[2] }, { hi[0], hi[1], hi[2] }, { lo[0], hi[1], hi[2] }, { hi[0], lo[1], lo[2] } }; RtsHold *h = NULL, *f = &s_rts[0]; float best = 1e30f;
    for (int i = 0; i < RTX_G; i++) {
        RtsHold *H = &s_rts[i]; if (H->key != key || !H->seen || H->seen == s_rts_no) { if (H->seen < f->seen) f = H; continue; }
        float dm = 0.f; for (int q = 0; q < 4; q++) for (int r = 0; r < 3; r++) { float d = p[r] - H->p[r]; for (int c = 0; c < 3; c++) d += (M[r * 3 + c] - H->M[r * 3 + c]) * m4[q][c]; dm = fmaxf(dm, fabsf(d)); }
        if (dm < best) { best = dm; h = H; }
    }
    if (!h || best > 3000.f) { h = f; h->key = key; best = 1e9f; }
    h->seen = s_rts_no;
    if (best > 40.f) { memcpy(h->M, M, sizeof h->M); memcpy(h->p, p, sizeof h->p); }
    uint32_t s = rtr_fnv(2166136261u ^ key, h->M, sizeof h->M); return rtr_fnv(s, h->p, sizeof h->p) | 1u;
}
/* the places at which the model draws its groups with the numbers of the studio's map: a group the walk draws beside it within 40 mm of such a place keeps those numbers */
typedef struct { uint32_t gp; float M[9], p[3]; } RtkPlace;
static RtkPlace s_rtk[MD_MAX * 2]; static int s_rtk_n = 0, s_rtk_st = -1; static const void *s_rtk_map = NULL;
static void rtk_put(uint32_t gp, const float *M, const float *p) {
    for (int i = 0; i < s_rtk_n; i++) if (s_rtk[i].gp == gp && !memcmp(s_rtk[i].M, M, sizeof s_rtk[i].M) && !memcmp(s_rtk[i].p, p, sizeof s_rtk[i].p)) return;
    if (s_rtk_n >= MD_MAX * 2) return;
    RtkPlace *k = &s_rtk[s_rtk_n++]; k->gp = gp; memcpy(k->M, M, sizeof k->M); memcpy(k->p, p, sizeof k->p);
}
static const RtkPlace *rtk_near(uint32_t gp, const float *M, const float *p, const float *lo, const float *hi) {
    const float m2[2][3] = { { lo[0], lo[1], lo[2] }, { hi[0], hi[1], hi[2] } };
    if (gp) for (int i = 0; i < s_rtk_n; i++) {
        const RtkPlace *k = &s_rtk[i]; if (k->gp != gp) continue;
        float dm = 0.f; for (int q = 0; q < 2; q++) for (int r = 0; r < 3; r++) { float d = p[r] - k->p[r]; for (int c = 0; c < 3; c++) d += (M[r * 3 + c] - k->M[r * 3 + c]) * m2[q][c]; dm = fmaxf(dm, fabsf(d)); }
        if (dm <= 40.f) return k;
    }
    return NULL;
}
/* 27.12.2026. His words (slot 9, ST60F): "in this scene where they go down on the elevator with Tom ... near the end the light changes". While the lift goes every piece of the shaft rides and the model of the room holds nothing: the rays had no room, the picture kept the
 * light of the studio's map (DC_LM_ROOM_ALONE), and with the first piece that stood still the rays took over. The walk notes all it draws beside the model: with the model empty that is the room. DC_RT_ROOM_ALONE=0 - no rays then, as before */
static int rtr_alone(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("DC_RT_ROOM_ALONE"); on = (e && *e == '0') ? 0 : 1; fprintf(stderr, "rt: while every piece of the room rides the rays have the room of these pieces: %s (DC_RT_ROOM_ALONE=0 - the map of the studio for that time, as before)%c", on ? "on" : "off", 10); }
    /* 29.12.2026, evening. His words: "the light blinks and changes a little when the scenes change over". In the fight of ST611 the model holds one piece, and the story hides it: the model is there, so the room was not "alone", and nothing of it is drawn, so
     * after eight frames the rays had no room at all - the scenes were lit by the rays, the fight between them by the map of the studio. Now it is asked what the walk has drawn. DC_RT_ROOM_WALK=0 - as before */
    static int wk = -1;
    if (wk < 0) { const char *e = getenv("DC_RT_ROOM_WALK"); wk = (e && *e == '0') ? 0 : 1; fprintf(stderr, "rt: a room whose model is there with nothing of it in the picture is for the rays what the walk has drawn beside it: %s (DC_RT_ROOM_WALK=0 - no room then, as before)%c", wk ? "on" : "off", 10); }
    return on && s_rtx_np > 0 && (s_md_alone || (wk && s_rtx_own));
}
/* 29.12.2026. His words (ST60C, the boat and the T-Rex, under the rays): "the picture is too flat and bad ... it is all faded ... because there is no light as such". The light of the rays has one exposure for the room: with it the polygons of his map that are here are on the
 * mean as bright as in his map, and it is found once, on entering. The rows that run past are never at their places, so they did not count - and on the boat nothing else stands: the scene had no light of the rays at all for its first shots, then the exposure came from two
 * polygons of a gate 20 m away, out of reach of any lamp. A save loaded in the fight had it from all of the canal, and the picture was another one. Now, when the room is entered, the pieces of the rows count as they stand at home - with the lamps at home, as the studio
 * bakes them. And the rows are alike from piece to piece: the light of what stands does not have to be counted anew at every tick they run. DC_BELT_RT_HOME=0 - as before */
static int rth_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("DC_BELT_RT_HOME"); on = (e && *e == '0') ? 0 : 1; fprintf(stderr, "rt full: where the scenery runs past the exposure of the room counts its pieces as they stand at home, and the light of what stands is not counted anew as they run: %s (DC_BELT_RT_HOME=0 - as before)%c", on ? "on" : "off", 10); }
    return on;
}
static DcRtTri *s_rth = NULL; static int s_rth_n = 0, s_rth_cap = 0, s_rth_st = -1; static const void *s_rth_map = NULL;
int dc_rt_room_home(const DcRtTri **out) {
    extern int dc_lmst_poly(const void *h, int i, const float **v12, uint32_t *rec);
    const uint8_t *ram = memory_get_ram_ptr(); const void *h = ram && s_bk_st > 0 && blt_rows() && rth_on() ? dc_lmst_pick(s_bk_st) : NULL; *out = s_rth;
    if (!h) return 0;
    if (s_rth_st == s_bk_st && s_rth_map == h) return s_rth_n;
    s_rth_st = s_bk_st; s_rth_map = h; s_rth_n = 0;
    const int bkon = s_bk_live && (s_bk_orig || !g_dc_orig_mode), n0[2] = { s_rtr_n[0], s_rtr_n[1] }; const double aa = s_rtr_aa, ab = s_rtr_ab; const float *v = NULL; uint32_t rec = 0; int np = 0;
    const uint32_t sv_gp = s_bk_hit_gp; const int sv_g = s_bk_hit_g, sv_i = s_bk_hit_i, ps = s_rtr_pass; s_rtr_pass = 0;
    for (int i = 0, nv; i < 4094 && (nv = dc_lmst_poly(h, i, &v, &rec)) >= 0; i++) {
        if (nv < 3 || !blt_rec(ram, rec)) continue;
        uint8_t bkb = 0; const float *mv = NULL; const int bk = bkon && bk_poly(rec, nv, &bkb, &mv); if (bk && (bkb & (g_dc_orig_mode ? BK_HIDE_O : BK_HIDE_M))) continue;
        float c[4][3]; for (int q = 0; q < 4; q++) for (int r = 0; r < 3; r++) c[q][r] = v[(q < nv ? q : 2) * 3 + r];
        rtr_poly(ram, rec, nv, c, (uint32_t)(i + 1), bk && (bkb & (g_dc_orig_mode ? BK_TWO_O : BK_TWO_M))); np++;
        for (int k = 0; k < 2; k++) for (int j = n0[k]; j < s_rtr_n[k]; j++) {
            if (s_rth_n >= s_rth_cap) { const int nc = s_rth_cap ? s_rth_cap * 2 : 1024; DcRtTri *q = (DcRtTri *)realloc(s_rth, (size_t)nc * sizeof *q); if (!q) break; s_rth = q; s_rth_cap = nc; }
            s_rth[s_rth_n] = s_rtr[k][j]; s_rth[s_rth_n++].a[0] &= 0xFFFFu;
        }
        s_rtr_n[0] = n0[0]; s_rtr_n[1] = n0[1];
    }
    s_rtr_aa = aa; s_rtr_ab = ab; s_rtr_pass = ps; s_bk_hit_gp = sv_gp; s_bk_hit_g = sv_g; s_bk_hit_i = sv_i; *out = s_rth;
    fprintf(stderr, "rt full: ST%03X - %d polygons of the scenery that runs past count at their home places%c", (unsigned)s_bk_st, np, 10);
    return s_rth_n;
}
/* 29.12.2026, evening. His words (the chase of ST611 and the boat, ST610): "there is loading at every change between the scene and the game ... everything had to be counted at once from the start, and nothing loaded in the process". The light of the rays knew only the
 * polygons that had been in the picture already: a new shot brought new ones, the light of ALL the points was counted anew in one frame (50..90 ms of the video card at 1422x800 on an RTX 4080: a jerk) and the exposure of the room went another way (ST611: 1142, 2217,
 * 2255, 3119, 3551 of 3740 polygons in one chase). Now, when the room is entered, every polygon of the studio's map is given at its place there, with its picture out of the room's own data, drawn or not. Not what his bake hides; the rows that run past have a rule of
 * their own (dc_rt_room_home). 65536 in a[0] - a piece the story hides now, in every shot of this phase: it has its light ready, the exposure is told without it. DC_RT_ROOM_ALL=0 - as before */
static DcRtTri *s_rtq = NULL; static int s_rtq_cap = 0;
int dc_rt_room_rest(const void *stm, const DcRtTri **out) {
    extern int dc_lmst_poly(const void *h, int i, const float **v12, uint32_t *rec);
    const uint8_t *ram = memory_get_ram_ptr(); *out = s_rtq;
    if (!ram || !stm || s_bk_st <= 0 || dc_lm_model_borrowed()) return 0;      /* a room drawn with the model of another one: that model holds all of its places from the start */
    uint32_t hid[64][4]; int nh = 0, n = 0, alien = 0, no[2] = { 0, 0 }, at[2] = { 0, 0 };
    if (s_ss_ready) for (int sl = 0; sl < 64; sl++) {
        const uint32_t gp = s_ss_gp[sl] & 0x1FFFFFu; if (gp < 0x100000u || gp + 12u >= 0x200000u || s_ss_mixed[sl] || s_ss_vis[sl] || s_ss_camshow[sl]) continue;
        int seen = 0; for (int k = 0; k < 64 && !seen; k++) seen = k != sl && (s_ss_gp[k] & 0x1FFFFFu) == gp && (s_ss_mixed[k] || s_ss_vis[k] || s_ss_camshow[k]);
        if (seen) continue;
        hid[nh][0] = rrm_u32(ram, gp) & 0x1FFFFFu; hid[nh][1] = hid[nh][0] + 40u * rrm_u16(ram, gp + 8u); hid[nh][2] = rrm_u32(ram, gp + 4u) & 0x1FFFFFu; hid[nh][3] = hid[nh][2] + 52u * rrm_u16(ram, gp + 10u); nh++;
    }
    const int bkon = s_bk_live && (s_bk_orig || !g_dc_orig_mode), n0[2] = { s_rtr_n[0], s_rtr_n[1] }, rows = blt_rows(); const double aa = s_rtr_aa, ab = s_rtr_ab; const float *v = NULL; uint32_t rec = 0;
    const uint32_t sv_gp = s_bk_hit_gp; const int sv_g = s_bk_hit_g, sv_i = s_bk_hit_i, ps = s_rtr_pass; s_rtr_pass = 0;
    for (int i = 0, nv; i < 4094 && (nv = dc_lmst_poly(stm, i, &v, &rec)) >= 0; i++) {
        if (nv < 3 || rec < 0x100000u || rec + 52u >= 0x200000u) continue;
        if (rows && blt_rec(ram, rec)) { no[0]++; continue; }
        uint8_t bkb = 0; const float *mv = NULL; const int bk = bkon && bk_poly(rec, nv, &bkb, &mv); if (bk && (bkb & (g_dc_orig_mode ? BK_HIDE_O : BK_HIDE_M))) { if (!no[1]++) at[0] = i + 1; at[1] = i + 1; continue; }
        int own = 1; for (int q = 0; q < 2 && own; q++) {            /* the record is the polygon of the map: its sides are as long */
            const uint32_t a = rec + (uint32_t)q * 8u, b = rec + (uint32_t)(q + 1) * 8u; float la = 0.f, lb = 0.f;
            for (int c = 0; c < 3; c++) { const float x = (float)rrm_s16(ram, a + 2u * (uint32_t)c) - (float)rrm_s16(ram, b + 2u * (uint32_t)c), y = v[q * 3 + c] - v[q * 3 + 3 + c]; la += x * x; lb += y * y; }
            if (fabsf(sqrtf(la) - sqrtf(lb)) > 24.f && !(bk && (bkb & BK_MOVE))) own = 0;
        }
        if (!own) { alien++; continue; }
        float c[4][3]; for (int q = 0; q < 4; q++) for (int r = 0; r < 3; r++) c[q][r] = v[(q < nv ? q : 2) * 3 + r];
        rtr_poly(ram, rec, nv, c, (uint32_t)(i + 1), bk && (bkb & (g_dc_orig_mode ? BK_TWO_O : BK_TWO_M)));
        uint32_t off = 0u; for (int k = 0; k < nh && !off; k++) if ((rec >= hid[k][0] && rec < hid[k][1]) || (rec >= hid[k][2] && rec < hid[k][3])) off = 65536u;
        for (int k = 0; k < 2; k++) for (int j = n0[k]; j < s_rtr_n[k]; j++) {
            if (n >= s_rtq_cap) { const int nc = s_rtq_cap ? s_rtq_cap * 2 : 2048; DcRtTri *q = (DcRtTri *)realloc(s_rtq, (size_t)nc * sizeof *q); if (!q) break; s_rtq = q; s_rtq_cap = nc; }
            s_rtq[n] = s_rtr[k][j]; s_rtq[n].a[0] = (s_rtq[n].a[0] & 0xFFFFu) | off; n++;
        }
        s_rtr_n[0] = n0[0]; s_rtr_n[1] = n0[1];
    }
    s_rtr_aa = aa; s_rtr_ab = ab; s_rtr_pass = ps; s_bk_hit_gp = sv_gp; s_bk_hit_g = sv_g; s_bk_hit_i = sv_i; *out = s_rtq;
    if (alien || no[0] || no[1]) fprintf(stderr, "rt full: ST%03X - polygons of the map not given: %d have another record in the room's data now, %d run past, %d the bake hides (%d..%d)%c", (unsigned)s_bk_st, alien, no[0], no[1], at[0], at[1], 10);
    return n;
}
/* solid, holed - the triangles (valid till the next call); returns the signature of what is given (0 - there is no room model in this frame) */
unsigned dc_rt_room(const DcRtTri **solid, int *nsolid, const DcRtTri **holed, int *nholed) {
    const uint8_t *ram = memory_get_ram_ptr();
    *solid = s_rtr[0]; *holed = s_rtr[1]; *nsolid = s_rtr_n[0]; *nholed = s_rtr_n[1];
    extern uint64_t s_frame_count;
    const int alone = ram && rtr_alone(); const long walk = alone ? s_rtx_w : s_md_rt_w;
    if (!ram || (!alone && s_md_n <= 0) || walk < 0 || s_frame_count > (alone ? s_rtx_f : s_md_rt_f) + 8u) { s_rtr_walk = -1; return 0u; }   /* the model draws nothing here */
    if (s_rtr_walk == walk) return s_rtr_sig;                         /* once a walk */
    s_rtr_walk = walk;
    uint32_t key = 2166136261u ^ (uint32_t)s_bk_st ^ ((uint32_t)g_dc_orig_mode << 20) ^ (s_md_lm_sig * 31u) ^ (s_sid_gen << 8);
    int any = alone; for (int i = 0; i < s_rtr_thru_n; i++) key = (key ^ s_rtr_thru[i]) * 16777619u;
    for (int i = 0; i < s_md_n; i++) {
        const MdPlace *P = &s_md_p[i];
        const uint32_t w[5] = { P->gp ^ (P->ident ? 0x80000000u : 0u) ^ (P->rt_w == walk ? 0x40000000u : 0u), (uint32_t)(uint16_t)P->pl[0] | ((uint32_t)(uint16_t)P->pl[1] << 16),
                                (uint32_t)(uint16_t)P->pl[2] | ((uint32_t)(uint16_t)P->rot[0] << 16), (uint32_t)(uint16_t)P->rot[1] | ((uint32_t)(uint16_t)P->rot[2] << 16), (uint32_t)i };
        key = rtr_fnv(key, w, sizeof w); any |= P->rt_w == walk;
    }
    if (!any) { for (int i = 0; i < s_rtm_n; i++) { s_rtm[i].tag = 0x10000u; s_rtm[i].row = -1; } return s_rtr_sig; }      /* nothing of the model in this walk (a menu, a panel): what was, and it stands */
    static RtxHold *bes[RTX_G]; key = rtx_place(key, bes);
    if (key == s_rtr_key && ++s_rtr_age < 4) {                        /* the same places; what a scene hides on top of them - within four ticks */
        for (int i = 0; i < s_rtm_n; i++) if (s_rtm[i].g >= 0) { const int in = s_rtm[i].g < s_rtx_ng; s_rtm[i].tag = in ? s_rtx_g[s_rtm[i].g].ptag : 0x10000u; s_rtm[i].row = in ? s_rtx_g[s_rtm[i].g].prow : -1; }      /* the tags are of this tick */
        return s_rtr_sig;
    }
    s_rtr_key = key; s_rtr_age = 0; s_rtr_n[0] = s_rtr_n[1] = 0; s_rtm_n = 0;
    s_rtw_n = 0; memset(s_rtw_at, 0xFF, sizeof s_rtw_at);
    const uint32_t sv_gp = s_bk_hit_gp; const int sv_g = s_bk_hit_g, sv_i = s_bk_hit_i;
    const int bkon = s_bk_live && (s_bk_orig || !g_dc_orig_mode);
    const uint8_t hidem = (uint8_t)(g_dc_orig_mode ? BK_HIDE_O : BK_HIDE_M), twom = (uint8_t)(g_dc_orig_mode ? BK_TWO_O : BK_TWO_M);
    const int slsm = s_slsid_map && s_slsid_n == s_sl_tot;
    s_rtr_aa = s_rtr_ab = 0.0; s_rts_no++; rtr_dome(ram);
    uint32_t so = 2166136261u ^ ((uint32_t)s_bk_st * 2654435761u) ^ (g_dc_orig_mode ? 0x5bd1e995u : 0u);
    if (s_rtk_st != s_bk_st || s_rtk_map != s_sid_map) { s_rtk_st = s_bk_st; s_rtk_map = s_sid_map; s_rtk_n = 0; }
    for (int i = 0; i < s_md_n; i++) {
        const MdPlace *P = &s_md_p[i];
        if (P->rt_w != walk) continue;
        const uint8_t *mem = ram; uint32_t tri = 0, quad = 0; int nt = 0, nq = 0;
        if (P->rsw) {
            if (!s_rsub_mem || !bk_grp_read(ram, P->gp, &tri, &quad, &nt, &nq)) continue;
            mem = s_rsub_mem;
        } else md_lm_counts(ram, P->gp, &tri, &quad, &nt, &nq);
        if (nt + nq <= 0 || nt > 8000 || nq > 8000) continue;
        if (sky_rec(mem, nt ? tri : quad)) continue;                 /* the dome of the sky */
        float twd[3] = { 0.f, 0.f, 0.f }, M[9];
        memcpy(M, P->M, sizeof M);
        int turned = 0, ol = 0;
        if (!P->rsw) {
            if (!P->ident) rsw_tw_at(P->gp, P->pl, P->rot, twd);
            turned = rl_obj_turn(ram, P->gp, P->pl[0], P->pl[1], P->pl[2], P->ident ? RL_ROT_NONE : P->rot[1], M, "model");
            ol = rl_obj_lift(ram, P->gp, P->pl[0], P->pl[1], P->pl[2], "model");
        }
        const int zero = P->rsw && !P->pl[0] && !P->pl[1] && !P->pl[2] && !P->rot[0] && !P->rot[1] && !P->rot[2];
        const int still = (P->ident && !turned) || zero;
        int lmb = -1;
        if (P->rsw) {
            const int k = (P->rsw_j >= 0 && P->rsw_j < RSW_MAXC) ? s_sl_jp[P->rsw_j] : -1;
            if (k >= 0 && k < s_sl_n) lmb = s_sl_p[k].b;
        } else if (i < s_md_lm_n && !s_md_lmdyn[i]) lmb = s_md_lmb[i];
        const float I3[9] = { 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f }, pp[3] = { (float)P->pl[0] + (still ? 0.f : twd[0]), (float)P->pl[1] + (still ? 0.f : twd[1]), (float)P->pl[2] + (still ? 0.f : twd[2]) }; const float *MM = still ? I3 : M;
        float blo[3] = { 1e9f, 1e9f, 1e9f }, bhi[3] = { -1e9f, -1e9f, -1e9f }; const int n0[2] = { s_rtr_n[0], s_rtr_n[1] }; s_rtr_pass = s_rtr_thru_n && !P->body && rtr_thru(P->gp & 0x1FFFFFu);
        if (lmb >= 0 && !P->rsw) rtk_put(P->gp, P->ident ? I3 : P->M, pp);
        for (int j = 0; j < nt + nq; j++) {
            const int isq = j >= nt, nv = isq ? 4 : 3;
            const uint32_t rec = isq ? quad + (uint32_t)(j - nt) * 52u : tri + (uint32_t)j * 40u;
            uint8_t bkb = 0; const float *mv = NULL;
            const int bk = bkon && bk_poly(rec, nv, &bkb, &mv);
            if (bk && (bkb & hidem)) continue;
            if (!bk || !(bkb & BK_MOVE)) mv = NULL;
            float c[4][3], qlo[3] = { 1e9f, 1e9f, 1e9f }, qhi[3] = { -1e9f, -1e9f, -1e9f };
            for (int q = 0; q < nv; q++) {
                const uint32_t vo = rec + (uint32_t)q * 8u;
                float m[3] = { (float)rrm_s16(mem, vo), (float)rrm_s16(mem, vo + 2u) - (float)ol, (float)rrm_s16(mem, vo + 4u) };
                if (mv) for (int r = 0; r < 3; r++) m[r] += mv[r];
                for (int r = 0; r < 3; r++) { if (m[r] < qlo[r]) qlo[r] = m[r]; if (m[r] > qhi[r]) qhi[r] = m[r]; }
                if (still) for (int r = 0; r < 3; r++) c[q][r] = m[r] + (float)P->pl[r];
                else for (int r = 0; r < 3; r++) c[q][r] = M[r * 3] * m[0] + M[r * 3 + 1] * m[1] + M[r * 3 + 2] * m[2] + (float)P->pl[r] + twd[r];
            }
            const int met = rtr_poly(mem, rec, nv, c, lmb < 0 ? 0u : P->rsw ? (slsm && lmb + j < s_slsid_n ? (uint32_t)s_slsid[lmb + j] : 0u) : md_lmid(lmb + j), bk && (bkb & twom));
            if (met || rtr_beams_heard()) for (int r = 0; r < 3; r++) { if (qlo[r] < blo[r]) blo[r] = qlo[r]; if (qhi[r] > bhi[r]) bhi[r] = qhi[r]; }
        }
        for (int k = 0; k < 2 && !P->body; k++) if (s_rtr_n[k] > n0[k] && s_rtm_n < (int)(sizeof s_rtm / sizeof s_rtm[0])) { DcRtRun *q = &s_rtm[s_rtm_n++]; q->tag = 0x10000u; q->key = P->gp & 0x1FFFFFu; q->k = k; q->first = n0[k]; q->n = s_rtr_n[k] - n0[k]; q->g = -1; q->row = -1; }      /* 27.12.2026: a piece at rest is drawn by the model */
        if (bhi[0] >= blo[0]) so += rts_piece(P->gp * 2654435761u + (P->rsw ? 7u : 0u), MM, pp, blo, bhi);
    }
    s_rtr_pass = 0; int nbes = 0;                                     /* and what is drawn beside it */
    static const RtkPlace *kept[RTX_G];
    for (int g = 0, k = 0; g < s_rtx_ng; g++) {
        float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f }; const int a = k; while (k < s_rtx_np && s_rtx_p[k].g == g) k++;
        kept[g] = NULL; if (k <= a || !bes[g]) continue;
        for (int i = a; i < k; i++) for (int q = 0; q < s_rtx_p[i].nv; q++) for (int c = 0; c < 3; c++) { const float v = (float)s_rtx_p[i].m[q][c]; if (v < lo[c]) lo[c] = v; if (v > hi[c]) hi[c] = v; }
        if (s_sid_map) kept[g] = rtk_near(s_rtx_g[g].gp, bes[g]->M, bes[g]->p, lo, hi);
        if (!rtr_beams_heard()) {                                     /* what of it is not see-through */
            for (int c = 0; c < 3; c++) { lo[c] = 1e9f; hi[c] = -1e9f; }
            for (int i = a; i < k; i++) { const RtxPoly *x = &s_rtx_p[i]; if (x->mem[x->rec + (x->nv == 4 ? 39u : 31u)] & 2u) continue; for (int q = 0; q < x->nv; q++) for (int c = 0; c < 3; c++) { const float v = (float)x->m[q][c]; if (v < lo[c]) lo[c] = v; if (v > hi[c]) hi[c] = v; } }
            if (hi[0] < lo[0]) continue;
        }
        if (s_rtx_g[g].belt && rth_on()) continue;                   /* 29.12.2026: a piece of a row that runs past: the next one takes its place */
        so += rts_piece(s_rtx_g[g].key, kept[g] ? kept[g]->M : bes[g]->M, kept[g] ? kept[g]->p : bes[g]->p, lo, hi);
    }
    for (int i = 0; i < s_rtx_np; i++) {
        const RtxPoly *x = &s_rtx_p[i]; const RtxHold *H = bes[x->g]; if (!H) continue;
        uint32_t lid = x->lmid; const RtkPlace *K = kept[x->g];
        if (K && x->mem == ram && !(lid > 4095u && lid < 65535u)) { float c0[3], c2[3]; rtx_at(K->M, K->p, x->m[0], c0); rtx_at(K->M, K->p, x->m[2], c2); const int id = dc_lmst_find(s_sid_map, x->rec & 0x1FFFFFu, x->nv, c0, c2); if (id > 0 && id < 65535) lid = (uint32_t)id; }
        float c[4][3]; for (int q = 0; q < x->nv; q++) rtx_at(H->M, H->p, x->m[q], c[q]);
        const int n0[2] = { s_rtr_n[0], s_rtr_n[1] }; const uint32_t rk = s_rtx_g[x->g].tg ? s_rtx_g[x->g].tg : s_rtx_g[x->g].key | 0x80000000u; s_rtr_pass = s_rtr_thru_n && rtr_thru(rk);
        rtr_poly(x->mem, x->rec, x->nv, c, lid, x->bk); nbes++;
        for (int k = 0; k < 2; k++) if (s_rtr_n[k] > n0[k]) {
            int r = s_rtm_n - 1; while (r >= 0 && r >= s_rtm_n - 2 && !(s_rtm[r].k == k && s_rtm[r].g == (int)x->g)) r--;
            if (r >= 0 && r >= s_rtm_n - 2 && s_rtm[r].first + s_rtm[r].n == n0[k]) s_rtm[r].n += s_rtr_n[k] - n0[k];
            else if (s_rtm_n < (int)(sizeof s_rtm / sizeof s_rtm[0])) { DcRtRun *q = &s_rtm[s_rtm_n++]; q->tag = s_rtx_g[x->g].ptag; q->key = rk; q->k = k; q->first = n0[k]; q->n = s_rtr_n[k] - n0[k]; q->g = (int)x->g; q->row = s_rtx_g[x->g].prow; }
        }
    }
    s_rtr_pass = 0; s_bk_hit_gp = sv_gp; s_bk_hit_g = sv_g; s_bk_hit_i = sv_i;
    rtw_ask();
    for (int k = 0; k < 2; k++) for (int i = 0; i < s_rtr_n[k]; i++) { uint32_t *a = s_rtr[k][i].a; const uint32_t w = a[0] >> 16; a[0] = (a[0] & 0xFFFFu) | (w ? ((uint32_t)s_rtw[w - 1u].st << 16) | ((uint32_t)s_rtw[w - 1u].lum << 24) : 0u); }
    if (s_rtr_aa > 0.0) { s_rtr_alb = (float)(s_rtr_ab / s_rtr_aa); if (s_rtr_alb < 0.02f) s_rtr_alb = 0.02f; }
    s_rtr_soft = so ? so : 1u;                                        /* what the light of the room hears of */
    uint32_t h = 2166136261u ^ (uint32_t)s_rtr_n[0] ^ ((uint32_t)s_rtr_n[1] << 16);
    for (int k = 0; k < 2; k++) if (s_rtr_n[k]) h = rtr_fnv(h, s_rtr[k], (size_t)s_rtr_n[k] * sizeof(DcRtTri));
    if (!h) h = 1u;
    if (h != s_rtr_sig) {
        static int said = 0; static int lst = -1;
        if (lst != s_bk_st && said < 200) { said++; lst = s_bk_st;
            fprintf(stderr, "rt: ST%03X - the room for the rays: %d solid triangles, %d with empty texels (%d polygons in %d pieces are drawn beside the room model), the mean brightness of its textures %.2f%c", (unsigned)s_bk_st, s_rtr_n[0], s_rtr_n[1], nbes, s_rtx_ng, s_rtr_alb, 10);
            if (s_rtr_dome) fprintf(stderr, "rt: ST%03X - its sky is not among them, a mirror sees its mean tone %.3f %.3f %.3f%c", (unsigned)s_bk_st, s_rtr_sky[0], s_rtr_sky[1], s_rtr_sky[2], 10); }
    }
    {   static const char *df = NULL; static int asked = 0; if (!asked) { asked = 1; df = getenv("DC_RT_ROOM_DUMP"); }     /* DC_RT_ROOM_DUMP=<file> - the triangles as they go to the rays (tests) */
        char nm[600]; static int no = 0; nm[0] = 0; if (df && *df && h != s_rtr_sig) snprintf(nm, sizeof nm, df, no++);
        FILE *f = nm[0] ? fopen(nm, "wb") : NULL;
        if (f) { fwrite(s_rtr_n, 4, 2, f); for (int k = 0; k < 2; k++) if (s_rtr_n[k]) fwrite(s_rtr[k], sizeof(DcRtTri), (size_t)s_rtr_n[k], f); fclose(f); } }
    s_rtr_sig = h;
    *solid = s_rtr[0]; *holed = s_rtr[1]; *nsolid = s_rtr_n[0]; *nholed = s_rtr_n[1];
    return s_rtr_sig;
}
