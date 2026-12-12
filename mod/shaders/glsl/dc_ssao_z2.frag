#version 460
// 03.11.2026: глубина растра = K / w; K задаёт gpu_vk_raster.cpp (dcvk_depth_spec, DC_DEPTH_K), 128 - как было
layout(constant_id = 40) const float DC_DEPTH_K = 128.0;
// ⭐ 01.12.2026 (слот 87): метка twin_lose в альфе - w обратно и доля, как у ячейки без метки (подробно - dc_ssao_z.frag)
layout(constant_id = 41) const float DC_TWZ_AO_K = 0.0;
// DC GPU raster - ЗАТЕНЕНИЕ УГЛОВ (SSAO), проход 1 из 3 с раздельными целями (29.10.2026, пункт 10 плана скорости).
// То же, что dc_ssao_z.frag, но вместо одной цели RG32F (r = ±w, g = доля затенения) - две: R32F (±w) и R8 (сырая альфа m
// цветной цели). Проходы 2 и 3 и дымка читают глубину на каждой выборке - теперь 4 байта вместо 8. Долю затенения
// g = clamp(m * 2 - 1, 0, 1) считает проход 3 (dc_ssao_comp2.frag) из той же m: R8 хранит альфу RGBA8 без потерь,
// m * 2 - 1 точно (Штербенц), поэтому картинка та же бит в бит. DC_SSAO_ZSPLIT=0 - прежняя цель RG32F.
#ifdef DC_MS
layout(binding = 0) uniform sampler2DMS depthTex;
#else
layout(binding = 0) uniform sampler2D depthTex;
#endif
layout(binding = 1) uniform sampler2D colorTex;
#if defined(DC_MS) && defined(DC_TWZ)
// ⭐ 01.12.2026 (слот 87, второй заход): метка twin_lose - из альфы выборки 0 цели MSAA, той же, что у глубины (подробно - dc_ssao_z.frag)
layout(binding = 2) uniform sampler2DMS colorMS;
#endif
layout(location = 0) out float out_z;
layout(location = 1) out float out_m;

void main() {
    ivec2 ip = ivec2(gl_FragCoord.xy);
    float d = texelFetch(depthTex, ip, 0).r;
    float m = texelFetch(colorTex, ip, 0).a;
    float w = (d > 0.0) ? DC_DEPTH_K / d : 0.0;
    if (DC_TWZ_AO_K > 1.0) {                       // ⭐ 01.12: метка twin_lose (dc_raster.frag aoMaskOut)
        float c = m * 255.0;
#if defined(DC_MS) && defined(DC_TWZ)
        float c0 = texelFetch(colorMS, ip, 0).a * 255.0;   // выборка 0 - та же, что у глубины
#else
        float c0 = c;
#endif
        bool tn = abs(c0 - 254.0) < 0.5, tc = c0 > 63.5 && c0 < 126.5;
        if (tn || tc) w /= DC_TWZ_AO_K;
        if (abs(c - 254.0) < 0.5) m = 1.0;
        else if (tc && c > 63.5 && c < 126.5) m = 0.5 + 0.5 * ((c - 64.0) / 62.0);
    }
    out_z = (m >= 0.5) ? w : -w;
    out_m = m;
}
