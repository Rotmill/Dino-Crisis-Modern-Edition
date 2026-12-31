/* dc_aobake.h - 26.12.2026: THE CONTACT SHADOWS OF A ROOM (the soft shade in its corners, AO) ARE BAKED WITH ITS LIGHT. One law for the game and the studio (as dc_lampride.h).
 * The player: "Why do you say that if I change a wall or a floor in the studio the new polygons will have a live shade, when in the studio I bake all the static?"; and 19.12: "Ambient occlusion ... bake it as the
 * light map. The very same thing. For the dynamic objects you leave it dynamic". The light map is baked by the studio (light.dclm), the shade was baked by the game alone: a wall changed in the studio had its light
 * ready and its shade not. Now the studio bakes both from the very same polygons, at the same press: beside light.dclm goes shade.dcao (beside RoomBake\lights\STxxx.dclm - STxxx.dcao); the game takes it first
 * (gpu_vk_aomap.inl), and the maps of RoomBake\ao only for a room that has none.
 *
 * Made by WORKS\WORK_2026-12-26_AOSTUDIO\tools\mk_aobake.py out of the game's own baker, word for word (its maps come out byte for byte the same). Nothing here knows of Vulkan, of the studio or of the disk.
 *
 * The studio:   dcao::Job J; J.room, tot, v12, meta, sn - those of its light's bake (RelightJob: v12, meta, sn); tau, rays, sg - leave as they are; J.cancel - the job's own flag
 *               dcao::Map M; if (dcao::bake(J, M)) { dcao::smooth(J, M); std::vector<uint8_t> f; dcao::pack(J, M, id.data(), f); write f whole, beside the light map }     (id - LightMapPoly: rec, half, live)
 *               it takes 0.2 .. 1.5 s a room (half of the cores, 8 at most) - on the thread of the bake, not on that of the window
 *               fresh or not: dcao::key(first 96 bytes) == dcao::geo(J) - the shade depends on the polygons alone: a lamp moved, the colour of the light changed - nothing to bake
 * What throws a shade and what has one: meta as in the light's bake - 1 drawn; 2, 64, 128 (moves, hidden, comes or goes) - neither; 8 see-through - neither; 16 (holes) - has one, throws none; 32 two-sided.
 *
 * The file, little-endian: 96 bytes: 0 "DCSTAO01"; 8 u32 version 1; 12 room; 16 tot; 20 W; 24 H; 28 TH = (tot + 256) / 256; 32 f32 tau; 36 u32 rays; 40 f32 R0; 44 f32 R1; 48 f32 sg; 52 u32 npatch; 56 u32 nconst;
 * 60 u32 zero; 64 u64 geo; the rest zeros. Then tot records of 56 bytes, the very ones of light.dclm: f32 v[12], u32 rec, u8 meta (128 - as 64), u8 half, u8 live, u8 zero. Then f32 T[1024 * TH * 4]: number i (1..tot) -
 * 4 texels at x = (i % 256) * 4, row i / 256: o + cols-1, U + x0, V + y0, n + rows-1 (cols-1 = 0: no shade of the map, -1: a plain 1 without a place in the atlas). Then u8 A[W * H * 2]: the shade of the reach R0 and of R1. */
#ifndef DC_AOBAKE_H
#define DC_AOBAKE_H
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

namespace dcao {
enum { AO_TW = 1024, AO_PATCH_MAX = 512, AO_TEX_MAX = 2000000 };
static const float AO_R0 = 300.f, AO_R1 = 600.f, AO_EPS = 16.f;

struct Job {
    int room = 0, tot = 0;                       /* the room (ST10D - 0x10D), its polygons: numbers 1..tot */
    const float* v12 = nullptr;                  /* 4 corners a polygon, mm in the room, Y down; a triangle's 4th = its 3rd; a quad - the triangles 0 1 2 and 1 3 2 */
    const uint8_t* meta = nullptr;
    const uint8_t* dyn = nullptr;                /* the game's tool: 1 - not here at all; none - nullptr */
    const float* sn = nullptr;                   /* 12 a polygon: the smooth normals of its corners (the bake's "smooth"), zeros - none; no such thing in the room - nullptr */
    float sg = 1.f, tau = 48.f;                  /* which way the faces look; a texel, mm */
    int rays = 256, threads = 0;                 /* 0 - half of the cores, 8 at most */
    const std::atomic<int>* cancel = nullptr;
    void (*thread_begin)(void) = nullptr;        /* called on every thread of the bake as it starts (its priority) */
};
struct Map {
    int W = 0, H = 0, TH = 0, npatch = 0, nconst = 0, nocc = 0, ndynp = 0, thr = 1, rays = 0, nsmooth = 0, nstitch = 0, nplain = 0;
    long long ntex = 0, nray = 0, nskip = 0, ninv = 0;
    float tau = 48.f;
    std::vector<unsigned char> A;                /* W x H, two channels */
    std::vector<float> T;                        /* AO_TW * TH * 4 */
};

struct LmTri { float a[3], e1[3], e2[3]; int id; };
struct LmNode { float lo[3], hi[3]; int l, n; };                       /* n > 0 - a leaf: the triangles l..l+n-1; else the children l and l+1 */
struct LmBvh { std::vector<LmTri> t; std::vector<LmNode> nd; };

inline void lm_bvh_build(LmBvh& B) {
    const int n = (int)B.t.size();
    B.nd.clear();
    if (!n) return;
    B.nd.reserve((size_t)n * 2 + 1);
    std::vector<float> cen((size_t)n * 3);
    for (int i = 0; i < n; i++) { const LmTri& T = B.t[(size_t)i]; for (int q = 0; q < 3; q++) cen[(size_t)i * 3 + q] = T.a[q] + (T.e1[q] + T.e2[q]) / 3.f; }
    std::vector<int> idx((size_t)n);
    for (int i = 0; i < n; i++) idx[(size_t)i] = i;
    struct It { int node, lo, hi; };
    std::vector<It> st;
    B.nd.push_back(LmNode{});
    st.push_back({ 0, 0, n });
    while (!st.empty()) {
        const It it = st.back(); st.pop_back();
        LmNode nd{};
        float clo[3] = { 1e30f, 1e30f, 1e30f }, chi[3] = { -1e30f, -1e30f, -1e30f };
        for (int q = 0; q < 3; q++) { nd.lo[q] = 1e30f; nd.hi[q] = -1e30f; }
        for (int k = it.lo; k < it.hi; k++) {
            const int ti = idx[(size_t)k];
            const LmTri& T = B.t[(size_t)ti];
            for (int q = 0; q < 3; q++) {
                const float a = T.a[q], b = T.a[q] + T.e1[q], c = T.a[q] + T.e2[q];
                const float mn = std::min(a, std::min(b, c)), mx = std::max(a, std::max(b, c));
                if (mn < nd.lo[q]) nd.lo[q] = mn;
                if (mx > nd.hi[q]) nd.hi[q] = mx;
                const float cc = cen[(size_t)ti * 3 + q];
                if (cc < clo[q]) clo[q] = cc;
                if (cc > chi[q]) chi[q] = cc;
            }
        }
        int ax = 0;
        for (int q = 1; q < 3; q++) if (chi[q] - clo[q] > chi[ax] - clo[ax]) ax = q;
        if (it.hi - it.lo <= 4 || chi[ax] - clo[ax] < 1e-3f) { nd.l = it.lo; nd.n = it.hi - it.lo; B.nd[(size_t)it.node] = nd; continue; }
        const int mid = (it.lo + it.hi) / 2;
        std::nth_element(idx.begin() + it.lo, idx.begin() + mid, idx.begin() + it.hi,
                         [&](int x, int y) { return cen[(size_t)x * 3 + ax] < cen[(size_t)y * 3 + ax]; });
        nd.l = (int)B.nd.size(); nd.n = 0;
        B.nd[(size_t)it.node] = nd;
        B.nd.push_back(LmNode{}); B.nd.push_back(LmNode{});
        st.push_back({ nd.l, it.lo, mid });
        st.push_back({ nd.l + 1, mid, it.hi });
    }
    std::vector<LmTri> t2((size_t)n);
    for (int i = 0; i < n; i++) t2[(size_t)i] = B.t[(size_t)idx[(size_t)i]];
    B.t.swap(t2);
}

/* what throws a shade: drawn, standing, solid, without holes, not hidden; a quad - the triangles 0 1 2 and 1 3 2 */
inline void lm_occ_add(LmBvh& B, const float* v, unsigned m, int id) {
    if (!(m & 1u) || (m & (2u | 8u | 16u | 64u))) return;
    const int nv = (m & 4u) ? 4 : 3;
    for (int h = 0; h < (nv == 4 ? 2 : 1); h++) {
        const int i0 = h ? 1 : 0, i1 = h ? 3 : 1, i2 = 2;
        LmTri T;
        for (int q = 0; q < 3; q++) { T.a[q] = v[i0 * 3 + q]; T.e1[q] = v[i1 * 3 + q] - T.a[q]; T.e2[q] = v[i2 * 3 + q] - T.a[q]; }
        const float cx = T.e1[1] * T.e2[2] - T.e1[2] * T.e2[1], cy = T.e1[2] * T.e2[0] - T.e1[0] * T.e2[2], cz = T.e1[0] * T.e2[1] - T.e1[1] * T.e2[0];
        if (cx * cx + cy * cy + cz * cz < 1e-2f) continue;
        T.id = id;
        B.t.push_back(T);
    }
}

inline void lm_closest_tri(const float* p, const float* a, const float* b, const float* c, float* out) {
    float ab[3], ac[3], ap[3], bp[3], cp[3];
    for (int q = 0; q < 3; q++) { ab[q] = b[q] - a[q]; ac[q] = c[q] - a[q]; ap[q] = p[q] - a[q]; bp[q] = p[q] - b[q]; cp[q] = p[q] - c[q]; }
    auto dt = [](const float* x, const float* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
    const float d1 = dt(ab, ap), d2 = dt(ac, ap);
    if (d1 <= 0.f && d2 <= 0.f) { memcpy(out, a, 12); return; }
    const float d3 = dt(ab, bp), d4 = dt(ac, bp);
    if (d3 >= 0.f && d4 <= d3) { memcpy(out, b, 12); return; }
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.f && d1 >= 0.f && d3 <= 0.f) {
        const float dd = d1 - d3;
        const float v = (dd > 0.f) ? d1 / dd : 0.f;
        for (int q = 0; q < 3; q++) out[q] = a[q] + v * ab[q];
        return;
    }
    const float d5 = dt(ab, cp), d6 = dt(ac, cp);
    if (d6 >= 0.f && d5 <= d6) { memcpy(out, c, 12); return; }
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.f && d2 >= 0.f && d6 <= 0.f) {
        const float dd = d2 - d6;
        const float w = (dd > 0.f) ? d2 / dd : 0.f;
        for (int q = 0; q < 3; q++) out[q] = a[q] + w * ac[q];
        return;
    }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.f && (d4 - d3) >= 0.f && (d5 - d6) >= 0.f) {
        const float dd = (d4 - d3) + (d5 - d6);
        const float w = (dd > 0.f) ? (d4 - d3) / dd : 0.f;
        for (int q = 0; q < 3; q++) out[q] = b[q] + w * (c[q] - b[q]);
        return;
    }
    const float den = va + vb + vc;
    const float v = den != 0.f ? vb / den : 0.f, w = den != 0.f ? vc / den : 0.f;
    for (int q = 0; q < 3; q++) out[q] = a[q] + ab[q] * v + ac[q] * w;
}

inline void lm_closest_poly(const float* s, const float* v, int nv, float* q) {
    lm_closest_tri(s, v, v + 3, v + 6, q);
    if (nv != 4) return;
    float q2[3];
    lm_closest_tri(s, v + 3, v + 9, v + 6, q2);
    float a = 0.f, b = 0.f;
    for (int c = 0; c < 3; c++) { a += (q[c] - s[c]) * (q[c] - s[c]); b += (q2[c] - s[c]) * (q2[c] - s[c]); }
    if (b < a) memcpy(q, q2, 12);
}

/* the nearest hit of a ray, past all that lies in the plane of the polygon it leaves: the polygon itself, its twins and overlays, the tiles of the floor beside it (every corner no higher than eps over the plane) */
inline int ao_trace(const LmBvh& B, const float* o, const float* d, float tmax, int skip, const float* pn, float pd, float eps, float* tout) {
    if (B.nd.empty()) return -1;
    float inv[3];
    for (int q = 0; q < 3; q++) inv[q] = fabsf(d[q]) > 1e-12f ? 1.f / d[q] : (d[q] >= 0.f ? 1e30f : -1e30f);
    int stk[96], sp = 0, best = -1;
    float tb = tmax;
    stk[sp++] = 0;
    while (sp) {
        const LmNode& N = B.nd[(size_t)stk[--sp]];
        float t0 = 0.f, t1 = tb;
        bool miss = false;
        for (int q = 0; q < 3 && !miss; q++) {
            float ta = (N.lo[q] - o[q]) * inv[q], tc = (N.hi[q] - o[q]) * inv[q];
            if (ta > tc) { const float x = ta; ta = tc; tc = x; }
            if (ta > t0) t0 = ta;
            if (tc < t1) t1 = tc;
            if (t0 > t1) miss = true;
        }
        if (miss) continue;
        if (N.n > 0) {
            for (int k = N.l; k < N.l + N.n; k++) {
                const LmTri& T = B.t[(size_t)k];
                if (T.id == skip) continue;
                const float p[3] = { d[1] * T.e2[2] - d[2] * T.e2[1], d[2] * T.e2[0] - d[0] * T.e2[2], d[0] * T.e2[1] - d[1] * T.e2[0] };
                const float det = T.e1[0] * p[0] + T.e1[1] * p[1] + T.e1[2] * p[2];
                if (fabsf(det) < 1e-12f) continue;
                const float id = 1.f / det;
                const float s[3] = { o[0] - T.a[0], o[1] - T.a[1], o[2] - T.a[2] };
                const float u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * id;
                if (u < 0.f || u > 1.f) continue;
                const float qv[3] = { s[1] * T.e1[2] - s[2] * T.e1[1], s[2] * T.e1[0] - s[0] * T.e1[2], s[0] * T.e1[1] - s[1] * T.e1[0] };
                const float v = (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]) * id;
                if (v < 0.f || u + v > 1.f) continue;
                const float t = (T.e2[0] * qv[0] + T.e2[1] * qv[1] + T.e2[2] * qv[2]) * id;
                if (t > 1e-3f && t < tb) {
                    const float h0 = pn[0] * T.a[0] + pn[1] * T.a[1] + pn[2] * T.a[2] - pd;
                    const float h1 = h0 + pn[0] * T.e1[0] + pn[1] * T.e1[1] + pn[2] * T.e1[2];
                    const float h2 = h0 + pn[0] * T.e2[0] + pn[1] * T.e2[1] + pn[2] * T.e2[2];
                    if (h0 <= eps && h1 <= eps && h2 <= eps) continue;
                    tb = t; best = k;
                }
            }
        } else if (sp < 94) {
            const LmNode& A = B.nd[(size_t)N.l];
            const LmNode& C2 = B.nd[(size_t)N.l + 1];
            float da = 0.f, dc = 0.f;
            for (int q = 0; q < 3; q++) { da += ((A.lo[q] + A.hi[q]) * 0.5f - o[q]) * d[q]; dc += ((C2.lo[q] + C2.hi[q]) * 0.5f - o[q]) * d[q]; }
            if (da <= dc) { stk[sp++] = N.l + 1; stk[sp++] = N.l; } else { stk[sp++] = N.l; stk[sp++] = N.l + 1; }
        }
    }
    if (tout) *tout = tb;
    return best;
}

/* is there a triangle that rises over the plane nearer than r to the point c: none - no rays, no shade (most of a floor and of a wall) */
inline bool ao_any_near(const LmBvh& B, const float* c, float r, const float* pn, float pd, float eps) {
    if (B.nd.empty()) return false;
    int stk[96], sp = 0;
    const float r2 = r * r;
    stk[sp++] = 0;
    while (sp) {
        const LmNode& N = B.nd[(size_t)stk[--sp]];
        float d2 = 0.f, top = -pd;
        for (int q = 0; q < 3; q++) {
            const float o = c[q] < N.lo[q] ? N.lo[q] - c[q] : c[q] > N.hi[q] ? c[q] - N.hi[q] : 0.f;
            d2 += o * o;
            top += pn[q] * (pn[q] >= 0.f ? N.hi[q] : N.lo[q]);
        }
        if (d2 > r2 || top <= eps) continue;
        if (N.n > 0) {
            for (int k = N.l; k < N.l + N.n; k++) {
                const LmTri& T = B.t[(size_t)k];
                const float h0 = pn[0] * T.a[0] + pn[1] * T.a[1] + pn[2] * T.a[2] - pd;
                const float h1 = h0 + pn[0] * T.e1[0] + pn[1] * T.e1[1] + pn[2] * T.e1[2];
                const float h2 = h0 + pn[0] * T.e2[0] + pn[1] * T.e2[1] + pn[2] * T.e2[2];
                if (h0 <= eps && h1 <= eps && h2 <= eps) continue;
                const float b[3] = { T.a[0] + T.e1[0], T.a[1] + T.e1[1], T.a[2] + T.e1[2] };
                const float cc[3] = { T.a[0] + T.e2[0], T.a[1] + T.e2[1], T.a[2] + T.e2[2] };
                float q[3];
                lm_closest_tri(c, T.a, b, cc, q);
                const float dx = q[0] - c[0], dy = q[1] - c[1], dz = q[2] - c[2];
                if (dx * dx + dy * dy + dz * dz <= r2) return true;
            }
        } else if (sp < 94) { stk[sp++] = N.l; stk[sp++] = N.l + 1; }
    }
    return false;
}

inline unsigned char ao_u8(float a) { return (unsigned char)(a <= 0.f ? 0 : a >= 1.f ? 255 : (int)(a * 255.f + 0.5f)); }
inline float ao_wt(float x) { return x <= 0.12f ? 1.f : x >= 1.f ? 0.f : 1.f - sqrtf((x - 0.12f) / 0.88f); }

struct AoPt { int id, nv, cols, rows, x0, y0, konst; size_t off; float o[3], U[3], V[3], n[3], c[3], w, h, pd; const float* v; };

/* the bake: a patch a polygon, a texel every tau mm, from each texel `rays` rays over the half-sphere by the cosine; the weight of a hit - as the screen pass has it (dc_ssao.frag), so the look is the same.
   Two channels: the shade of the reach R0 and of R1, the player's option picks between them. 0 - stopped or nothing to bake */
inline int bake(const Job& J, Map& L) {
    const int tot = J.tot;
    if (tot <= 0 || !J.v12 || !J.meta) return 0;
    L = Map(); L.tau = J.tau; L.rays = J.rays;
    std::vector<unsigned char> mk((size_t)tot);      /* 128 (the studio: it moves, comes or goes) - as hidden */
    for (int k = 0; k < tot; k++) mk[(size_t)k] = (unsigned char)((J.meta[k] & 128u) ? (J.meta[k] & 127u) | 64u : J.meta[k]);
    auto stop = [&]() { return J.cancel && J.cancel->load() != 0; };
    LmBvh B;
    B.t.reserve((size_t)tot * 2);
    for (int k = 0; k < tot; k++) if (!J.dyn || !J.dyn[k]) lm_occ_add(B, &J.v12[(size_t)k * 12], mk[(size_t)k], k + 1);
    L.nocc = (int)B.t.size();
    lm_bvh_build(B);
    if (stop()) return 0;
    std::vector<AoPt> P;
    P.reserve((size_t)tot);
    int ndynp = 0;
    for (int k = 0; k < tot; k++) {
        const unsigned m = mk[(size_t)k];
        if (!(m & 1u) || (m & (2u | 8u | 64u))) continue;
        if (J.dyn && J.dyn[k]) { ndynp++; continue; }
        const float* v = &J.v12[(size_t)k * 12];
        const int nv = (m & 4u) ? 4 : 3;
        float n[3] = { 0.f, 0.f, 0.f };
        for (int h = 0; h < (nv == 4 ? 2 : 1); h++) {
            const int i0 = h ? 1 : 0, i1 = h ? 3 : 1, i2 = 2;
            const float e1[3] = { v[i1 * 3] - v[i0 * 3], v[i1 * 3 + 1] - v[i0 * 3 + 1], v[i1 * 3 + 2] - v[i0 * 3 + 2] };
            const float e2[3] = { v[i2 * 3] - v[i0 * 3], v[i2 * 3 + 1] - v[i0 * 3 + 1], v[i2 * 3 + 2] - v[i0 * 3 + 2] };
            n[0] += e1[1] * e2[2] - e1[2] * e2[1]; n[1] += e1[2] * e2[0] - e1[0] * e2[2]; n[2] += e1[0] * e2[1] - e1[1] * e2[0];
        }
        const float nl = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (nl < 1e-2f) continue;
        AoPt p{};
        p.id = k + 1; p.nv = nv; p.v = v;
        for (int q = 0; q < 3; q++) p.n[q] = -J.sg * n[q] / nl;
        const int ring4[4] = { 0, 1, 3, 2 }, ring3[3] = { 0, 1, 2 };
        const int* rg = nv == 4 ? ring4 : ring3;
        float el = -1.f;
        for (int e = 0; e < nv; e++) {
            const int a = rg[e], b2 = rg[(e + 1) % nv];
            float d[3] = { v[b2 * 3] - v[a * 3], v[b2 * 3 + 1] - v[a * 3 + 1], v[b2 * 3 + 2] - v[a * 3 + 2] };
            const float dn = d[0] * p.n[0] + d[1] * p.n[1] + d[2] * p.n[2];
            for (int q = 0; q < 3; q++) d[q] -= p.n[q] * dn;
            const float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (l > el) { el = l; for (int q = 0; q < 3; q++) p.U[q] = l > 1e-6f ? d[q] / l : 0.f; }
        }
        if (el < 1e-3f) continue;
        p.V[0] = p.n[1] * p.U[2] - p.n[2] * p.U[1]; p.V[1] = p.n[2] * p.U[0] - p.n[0] * p.U[2]; p.V[2] = p.n[0] * p.U[1] - p.n[1] * p.U[0];
        float umin = 1e30f, umax = -1e30f, vmin = 1e30f, vmax = -1e30f;
        for (int i = 0; i < nv; i++) {
            const float r[3] = { v[i * 3] - v[0], v[i * 3 + 1] - v[1], v[i * 3 + 2] - v[2] };
            const float u = r[0] * p.U[0] + r[1] * p.U[1] + r[2] * p.U[2], w = r[0] * p.V[0] + r[1] * p.V[1] + r[2] * p.V[2];
            umin = std::min(umin, u); umax = std::max(umax, u); vmin = std::min(vmin, w); vmax = std::max(vmax, w);
        }
        for (int q = 0; q < 3; q++) p.o[q] = v[q] + p.U[q] * umin + p.V[q] * vmin;
        p.w = umax - umin; p.h = vmax - vmin;
        for (int q = 0; q < 3; q++) { float s = 0.f; for (int i = 0; i < nv; i++) s += v[i * 3 + q]; p.c[q] = s / (float)nv; }
        p.pd = p.n[0] * p.c[0] + p.n[1] * p.c[1] + p.n[2] * p.c[2];
        P.push_back(p);
    }
    L.ndynp = ndynp;
    if (P.empty()) return 0;
    float tau = L.tau;
    long long total = 0;
    for (int at = 0; at < 16; at++) {
        total = 0;
        for (AoPt& p : P) {
            p.cols = std::max(2, std::min((int)AO_PATCH_MAX, (int)ceilf(p.w / tau) + 1));
            p.rows = std::max(2, std::min((int)AO_PATCH_MAX, (int)ceilf(p.h / tau) + 1));
            total += (long long)p.cols * p.rows;
        }
        if (total <= AO_TEX_MAX) break;
        tau *= 1.25f;
    }
    if (total > AO_TEX_MAX) return 0;
    L.tau = tau; L.npatch = (int)P.size();
    size_t off = 0;
    for (AoPt& p : P) { p.off = off; off += (size_t)p.cols * (size_t)p.rows; }
    std::vector<unsigned char> val(off * 2u, (unsigned char)255);
    const int N = J.rays;
    const float R = AO_R1;
    std::atomic<int> next{ 0 };
    std::atomic<long long> nray{ 0 }, nskip{ 0 }, ninv{ 0 };
    auto work = [&]() {
        if (J.thread_begin) J.thread_begin();
        std::vector<float> dir((size_t)N * 3u);
        std::vector<unsigned char> bad, nb;
        long long lr = 0, ls = 0, li = 0;
        for (;;) {
            if (stop()) break;
            const int i = next.fetch_add(1);
            if (i >= (int)P.size()) break;
            AoPt& p = P[(size_t)i];
            const size_t nt = (size_t)p.cols * (size_t)p.rows;
            unsigned char* out = &val[p.off * 2u];
            {   /* the whole patch is far from everything - a plain 1, no place in the atlas */
                float cc[3];
                for (int q = 0; q < 3; q++) cc[q] = p.o[q] + p.U[q] * (p.w * 0.5f) + p.V[q] * (p.h * 0.5f);
                if (!ao_any_near(B, cc, 0.5f * sqrtf(p.w * p.w + p.h * p.h) + R + 8.f, p.n, p.pd, AO_EPS)) { p.konst = 1; ls += (long long)nt; continue; }
            }
            float T[3], Bv[3];
            {   /* the axes of the half-sphere - as in dc_ssao.frag */
                const float up[3] = { fabsf(p.n[1]) < 0.9f ? 0.f : 1.f, fabsf(p.n[1]) < 0.9f ? 1.f : 0.f, 0.f };
                T[0] = p.n[1] * up[2] - p.n[2] * up[1]; T[1] = p.n[2] * up[0] - p.n[0] * up[2]; T[2] = p.n[0] * up[1] - p.n[1] * up[0];
                const float tl = sqrtf(T[0] * T[0] + T[1] * T[1] + T[2] * T[2]);
                for (int q = 0; q < 3; q++) T[q] = tl > 1e-6f ? T[q] / tl : 0.f;
                Bv[0] = p.n[1] * T[2] - p.n[2] * T[1]; Bv[1] = p.n[2] * T[0] - p.n[0] * T[2]; Bv[2] = p.n[0] * T[1] - p.n[1] * T[0];
            }
            for (int r = 0; r < N; r++) {
                const float u = ((float)r + 0.5f) / (float)N, cosT = sqrtf(1.f - u), sinT = sqrtf(u), phi = (float)r * 2.3999632f;
                const float hx = cosf(phi) * sinT, hy = sinf(phi) * sinT;
                for (int q = 0; q < 3; q++) dir[(size_t)r * 3u + (size_t)q] = T[q] * hx + Bv[q] * hy + p.n[q] * cosT;
            }
            bad.assign(nt, (unsigned char)0);
            const float tu = p.cols > 1 ? p.w / (float)(p.cols - 1) : 0.f, tv = p.rows > 1 ? p.h / (float)(p.rows - 1) : 0.f;
            int nbad = 0;
            for (int jy = 0; jy < p.rows; jy++) {
                for (int ix = 0; ix < p.cols; ix++) {
                    float s[3], q[3], ro[3];
                    for (int c = 0; c < 3; c++) s[c] = p.o[c] + p.U[c] * ((float)ix * tu) + p.V[c] * ((float)jy * tv);
                    lm_closest_poly(s, p.v, p.nv, q);
                    {   /* the rays leave from a point 6 mm inside the polygon: a texel on the edge of a floor and a wall lies in the
                         * plane of the wall, and the rays towards it would pass through */
                        const float dc[3] = { p.c[0] - q[0], p.c[1] - q[1], p.c[2] - q[2] };
                        const float l = sqrtf(dc[0] * dc[0] + dc[1] * dc[1] + dc[2] * dc[2]);
                        if (l > 1e-3f) { const float sh = (l < 6.f ? l : 6.f) / l; for (int c = 0; c < 3; c++) q[c] += dc[c] * sh; }
                    }
                    for (int c = 0; c < 3; c++) ro[c] = q[c] + p.n[c] * 4.f;
                    const size_t ti = (size_t)jy * (size_t)p.cols + (size_t)ix;
                    if (!ao_any_near(B, ro, R, p.n, p.pd, AO_EPS)) { ls++; continue; }
                    float occ0 = 0.f, occ1 = 0.f;
                    int back = 0;
                    for (int r = 0; r < N; r++) {
                        const float* d = &dir[(size_t)r * 3u];
                        float t = R;
                        const int hit = ao_trace(B, ro, d, R, p.id, p.n, p.pd, AO_EPS, &t);
                        if (hit < 0) continue;
                        const LmTri& Tr = B.t[(size_t)hit];
                        if (!(mk[(size_t)(Tr.id - 1)] & 32u)) {   /* the back of a one-sided one - the point is inside the geometry or behind a wall */
                            const float cx = Tr.e1[1] * Tr.e2[2] - Tr.e1[2] * Tr.e2[1], cy = Tr.e1[2] * Tr.e2[0] - Tr.e1[0] * Tr.e2[2],
                                        cz = Tr.e1[0] * Tr.e2[1] - Tr.e1[1] * Tr.e2[0];
                            if (-J.sg * (cx * d[0] + cy * d[1] + cz * d[2]) > 0.f) back++;
                        }
                        occ1 += ao_wt(t / AO_R1);
                        if (t < AO_R0) occ0 += ao_wt(t / AO_R0);
                    }
                    lr += N;
                    if (back * 4 >= N) { bad[ti] = 1; nbad++; continue; }
                    out[ti * 2u] = ao_u8(1.f - occ0 / (float)N);
                    out[ti * 2u + 1u] = ao_u8(1.f - occ1 / (float)N);
                }
            }
            if (nbad > 0 && nbad < (int)nt) {   /* the texels inside the geometry take the value of their neighbours outside, as lightmappers do */
                li += nbad;
                for (int pass = 0; pass < 512 && nbad > 0; pass++) {
                    int fixed = 0;
                    nb = bad;
                    for (int jy = 0; jy < p.rows; jy++) {
                        for (int ix = 0; ix < p.cols; ix++) {
                            const size_t ti = (size_t)jy * (size_t)p.cols + (size_t)ix;
                            if (!bad[ti]) continue;
                            int s0 = 0, s1 = 0, cnt = 0;
                            for (int dy = -1; dy <= 1; dy++) {
                                for (int dx = -1; dx <= 1; dx++) {
                                    const int x = ix + dx, y = jy + dy;
                                    if ((!dx && !dy) || x < 0 || y < 0 || x >= p.cols || y >= p.rows) continue;
                                    const size_t tj = (size_t)y * (size_t)p.cols + (size_t)x;
                                    if (bad[tj]) continue;
                                    s0 += out[tj * 2u]; s1 += out[tj * 2u + 1u]; cnt++;
                                }
                            }
                            if (!cnt) continue;
                            out[ti * 2u] = (unsigned char)((s0 + cnt / 2) / cnt);
                            out[ti * 2u + 1u] = (unsigned char)((s1 + cnt / 2) / cnt);
                            nb[ti] = 0; fixed++;
                        }
                    }
                    bad.swap(nb);
                    nbad -= fixed;
                    if (!fixed) break;
                }
            } else if (nbad > 0) li += nbad;
        }
        nray += lr; nskip += ls; ninv += li;
    };
    const unsigned hc = std::thread::hardware_concurrency();
    int K = (int)(hc / 2u);
    if (K < 1) K = 1;
    if (K > 8) K = 8;
    if (J.threads > 0) K = J.threads;
    std::vector<std::thread> th;
    for (int i = 1; i < K; i++) { try { th.emplace_back(work); } catch (...) { break; } }
    L.thr = (int)th.size() + 1;
    work();
    for (auto& t : th) t.join();
    if (stop()) return 0;
    L.nray = nray.load(); L.nskip = nskip.load(); L.ninv = ninv.load();
    std::vector<int> ord;
    ord.reserve(P.size());
    long long ntex = 0;
    for (size_t i = 0; i < P.size(); i++) {
        AoPt& p = P[i];
        if (!p.konst) {
            const size_t nt = (size_t)p.cols * (size_t)p.rows;
            const unsigned char* o = &val[p.off * 2u];
            bool all1 = true;
            for (size_t k = 0; k < nt * 2u && all1; k++) if (o[k] < 253) all1 = false;
            if (all1) p.konst = 1;
        }
        if (!p.konst) { ord.push_back((int)i); ntex += (long long)p.cols * p.rows; }
    }
    L.nconst = (int)P.size() - (int)ord.size();
    L.ntex = ntex;
    int W = 1, H = 1;
    if (!ord.empty()) {
        W = ntex <= 1024LL * 900 ? 1024 : 2048;
        std::sort(ord.begin(), ord.end(), [&](int a, int b) { return P[(size_t)a].rows != P[(size_t)b].rows ? P[(size_t)a].rows > P[(size_t)b].rows
                                                                                                        : P[(size_t)a].cols > P[(size_t)b].cols; });
        int x = 0, y = 0, shh = 0;
        for (int i : ord) {
            AoPt& p = P[(size_t)i];
            if (x + p.cols > W) { y += shh; x = 0; shh = 0; }
            p.x0 = x; p.y0 = y; x += p.cols;
            if (p.rows > shh) shh = p.rows;
        }
        H = std::max(1, y + shh);
        if (H > 4096) return 0;
    }
    L.W = W; L.H = H;
    L.A.assign((size_t)W * (size_t)H * 2u, (unsigned char)255);
    for (int i : ord) {
        const AoPt& p = P[(size_t)i];
        for (int jy = 0; jy < p.rows; jy++)
            memcpy(&L.A[((size_t)(p.y0 + jy) * (size_t)W + (size_t)p.x0) * 2u], &val[(p.off + (size_t)jy * (size_t)p.cols) * 2u], (size_t)p.cols * 2u);
    }
    L.TH = (tot + 1 + 255) / 256;
    L.T.assign((size_t)AO_TW * (size_t)L.TH * 4u, 0.f);
    for (const AoPt& p : P) {
        const float su = p.w > 1e-3f ? (float)(p.cols - 1) / p.w : 0.f, sv = p.h > 1e-3f ? (float)(p.rows - 1) / p.h : 0.f;
        float* t = &L.T[((size_t)(p.id / 256) * AO_TW + (size_t)(p.id % 256) * 4u) * 4u];
        for (int q = 0; q < 3; q++) { t[q] = p.o[q]; t[4 + q] = p.U[q] * su; t[8 + q] = p.V[q] * sv; t[12 + q] = p.n[q]; }
        if (p.konst) { t[3] = -1.f; t[7] = 0.5f; t[11] = 0.5f; t[15] = 0.f; }
        else { t[3] = (float)(p.cols - 1); t[7] = (float)p.x0 + 0.5f; t[11] = (float)p.y0 + 0.5f; t[15] = (float)(p.rows - 1); }
    }
    return 1;
}

/* 23.12.2026 (his slot 12, ST113, the corpse: "not smoothed ... hard edges again"): the shade of the smoothed things is stitched across their corners. It is baked by the flat face of a polygon, two faces
   of a smoothed body met with different shades: each corner takes the mean over the smoothed polygons that meet there with the same smooth normal, the difference runs linearly over the polygon. Job::sn - none: nothing to do */
inline int smooth(const Job& J, Map& L) {
    const int tot = J.tot;
    if (!J.sn || !J.v12 || !J.meta || L.T.empty() || L.A.empty()) return 0;
    struct Cn { int k, i; float p[3], n[3], a[2], m[2]; };
    std::vector<Cn> C2; std::vector<int> K;
    auto row = [&](int k) { return &L.T[((size_t)((k + 1) / 256) * AO_TW + (size_t)((k + 1) % 256) * 4u) * 4u]; };
    auto smp = [&](const float* t, const float* p, float o[2]) {
        if (t[3] < 0.f) { o[0] = o[1] = 1.f; return; }
        const float r[3] = { p[0] - t[0], p[1] - t[1], p[2] - t[2] };
        float u = r[0] * t[4] + r[1] * t[5] + r[2] * t[6], v = r[0] * t[8] + r[1] * t[9] + r[2] * t[10];
        u = std::min(std::max(u, 0.f), t[3]); v = std::min(std::max(v, 0.f), t[15]);
        const int x0 = (int)(t[7] - 0.5f), y0 = (int)(t[11] - 0.5f), xi = std::min((int)u, (int)t[3] - 1 < 0 ? 0 : (int)t[3] - 1), yi = std::min((int)v, (int)t[15] - 1 < 0 ? 0 : (int)t[15] - 1);
        const float fx = u - (float)xi, fy = v - (float)yi;
        for (int c = 0; c < 2; c++) {
            auto at = [&](int x, int y) { return (float)L.A[((size_t)(y0 + std::min(y, (int)t[15])) * (size_t)L.W + (size_t)(x0 + std::min(x, (int)t[3]))) * 2u + (size_t)c] / 255.f; };
            o[c] = (at(xi, yi) * (1.f - fx) + at(xi + 1, yi) * fx) * (1.f - fy) + (at(xi, yi + 1) * (1.f - fx) + at(xi + 1, yi + 1) * fx) * fy;
        }
    };
    for (int k = 0; k < tot; k++) {
        const float* s = &J.sn[(size_t)k * 12u];
        if (s[0] == 0.f && s[1] == 0.f && s[2] == 0.f) continue;
        const float* t = row(k);
        if (!(fabsf(t[3]) > 0.5f)) continue;
        K.push_back(k);
        const int nv = (J.meta[k] & 4u) ? 4 : 3;
        for (int i = 0; i < nv; i++) {
            Cn c{}; c.k = k; c.i = i;
            for (int q = 0; q < 3; q++) { c.p[q] = J.v12[(size_t)k * 12u + (size_t)(i * 3 + q)]; c.n[q] = s[i * 3 + q]; }
            const float l = sqrtf(c.n[0] * c.n[0] + c.n[1] * c.n[1] + c.n[2] * c.n[2]);
            if (l > 1e-6f) for (int q = 0; q < 3; q++) c.n[q] /= l;
            smp(t, c.p, c.a);
            C2.push_back(c);
        }
    }
    if (K.empty()) return 0;
    std::vector<int> ord(C2.size());
    for (size_t i = 0; i < ord.size(); i++) ord[i] = (int)i;
    std::sort(ord.begin(), ord.end(), [&](int x, int y) { return C2[(size_t)x].p[0] < C2[(size_t)y].p[0]; });
    for (size_t i = 0; i < ord.size(); i++) {
        Cn& c = C2[(size_t)ord[i]];
        float s0 = 0.f, s1 = 0.f; int n = 0;
        for (int dir = -1; dir <= 1; dir += 2)
            for (long long j = (long long)i + (dir > 0 ? 0 : -1); j >= 0 && j < (long long)ord.size(); j += dir) {
                const Cn& e = C2[(size_t)ord[(size_t)j]];
                if (fabsf(e.p[0] - c.p[0]) > 1.5f) break;
                if (fabsf(e.p[1] - c.p[1]) > 1.5f || fabsf(e.p[2] - c.p[2]) > 1.5f) continue;
                if (e.n[0] * c.n[0] + e.n[1] * c.n[1] + e.n[2] * c.n[2] < 0.9f) continue;
                s0 += e.a[0]; s1 += e.a[1]; n++;
            }
        c.m[0] = n ? s0 / (float)n - c.a[0] : 0.f; c.m[1] = n ? s1 / (float)n - c.a[1] : 0.f;
    }
    int put = 0, nx = 0, ny = L.H, added = 0;                          /* places for the constant ones: strips of 4 rows under the atlas */
    size_t at = 0;
    for (int k : K) {
        const int nv = (J.meta[k] & 4u) ? 4 : 3;
        const Cn* c = &C2[at]; at += (size_t)nv;
        float big = 0.f;
        for (int i = 0; i < nv; i++) big = std::max(big, std::max(fabsf(c[i].m[0]), fabsf(c[i].m[1])));
        if (big < 1.5f / 255.f) continue;
        float* t = row(k);
        const float ul = sqrtf(t[4] * t[4] + t[5] * t[5] + t[6] * t[6]), vl = sqrtf(t[8] * t[8] + t[9] * t[9] + t[10] * t[10]);
        if (!(ul > 1e-9f) || !(vl > 1e-9f)) continue;
        float cu[4], cv[4], w = 0.f, h = 0.f;                           /* the corners in the patch, units of the room */
        for (int i = 0; i < nv; i++) {
            const float r[3] = { c[i].p[0] - t[0], c[i].p[1] - t[1], c[i].p[2] - t[2] };
            cu[i] = (r[0] * t[4] + r[1] * t[5] + r[2] * t[6]) / ul; cv[i] = (r[0] * t[8] + r[1] * t[9] + r[2] * t[10]) / vl;
            w = std::max(w, cu[i]); h = std::max(h, cv[i]);
        }
        const bool was1 = t[3] < 0.f;
        int cols, rows, x0, y0;
        if (was1) {
            if (nx + 4 > L.W) { nx = 0; ny += 4; }
            if (ny + 4 > 4096 || !(w > 1e-3f) || !(h > 1e-3f)) continue;
            if (ny + 4 > L.H) { L.A.resize((size_t)L.W * (size_t)(ny + 4) * 2u, (unsigned char)255); L.H = ny + 4; }
            cols = rows = 4; x0 = nx; y0 = ny; nx += 4; added++;
            for (int q = 0; q < 3; q++) { t[4 + q] *= 3.f / (w * ul); t[8 + q] *= 3.f / (h * vl); }
            t[3] = 3.f; t[15] = 3.f; t[7] = (float)x0 + 0.5f; t[11] = (float)y0 + 0.5f;
        } else { cols = (int)t[3] + 1; rows = (int)t[15] + 1; x0 = (int)(t[7] - 0.5f); y0 = (int)(t[11] - 0.5f); }
        for (int jy = 0; jy < rows; jy++) for (int ix = 0; ix < cols; ix++) {
            const float u = cols > 1 ? w * (float)ix / (float)(cols - 1) : 0.f, v = rows > 1 ? h * (float)jy / (float)(rows - 1) : 0.f;
            /* the shares of the corners: the triangle (0 1 2 or 1 3 2) the point is in, or the nearer one with the shares cut at 0 */
            float bw[4] = { 0.f, 0.f, 0.f, 0.f }; float bd = 1e30f;
            for (int h2 = 0; h2 < (nv == 4 ? 2 : 1); h2++) {
                const int a = h2 ? 1 : 0, b2 = h2 ? 3 : 1, d = 2;
                const float den = (cu[b2] - cu[a]) * (cv[d] - cv[a]) - (cu[d] - cu[a]) * (cv[b2] - cv[a]);
                if (fabsf(den) < 1e-6f) continue;
                float wb = ((u - cu[a]) * (cv[d] - cv[a]) - (cu[d] - cu[a]) * (v - cv[a])) / den, wd = ((cu[b2] - cu[a]) * (v - cv[a]) - (u - cu[a]) * (cv[b2] - cv[a])) / den;
                float wa = 1.f - wb - wd;
                const float out = std::max(0.f, -std::min(wa, std::min(wb, wd)));
                if (out < bd) {
                    bd = out; wa = std::max(wa, 0.f); wb = std::max(wb, 0.f); wd = std::max(wd, 0.f);
                    const float s = wa + wb + wd; bw[0] = bw[1] = bw[2] = bw[3] = 0.f;
                    if (s > 1e-6f) { bw[a] = wa / s; bw[b2] = wb / s; bw[d] = wd / s; }
                }
            }
            unsigned char* o = &L.A[((size_t)(y0 + jy) * (size_t)L.W + (size_t)(x0 + ix)) * 2u];
            for (int q = 0; q < 2; q++) {
                float x = (float)o[q] / 255.f;
                for (int i = 0; i < nv; i++) x += bw[i] * c[i].m[q];
                o[q] = ao_u8(x);
            }
        }
        put++;
    }
    L.nsmooth = (int)K.size(); L.nstitch = put; L.nplain = added;
    return put;
}

/* ---- the file ---- */
inline uint64_t geo(const Job& J) {                      /* of all the bake is baked from; never 0 */
    uint64_t h = 1469598103934665603ull;
    auto add = [&](const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; } };
    const uint32_t v[4] = { 1u, (uint32_t)J.room, (uint32_t)J.tot, (uint32_t)J.rays };
    const float f[4] = { J.tau, J.sg, AO_R0, AO_R1 };
    add(v, sizeof v); add(f, sizeof f);
    if (J.tot > 0 && J.v12) add(J.v12, (size_t)J.tot * 48u);
    if (J.tot > 0 && J.meta) for (int k = 0; k < J.tot; k++) { const uint8_t m = (uint8_t)((J.meta[k] & 128u) ? (J.meta[k] & 127u) | 64u : J.meta[k]); add(&m, 1); }
    if (J.tot > 0 && J.sn) add(J.sn, (size_t)J.tot * 48u);
    return h ? h : 1ull;
}
template <class Id> inline bool pack(const Job& J, const Map& M, const Id* id, std::vector<uint8_t>& out) {      /* id: rec, half, live of every polygon, as light.dclm has them */
    out.clear();
    if (J.tot < 1 || J.tot > 65534 || M.W < 1 || M.H < 1 || M.TH != (J.tot + 256) / 256 || M.T.size() != (size_t)AO_TW * (size_t)M.TH * 4u || M.A.size() != (size_t)M.W * (size_t)M.H * 2u) return false;
    uint8_t hd[96]; memset(hd, 0, sizeof hd); memcpy(hd, "DCSTAO01", 8);
    const uint32_t u[6] = { 1u, (uint32_t)J.room, (uint32_t)J.tot, (uint32_t)M.W, (uint32_t)M.H, (uint32_t)M.TH }; memcpy(hd + 8, u, 24);
    memcpy(hd + 32, &M.tau, 4); const uint32_t rays = (uint32_t)J.rays; memcpy(hd + 36, &rays, 4); memcpy(hd + 40, &AO_R0, 4); memcpy(hd + 44, &AO_R1, 4); memcpy(hd + 48, &J.sg, 4);
    const uint32_t n2[2] = { (uint32_t)M.npatch, (uint32_t)M.nconst }; memcpy(hd + 52, n2, 8);
    const uint64_t g = geo(J); memcpy(hd + 64, &g, 8);
    out.reserve(96u + (size_t)J.tot * 56u + M.T.size() * 4u + M.A.size());
    auto put = [&](const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; out.insert(out.end(), b, b + n); };
    put(hd, 96);
    for (int k = 0; k < J.tot; k++) {
        put(J.v12 + (size_t)k * 12u, 48);
        const uint32_t rec = id[k].rec; put(&rec, 4);
        const uint8_t m[4] = { (uint8_t)((J.meta[k] & 128u) ? (J.meta[k] & 127u) | 64u : J.meta[k]), (uint8_t)id[k].half, (uint8_t)id[k].live, 0 }; put(m, 4);
    }
    put(M.T.data(), M.T.size() * 4u); put(M.A.data(), M.A.size());
    return true;
}
inline uint64_t key(const uint8_t* head96) {             /* geo of the file whose first 96 bytes these are; 0 - not such a file */
    uint32_t v; memcpy(&v, head96 + 8, 4);
    if (memcmp(head96, "DCSTAO01", 8) || v != 1u) return 0ull;
    uint64_t g; memcpy(&g, head96 + 64, 8); return g;
}
struct File {
    int room = -1, tot = 0, W = 0, H = 0, TH = 0, rays = 0, npatch = 0, nconst = 0; float tau = 48.f, sg = 1.f; uint64_t geo = 0ull;
    std::vector<float> v12, T; std::vector<uint32_t> rec; std::vector<uint8_t> meta, half, live; std::vector<unsigned char> A;
};
inline bool unpack(const uint8_t* b, size_t n, File& F, std::string& why) {
    if (n < 96 || memcmp(b, "DCSTAO01", 8)) { why = "not a DCSTAO01 file"; return false; }
    uint32_t u[6]; memcpy(u, b + 8, 24);
    if (u[0] != 1u) { why = "version " + std::to_string(u[0]); return false; }
    if (!u[1] || u[1] > 0xFFFu || u[2] < 1u || u[2] > 65534u || u[3] < 1u || u[3] > 4096u || u[4] < 1u || u[4] > 4096u || u[5] != (u[2] + 256u) / 256u) { why = "header (room, polygons, size)"; return false; }
    const size_t tot = u[2], nT = (size_t)AO_TW * u[5] * 4u, nA = (size_t)u[3] * u[4] * 2u, need = 96u + tot * 56u + nT * 4u + nA;
    if (n != need) { why = "size " + std::to_string(n) + ", not " + std::to_string(need); return false; }
    float r[2]; memcpy(r, b + 40, 8);
    if (r[0] != AO_R0 || r[1] != AO_R1) { why = "another reach of the shade"; return false; }
    F.room = (int)u[1]; F.tot = (int)u[2]; F.W = (int)u[3]; F.H = (int)u[4]; F.TH = (int)u[5];
    uint32_t w; memcpy(&F.tau, b + 32, 4); memcpy(&w, b + 36, 4); F.rays = (int)w; memcpy(&F.sg, b + 48, 4); memcpy(&w, b + 52, 4); F.npatch = (int)w; memcpy(&w, b + 56, 4); F.nconst = (int)w; memcpy(&F.geo, b + 64, 8);
    F.v12.resize(tot * 12u); F.rec.resize(tot); F.meta.resize(tot); F.half.resize(tot); F.live.resize(tot);
    for (size_t i = 0; i < tot; i++) { const uint8_t* q = b + 96u + i * 56u; memcpy(&F.v12[i * 12u], q, 48); memcpy(&F.rec[i], q + 48, 4); F.meta[i] = q[52]; F.half[i] = q[53]; F.live[i] = q[54]; }
    F.T.resize(nT); memcpy(F.T.data(), b + 96u + tot * 56u, nT * 4u);
    F.A.resize(nA); memcpy(F.A.data(), b + 96u + tot * 56u + nT * 4u, nA);
    return true;
}
}  // namespace dcao
#endif
