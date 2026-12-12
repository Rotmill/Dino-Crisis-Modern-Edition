#version 460
#extension GL_GOOGLE_include_directive : require
// 06.10.2026: меш из mods в карте теней лампы — как dc_shadow.vert: окклюдер — персонаж (F_ACTOR 16, F_CHAR 8388608), точка
// вида → пространство лампы. Свет вершины не нужен.
#include "dc_mesh_common.glsl"

layout(push_constant) uniform PC {
    vec4 view;
    vec4 params;
    vec4 prevRect;
    vec4 prevMap;
    vec4 wq;
    vec4 wt;
    vec4 wd;          // w = номер лампы на этом проходе
    vec4 wp;
} pc;

layout(binding = 4, std140) uniform ShadowUBO {
    mat4 vp[4];
    vec4 par[4];
    vec4 lpos[4];
    vec4 cfg;
    vec4 cfg2;
    // 27.11.2026 (слот 64): слои карты 4..7 - хвост блока за 16 КБ (gpu_vk_raster.cpp SH_UBO_L4 = 4096)
    vec4 pad104_[998];
    mat4 vp4[4];
    // 29.11.2026 (слот 64): грани кубических карт ламп (gpu_vk_raster.cpp SH_UBO_CVP = 4228); wd.w = 8 + грань (sh_layers_record)
    vec4 pad4160_[17];
    mat4 cvp[48];
} sh;
mat4 shVP(int i) { return (i < 4) ? sh.vp[clamp(i, 0, 3)] : sh.vp4[clamp(i - 4, 0, 3)]; }

void main() {
    const int I = gl_InstanceIndex * 9;
    const int fl = int(round(mi[I + 2].w));
    if ((fl & (16 | 8388608)) == 0 || (fl & 2) != 0) { gl_Position = vec4(0.0, 0.0, -2.0, 1.0); return; }
    vec3 p, col;
    mesh_vertex(false, p, col);
    const vec3 q = p * mi[I + 1].x;
    if (q.z < 1.5) { gl_Position = vec4(0.0, 0.0, -2.0, 1.0); return; }
    const int code = int(pc.wd.w + 0.5);         // 27.11.2026: до 8 слоёв; 29.11.2026: 8 + грань - кубическая карта
    gl_Position = (code >= 8) ? sh.cvp[clamp(code - 8, 0, 47)] * vec4(q, 1.0) : shVP(clamp(code, 0, 7)) * vec4(q, 1.0);
}
