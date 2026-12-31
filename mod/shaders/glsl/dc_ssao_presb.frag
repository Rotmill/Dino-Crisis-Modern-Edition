#version 460
// 20.12.2026 (fork Fable): the presence pyramid of the AO contact shading, passes 2 and 3 of 3 (see dc_ssao_presa.frag).
// par2.w = the pass (1 or 2). Pass l writes levels k0 = 3l - 2, k0 + 1, k0 + 2 from level k0 - 1 (the source: a layer of the
// same image): blocks of 2x2, 4x4 and 8x8 source texels, true min/max. At most 16 gather pairs a pixel.
layout(binding = 3) uniform sampler2D src;
layout(push_constant) uniform PC {
    vec4 view;
    vec4 wp;
    vec4 rt;
    vec4 par;
    vec4 par2;
} pc;
layout(location = 0) out vec2 out_p;
ivec2 presSize(int k, ivec2 fs) { return (fs + (8 << k) - 1) >> (k + 3); }
void main() {
    const ivec2 fs = ivec2(pc.rt.xy);
    const ivec2 f = ivec2(gl_FragCoord.xy);
    const int l = int(pc.par2.w + 0.5);
    const int k0 = 3 * l - 2, ks = k0 - 1;
    // where the source level lies in its layer: level 0 - at (0, 0); level 3 - the third of layer 1
    const ivec2 so = (ks == 0) ? ivec2(0) : ivec2(presSize(1, fs).x, presSize(2, fs).y);
    const ivec2 ssz = presSize(ks, fs);
    const int X1 = presSize(k0, fs).x, H2 = presSize(k0 + 1, fs).y;
    int j = 0;
    ivec2 p = f;
    if (f.x >= X1) {
        if (f.y < H2) { j = 1; p = ivec2(f.x - X1, f.y); }
        else          { j = 2; p = ivec2(f.x - X1, f.y - H2); }
    }
    const ivec2 sz = presSize(k0 + j, fs);
    if (p.x >= sz.x || p.y >= sz.y) { out_p = vec2(0.0); return; }   // the gaps of the layer
    const int m = 2 << j;                                            // source texels per block side: 2, 4, 8
    const ivec2 b = p * m;
    const vec2 inv = 1.0 / vec2(textureSize(src, 0));
    float mn = 1e30, mx = 0.0;
    for (int y = 0; y < m; y += 2) {
        if (b.y + y >= ssz.y) break;
        for (int x = 0; x < m; x += 2) {
            if (b.x + x >= ssz.x) break;
            const vec2 c = vec2(so + b + ivec2(x, y) + 1) * inv;
            vec4 n4 = textureGather(src, c, 0);       // nearest: 0 = nothing dynamic in that block
            vec4 f4 = textureGather(src, c, 1);       // farthest
            if (b.x + x + 1 >= ssz.x) { n4.yz = vec2(0.0); f4.yz = vec2(0.0); }   // the neighbour level is there
            if (b.y + y + 1 >= ssz.y) { n4.xy = vec2(0.0); f4.xy = vec2(0.0); }
            mx = max(mx, max(max(f4.x, f4.y), max(f4.z, f4.w)));
            const vec4 h = mix(vec4(1e30), n4, greaterThan(n4, vec4(0.0)));
            mn = min(mn, min(min(h.x, h.y), min(h.z, h.w)));
        }
    }
    out_p = (mx > 0.0) ? vec2(mn, mx) : vec2(0.0);
}
