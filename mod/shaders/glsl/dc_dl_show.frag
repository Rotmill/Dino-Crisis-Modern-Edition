#version 460
// dc_dl_show.frag - the picture DLSS has made, under the texts of the frame (24.12.2026, gpu_vk_dlss.inl); m.x 1 - a check: the way in colours (grey - stands, 8 points - a full step)
layout(set = 1, binding = 2) uniform sampler2D dlO;
layout(set = 1, binding = 3) uniform sampler2D dlM;
layout(push_constant) uniform P { vec4 m; } pc;
layout(location = 0) out vec4 o_col;
void main() {
    if (pc.m.x > 0.5 && pc.m.x < 1.5) { const vec2 v = texelFetch(dlM, ivec2(gl_FragCoord.xy * pc.m.yz), 0).rg; o_col = vec4(clamp(0.5 + v / 16.0, 0.0, 1.0), 0.5, 1.0); return; }
    o_col = vec4(texelFetch(dlO, ivec2(gl_FragCoord.xy), 0).rgb, 1.0);
}
