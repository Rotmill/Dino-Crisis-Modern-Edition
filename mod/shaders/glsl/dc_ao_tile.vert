#version 460
// 22.12.2026 (fork, speed list item 5): THE SCREEN AO ONLY WHERE SOMETHING DYNAMIC IS NEAR. With the baked map the still part of the room has its
// shade in the colour already; the screen passes serve the characters, the enemies, the story pieces and the shade they cast on what is
// near them (dc_ssao_zma.frag DC_AO_CONTACT). The rest of the screen gave "no shade" pixel by pixel. Now the frame is cut into tiles of
// 64x64 pixels, an instance each (a strip of 4 corners); a tile that no dynamic block can reach shrinks to a point. The blocks - level 4 of
// the presence pyramid (dc_ssao_presb.frag: 128 pixels, the nearest and the farthest dynamic depth), the reach - the radius of the shade
// at the depth of a still point it may fall on: not nearer than (the block's nearest depth - R), as in dc_ssao_zma.frag.
layout(constant_id = 50) const int DC_TILE_HALF = 0;   // 1 - the target is half the frame (the occlusion), 0 - the frame itself
layout(binding = 0) uniform sampler2DArray zPres;
layout(push_constant) uniform PC {
    vec4 view;
    vec4 wp;
    vec4 rt;     // the frame, pixels
    vec4 par;    // x - the radius, units of the room
    vec4 par2;   // x - the largest radius on the screen, parts of its height
} pc;
const int TS = 64, BS = 128;
void main() {
    const ivec2 fs = ivec2(pc.rt.xy);
    const ivec2 nt = (fs + TS - 1) / TS;
    const ivec2 t = ivec2(gl_InstanceIndex % nt.x, gl_InstanceIndex / nt.x);
    const ivec2 a = t * TS, b = min(a + TS, fs);                       // the pixels [a, b)
    const ivec2 lsz = (fs + BS - 1) / BS;                              // level 4: layer 2, at (0, 0)
    const float R = pc.par.x, mp = pc.par2.x * pc.rt.y, f = pc.wp.z * pc.rt.y / pc.view.w;
    const int ri = int(mp * 1.05) + 3;
    const ivec2 lo = clamp((a - ri) / BS, ivec2(0), lsz - 1), hi = clamp((b - 1 + ri) / BS, ivec2(0), lsz - 1);
    bool hit = false;
    for (int j = lo.y; j <= hi.y && !hit; j++)
        for (int i = lo.x; i <= hi.x; i++) {
            const vec2 p = texelFetch(zPres, ivec3(i, j, 2), 0).rg;
            if (!(p.g > 0.0)) continue;
            const float rr = min(mp, R * f / max(p.r - R, 1.0)) * 1.05 + 3.0;
            const ivec2 c = ivec2(i, j) * BS;
            const vec2 g = vec2(max(max(c - b + 1, a - c - BS + 1), ivec2(0)));
            if (dot(g, g) <= rr * rr) { hit = true; break; }
        }
    if (!hit) { gl_Position = vec4(-2.0, -2.0, 0.0, 1.0); return; }
    vec2 c = vec2((gl_VertexIndex & 1) != 0 ? b.x : a.x, (gl_VertexIndex & 2) != 0 ? b.y : a.y), sz = vec2(fs);
    if (DC_TILE_HALF == 1) { c = floor((c + 1.0) * 0.5); sz = floor((sz + 1.0) * 0.5); }
    gl_Position = vec4(c / sz * 2.0 - 1.0, 0.0, 1.0);
}
