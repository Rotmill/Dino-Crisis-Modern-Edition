#version 460
// 20.12.2026 (fork Fable): the AO depth pyramid in ONE pass - all its levels go into one atlas (a render pass costs
// about 2 microseconds of GPU time whatever its size, so five small passes cost more than this one).
// A texel of a level is ONE texel of the 2x2 block of the level above (rotated grid, as in McGuire's Scalable Ambient
// Obscurance) - no averaging, so the sign (the AO mask) and the "no geometry" zero of dc_ssao_z2.frag survive. Here the
// grid of every level on the way down is applied in a row, so the values are those of the level by level chain.
// Atlas: level 0 (half resolution) at the left top, levels 1.. in a column at its right:
//   x = (w + 1) / 2,  y(l) = H - (H >> (l - 1)),  H = the height of level 0 padded to 16.
// rt.xy - the size of the frame (full resolution).
layout(binding = 3) uniform sampler2D zTex;
layout(push_constant) uniform PC {
    vec4 view;
    vec4 wp;
    vec4 rt;
    vec4 par;
    vec4 par2;
} pc;
layout(location = 0) out float out_z;
#ifndef DC_AO_ZMIP_LV
#define DC_AO_ZMIP_LV 5
#endif
void main() {
    const ivec2 fs = ivec2(pc.rt.xy);
    const ivec2 f = ivec2(gl_FragCoord.xy);
    const int x1 = (fs.x + 1) >> 1;
    const int H = (((fs.y + 1) >> 1) + 15) & ~15;
    int l = 0;
    ivec2 p = f;
    if (f.x >= x1) {
        l = 1;
        while (l < DC_AO_ZMIP_LV - 1 && f.y >= H - (H >> l)) l++;
        p = ivec2(f.x - x1, f.y - (H - (H >> (l - 1))));
    }
    const ivec2 sz = (fs + (2 << l) - 1) >> (l + 1);
    if (p.x >= sz.x || p.y >= sz.y) { out_z = 0.0; return; }      // the gaps of the atlas: nobody reads them
    for (int j = l; j >= 0; j--)
        p = min(p * 2 + ivec2(p.y & 1, p.x & 1), ((fs + (1 << j) - 1) >> j) - 1);
    out_z = texelFetch(zTex, p, 0).r;
}
