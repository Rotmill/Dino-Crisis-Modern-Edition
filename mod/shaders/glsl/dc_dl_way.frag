#version 460
#extension GL_GOOGLE_include_directive : enable
// dc_dl_way.frag - DLSS: the way of what stands, over the whole screen by its depth (24.12.2026, gpu_vk_dlss.inl); what moves by itself is drawn over it (dc_dl_obj.frag)
#include "dc_dl_common.glsl"
layout(location = 0) out vec2 o_way;
void main() {
    const float d = texelFetch(dlZ, ivec2(gl_FragCoord.xy), 0).r;
    const float w = d > 0.0 ? dl.info.x / d : 1e6;                    // nothing there - far away: only the turn of the camera moves it
    const vec2 s = dl.view.xy + dl.shift.xy + gl_FragCoord.xy / dl.shift.zw * dl.view.zw;
    const vec4 p = vec4((s - dl.wp.xy) * w / dl.wp.wz, w, 1.0);
    o_way = dlWay(p.xyz, vec3(dot(dl.fill[0], p), dot(dl.fill[1], p), dot(dl.fill[2], p)));
}
