// 23.12.2026: rays for what is alive (gpu_vk_rt.inl) - what its shaders share.
// The block of the raster (dc_raster.frag ShadowUBO) by rows of four numbers: the row is the number of the float / 4 (gpu_vk_raster.cpp SH_UBO_*)
layout(binding = 4, std140) uniform ShadowUBO { vec4 u[1868]; } sh;
const int U_LPOS = 20, U_FLP = 26, U_V2R = 65, U_R2V = 68, U_HQ = 132, U_HC = 133, U_BQ = 134, U_BT = 150, U_PQ = 166, U_PR = 167, U_RFP = 30, U_RFC = 31, U_LMC = 999, U_LMB = 1000, U_LMDP = 1001,
          U_CHVH = 1383, U_CHVA = 1384, U_CHVB = 1388, U_SCNC = 1683, U_SCNP = 1684, U_SCNZ = 1780, U_SCNL = 1804, U_LMMV = 1812, U_LMLM = 1828, U_CHP = 1864;      // U_CHP - 24.12.2026: Lighting: Characters (rt.chr.w), what U_LMDP holds in Full (gpu_vk_raster.cpp SH_UBO_CHP)
vec3 qrot(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
vec3 v2room(vec3 p) { const vec4 q = vec4(p, 1.0); return vec3(dot(sh.u[U_V2R], q), dot(sh.u[U_V2R + 1], q), dot(sh.u[U_V2R + 2], q)); }   // the view of frame A -> the room
vec3 v2roomN(vec3 n) { return vec3(dot(sh.u[U_V2R].xyz, n), dot(sh.u[U_V2R + 1].xyz, n), dot(sh.u[U_V2R + 2].xyz, n)); }
vec3 room2v(vec3 p) { const vec4 q = vec4(p, 1.0); return vec3(dot(sh.u[U_R2V], q), dot(sh.u[U_R2V + 1], q), dot(sh.u[U_R2V + 2], q)); }
// a way as two numbers of n bits (octahedron)
uint octEnc(vec3 n, float m, int sh_) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    const vec2 p = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    const uvec2 q = uvec2(clamp(round((p + 1.0) * m), 0.0, 2.0 * m));
    return q.x | (q.y << sh_);
}
vec3 octDec2(vec2 p) {
    vec3 n = vec3(p, 1.0 - abs(p.x) - abs(p.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return normalize(n);
}
// place j of an even spread over the unit square (Roberts' R2 sequence: every run of neighbours of it is even too)
vec2 r2At(int j) { return fract(0.5 + float(j) * vec2(0.7548776662466927, 0.5698402909980532)); }
#ifdef DC_RT_FRAME
// one frame of the rays (gpu_vk_rt.inl RtFrame)
layout(binding = 6, std140) uniform RtFrame {
    vec4 f2r[3];      // the view of THIS frame (between the ticks too) -> the room: rows
    vec4 view;        // the display rectangle in the game's points: x0, y0, w, h
    vec4 wp;          // the centre of the projection x, y; H; H * the horizontal squeeze
    vec4 size;        // the picture: w, h, 1 / w, 1 / h
    vec4 eye;         // the eye in the room
    vec4 info;        // x lamps, y rays of a point to a lamp, z solid triangles of the room (then the ones with empty texels), w bits: 1 - the flash of a shot goes to channel 7
    vec4 chr;         // the characters: x the room's lamps that light them (0 - not by rays), y directional ones, z rays of a point to a lamp
    vec4 lc[8];       // the lamp of each shadow layer: the middle of its source in the room, w - 0 none, 1 a ball, 2 a capsule, 3 a patch
    vec4 la[8];       // half of its axis (a capsule), the first half axis (a patch); w - how far its light goes
    vec4 lb[8];       // the second half axis (a patch); w - the radius of the source
    vec4 mv[16];      // 29.12.2026: the moves of the pieces that ride (sh.u[U_LMMV]) at the share of the way this picture is at
} rt;
#endif
#ifdef DC_RT_GBUF
layout(binding = 7) uniform usampler2D gBuf;      // x - the depth of the point (float bits), y - its normal in the room (12 + 12 bits, octahedron) | bits << 24
const uint G_ON = 1u, G_CHAR = 2u, G_HER = 4u;    // there is a point; of a character; hers
vec3 gDec(uint y) { return octDec2(vec2(float(y & 4095u), float((y >> 12) & 4095u)) / 2047.0 - 1.0); }
vec3 gRoom(ivec2 px, float z) {                   // the point of a pixel in the room
    const vec2 d = rt.view.xy + (vec2(px) + 0.5) * rt.size.zw * rt.view.zw;
    const vec4 q = vec4((d.x - rt.wp.x) * z / rt.wp.w, (d.y - rt.wp.y) * z / rt.wp.z, z, 1.0);
    return vec3(dot(rt.f2r[0], q), dot(rt.f2r[1], q), dot(rt.f2r[2], q));
}
#endif
#ifdef DC_RT_LAMPS
#ifndef DC_RT_LSET
#define DC_RT_LSET 0
#endif
// the room's lamps as they light the characters (gpu_vk_rt.inl rt_lamps_put): the same numbers as the row of dc_raster.frag rlChrLit
struct CLamp { vec4 c;    // the middle, how far its light goes
               vec4 col;  // the colour (with the room's tone), the kind: 2 - a spot
               vec4 sd;   // a spot's way, the half angle of its beam
               vec4 su;   // its face's axis, the second half angle
               vec4 sv;   // its other axis, the soft edge
               vec4 ar;   // its face: x, y; z - a rectangle; w - the radius of a ball or a capsule
               vec4 ax;   // a capsule's axis, half of its length
               vec4 lo, hi; };   // the lamp's own box: what is inside it does not hide it (as the baking, lm_vis)
layout(set = DC_RT_LSET, binding = 12, std430) readonly buffer CLB {
    vec4 dc[2];       // directional lights: the colour
    vec4 dl[2];       // the way to it, its length - the strength
    vec4 da[6];       // their places and areas (dc_raster.frag rlDirIn)
    vec4 fill;        // the light of the walls as it was: one colour for all (the mean of the room's map x w's share); w - that share
    vec4 more;        // x - 1 / the mean brightness of the room's textures
    vec4 kc;          // 1 / the tone of the room on the lamps of the characters: x their colour - the lamp's own (Full, dc_rt_full.glsl); w - free
    vec4 sky;         // the mean tone of the sky over the room; w 1 - it has one (it is not among the triangles)
    CLamp cl[64];
} T;
#endif
