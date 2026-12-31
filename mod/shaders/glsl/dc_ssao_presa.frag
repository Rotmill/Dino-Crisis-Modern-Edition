#version 460
// 20.12.2026 (fork Fable): the presence pyramid of the AO contact shading, pass 1 of 3: level 0.
// A texel = (nearest, farthest) depth of the DYNAMIC pixels (positive depth of dc_ssao_z2.frag) of its block, (0, 0) = none.
// Level k has blocks of (8 << k) pixels, k = 0..6 (8 .. 512 px). Level 0 is taken from level 0 of the atlas of the AO depth
// pyramid (dc_ssao_zmipa.frag: one point of every 2x2 pixels, rotated grid) - 16 points a block, 4 gathers.
// The other levels are true min/max of this one (dc_ssao_presb.frag), so a coarse level never misses what a fine one has.
// The time of such a small pass is the LONGEST LOOP OF ONE PIXEL (about 0.08 us a step), not the amount of work: that is
// why the pyramid is built in 3 passes of short loops (4, 32, 32 fetches) and not in one pass of long ones.
// Layers of the image: 0 - level 0; 1 - levels 1, 2, 3; 2 - levels 4, 5, 6 (the first at (0, 0), the second at (X1, 0),
// the third at (X1, H2): X1 - the width of the first, H2 - the height of the second).
// rt.xy - the size of the frame (full resolution).
layout(binding = 3) uniform sampler2D zMip;
layout(push_constant) uniform PC {
    vec4 view;
    vec4 wp;
    vec4 rt;
    vec4 par;
    vec4 par2;
} pc;
layout(location = 0) out vec2 out_p;
void main() {
    const ivec2 fs = ivec2(pc.rt.xy);
    const ivec2 p = ivec2(gl_FragCoord.xy);
    const ivec2 ssz = (fs + 1) >> 1;                  // level 0 of the depth atlas: at (0, 0)
    const ivec2 b = p * 4;
    const vec2 inv = 1.0 / vec2(textureSize(zMip, 0));
    float mn = 1e30, mx = 0.0;
    for (int j = 0; j < 4; j += 2) {
        if (b.y + j >= ssz.y) break;
        for (int i = 0; i < 4; i += 2) {
            if (b.x + i >= ssz.x) break;
            vec4 g = textureGather(zMip, vec2(b + ivec2(i, j) + 1) * inv);   // x: (0,1), y: (1,1), z: (1,0), w: (0,0)
            if (b.x + i + 1 >= ssz.x) g.yz = vec2(0.0);                      // the other levels of the atlas are there
            if (b.y + j + 1 >= ssz.y) g.xy = vec2(0.0);
            g = mix(g, vec4(0.0), notEqual(floatBitsToUint(g) & uvec4(3u), uvec4(0u)));   // 22.12.2026: the baked pixels (dc_ssao_z2.frag) are still
            mx = max(mx, max(max(g.x, g.y), max(g.z, g.w)));
            const vec4 h = mix(vec4(1e30), g, greaterThan(g, vec4(0.0)));
            mn = min(mn, min(min(h.x, h.y), min(h.z, h.w)));
        }
    }
    out_p = (mx > 0.0) ? vec2(mn, mx) : vec2(0.0);
}
