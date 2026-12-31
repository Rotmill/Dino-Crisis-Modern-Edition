// 23.12.2026 (r82; the player: "with path tracing one needs one of those filters that scale ... DLSS, FSR ... much more speed"): THE LIGHT IS COUNTED AT A QUARTER OF THE POINTS of the picture and lifted to all of them.
// One point of every 2 x 2 (a cell) has rays; its place in the square changes from cell to cell, so that 4 x 4 cells hold all the 16 sets of places on a source (dc_rt_full.comp BAY). Their mean has no noise of the rays in
// it, and where that mean steps from place to place - the edge of a shadow - every point gets its own rays and is gathered as before (dc_rt_scale.comp). The textures, the edges of things, the polygons of the light stay those
// of the full picture; nothing is taken from the pictures before - no trail, no lag, no need of a card of one maker.
// After: MegaLights (Unreal Engine 5.5) - lamps at half the resolution, lifted by the depth and the normal; SIGMA (NVIDIA) - the picture sorted by where the edges of the shadows are
ivec2 cellPx(ivec2 c) { return min(c * 2 + ((c >> 1) & 1), ivec2(rt.size.xy) - 1); }
ivec2 cellN() { return (ivec2(rt.size.xy) + 1) / 2; }
uint stamp() { return uint(pc.d.z + 0.5); }                           // the number of this picture
struct Flat { ivec2 px; uvec2 g; vec3 N; vec2 e1; float e0, pl, tol; };                  // the flat of a point and a quick way to ask whether another pixel lies on it
Flat flatAt(ivec2 px, uvec2 g) {
    Flat f; f.px = px; f.g = g; f.N = gDec(g.y); const float z = uintBitsToFloat(g.x); const vec3 nv = f.N.x * rt.f2r[0].xyz + f.N.y * rt.f2r[1].xyz + f.N.z * rt.f2r[2].xyz;
    const vec2 at = (rt.view.xy + (vec2(px) + 0.5) * rt.size.zw * rt.view.zw - rt.wp.xy) / rt.wp.wz;
    f.e1 = nv.xy * rt.size.zw * rt.view.zw / rt.wp.wz; f.e0 = dot(nv, vec3(at, 1.0)); f.pl = f.e0 * z; f.tol = 1.5 + z * 0.0015; return f;
}
layout(binding = 38) uniform usampler2D cG;                         // the cells: gBuf of the counted point, 0 - no point of the room
bool onFlat(Flat f, ivec2 q, uvec2 h) {                              // q - a pixel, h - its gBuf
    if ((((h.y ^ f.g.y) >> 24) & (G_ON | G_CHAR)) != 0u) return false;
    if (((h.y ^ f.g.y) & 0xFFFFFFu) != 0u && dot(gDec(h.y), f.N) < 0.9) return false;
    return abs((f.e0 + dot(f.e1, vec2(q - f.px))) * uintBitsToFloat(h.x) - f.pl) <= f.tol;
}
// the cells a pixel takes its light from: the four round it, and where none of them lies on its flat - at an edge, on a thin thing - the twelve round those
const ivec2 NEAR[16] = ivec2[16](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 1), ivec2(0, -1), ivec2(1, -1), ivec2(-1, 0), ivec2(2, 0), ivec2(-1, 1), ivec2(2, 1), ivec2(0, 2), ivec2(1, 2), ivec2(-1, -1), ivec2(2, -1), ivec2(-1, 2), ivec2(2, 2));
// the polygon of the light map a pixel shows, from the raster itself (dc_raster.frag DC_RTGB): no ray has to look for it. 0 - it has none there (a door, a thing, a smoothed pipe)
layout(binding = 29) uniform sampler2D gId;                          // z - the number + 1024 as a half; a - -(1 | 2) - 4 x the number of its move
uint idAt(ivec2 px, out vec3 mv) {
    mv = vec3(0.0); const vec4 r = texelFetch(gId, px, 0); if (r.a > -0.5) return 0u;
    const uint h = packHalf2x16(vec2(r.z, 0.0)) & 65535u; if (h <= 1024u) return 0u;
    const uint id = h - 1024u, m = uint(0.5 - r.a) >> 2u;
    if (m != 0u) mv = rt.mv[int(min(m, 15u))].xyz;
    return ofPlace(id, m);
}
uint rawAt(ivec2 px) {                                               // 27.12.2026: the number as the triangles of the room have it (ra[7] & 65535), whether it has a patch or not; 0 - the picture has none here
    const vec4 r = texelFetch(gId, px, 0); if (r.a > -0.5) return 0u;
    const uint h = packHalf2x16(vec2(r.z, 0.0)) & 65535u; return h <= 1024u ? 0u : (h - 1024u) | ((uint(0.5 - r.a) >> 2u) << 12u);
}
