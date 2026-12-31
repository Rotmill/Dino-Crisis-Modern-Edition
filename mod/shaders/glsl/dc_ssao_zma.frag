#version 460
// DC GPU raster — ЗАТЕНЕНИЕ УГЛОВ (SSAO), проход 2 из 3 (25.09.2026, игрок: «сделай 2 (ssao)»).
// Сырое затенение в ПОЛОВИННОМ разрешении (точка половинной сетки = левый верхний пиксель своего квадрата 2x2):
// мягкая темнота в стыках стен и пола, под мебелью, у ног.
//  - Видовая точка: w из прохода 1 (zTex, полное разрешение), координаты — по параметрам проекции wp (те же, что у
//    теней: центр + сдвиг области рисования, H, H·сжатие 16:9).
//  - Нормаль — из соседних пикселей полного разрешения: на каждой оси берётся сосед с меньшим скачком глубины (на ребре
//    второй сосед — чужая поверхность). Полигоны PS1 плоские, поэтому нормаль точная.
//  - Выборки — полусфера над нормалью радиусом R единиц комнаты (косинусное распределение, ближе к точке гуще),
//    повёрнутая по узору 4x4 половинной сетки. Проход 3 размывает 4x4 и усредняет все 16 поворотов.
// Выход (RG32F): r — незатенённость 0..1, g — w точки (0 — затенять нечего: пустота или поверх плоское).
// 30.10.2026 (игрок: «сделай SSAO в низком пресете дешевле»): DC_AO_STEP=4 - dc_ssao_q.frag.spv, сетка в четверть
// разрешения (точка - пиксель (2, 2) своего квадрата 4x4, у края - последний пиксель): точек в 4 раза меньше, выборки и
// узор 4x4 те же. Размытие - отдельным проходом на этой же сетке (dc_ssao_qblur.frag), кадр - dc_ssao_comp2.frag с DC_AO_STEP=4.
#ifndef DC_AO_STEP
#define DC_AO_STEP 2
#endif
layout(binding = 3) uniform sampler2D zTex;
#ifdef DC_AO_ZMIP
layout(binding = 2) uniform sampler2D zMip;   // depth pyramid atlas (dc_ssao_zmipa.frag): level 0 = half resolution
#ifndef DC_AO_ZMIP_LV
#define DC_AO_ZMIP_LV 5
#endif
#endif
#ifdef DC_AO_CONTACT
layout(binding = 1) uniform sampler2DArray zPres;  // presence pyramid (dc_ssao_presa/presb.frag): (nearest, farthest) dynamic depth
#ifndef DC_AO_PRES_LV
#define DC_AO_PRES_LV 7
#endif
// level k of the presence pyramid: xy - its origin, z - its layer (0: level 0; 1: levels 1-3; 2: levels 4-6)
ivec3 presOrg(int k, ivec2 fs) {
    if (k == 0) return ivec3(0);
    const int ly = (k + 2) / 3, j = (k - 1) % 3, k0 = k - j;
    if (j == 0) return ivec3(0, 0, ly);
    const int X1 = (fs.x + (8 << k0) - 1) >> (k0 + 3);
    if (j == 1) return ivec3(X1, 0, ly);
    return ivec3(X1, (fs.y + (8 << (k0 + 1)) - 1) >> (k0 + 4), ly);
}
#endif

layout(push_constant) uniform PC {
    vec4 view;   // x0, y0, w, h — область дисплея в draw-space
    vec4 wp;     // ox, oy (центр проекции + сдвиг области рисования), H, H * сжатие по горизонтали
    vec4 rt;     // ширина и высота активной области цели (полное разрешение, px), 1/ширина, 1/высота
    vec4 par;    // x — радиус (ед. комнаты), y — сила, z — смещение (ед.), w — выборок
    vec4 par2;   // x — предел радиуса на экране (доля высоты), y — размытие, z — отладка
} pc;

layout(location = 0) out vec4 out_ao;

float wAt(ivec2 p) {                             // |w| пикселя полного разрешения (0 — геометрии нет)
    p = clamp(p, ivec2(0), ivec2(pc.rt.xy) - 1);
    return abs(texelFetch(zTex, p, 0).r);
}
vec3 viewPos(vec2 pix, float w) {
    vec2 ds = pc.view.xy + pix * pc.rt.zw * pc.view.zw;
    return vec3((ds.x - pc.wp.x) * w / pc.wp.w, (ds.y - pc.wp.y) * w / pc.wp.z, w);
}
vec2 projPix(vec3 P) {
    vec2 ds = vec2(pc.wp.x + P.x * pc.wp.w / P.z, pc.wp.y + P.y * pc.wp.z / P.z);
    return (ds - pc.view.xy) / pc.view.zw * pc.rt.xy;
}

const int bayer4[16] = int[16]( 0,  8,  2, 10,
                               12,  4, 14,  6,
                                3, 11,  1,  9,
                               15,  7, 13,  5);

bool aoBaked(float z) { return (floatBitsToUint(z) & 1u) != 0u; }   // 22.12.2026: the shade of this pixel is in the baked map (dc_ssao_z2.frag)
bool aoItem(float z) { return (floatBitsToUint(z) & 2u) != 0u; }    // 26.12.2026: a thing to pick up (dc_ssao_z2.frag): no shade on it, none from it
void main() {
    ivec2 hp = ivec2(gl_FragCoord.xy);
#if DC_AO_STEP == 4
    // 30.10.2026 (разбор): ширина не кратна 4 (853, 1707, 2133) - последняя клетка у края; точка не дальше rt - 2, чтобы у неё был
    // настоящий сосед справа (сосед, прижатый к ней самой, разворачивал нормаль к камере - тёмная полоса у правого края)
    ivec2 ip = min(hp * 4 + 2, ivec2(pc.rt.xy) - 2);
#else
    ivec2 ip = hp * 2;
#endif
    if (ip.x >= int(pc.rt.x) || ip.y >= int(pc.rt.y)) { out_ao = vec4(1.0, 0.0, 0.0, 1.0); return; }
    float zs = texelFetch(zTex, ip, 0).r;
#ifdef DC_AO_ZMIP
    const int zmX = (int(pc.rt.x) + 1) >> 1;                    // the atlas: level 0 at the left top, levels 1.. in a
    const int zmH = (((int(pc.rt.y) + 1) >> 1) + 15) & ~15;     // column at its right, y(l) = zmH - (zmH >> (l - 1))
#endif
#ifdef DC_AO_CONTACT
    // par2.w: bits 0-3 - Q of the depth pyramid, bit 4 - the contact shading is on, bits 5-8 - its depth reach K (in radii).
    // A baked still pixel (aoBaked) is shaded only by the DYNAMIC samples (positive raw depth, not baked), and only when
    // something dynamic is near: within the radius on the screen (the presence atlas) and within the reach in depth.
    const int cv = int(pc.par2.w + 0.5);
    const float cK = float((cv >> 5) & 15);
    bool ct = false;
    if (zs <= 0.0 || aoBaked(zs)) {
        if (zs == 0.0 || (cv & 16) == 0) { out_ao = vec4(1.0, 0.0, 0.0, 1.0); return; }
        zs = abs(zs);
        float Rc = pc.par.x;
        float rc = Rc * pc.wp.z / zs * pc.rt.y / pc.view.w;
        const float mp = pc.par2.x * pc.rt.y;
        if (rc > mp) { Rc *= mp / rc; rc = mp; }
        if (rc < 2.0) { out_ao = vec4(1.0, 0.0, 0.0, 1.0); return; }
        const float zn = zs + Rc, zf = max(zs - cK * Rc, 0.0);
        const int ri = int(rc * 1.05) + 2;                      // a sample nearer to the eye lands up to 4.5 % farther
        // fine level: blocks of 0.4 .. 0.8 radii; coarse level: 4 times that (3x3 texels at most reach the radius).
        // The pyramid is a true min/max one: what the fine level has, the coarse one has too.
        const int kf = clamp(findMSB(max(int(rc * 0.1), 1)), 0, DC_AO_PRES_LV - 1);
        const int kc = min(kf + 2, DC_AO_PRES_LV - 1);
        bool hit = false;
        {
            const ivec3 o = presOrg(kc, ivec2(pc.rt.xy));
            const ivec2 lsz = (ivec2(pc.rt.xy) + (8 << kc) - 1) >> (kc + 3);
            const ivec2 lo = clamp((ip - ri) >> (kc + 3), ivec2(0), lsz - 1);
            const ivec2 hi = clamp((ip + ri) >> (kc + 3), ivec2(0), lsz - 1);
            for (int j = lo.y; j <= hi.y && !hit; j++)
                for (int i = lo.x; i <= hi.x; i++) {
                    const vec2 a = texelFetch(zPres, ivec3(o.xy + ivec2(i, j), o.z), 0).rg;
                    if (a.g > zf && a.r < zn) { hit = true; break; }
                }
        }
        if (hit && kc != kf) {                                  // now the circle of the radius itself
            hit = false;
            const int sh = kf + 3, T = 1 << sh;
            const ivec3 o = presOrg(kf, ivec2(pc.rt.xy));
            const ivec2 lsz = (ivec2(pc.rt.xy) + T - 1) >> sh;
            const ivec2 lo = clamp((ip - ri) >> sh, ivec2(0), lsz - 1);
            const ivec2 hi = clamp((ip + ri) >> sh, ivec2(0), lsz - 1);
            const int r2 = ri * ri;
            for (int j = lo.y; j <= hi.y && !hit; j++) {
                const int dy = max(max(j * T - ip.y, ip.y - (j * T + T - 1)), 0);
                for (int i = lo.x; i <= hi.x; i++) {
                    const int dx = max(max(i * T - ip.x, ip.x - (i * T + T - 1)), 0);
                    if (dx * dx + dy * dy > r2) continue;
                    const vec2 a = texelFetch(zPres, ivec3(o.xy + ivec2(i, j), o.z), 0).rg;
                    if (a.g > zf && a.r < zn) { hit = true; break; }
                }
            }
        }
        if (!hit) { out_ao = vec4(1.0, 0.0, 0.0, 1.0); return; }
        ct = true;
    }
#else
    if (zs <= 0.0 || aoBaked(zs)) { out_ao = vec4(1.0, 0.0, 0.0, 1.0); return; }
#endif   // пустота или поверх плоское
    if (aoItem(zs)) { out_ao = vec4(1.0, zs, 0.0, 1.0); return; }
    vec2 fc = vec2(ip) + 0.5;
    vec3 P = viewPos(fc, zs);

    // нормаль по соседям полного разрешения
    float wr = wAt(ip + ivec2(1, 0)), wl = wAt(ip - ivec2(1, 0));
    float wd = wAt(ip + ivec2(0, 1)), wu = wAt(ip - ivec2(0, 1));
    vec3 N = -normalize(P);
    if ((wr > 0.0 || wl > 0.0) && (wd > 0.0 || wu > 0.0)) {
        vec3 Pr = viewPos(fc + vec2(1.0, 0.0), wr), Pl = viewPos(fc - vec2(1.0, 0.0), wl);
        vec3 Pd = viewPos(fc + vec2(0.0, 1.0), wd), Pu = viewPos(fc - vec2(0.0, 1.0), wu);
        vec3 ex = (wr > 0.0 && (wl <= 0.0 || abs(Pr.z - P.z) < abs(P.z - Pl.z))) ? Pr - P : P - Pl;
        vec3 ey = (wd > 0.0 && (wu <= 0.0 || abs(Pd.z - P.z) < abs(P.z - Pu.z))) ? Pd - P : P - Pu;
        vec3 c = cross(ex, ey);
        float cl = length(c);
        if (cl > 1e-12) N = c / cl;
    }
    if (dot(N, P) > 0.0) N = -N;                         // к камере (она в начале координат)

    // радиус: в единицах комнаты, но вблизи камеры не больше доли кадра
    float R = pc.par.x;
    float pxPerUnit = pc.wp.z / P.z * pc.rt.y / pc.view.w;
    float rpx = R * pxPerUnit;
    float maxPx = pc.par2.x * pc.rt.y;
    if (rpx > maxPx) { R *= maxPx / rpx; rpx = maxPx; }
    if (rpx < 2.0) { out_ao = vec4(1.0, zs, 0.0, 1.0); return; }   // так далеко, что затенению не на чем лечь

    // базис полусферы, повёрнутый по узору 4x4 половинной сетки
    float rot = (float(bayer4[(hp.y & 3) * 4 + (hp.x & 3)]) + 0.5) / 16.0 * 6.2831853;
    vec3 T = normalize(cross(N, (abs(N.y) < 0.9) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
    vec3 B = cross(N, T);
    int n = clamp(int(pc.par.w + 0.5), 1, 64);
    float bias = pc.par.z + P.z * 0.0015;
    float occ = 0.0;
    for (int i = 0; i < n; i++) {
        float u = (float(i) + 0.5) / float(n);
        float cosT = sqrt(1.0 - u), sinT = sqrt(u);
        float phi = float(i) * 2.3999632 + rot;
        float t = fract(float(i) * 0.7548776662 + 0.5698402910);
        float sc = 0.12 + 0.88 * t * t;
        vec3 h = vec3(cos(phi) * sinT, sin(phi) * sinT, cosT);
        vec3 S = P + (T * h.x + B * h.y + N * h.z) * (R * sc);
        if (S.z <= 1.0) continue;
        vec2 sp = projPix(S);
        if (sp.x < 0.0 || sp.y < 0.0 || sp.x >= pc.rt.x || sp.y >= pc.rt.y) continue;   // за кадром — сведений нет
#ifdef DC_AO_ZMIP
        // level = floor(log2(distance in pixels)) - Q: a far sample reads a coarse level, so neighbouring
        // pixels hit the same texels (the cost of this pass is cache misses of the scattered fetches)
        vec2 dv = sp - fc;
#ifdef DC_AO_CONTACT
        int ml = (findMSB(int(dot(dv, dv)) | 1) >> 1) - (cv & 15);
        float sw;
        if (ml <= 0) sw = texelFetch(zTex, ivec2(sp), 0).r;
        else { ml = min(ml, DC_AO_ZMIP_LV); sw = texelFetch(zMip, ((ml == 1) ? ivec2(0) : ivec2(zmX, zmH - (zmH >> (ml - 2)))) + (ivec2(sp) >> ml), 0).r; }
        if (!ct) sw = abs(sw);
        else if (aoBaked(sw)) continue;                         // a still pixel: the dynamic samples only
#else
        int ml = (findMSB(int(dot(dv, dv)) | 1) >> 1) - int(pc.par2.w + 0.5);
        float sw;
        if (ml <= 0) sw = abs(texelFetch(zTex, ivec2(sp), 0).r);
        else { ml = min(ml, DC_AO_ZMIP_LV); sw = abs(texelFetch(zMip, ((ml == 1) ? ivec2(0) : ivec2(zmX, zmH - (zmH >> (ml - 2)))) + (ivec2(sp) >> ml), 0).r); }
#endif
#else
        float sw = abs(texelFetch(zTex, ivec2(sp), 0).r);
#endif
        if (sw <= 0.0 || aoItem(sw)) continue;
        if (sw < S.z - bias) {
            // заслонивший далеко впереди (Регина в метрах от стены) — не угол, ореола нет
#ifdef DC_AO_CONTACT
            const float dz = abs(P.z - sw);
            float ov = smoothstep(0.0, 1.0, R / max(dz, 1e-3));
            if (ct) ov *= clamp(cK - dz / R, 0.0, 1.0);          // fades out at K radii in depth (no halo far behind)
            occ += ov;
#else
            occ += smoothstep(0.0, 1.0, R / max(abs(P.z - sw), 1e-3));
#endif
        }
    }
#ifdef DC_AO_CONTACT
    out_ao = vec4(clamp(1.0 - occ / float(n), 0.0, 1.0), ct ? -zs : zs, 0.0, 1.0);   // negative depth marks a contact texel
#else
    out_ao = vec4(clamp(1.0 - occ / float(n), 0.0, 1.0), zs, 0.0, 1.0);
#endif
}
