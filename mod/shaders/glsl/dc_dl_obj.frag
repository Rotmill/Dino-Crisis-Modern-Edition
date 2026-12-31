#version 460
#extension GL_GOOGLE_include_directive : enable
// dc_dl_obj.frag - DLSS: the way of what moves by itself (24.12.2026, gpu_vk_dlss.inl); the vertex shader is dc_raster.vert with DC_MV
#include "dc_dl_common.glsl"
layout(location = 15) in vec3 v_now;
layout(location = 16) in vec3 v_was;
layout(location = 0) out vec2 o_way;
void main() {
    const float d = texelFetch(dlZ, ivec2(gl_FragCoord.xy), 0).r;
    if (abs(d - gl_FragCoord.z) > d * 4e-6) discard;                  // another surface is seen here: a hole of the texture, a thing before it
    o_way = dlWay(v_now, v_was);
}
