#version 460
// 03.11.2026: глубина растра = K / w; K задаёт gpu_vk_raster.cpp (dcvk_depth_spec, DC_DEPTH_K), 128 - как было
layout(constant_id = 40) const float DC_DEPTH_K = 128.0;
// 25.09.2026 вечер: СВЕЧЕНИЕ ИСТОЧНИКОВ И ОТРАЖЕНИЯ НА ПОЛУ (gpu_vk_raster.cpp fx_geom_pass) — вершины кадра в цели
// половинного разрешения. Вид прохода — pc.prevMap.w: 1 — свечение (та же проекция, что у основного прохода), 2 — отражение:
// видовая точка (обратная перспектива по PGXP w, как у кадра B) отражается плоскостью пола (блок ShadowUBO, rfp: нормаль к
// камере, n·p = d) и проецируется обратно. Кадр B (pc.wt.w > 0.5) перепроецирует точку, как dc_raster.vert, — отражение
// строится в пространстве кадра A, потом поворот. Без глубины PGXP (интерфейс, текст) — отсекается.
layout(location = 0) in vec2 in_pos;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec4 in_color;
layout(location = 3) in vec4 in_info;
layout(location = 4) in float in_w;
layout(location = 6) in uint in_pair;   // 26.10.2026: метка куска (второй буфер вершин прохода; dc_raster.vert)
// 08.12.2026 (игрок: «reflections остаются типа старые отражения и их разрешение типа по старым картинкам. А можно как-то
// автоматом конвертить заодно и reflections?»): номер HD-картинки паков и место в ней - второй буфер вершин, как у основного
// прохода (dc_raster.vert in_rep: x - номер, -1 нет, +4096 - сверка с маской живых лиц, у всех картинок при HD-лицах; yz - место в картинке). Отражение пола и свечение берут
// ту же картинку, что видна в кадре. 0 (gpu_vk_raster.cpp fx_vert_spec, DC_FX_HD=0) - старые картинки игры, как было
layout(location = 5) in vec4 in_rep;
layout(constant_id = 43) const float DC_FX_HD = 1.0;
layout(constant_id = 44) const float DC_REFL_ORDER = 1.0;   // 23.12.2026: the mirror keeps the order of the frame (below)
layout(constant_id = 45) const float DC_REFL_DROP = 110.0;  // 23.12.2026: a glow inside its ceiling lamp is not hidden by the lamp (below)

layout(push_constant) uniform PC {
    vec4 view;
    vec4 params;
    vec4 prevRect;    // здесь — параметры прохода (dc_raster.frag, DC_FX_PASS)
    vec4 prevMap;     // w = вид прохода
    vec4 wq;
    vec4 wt;
    vec4 wd;
    vec4 wp;
} pc;

layout(binding = 4, std140) uniform ShadowUBO {
    mat4 vp[4];
    vec4 par[4];
    vec4 lpos[4];
    vec4 cfg;
    vec4 cfg2;
    vec4 flp;
    vec4 flc;
    vec4 mdir;
    vec4 mcol;
    vec4 rfp;         // плоскость пола в видовом пространстве кадра A: xyz нормаль (к камере), w = d
    vec4 rfc;
    vec4 rfm0;        // 25.09 ночь: материалы пола, луна гладкой тенью (dc_raster.frag)
    vec4 rfm1;
    vec4 mpf;
    vec4 spare;
    // 19.10.2026: её собственный доворот в кадрах между тактами (gpu_vk_raster.cpp warp_pc_make, ячейки 528..535; поля
    // dc_raster.frag до них - здесь только ради раскладки блока)
    vec4 pad144_[96];
    vec4 hq;          // кватернион её поворота в видовом пространстве кадра A (доля пути)
    vec4 hc;          // xyz - точка на её вертикальной оси (вид кадра A), w > 0.5 - доворот есть
    vec4 bq[16];      // 26.10.2026: кости (dc_raster.vert) - здесь только ради раскладки блока
    vec4 bt[16];
    vec4 pq;          // 26.10.2026: пары кусков (dc_raster.vert): x > 0.5 - пары вместо камеры, y - проход кадра A & 3, z - число кусков
                      // 22.11.2026: x > 1.5 - и плоскость пола на эту долю пути сразу за строками пар, pr[z * 3] (gpu_vk_raster.cpp)
    vec4 pr[768];
} sh;

vec3 qrot(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }

// 26.10.2026: кусок - своими строками пары на эту долю пути (метка куска in_pair; нет своей пары - как в кадре A)
vec3 pair_move(vec3 p) {
    const int idx = int(in_pair & 0x1FFFu) - 1;
    if (idx >= 0 && int((in_pair & 0xFFFFu) >> 13) == int(sh.pq.y + 0.5) && idx < int(sh.pq.z + 0.5)) {
        const int r = idx * 3;
        return vec3(dot(sh.pr[r].xyz, p) + sh.pr[r].w, dot(sh.pr[r + 1].xyz, p) + sh.pr[r + 1].w, dot(sh.pr[r + 2].xyz, p) + sh.pr[r + 2].w);
    }
    return p;
}

layout(location = 0)      out vec2 v_uv;
layout(location = 1)      out vec3 v_color;
layout(location = 2) flat out ivec4 v_info;
layout(location = 3) flat out vec2  v_uvp;
layout(location = 4)      out vec3  v_view;
layout(location = 5)      out float v_rfd;   // высота над полом (отражение: ниже пола — отбрасывается)
layout(location = 6) flat out int   v_rep;   // 06.10.2026: картинка из mods — у потока нет (−1), у мешей — dc_mesh_fx.vert
layout(location = 7)      out vec2  v_repuv;

void main() {
    v_uv = in_uv;
    v_color = in_color.rgb;
    v_info = ivec4(round(in_info));
    v_uvp = in_uv;
    v_view = vec3(0.0);
    v_rfd = 1e6;
    v_rep = -1;
    v_repuv = vec2(0.0);
    // ⭐ 24.11.2026 (слот 37, ST107): хвост отражения (gpu_vk_raster.cpp fx_geom_pass, pt_renderer.c rfx_add) - куски комнаты за
    // ближней плоскостью обхода: x, y, w - уже точка вида кадра A (глубина бывает и отрицательной), рисуется только в проходе 2
    const bool vsp = pc.prevMap.y > 0.5;
    // 08.12.2026: HD-картинка паков (in_rep); у хвоста отражения - тоже (pt_renderer.c rfx_add, DC_FX_HD_TAIL=0 - там -1)
    if (DC_FX_HD > 0.5) { v_rep = int(round(in_rep.x)); v_repuv = in_rep.yz; }
    if (!vsp && in_w < 1.5) { gl_Position = vec4(0.0, 0.0, -2.0, 1.0); return; }   // без глубины — не мир
    const int mode = int(pc.prevMap.w + 0.5);
    const bool warp = pc.wt.w > 0.5;
    if (mode == 1 && !warp) {
        // свечение кадра A: ровно та же проекция, что у основного прохода (ореол не съезжает с источника)
        vec2 ndc = ((in_pos - pc.view.xy) / pc.view.zw) * 2.0 - 1.0;
        gl_Position = vec4(ndc * in_w, min(DC_DEPTH_K, in_w * 0.999), in_w);
        return;
    }
    vec3 p = vsp ? vec3(in_pos, in_w) : vec3((in_pos.x - pc.wp.x) * in_w / pc.wp.w, (in_pos.y - pc.wp.y) * in_w / pc.wp.z, in_w);
    const bool actor = (int(round(in_info.w)) & 16) != 0;
    const bool pairs = warp && sh.pq.x > 0.5;           // 26.10.2026: пары кусков (dc_raster.vert) - камеры кадра B нет
    const bool rigid = !pairs && actor && pc.wd.w > 0.5;   // кадр B в прицеливании: её вершины не трогаются
    if (warp && !pairs && actor && !rigid && sh.hc.w > 0.5) p = sh.hc.xyz + qrot(sh.hq, p - sh.hc.xyz);   // 19.10: её доворот (dc_raster.vert)
    if (warp && !pairs && actor && !rigid) p += pc.wd.xyz;   // Регина едет с пивотом (в пространстве кадра A)
    // ⭐ 22.11.2026 (игрок, слот 33: «Изображение отражения в кат-сцене дрожит сейчас»): в сцене с камерой игры кадры между тактами
    // идут парами кусков, а пара - поворот куска вокруг его же начала (над полом) и сдвиг. Отражённая точка лежит под полом, и тот же
    // поворот уносил её по дуге вокруг чужой точки: замер кольца сцены ST307 - отражение компи уходило на 1-4 точки за показ, пока
    // сами компи шли на 0.3, и прыгало назад каждый такт. Теперь кусок сначала идёт долей пути своей пары, потом отражается
    // плоскостью пола на ту же долю пути (плоскость кадра A, которую провела пара тела комнаты, gpu_vk_raster.cpp). Нет такой
    // плоскости (pq.x < 1.5) или DC_REFL_PAIRS=0 - как было: отражение в кадре A, потом пара
    const bool pairFirst = pairs && mode == 2 && sh.pq.x > 1.5 && int(sh.pq.z + 0.5) < 256;
    if (pairFirst) p = pair_move(p);
    if (mode == 2) {
        const vec4 pl = pairFirst ? sh.pr[int(sh.pq.z + 0.5) * 3] : sh.rfp;
        float sd = dot(pl.xyz, p) - pl.w;               // высота над полом
        v_rfd = sd;
        p -= 2.0 * sd * pl.xyz;
    }
    if (pairs) {                                        // 26.10: кусок - своими строками пары (отражение уже в пространстве кадра A)
        if (!pairFirst) p = pair_move(p);
    } else if (warp && !rigid) p = qrot(pc.wq, p) + pc.wt.xyz;
    vec2 cxy = vec2(((pc.wp.x - pc.view.x) / pc.view.z * 2.0 - 1.0) * p.z + 2.0 * pc.wp.w * p.x / pc.view.z,
                    ((pc.wp.y - pc.view.y) / pc.view.w * 2.0 - 1.0) * p.z + 2.0 * pc.wp.z * p.y / pc.view.w);
    // 04.11.2026 (игрок, слот 0: у стены в кадрах между тактами стена пропадала целиком): с тонкой камерой (K < 20) вершины
    // кадра A лежат до плоскости 12 и в кадре B уходят за камеру; min() ломал линейность z - видеокарта резала треугольник
    // не у камеры, а глубоко в нём. Постоянное z = K режет ровно по w = K. K 128 (DC_CAM_THIN=0) - как было
    // 24.11.2026: у хвоста отражения z постоянное (K) и без тонкой камеры - отражённая точка бывает и за камерой, видеокарта режет
    // треугольник ровно по w = K
    const bool zk = vsp || (warp && DC_DEPTH_K < 20.0);
    float zc = zk ? DC_DEPTH_K : min(DC_DEPTH_K, p.z * 0.999);
    // ⭐ 23.12.2026 (his slot 12, ST113: "this spot - you move the camera up and down, it goes and comes back"): the spot on the floor is the
    // mirror of a light strip pasted on the underside of a ceiling lamp - one plane. In the frame the strip lies over the underside by its
    // order (dc_raster.vert: in_color.a * 2e-7, +0.02 % for a see-through polygon); here there was no such rule, and the underside covered
    // the strip - until the camera rose over the plane of the lamp and the underside (its back) left the stream. The same order here
    if (DC_REFL_ORDER > 0.5 && mode == 2) {
        zc *= 1.0 + in_color.a * 2e-7;
        if ((int(round(in_info.w)) & 2) != 0) zc *= 1.0002;
        // and the glow of a ceiling lamp that hangs INSIDE the lamp (ST113: 50 over its underside; pt_renderer.c rl_lamp_glow, bit 17): the depth of a
        // glow DC_REFL_DROP lower. The mirrored sheet lies (eye over the floor + sheet over the floor) under the eye - for a flat sheet it is one
        // factor for all of it, the plane stays a plane
        if (DC_REFL_DROP > 0.0 && (int(round(in_info.w)) & 131072) != 0) {
            const float hh = v_rfd - sh.rfp.w;
            if (hh > 4.0 * DC_REFL_DROP) zc *= hh / (hh - DC_REFL_DROP);
        }
        if (!zk) zc = min(zc, p.z);
    }
    gl_Position = vec4(cxy, zc, p.z);
}
