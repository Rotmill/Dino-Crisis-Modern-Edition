#version 460
// 03.11.2026: глубина растра = K / w; K задаёт gpu_vk_raster.cpp (dcvk_depth_spec, DC_DEPTH_K), 128 - как было
layout(constant_id = 40) const float DC_DEPTH_K = 128.0;
// ⭐ 01.12.2026 (слот 87, ST506, игрок: «Надо, чтобы все было как в студии со статикой»): полигон, проигравший двойнику в запекании
// студии (twin_lose), стоит на месте, а позади двойника только по глубине теста - в DC_TWZ_AO_K раз (1.002, как студия S45). Отсюда
// w такой точки вышел бы на 0,2 % дальше соседки в той же плоскости, и затенение видело ступеньку (тёмная полоса у шва). Растр
// метит её в альфе цели кадра (dc_raster.frag aoMaskOut): 254 - обычная точка, 64..126 - ячейка «третьей энергии» с долей 0..1;
// здесь w делится обратно, доля - как у ячейки без метки. 0 (DC_TWZ_AO=0, старый exe) - как было.
layout(constant_id = 41) const float DC_TWZ_AO_K = 0.0;
// DC GPU raster — ЗАТЕНЕНИЕ УГЛОВ (SSAO), проход 1 из 3 (25.09.2026): линейная глубина кадра + маска, полное разрешение.
// Глубина растра = 128 / w (dc_raster.vert) -> w, видовая глубина. Знак — маска из альфы цветной цели (dc_raster.frag
// aoMaskOut): +w — точку последней закрасила непрозрачная 3D-геометрия (затенять можно), -w — поверх неё плоское
// (интерфейс, текст), 0 — геометрии нет. Проходы 2 и 3 читают только эту текстуру: с MSAA глубина N выборок читается
// здесь один раз (выборка 0), а не на каждой выборке затенения.
#ifdef DC_MS
layout(binding = 0) uniform sampler2DMS depthTex;
#else
layout(binding = 0) uniform sampler2D depthTex;
#endif
layout(binding = 1) uniform sampler2D colorTex;
#if defined(DC_MS) && defined(DC_TWZ)
// ⭐ 01.12.2026 (слот 87, второй заход): с MSAA глубина выше - выборка 0, а colorTex - уже сведённый кадр (среднее выборок). У
// края полигона twin_lose среднее 254 и 255 давало «метку» там, где выборка 0 - соседка, и наоборот: w делился не у той точки,
// и затенение рисовало пунктир вдоль краёв (замер на копии 87, MSAA 4x: точки через ~30 px, отладка SSAO до 211). Вариант
// dc_ssao_zt_ms / dc_ssao_z2t_ms берёт метку из альфы выборки 0 самой цели MSAA - той же выборки, что и глубина
// (gpu_vk_raster.cpp pp_twz_ms: свой набор дескрипторов, binding 2). Маска «3D / плоское» и доля ячейки - по-прежнему из среднего.
layout(binding = 2) uniform sampler2DMS colorMS;
#endif
layout(location = 0) out vec4 out_z;

// 22.12.2026 (fork): THE BAKED PIXEL IS TOLD BY THE LOWEST BIT OF ITS DEPTH. The mask 127 of the frame's alpha (dc_raster.frag aoMaskOut: the still
// part of the room with its shade from the baked map) used to give the depth a minus, like the pixels under the interface - and the haze and
// the dust in the lamps' light, which skip those, skipped the walls and the floor too. The minus is again "something flat is over it" only.
void main() {
    ivec2 ip = ivec2(gl_FragCoord.xy);
    float d = texelFetch(depthTex, ip, 0).r;
    float m = texelFetch(colorTex, ip, 0).a;
    float w = (d > 0.0) ? DC_DEPTH_K / d : 0.0;
    const bool bk = abs(m * 255.0 - 127.0) < 0.5 && w > 0.0, it = abs(m * 255.0 - 128.0) < 0.5 && w > 0.0;      // 26.12.2026: it - a thing to pick up: the second bit, it throws no shade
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
    // 01.10.2026: g — доля затенения (цель RG32F): 1 у обычной 3D-точки (альфа 1), 0.5..1 альфы — ячейка «третьей энергии»,
    // которая гасит затенение там, где картинка сдвинута (dc_raster.frag g_aoCell); проход 3 умножает на неё силу
    w = uintBitsToFloat((floatBitsToUint(w) & ~3u) | (bk ? 1u : 0u) | (it ? 2u : 0u));
    out_z = vec4((m >= 0.5 || bk) ? w : -w, clamp(m * 2.0 - 1.0, 0.0, 1.0), 0.0, 1.0);
}
