// 23.12.2026: FULL - all the light of the room by rays (gpu_vk_rt_full.inl), what its shaders share. The player: "do the full path tracing ... off, part, full".
//  - The light of every lamp of the room at every point of the picture, hidden by whatever stands there now: the room, its doors, the bodies (dc_rt_full.comp).
//  - What the surfaces throw to each other - paths over the room with the colours of its textures, all the bounces - is gathered in the axes of the ROOM, on points
//    laid over its polygons (dc_rt_atlas.comp), not on the picture: it does not crawl, has no trail and stands still when nothing changes.
//  - The light is that of the rays alone (the player: "unbind it - every game with path tracing does so when the option is on"): the lamps, the glowing textures, the sky through the openings and what the walls
//    throw to each other, summed linear; no fill, nothing taken from the light of his map. A material keeps its tone (how bright the game shows its picture), the room has one exposure (pc.d.w > 0.5).
//    DC_RT_FULL_MAP=1 - as before: the mean light of every material is that of his map, only how the light LIES is found anew.
struct Poly {                                                        // a polygon of the light map, by its number
    vec4 o;                                                          // the corner of its patch in the baked axes; w - columns - 1, 0 - there is none
    vec4 du, dv;                                                     // the step to the next point along a row, a column, mm; w - where the patch lies in our map
    vec4 n;                                                          // its face; w - 1: both sides
    vec4 v[4];                                                       // the corners; w: how many (3, 4) | the area of a point, dm2 (0 - not drawn now) | rows - 1 | the number of its move
    vec4 h;                                                          // the patch in HIS map: x0 + 0.5, y0 + 0.5, columns - 1, rows - 1
    vec4 rho;                                                        // how much of the light it throws back, linear
    uvec4 m;                                                         // x its group of the tone
    uvec4 vn; };                                                     // smooth normals of the corners (octahedron, + 1), 0 - flat
layout(binding = 0) uniform accelerationStructureEXT tlas;
layout(binding = 1, std430) readonly buffer RP { float rp[]; };      // the room's triangles
layout(binding = 2, std430) readonly buffer RA { uint ra[]; };       // ... what they carry (pt_rt_room.inl DcRtTri.a)
layout(binding = 3, std430) readonly buffer PL { Poly pl[]; };
layout(binding = 8) uniform usampler2D vram;
layout(binding = 16) uniform sampler2D sD;                           // the direct light on the map: r, g, b, a - what is hidden of it
layout(binding = 17) uniform sampler2D sX;                           // the light thrown from surface to surface, linear; a - how open the point is to the room
#ifndef DC_RT_TONE_W
#define DC_RT_TONE_W readonly
#endif
layout(binding = 24, std430) DC_RT_TONE_W buffer TN { vec4 tn[]; };  // the tone: polygon x 4 + corner; then the groups; then the strength of the thrown light in this room
layout(push_constant) uniform PC { ivec4 a; vec4 b; vec4 c; vec4 d; } pc;

const uint FILL_AT = 40960u;                                         // gpu_vk_rt_full.inl RTF_FILL Without the map: the exposure of the room; + 1 - the mean light of it, linear
const uint COMB_AT = FILL_AT + 2u;                                   // the tone of the corners with the steps between flat neighbours (dc_rt_atlas.comp 6), polygon x 4 + corner
const uint M_ROOM = 1u, M_BODY = 2u;
bool lin_() { return pc.d.w > 0.5; }
vec3 ambOf(float open) { return litCol(pc.c.rgb) * (tn[FILL_AT + 1u].w * open); }      // without the map: the share of the game's ambient the lamps of the room leave to it (dc_rt_atlas.comp 3), linear, by how open the point is
float lum3(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
vec3 toLin(vec3 e) { return pow(max(e, vec3(0.0)), vec3(2.2)); }
vec3 toGame(vec3 l) { return pow(max(l, vec3(0.0)), vec3(1.0 / 2.2)); }
vec3 rAt(uint o) { return vec3(rp[o], rp[o + 1u], rp[o + 2u]); }
uint vr(int x, int y) { return texelFetch(vram, ivec2(x & 1023, y & 511), 0).r; }
uint tx(int pg, int cx, int cy, vec2 uv) {                           // a texel (dc_raster.frag sampleTexel)
    const int u = int(uv.x) & 255, v = int(uv.y) & 255, mode = (pg >> 7) & 3, sh_ = (mode == 0) ? 2 : (mode == 1) ? 1 : 0;
    const uint w = vr((pg & 15) * 64 + (u >> sh_), ((pg >> 4) & 1) * 256 + v);
    if (mode >= 2) return w;
    return vr(cx + int((mode == 0) ? (w >> ((u & 3) * 4)) & 15u : (w >> ((u & 1) * 8)) & 255u), cy);
}
vec2 roomUv(uint a, vec3 b) {
    const uint x = ra[a], y = ra[a + 1u], z = ra[a + 2u];
    return vec2(float(x & 255u), float((x >> 8) & 255u)) * b.x + vec2(float(y & 255u), float((y >> 8) & 255u)) * b.y + vec2(float(z & 255u), float((z >> 8) & 255u)) * b.z;
}
uint roomTx(uint a, vec2 uv) { const uint tc = ra[a + 3u], cl = tc >> 16; return tx(int(tc & 65535u), int(cl & 63u) * 16, int((cl >> 6) & 511u), uv); }
vec3 v3c(uint c) { return vec3(float(c & 255u), float((c >> 8) & 255u), float((c >> 16) & 255u)); }
bool hidden(vec3 o, vec3 d, float t1, uint mask) {                   // what stands on the way o + t d, t < t1; a fence and the like - not (as the baking of the room's light)
    rayQueryEXT q;
    rayQueryInitializeEXT(q, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsCullNoOpaqueEXT, mask, o, 0.0, d, t1);
    while (rayQueryProceedEXT(q)) { }
    return rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT;
}
int hiddenBy(vec3 o, vec3 d, float t1, uint mask) {                  // ... 0 - nothing, 1 - the room, 2 - a body alone
    rayQueryEXT q;
    rayQueryInitializeEXT(q, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsCullNoOpaqueEXT, mask, o, 0.0, d, t1);
    while (rayQueryProceedEXT(q)) { }
    if (rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT) return 0;
    return rayQueryGetIntersectionInstanceCustomIndexEXT(q, true) == 0 || hidden(o, d, t1, M_ROOM) ? 1 : 2;
}
// the game draws a face of the room from one side only, by the order of its corners (but the sheets of two sides, flag 1): is it seen along d from its back. Two faces of one sheet lie in one
// plane - the top and the underside of a table - and a ray meets any of them: the one that looks at it is meant (faceAt - it, or -1)
bool away(uint ti, vec3 d) { if (((ra[ti * 8u + 7u] >> 16) & 1u) != 0u) return false; const uint o = ti * 9u; const vec3 a = rAt(o); return dot(cross(rAt(o + 3u) - a, rAt(o + 6u) - a), d) < 0.0; }
int faceAt(vec3 X, vec3 d, out vec2 bc) {
    rayQueryEXT q; int r = -1; float tb = 1e9; bc = vec2(0.0);
    rayQueryInitializeEXT(q, tlas, gl_RayFlagsNoOpaqueEXT, 1u, X - d * 6.0, 0.0, d, 12.0);
    while (rayQueryProceedEXT(q)) {
        if (rayQueryGetIntersectionTypeEXT(q, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
        const bool holed = rayQueryGetIntersectionGeometryIndexEXT(q, false) == 1; const float t = rayQueryGetIntersectionTEXT(q, false);
        const uint i = uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, false)) + (holed ? uint(rt.info.z + 0.5) : 0u);
        if (t >= tb || ((ra[i * 8u + 7u] >> 16) & 8u) != 0u || away(i, d)) continue;
        const vec2 b2 = rayQueryGetIntersectionBarycentricsEXT(q, false);
        if (holed && roomTx(i * 8u, roomUv(i * 8u, vec3(1.0 - b2.x - b2.y, b2))) == 0u) continue;
        tb = t; r = int(i); bc = b2;
    }
    return r;
}
vec3 moveOf(uint id) { const int i = int(pl[id].v[3].w + 0.5); return i == 0 ? vec3(0.0) : rt.mv[min(i, 15)].xyz; }      // a piece that rides
// 27.12.2026: the polygon whose place in the map it has: its own, or - without one - that of the polygon it lies on (o.w < 0, gpu_vk_rt_full.inl rtf_build), if that one stands where it stands; 0 - none. m - the number of its move
uint ofPlace(uint id, uint m) {
    if (int(id) >= pc.a.w) return 0u;
    const float w = pl[id].o.w; if (w > 0.5) return id; if (w > -0.5) return 0u;
    const uint j = uint(0.5 - w); return int(j) < pc.a.w && pl[j].o.w > 0.5 && uint(pl[j].v[3].w + 0.5) == m ? j : 0u;
}
uint polyOf(uint id16, out vec3 mv) {                                // the number in the map and the move of a triangle's polygon; 0 - it has no patch
    mv = vec3(0.0); uint id = id16;
    if (id == 0u || id >= 61440u) return 0u;                          // 61440 + - the lamps live (27.12.2026: with the tone of its home too)
    uint m = 0u; if (id > 4095u && rt.mv[0].w > 0.5) { m = id >> 12u; mv = rt.mv[int(m)].xyz; id &= 4095u; }
    return ofPlace(id, m);
}
vec3 octN(uint e) { return octDec2(vec2(float((e - 1u) & 65535u), float((e - 1u) >> 16)) / 32767.0 - 1.0); }
vec3 triNear(vec3 p, vec3 a, vec3 b, vec3 c) {                       // the nearest place of a triangle to p, by the weights of its corners (Ericson 5.1.5)
    const vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) return vec3(1.0, 0.0, 0.0);
    const vec3 bp = p - b; const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) return vec3(0.0, 1.0, 0.0);
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) { const float v = d1 / max(d1 - d3, 1e-6); return vec3(1.0 - v, v, 0.0); }
    const vec3 cp = p - c; const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) return vec3(0.0, 0.0, 1.0);
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) { const float w = d2 / max(d2 - d6, 1e-6); return vec3(1.0 - w, 0.0, w); }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) { const float w = (d4 - d3) / max((d4 - d3) + (d5 - d6), 1e-6); return vec3(0.0, 1.0 - w, w); }
    const float dn = 1.0 / max(va + vb + vc, 1e-9), v = vb * dn, w = vc * dn;
    return vec3(1.0 - v - w, v, w);
}
vec4 cornersAt(uint id, vec3 p) {                                    // the weights of its corners at the nearest place of the polygon to p (0 1 2 and 1 3 2)
    const vec3 v0 = pl[id].v[0].xyz, v1 = pl[id].v[1].xyz, v2 = pl[id].v[2].xyz;
    const vec3 a = triNear(p, v0, v1, v2);
    if (pl[id].v[0].w < 3.5) return vec4(a, 0.0);
    const vec3 v3 = pl[id].v[3].xyz, b = triNear(p, v1, v3, v2), ea = v0 * a.x + v1 * a.y + v2 * a.z - p, eb = v1 * b.x + v3 * b.y + v2 * b.z - p;
    return dot(ea, ea) <= dot(eb, eb) ? vec4(a, 0.0) : vec4(0.0, b.x, b.z, b.y);
}
vec3 placeAt(uint id, vec4 w) { return pl[id].v[0].xyz * w.x + pl[id].v[1].xyz * w.y + pl[id].v[2].xyz * w.z + pl[id].v[3].xyz * w.w; }
vec3 toneOf(uint id, vec4 w) { const uint i = id * 4u; return tn[i].rgb * w.x + tn[i + 1u].rgb * w.y + tn[i + 2u].rgb * w.z + tn[i + 3u].rgb * w.w; }      // of the materials alone
vec3 toneAt(uint id, vec4 w) { const uint i = COMB_AT + id * 4u; return tn[i].rgb * w.x + tn[i + 1u].rgb * w.y + tn[i + 2u].rgb * w.z + tn[i + 3u].rgb * w.w; }      // ... with the steps of his map between flat neighbours (dc_rt_atlas.comp 6)
vec3 normAt(uint id, vec4 w) {
    if (pl[id].vn.x == 0u) return pl[id].n.xyz;
    vec3 n = octN(pl[id].vn.x) * w.x + octN(pl[id].vn.y) * w.y + octN(pl[id].vn.z) * w.z;
    if (w.w > 0.0) n += octN(pl[id].vn.w) * w.w;
    const float l = length(n); return l > 1e-3 ? n / l : pl[id].n.xyz;
}
// 27.12.2026: A ROUND THING - smoothed by the bake (a corpse, a pipe) or painted round by the game (a battery), gpu_vk_rt_full.inl rtf_build. Its faces are few and flat, its light is asked for by its smooth normals; the rays went out of the flat face, and the
// next face of the same body stood in their way: a face was black up to its very edge beside a light one. They go from the round surface the normals tell of: the place of the face lifted to the planes of its corners
// (J. Hanika, Hacking the Shadow Terminator, Ray Tracing Gems II, ch. 4)
bool roundOf(uint id) { return (pl[id].m.w & 2u) != 0u; }
bool keepsOf(uint id) { return (pl[id].m.w & 4u) != 0u; }            // of a piece that moves and has such parts: near its home it keeps the light of its home (dc_rt_full.comp)
vec3 roundAt(uint id, vec4 w, vec3 p) {                              // how far from p, a place of the polygon by the weights w of its corners
    vec3 s = vec3(0.0);
    for (int k = 0; k < 4; k++) if (w[k] > 0.0) { const vec3 n = octN(pl[id].vn[k]); s += n * (w[k] * max(dot(pl[id].v[k].xyz - p, n), 0.0)); }
    const float l = length(s); return l > 150.0 ? s * (150.0 / l) : s;
}
uint knownOf(uint id16) { const uint k = id16 & 4095u; return id16 > 61440u && id16 < 65535u && int(k) < pc.a.w && pl[k].o.w > 0.5 ? k : 0u; }      // a thing that is not at its place: its own polygon of the map (0xF000 | its number)
vec3 g_from = vec3(0.0);                                              // lampsAt: the rays start this far from the point the light is asked for (a thing that carries the light of its home, dc_rt_full.comp)
vec2 mapAt(uint id, vec3 p) {                                        // the place in the map (the middles of texels + 0.5), inside its patch
    const vec3 r = p - pl[id].o.xyz, U = pl[id].du.xyz, V = pl[id].dv.xyz;
    const vec2 q = vec2(dot(r, U) / max(dot(U, U), 1e-9), dot(r, V) / max(dot(V, V), 1e-9));
    return vec2(pl[id].du.w, pl[id].dv.w) + 0.5 + clamp(q, vec2(0.0), vec2(pl[id].o.w, pl[id].v[2].w));
}
bool dirIn(int d, vec3 p, vec3 L) {                                  // does a directional light shine at p (gpu_vk_raster.cpp rl_dir_in)
    const vec4 a = T.da[d * 3], b = T.da[d * 3 + 1], c = T.da[d * 3 + 2];
    if (a.x > 0.5 && !(dot(a.yzw - p, L) > 0.0)) return false;
    if (b.x > 0.5) {
        if (b.x < 1.5) return all(greaterThanEqual(p, b.yzw)) && all(lessThanEqual(p, c.xyz));
        const vec3 r = p - b.yzw; return dot(r, r) <= c.x * c.x;
    }
    return true;
}
// A LAMP ON A POINT OF THE ROOM, exactly as his map has it (the studio's relight_game.inc rl_texel, rl_spot_at, rl_cap_cos, lm_vis_tx, lm_vis_face_tx): the falloff and the way are those of its middle, the source - for the
// shadow only; a capsule is a line of light.
struct RLamp { float w, nl, side; vec3 S, E1, E2; bool rect, big, cap, all; vec2 c, i, o; float h; };      // its light, n.l, the side of the sheet that is lit; the source: the middle, two half axes, a face or a disc; big - a face over
                                                                                            // 1 m: only the part whose beam comes to the point (c - the point on the face, i, o - the soft edge of the beam there, h - the radius of a round one);
                                                                                            // cap - a capsule: c - its foot on the axis and how far off it, i - the angles of its ends; all - seen whole, no shadow
bool rLamp(int b, vec3 P, vec3 N, bool two, vec4 mv, out RLamp q) {
    const vec4 t0 = T.cl[b].c, t5 = T.cl[b].ar, t6 = T.cl[b].ax; const vec3 C = t0.xyz + mv.xyz, tc = C - P; const float d2 = dot(tc, tc), r = t5.w;
    q.w = 0.0; q.nl = 0.0; q.side = 1.0; q.S = C; q.E1 = q.E2 = vec3(0.0); q.rect = q.big = q.cap = q.all = false; q.c = q.i = q.o = vec2(0.0); q.h = 0.0;
    if (t6.w > 0.5) {                                                // a capsule: the falloff from the nearest place of its axis; the parts of the line equal by angle from the point, each by its cosine, over the same for a face
        const float x = -dot(tc, t6.xyz), hl = t6.w, tn = clamp(x, -hl, hl); const vec3 nr = tc + t6.xyz * tn; const float dn = length(nr);      // turned to it best (rl_cap_cos)
        if (dn >= t0.w) return false;
        const vec3 up = tc + t6.xyz * x; const float hh = length(up);
        if (hh < 1.0) { q.nl = dn > 1e-3 ? dot(N, nr / dn) : 1.0; if (two && q.nl < 0.0) { q.nl = -q.nl; q.side = -1.0; } }
        else {
            const float a0 = atan((-hl - x) / hh), a1 = atan((hl - x) / hh), a = dot(N, up / hh), b = dot(N, t6.xyz), A = sqrt(a * a + b * b), f = A > 1e-6 ? atan(b, a) : 0.0;
            // the integral of A cos(s - f) over a0..a1 where it is over 0, and where it is under
            float np = 0.0; for (int k = -1; k <= 1; k++) { const float m = f + 6.2831853 * float(k), l0 = max(a0, m - 1.5707963), l1 = min(a1, m + 1.5707963); if (l1 > l0) np += A * (sin(l1 - m) - sin(l0 - m)); }
            const float al = A * (sin(a1 - f) - sin(a0 - f)), nn = np - al, den = 2.0 * sin(max(0.5 * (a1 - a0), 1e-5));
            q.nl = np / den; if (two && nn > np) { q.nl = nn / den; q.side = -1.0; }
            q.nl = min(q.nl, 1.0); q.cap = true; q.c = vec2(x, hh); q.i = vec2(a0, a1);
        }
        if (!(q.nl > 0.0)) return false;
        q.w = (lin_() ? litFall(dn, t0.w, t6.w, r) * pow(mv.w, 2.2) : (1.0 - dn / t0.w) * mv.w) * q.nl;
        const vec3 s = cross(tc, t6.xyz); const float sl = length(s); q.E1 = t6.xyz * hl; q.E2 = sl > 1e-4 ? s * (r / sl) : vec3(0.0); q.rect = true; return true;
    }
    if (d2 >= t0.w * t0.w) return false;
    const float d = sqrt(d2); const vec3 L = d > 1e-3 ? tc / d : N;
    q.nl = dot(N, L); if (two && q.nl < 0.0) { q.nl = -q.nl; q.side = -1.0; }
    if (!(q.nl > 0.0)) return false;
    q.w = (lin_() ? litFall(d, t0.w, 0.0, max(r, max(t5.x, t5.y) * 0.5)) * pow(mv.w, 2.2) : (1.0 - d / t0.w) * mv.w) * q.nl;
    if (int(T.cl[b].col.w + 0.5) == 2) {
        const vec4 t2 = T.cl[b].sd, t3 = T.cl[b].su, t4 = T.cl[b].sv; const vec3 rr = -tc; const float z = dot(rr, t2.xyz); if (z <= 0.0) return false;
        const vec2 c = vec2(dot(rr, t3.xyz), dot(rr, t4.xyz)); const bool rect = t5.z > 0.5;
        const vec2 an = clamp(vec2(t2.w, rect ? t3.w : t2.w), vec2(1.0), vec2(89.0)), h = max(vec2(t5.x, rect ? t5.y : t5.x), vec2(0.0)) * 0.5;
        const vec2 o = z * tan(radians(an)), i = z * tan(radians(an - clamp(vec2(t4.w), vec2(0.0), an)));
        q.w *= rect ? cEdge(abs(c.x), h.x + i.x, h.x + o.x) * cEdge(abs(c.y), h.y + i.y, h.y + o.y) : cEdge(length(c), h.x + i.x, h.x + o.x);
        if (!(q.w > 0.0)) return false;
        if (max(h.x, h.y) >= 1.0) {
            q.rect = rect; q.big = max(h.x, h.y) > 500.0; q.E1 = t3.xyz * h.x; q.E2 = t4.xyz * h.y;
            if (q.big) {
                q.c = c; q.i = i; q.o = o; q.h = h.x;
                if (rect) { const vec2 lo = max(-h, c - o), hi = min(h, c + o); if (any(greaterThan(lo, hi)) || z <= 1.0) { q.all = true; return true; }
                            const vec2 m = 0.5 * (lo + hi), k = 0.5 * (hi - lo); q.S += t3.xyz * m.x + t4.xyz * m.y; q.E1 = t3.xyz * k.x; q.E2 = t4.xyz * k.y; }
                else if (o.x < h.x) { q.S += t3.xyz * c.x + t4.xyz * c.y; q.E1 = t3.xyz * o.x; q.E2 = t4.xyz * o.x; }
            }
            return true;
        }
    }
    const vec3 a = normalize(abs(L.y) < 0.9 ? cross(L, vec3(0.0, 1.0, 0.0)) : cross(L, vec3(1.0, 0.0, 0.0))); q.E1 = a * r; q.E2 = cross(L, a) * r;
    return true;
}
// THE LIGHT OF ALL THE LAMPS at the point X of a surface: N - its (smooth) normal, F - its flat face, both to the side that is lit or seen; two - a sheet lit from both sides.
// n rays to fixed places of a source, the j-th of them - place first + j * step of one even spread.
// hid - how much of the lamps' light the room hides here (the strength of the shadows); what a body hides is just gone
vec3 lampsAt(vec3 X, vec3 N, vec3 F, bool two, int n, int first, int step_, uint mask, out float hid) {
    vec3 E = vec3(0.0); hid = 0.0;
    const int nb = int(rt.chr.x + 0.5), nd = int(rt.chr.y + 0.5);
    for (int b = 0; b < nb; b++) {
        const vec4 mv = (b < 32 && pc.d.x < 0.5) ? sh.u[U_LMLM + b] : vec4(0.0, 0.0, 0.0, 1.0);
        RLamp q; const bool rd = dot(mv.xyz, mv.xyz) > 1.0; const vec3 Y = rd ? X + g_from : X, gf = rd ? vec3(0.0) : g_from;      // a lamp that rides itself lights where the thing is
        if (!(mv.w > 0.0) || !rLamp(b, Y, N, two, mv, q)) continue;
        const vec3 c = lin_() ? litCol(T.cl[b].col.rgb * T.kc.rgb) : T.cl[b].col.rgb * T.kc.rgb; const float l = lum3(c), lg = lin_() ? pow(l * q.w, 0.4545) : l * q.w;
        if (!(lg > (lin_() ? 0.01 : 0.002))) continue;
        const int m = step_ < 16 ? n : min(n, max(lg > 0.16 ? 4 : lg > 0.05 ? 2 : 1, q.big || q.cap ? 2 : 1));      // the picture: 16 points share their places - a weak lamp needs fewer rays of each
        const vec3 lo = T.cl[b].lo.xyz + mv.xyz, hi = T.cl[b].hi.xyz + mv.xyz, t2 = T.cl[b].sd.xyz, t3 = T.cl[b].su.xyz, t4 = T.cl[b].sv.xyz, C = T.cl[b].c.xyz + mv.xyz;
        const bool part = (mask & M_BODY) != 0u && (q.big || (q.cap && T.cl[b].ax.w > 150.0));      // a big source: the walls hide all of it, a body - its nearest part (below)
        float vis = 0.0, dark = 0.0;
        for (int k = 0; k < (two && q.big ? 2 : 1); k++) {            // under a big face a sheet of two sides takes the light of the lighter one
            const float side = k == 0 ? q.side : -q.side; const vec3 O = Y + F * (4.0 * side), Ns = N * side, Or = O + gf;
            float vs = 0.0, ws = 0.0, hs = 0.0, bs = 0.0;
            if (q.all || (all(greaterThan(Or, lo)) && all(lessThan(Or, hi)))) vs = ws = bs = 1.0;
            else for (int j = 0; j < m; j++) {
                vec2 u = r2At(first + j * step_);
                if (q.rect) u = u * 2.0 - 1.0;
                else { const float r = sqrt(u.x), an = u.y * 6.2831853; u = r * vec2(cos(an), sin(an)); }
                const vec3 at = q.S + (q.cap ? T.cl[b].ax.xyz * clamp(q.c.x + q.c.y * tan(mix(q.i.x, q.i.y, u.x * 0.5 + 0.5)), -T.cl[b].ax.w, T.cl[b].ax.w) : q.E1 * u.x) + q.E2 * u.y, d = at - O; float w = 1.0; const float cs = dot(Ns, d) / max(length(d), 1e-3);
                if (q.big) {
                    const vec2 f = vec2(dot(at - C, t3), dot(at - C, t4)), g = abs(f - q.c);
                    if (!q.rect && dot(f, f) > q.h * q.h * 1.0001) continue;
                    w = q.rect ? cEdge(g.x, q.i.x, q.o.x) * cEdge(g.y, q.i.y, q.o.y) : cEdge(length(f - q.c), q.i.x, q.o.x);
                    bs += w; w *= cs;
                } else if (q.cap) w = cs; else if (!(cs > 0.0)) continue;
                if (!(w > 0.0)) continue;
                ws += w;
                const vec3 dr = at - Or; const float t1 = boxIn(Or, dr, lo, hi); const int by = t1 <= 1e-4 ? 0 : part ? (hidden(Or, dr, t1, M_ROOM) ? 1 : 0) : hiddenBy(Or, dr, t1, mask);
                if (by == 0) vs += w; else if (by == 1) hs += w;
            }
            if (part && vs > 0.0 && !q.all) {                         // the shadow of a body from a big lamp comes from the part of it nearest to the point, 150 to each side
                const vec3 a1 = q.cap ? T.cl[b].ax.xyz : t3, a2 = t4; const float l1 = q.cap ? T.cl[b].ax.w : length(q.E1), l2 = q.cap ? 0.0 : length(q.E2), e1 = min(l1, 150.0), e2 = min(l2, 150.0);
                const vec3 S0 = q.cap ? C : q.S, rl = Y + gf - S0, S1 = S0 + a1 * clamp(dot(rl, a1), e1 - l1, l1 - e1) + (q.cap ? vec3(0.0) : a2 * clamp(dot(rl, a2), e2 - l2, l2 - e2)), v1 = a1 * e1, v2 = q.cap ? q.E2 : a2 * e2;
                float nb = 0.0;
                for (int j = 0; j < m; j++) { const vec2 u = r2At(first + j * step_) * 2.0 - 1.0; const vec3 d = S1 + v1 * u.x + v2 * u.y - Or; const float t1 = boxIn(Or, d, lo, hi); if (t1 > 1e-4 && hidden(Or, d, t1, M_BODY)) nb += 1.0; }
                vs *= 1.0 - nb / float(m);
            }
            const float v = ws > 0.0 ? vs / ws : 1.0, h = ws > 0.0 ? hs / ws : 0.0;
            if (k == 0 || v > vis) { vis = v; dark = h * (q.big ? q.w / q.nl * (bs > 0.0 ? ws / bs : 0.0) : q.w); }
        }
        E += c * (q.w * vis); hid += l * dark;
    }
    for (int d = 0; d < min(nd, 2); d++) {
        const float s = length(T.dl[d].xyz); if (!(s > 1e-6)) continue;
        const vec3 L = T.dl[d].xyz / s;
        if (!dirIn(d, X, T.dl[d].xyz)) continue;
        float nl = dot(N, L), side = 1.0; if (two && nl < 0.0) { nl = -nl; side = -1.0; }
        if (!(nl > 0.0) || !(lum3(T.dc[d].rgb * T.kc.rgb) * (s * nl) > 0.002)) continue;
        const vec3 c = lin_() ? litCol(T.dc[d].rgb * T.kc.rgb * s) * nl : T.dc[d].rgb * T.kc.rgb * (s * nl), O = X + F * (4.0 * side) + g_from, a = normalize(abs(L.y) < 0.9 ? cross(L, vec3(0.0, 1.0, 0.0)) : cross(L, vec3(1.0, 0.0, 0.0))), e = cross(L, a);
        const int m = max(n / 2, 1); float vs = 0.0, hs = 0.0;
        for (int j = 0; j < m; j++) {                                 // a cone of half a degree, as his map has it
            const vec2 u = r2At(first + j * step_); const float r = sqrt(u.x) * 0.0087, an = u.y * 6.2831853;
            const vec3 w = L + a * (r * cos(an)) + e * (r * sin(an)); float far = 60000.0; const vec4 pl_ = T.da[d * 3];
            if (pl_.x > 0.5) { const float s1 = dot(pl_.yzw - O, L); if (!(s1 > 0.0)) { vs += 1.0; continue; } far = min(far, s1 / max(dot(w, L), 1e-3)); }      // from its place: only what stands before it
            const int by = hiddenBy(O, w * far, 1.0, mask);
            if (by == 0) vs += 1.0; else if (by == 1) hs += 1.0;
        }
        E += c * (vs / float(m)); hid += lum3(c) * (hs / float(m));
    }
    return E;
}
// WHAT COMES TO X FROM THE ROOM: n ways over the half sphere about F (a sheet of two sides - both), the places first + j * step of one even spread, turned by cp. rgb - the light thrown by what they meet, linear,
// a - how open the point is (out through an opening, or far); back - how much of the light a thing without a patch throws back; bad - the share that met the back of a wall near by: X is inside other things
vec4 around(vec3 X, vec3 F, bool two, int n, int first, int step_, vec2 cp, float back, out float bad) {
    const vec3 t = normalize(abs(F.y) < 0.9 ? cross(F, vec3(0.0, 1.0, 0.0)) : cross(F, vec3(1.0, 0.0, 0.0))), e = cross(F, t);
    vec3 s = vec3(0.0); float open = 0.0; bad = 0.0;
    for (int j = 0; j < n; j++) {
        const vec2 u = fract(r2At(first + j * step_) + cp);
        const float r = sqrt(u.x), an = u.y * 6.2831853; float side = 1.0;
        if (two && (j & 1) != 0) side = -1.0;
        const vec3 d = (t * (r * cos(an)) + e * (r * sin(an)) + F * sqrt(max(1.0 - u.x, 0.0))) * side, O = X + F * (4.0 * side);
        rayQueryEXT q;
        rayQueryInitializeEXT(q, tlas, gl_RayFlagsNoneEXT, M_ROOM, O, 0.0, d, 60000.0);
        while (rayQueryProceedEXT(q)) {
            if (rayQueryGetIntersectionTypeEXT(q, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
            const uint h = (uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, false)) + uint(rt.info.z + 0.5)) * 8u;
            if (((ra[h + 7u] >> 16) & 8u) != 0u) continue;             // see-through
            const vec2 b2 = rayQueryGetIntersectionBarycentricsEXT(q, false);
            if (roomTx(h, roomUv(h, vec3(1.0 - b2.x - b2.y, b2))) != 0u) rayQueryConfirmIntersectionEXT(q);
        }
        if (rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionTriangleEXT) { open += 1.0; if (lin_()) s += toLin(pc.c.rgb); continue; }      // out through an opening: no light from there but the ambient - that is the sky
        uint ti = uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, true)) + (rayQueryGetIntersectionGeometryIndexEXT(q, true) == 1 ? uint(rt.info.z + 0.5) : 0u);
        const float dist = rayQueryGetIntersectionTEXT(q, true);
        if (away(ti, d)) { vec2 bf; const int f = faceAt(O + d * dist, d, bf); if (f >= 0) ti = uint(f); }
        const uint a = ti * 8u, fg = ra[a + 7u] >> 16;
        open += min(dist / (lin_() ? 4000.0 : 1500.0), 1.0);              // without the map: the ambient is as if the air of the room glowed - the longer the way, the more of it: less in the corners and under things, most in the open
        const vec3 mc = vec3(float(ra[a + 4u] >> 24), float(ra[a + 5u] >> 24), float(ra[a + 6u] >> 24)) / 255.0;
        vec3 mv; const uint h = polyOf(ra[a + 7u] & 65535u, mv);
        if ((fg & 64u) != 0u) {                                       // painted as it is: a lamp's glass, a screen. One a lamp stands for already (128) gives nothing of its own
            if ((fg & 128u) == 0u) s += toLin(mc * (v3c(ra[a + 4u]) + v3c(ra[a + 5u]) + v3c(ra[a + 6u])) / 384.0) * pc.c.w;
            continue;
        }
        if (h == 0u) { s += min(toLin(mc) * back, vec3(0.85)) * (lin_() ? tn[FILL_AT + 1u].rgb : toLin(T.fill.rgb * T.kc.rgb)); continue; }                         // a thing without a patch: the mean light of the walls on it
        if (pl[h].n.w < 0.5 && dot(pl[h].n.xyz, d) > 0.0) { if (dist < 400.0) bad += 1.0; continue; }                               // the back of a wall: the point is inside of something
        const vec2 uv = mapAt(h, O + d * dist - mv) / vec2(textureSize(sD, 0));
        const vec4 hx = textureLod(sX, uv, 0.0);
        const vec3 dl_ = textureLod(sD, uv, 0.0).rgb; s += pl[h].rho.rgb * (lin_() ? dl_ + hx.rgb + ambOf(hx.a) : toLin(dl_) + hx.rgb + toLin(pc.c.rgb * hx.a));
        if ((fg & 2048u) != 0u && (fg & 128u) == 0u) s += toLin(mc) * pc.c.w * 0.5;                                               // an area of it glows (his emissive)
    }
    bad /= float(n); return vec4(s, open) / float(n);
}
// the whole light of a point in the numbers of the game. The parts add up as in his map, in these numbers - his lamps are chosen for that sum: the lamps, exactly as bright as he made them; the
// thrown light (X.rgb, linear) x a number for the room; a level all over it, less in the corners (X.a - how open the point is): with the two the light of the room lies as near to his map as it can, and its mean and
// colour are those of his map (dc_rt_atlas.comp 3). ao - what the bodies near by leave of the last two; then the strength of the shadows of his look (hid - how much of the lamps' light is hidden here)
vec3 fillOf() { return tn[FILL_AT].rgb; }                             // the thrown light in the numbers of the game x this
vec3 levelOf() { return tn[FILL_AT + 1u].rgb; }                       // the level of the fill all over the room
// (rl_finish) the strength of his shadows: where a lamp is hidden the FILL goes down - the ambient, the thrown light - not the light of the others; under 1 - a part of what is hidden comes back
float shadowOf(float le, float hid) { const float s = pc.b.x; return hid > 1e-4 && le > 0.0 && s > 1.0 ? pow(le / (le + hid), s - 1.0) : 1.0; }
vec3 whole(vec3 D, float hid, vec4 X, float ao) {
    if (lin_()) return toGame(D + (X.rgb + ambOf(X.a)) * ao) * tn[FILL_AT].x;      // the light of the rays, by the exposure of the room
    const vec3 R = (toGame(X.rgb) * fillOf() + levelOf() * X.a) * ao; return D + R * shadowOf(lum3(D + R), hid) + vec3(max(1.0 - pc.b.x, 0.0) * hid); }
