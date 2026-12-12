#version 460
// 03.11.2026: глубина растра = K / w; K задаёт gpu_vk_raster.cpp (dcvk_depth_spec, DC_DEPTH_K), 128 - как было
layout(constant_id = 40) const float DC_DEPTH_K = 128.0;
// ⭐ 01.12.2026 (слот 87, ST506): во сколько раз дальше по глубине теста стоит полигон, проигравший двойнику в запекании студии
// (twin_lose, gpu_vk_raster.cpp twz_seq: номер порядка ниже -4000), если проходу глубины SSAO нужна его метка (DC_TWZ_AO,
// dcvk_depth_spec); 0 - метки нет, как было. Метка - бит 25 флагов (dc_raster.frag F_TWZ, aoMaskOut).
layout(constant_id = 41) const float DC_TWZ_AO_K = 0.0;
// ⭐ 06.12.2026 ночь - ПОПРАВКА ПОРЯДКА НЕ ВЫВОДИТ ГЛУБИНУ ЗА 1 (игрок, слот 41: «фон этих кнопок, этих окошек с
// показанным оружием тоже пропадает, меняется, обрезается»). Поправка порядка в главной ветке (zc *= 1 + номер*2e-7, у
// полупрозрачных ещё *1.0002) у плоского полигона (меню, текст, HUD: w = 1, глубина 0.999) после ~5000 примитивов в кадре
// (полупрозрачного - после ~4000) даёт z больше w, и видеокарта отсекает такой треугольник целиком (depthClamp не
// включён), даже у конвейера без проверки глубины. Замер (копия слота 41, ST203, выезд полосы быстрых слотов с плашкой
// патронов, дамп растра): тело верхней кнопки - номера 4990..5077, от него оставались ровно 15 первых треугольников (до
// 5004) - белые полосы сверху и слева; значки и цифры (бит 8192, z = w) целы. Так же пропадало всё ближе K (w < K) поздно
// в загруженном кадре. 1 - глубина не больше 1 (z <= w): ничьи на глубине 1 решает порядок (GREATER_OR_EQUAL), как у
// всего ближе K; 0 - как было (DC_DEPTH_CAP=0, gpu_vk_raster.cpp dcvk_depth_spec). Ветку warp (кадр B) не трогает.
layout(constant_id = 42) const float DC_DEPTH_CAP = 1.0;
// DC GPU raster backend — vertex stage.
// Inputs are native PS1 draw-space coordinates (PGXP sub-pixel floats) plus
// the PGXP per-vertex w. Multiplying the clip position by w makes the GPU
// interpolate uv/color perspective-correct exactly like the CPU fast spans;
// gl_Position.z = DEPTH_K yields depth = DEPTH_K / w — linear in 1/w, the
// same quantity the CPU z-buffer stores (compare GREATER, nearer wins).
// Primitives without PGXP w arrive with w = 1 (affine, depth handled by
// per-draw depth-write state, mirroring zt=0 on the CPU).

layout(location = 0) in vec2 in_pos;      // draw-space x,y (0..1023, 0..511)
layout(location = 1) in vec2 in_uv;       // texel coords (0..255)
layout(location = 2) in vec4 in_color;    // modulation r,g,b in 0..255; a unused
layout(location = 3) in vec4 in_info;     // tpage, clut_x, clut_y, flags
layout(location = 4) in float in_w;       // PGXP w (1.0 = affine)
// 05.10.2026: текстура PNG из mods (второй буфер вершин, gpu_vk_raster.cpp TEXREP): x — номер в массиве repTex (−1 — нет),
// yz — место в картинке замены (0..1)
layout(location = 5) in vec4 in_rep;
// 26.10.2026: метка куска модели (третий буфер вершин, gpu_vk_raster.cpp s_pvBuf): биты 13.. - проход кадра A & 3, биты 0..12 -
// номер куска + 1 (gte.cpp pair_note); 0 - метки нет
layout(location = 6) in uint in_pair;

layout(push_constant) uniform PC {
    vec4 view;        // x0, y0, w, h of the display area in draw space
    vec4 params;      // pass (0=opaque part,1=blend part), semi_mode, depth_k, unused
    vec4 prevRect;    // fragment stage (previous hi-res frame copy)
    vec4 prevMap;     // fragment stage
    // 17.09.2026: FRAME WARP - the in-between frame (B vblank) re-projects the last frame's triangles for a camera
    // half way to the next one. View space comes back from (x, y, w) exactly as the CPU near clip does it.
    vec4 wq;          // rotation quaternion (x, y, z, w) of the view-space rigid transform
    vec4 wt;          // xyz = translation; w > 0.5 -> warp on
    vec4 wd;          // xyz = offset added to Regina's vertices (F_ACTOR) before the transform
    vec4 wp;          // ox, oy (projection centre + draw offset), H, H * horizontal squeeze
} pc;

// 18.09.2026: ТЕНИ ОТ ЛАМП ИГРЫ. Данные ламп лежат в отдельном блоке (раньше
// были в константах, но 208 байт не даёт добрая половина устройств). Здесь
// нужна только пометка «тени включены»: по ней считается видовая точка.
layout(binding = 4, std140) uniform ShadowUBO {
    mat4 vp[4];
    vec4 par[4];
    vec4 lpos[4];
    vec4 cfg;         // x = число ламп, y = смещение, z = 1/размер карты, w = отладка
    vec4 cfg2;
    vec4 flp;         // 25.09: вспышка выстрела/взрыва — точка в видовом пространстве, w = радиус (0 — нет)
    vec4 flc;         //        цвет × яркость, w = «обтекание»
    vec4 mdir;        // 25.09 вечер: луна (dc_raster.frag)
    vec4 mcol;
    vec4 rfp;         // 25.09 вечер: отражения — плоскость пола в видовом пространстве (xyz нормаль, w = d)
    vec4 rfc;
    vec4 rfm0;        // 25.09 ночь: материалы пола, луна гладкой тенью (dc_raster.frag)
    vec4 rfm1;
    vec4 mpf;
    vec4 spare;
    // 19.10.2026: её собственный доворот в кадрах между тактами (gpu_vk_raster.cpp warp_pc_make, ячейки 528..535; поля
    // dc_raster.frag до них - здесь только ради раскладки блока)
    // 15.11.2026 (lmVertex ниже): из полей dc_raster.frag нужны точки источников света светящихся текстур, матрицы вид <-> комната
    // и лампы бликов; остальное - только ради раскладки блока
    vec4 glp[8];      // 144: свет светящихся текстур 1..8 - точка вида кадра A + радиус
    vec4 pad176_[10]; // 176..215
    vec4 spp[4];      // 216: лампы бликов 1..4 - точка вида кадра A + радиус блика
    vec4 spc[4];      // 232: их цвет, w - форма (dc_raster.frag)
    vec4 pad248_[3];  // 248..259
    vec4 v2r[3];      // 260: вид кадра A -> комната
    vec4 r2v[3];      // 272: комната -> вид кадра A
    vec4 pad284_[45]; // 284..463
    vec4 glp2[8];     // 464: источники 9..16
    vec4 pad496_[8];  // 496..527
    vec4 hq;          // кватернион её поворота в видовом пространстве кадра A (доля пути)
    vec4 hc;          // xyz - точка на её вертикальной оси (вид кадра A), w > 0.5 - доворот есть
    // 20.10.2026: её руки, кисти с оружием и голова между тактами (gpu_vk_raster.cpp arm_warp_make; 25.10: все 15 костей,
    // ячейки 536..663)
    vec4 bq[16];      // кватернион вершин кости в виде кадра A
    vec4 bt[16];      // xyz - перенос, w > 0.5 - есть
    // 26.10.2026: ПАРЫ КУСКОВ (gpu_vk_raster.cpp pair_pc_make, ячейки 664..): кадры между тактами без нашей камеры (двери)
    vec4 pq;          // x > 0.5 - пары вместо камеры, y - проход кадра A & 3, z - число кусков; 29.10.2026: w > 0.5 - строки
                      // актёров (враги, NPC) в pr[] вместо пар: по две на узел (gpu_vk_raster.cpp actor_warp_make)
    vec4 pr[768];     // по три строки на кусок: xyz - строка матрицы на эту долю пути, w - сдвиг
    // 09.11.2026: свет светящихся текстур 17..32, дымка, блики 5..16 (dc_raster.frag) - здесь только ради раскладки блока
    vec4 glp3_[16];
    vec4 glc3_[16];
    vec4 ghz_[8];
    vec4 spp2_[12];
    vec4 spc2_[12];
    vec4 lmc;         // 09.11.2026: запечённый свет комнаты (dc_raster.frag lmc): x > 0.5 - карта этого кадра
    uvec4 lmb;        // 15.11.2026: y != 0 - карта relight (её полигоны читает фрагментная ступень, как раньше)
    vec4 lmdp_[8];
    vec4 lmdc_[8];
    vec4 spa[7];      // половины осей ламп-капсул (dc_raster.frag)
} sh;

vec3 qrot(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }

layout(location = 0)      out vec2 v_uv;
layout(location = 1)      out vec3 v_color;
layout(location = 2) flat out ivec4 v_info;
layout(location = 3) flat out vec2  v_uvp;   // provoking-vertex UV: stable prim identity
layout(location = 4)      out vec3  v_view;  // положение в видовом пространстве (для теней)
layout(location = 5) flat out int   v_rep;   // 05.10: текстура из mods (−1 — нет)
layout(location = 6)      out vec2  v_repuv;
// 12.10.2026: блеск предметов — место точки вдоль диагонали предмета (1..2), 0 — не предмет (pt_renderer.c rl_glint_*)
layout(location = 7)      out float v_glint;
// 09.11.2026: номер полигона модели комнаты для запечённого света (pt_renderer.c md_emit, биты 16..31 метки; 0 - нет)
layout(location = 8) flat out uint  v_lmid;
// 10.11.2026 ночь: гладкая нормаль вершины персонажа для света ламп комнаты (gpu_vk_raster.cpp rl_chr_frame: oct16 в битах 16..31
// метки, вид кадра A; у персонажа номера полигона модели нет); 0 - нормали нет (свет игры)
layout(location = 9)      out vec3  v_cn;
// 15.11.2026 (игрок: «как в старой игре, 1-2 чтения... весь свет, материалы нужно запечь»; gpu_vk_raster.cpp DC_LM_VERTEX): МЕСТО
// В КАРТЕ СВЕТА - ИЗ ВЕРШИНЫ. Прежде каждая точка полигона с запечённым светом читала 4 строки таблицы полигона, дважды
// переводила себя в комнату и только потом читала карту (в комнате с 30 светильниками это стоило больше самого пикселя).
// Таблицу читает вершина (lmVertex): место в карте линейно по полигону и едет в пиксель обычной интерполяцией, рамка
// полигона в карте, сторона и состояние - плоско. Пикселю остаётся одно чтение карты, как у лайтмапа старой игры.
// v_lmst: x - 0 записи нет, 1 карта и видна лицевая сторона, 2 карта, но видна изнанка, 3 лампы карты не достают (DC_LM_DARK);
// y - какие источники света светящихся текстур достают до полигона (бит на источник), z - какие лампы бликов
layout(binding = 11) uniform sampler2D lmPoly;
layout(location = 10)      out vec2  v_lmuv;
layout(location = 11) flat out vec4  v_lmrc;
layout(location = 12) flat out uvec4 v_lmst;

vec3 octDec(uint e) {
    const vec2 p = (vec2(float(e & 255u), float((e >> 8u) & 255u)) - 1.0) / 127.0 - 1.0;
    vec3 n = vec3(p, 1.0 - abs(p.x) - abs(p.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return normalize(n);
}

vec4 glPv(int i) { return (i < 8) ? sh.glp[min(i, 7)] : (i < 16) ? sh.glp2[clamp(i - 8, 0, 7)] : sh.glp3_[clamp(i - 16, 0, 15)]; }
vec4 spPv(int i) { return (i < 4) ? sh.spp[min(i, 3)] : sh.spp2_[clamp(i - 4, 0, 11)]; }
vec4 spCv(int i) { return (i < 4) ? sh.spc[min(i, 3)] : sh.spc2_[clamp(i - 4, 0, 11)]; }
// pA - точка вершины в виде кадра A (в нём снята карта и лежат источники света)
void lmVertex(vec3 pA) {
    v_lmuv = vec2(0.0);
    v_lmrc = vec4(0.0);
    v_lmst = uvec4(0u, 0xFFFFFFFFu, 0xFFFFFFFFu, 0u);
    if (!(sh.lmc.x > 0.5) || sh.lmb.y != 0u || v_lmid == 0u || v_lmid >= 65535u || in_w < 1.5) return;
    const ivec2 tb = ivec2(int(v_lmid & 255u) * 4, int(v_lmid >> 8u));
    const vec4 t0 = texelFetch(lmPoly, tb, 0);
    if (t0.w < -0.5) { v_lmst.x = 3u; return; }               // лампы карты до полигона не достают
    if (!(t0.w > 0.5)) return;                                // записи нет: свет считает пиксель, как раньше
    const vec4 t1 = texelFetch(lmPoly, tb + ivec2(1, 0), 0);
    const vec4 t2 = texelFetch(lmPoly, tb + ivec2(2, 0), 0);
    const vec4 t3 = texelFetch(lmPoly, tb + ivec2(3, 0), 0);
    const float cols1 = floor(t0.w);                          // дробная часть 0.5 - полигон плоский (маски ниже)
    const vec3 pr = vec3(dot(sh.v2r[0].xyz, pA) + sh.v2r[0].w, dot(sh.v2r[1].xyz, pA) + sh.v2r[1].w, dot(sh.v2r[2].xyz, pA) + sh.v2r[2].w);
    const vec3 rel = pr - t0.xyz;
    v_lmuv = vec2(t1.w, t2.w) + vec2(dot(rel, t1.xyz), dot(rel, t2.xyz));
    v_lmrc = vec4(t1.w, t2.w, t1.w + cols1, t2.w + t3.w);
    // сторона: глаз этой картинки в комнате (кадр B - его глаз в пространстве кадра A, как viewEye в dc_raster.frag)
    vec3 eyeV = vec3(0.0);
    if (pc.wt.w > 0.5 && (int(pc.prevMap.w + 0.5) & 4) == 0) eyeV = qrot(vec4(-pc.wq.xyz, pc.wq.w), -pc.wt.xyz);
    const vec3 eyeR = vec3(dot(sh.v2r[0].xyz, eyeV) + sh.v2r[0].w, dot(sh.v2r[1].xyz, eyeV) + sh.v2r[1].w, dot(sh.v2r[2].xyz, eyeV) + sh.v2r[2].w);
    v_lmst.x = (dot(t3.xyz, eyeR - pr) > 0.0) ? 1u : 2u;
    if (fract(t0.w) > 0.25) {
        // шар вокруг рамки полигона (с запасом на неровность, запекание проверило её): источник, чей радиус до шара не достаёт,
        // не достаёт ни до одной точки полигона - пиксель его не перебирает
        const float su2 = dot(t1.xyz, t1.xyz), sv2 = dot(t2.xyz, t2.xyz);
        const vec3 hu = (su2 > 1e-12) ? t1.xyz * (0.5 * cols1 / su2) : vec3(0.0);
        const vec3 hv = (sv2 > 1e-12) ? t2.xyz * (0.5 * t3.w / sv2) : vec3(0.0);
        const vec3 cR = t0.xyz + hu + hv;
        const float rad = length(hu + hv) * 1.5 + 64.0;
        const vec3 cV = vec3(dot(sh.r2v[0].xyz, cR) + sh.r2v[0].w, dot(sh.r2v[1].xyz, cR) + sh.r2v[1].w, dot(sh.r2v[2].xyz, cR) + sh.r2v[2].w);
        uint gm = 0u;
        const int ngl = int(sh.spare.x + 0.5) + int(sh.spare.w + 0.5);
        for (int j = 0; j < 32; j++) {
            if (j >= ngl) break;
            const vec4 g = glPv(j);
            const vec3 d = g.xyz - cV;
            const float rr = g.w + rad;
            if (dot(d, d) < rr * rr) gm |= 1u << uint(j);
        }
        uint sm = 0u;
        const int nsp = int(sh.spare.z + 0.5);
        for (int j = 0; j < 16; j++) {
            if (j >= nsp) break;
            const vec4 s = spPv(j);
            const float cw = spCv(j).w;
            float ext = 0.0;                                  // капсула: до её ближней точки ближе на половину оси
            if (cw > 0.5) {
                const float cs = floor(cw / 65536.0 + 1e-4);
                if (cs > 0.5) ext = length(sh.spa[clamp(int(cs + 0.5) - 1, 0, 6)].xyz);
            }
            const vec3 d = s.xyz - cV;
            const float rr = s.w + rad + ext;
            if (dot(d, d) < rr * rr) sm |= 1u << uint(j);
        }
        v_lmst.y = gm;
        v_lmst.z = sm;
    }
}

// 15.11.2026 (gpu_vk_raster.cpp DC_ZFIRST): положение вершины - одно и то же у прохода глубины и у основного прохода
// (проверка EQUAL), какой бы фрагментный шейдер ни стоял следом
invariant gl_Position;

void main() {
    v_rep = int(round(in_rep.x));
    v_repuv = in_rep.yz;
    v_glint = in_rep.w;
    const bool chrV = (int(round(in_info.w)) & (16 | 8388608)) != 0;   // F_ACTOR | F_CHAR
    // 13.11.2026 ночь: вещь комнаты с гладкими нормалями (pt_renderer.c DC_SMOOTH_EDGES, бит 12; не решётки 512/1024 и не полоса
    // слотов 8192, у них эти биты - данные) - в битах 16..31 метки её нормаль (gpu_vk_raster.cpp sm_nrm_frame), а не номер полигона
    const int smF = int(round(in_info.w));
    const bool smV = (smF & 4096) != 0 && (smF & (512 | 1024 | 8192)) == 0;
    v_lmid = (chrV || smV) ? 0u : (in_pair >> 16u);
    v_cn = ((chrV || smV) && (in_pair >> 16u) != 0u) ? octDec(in_pair >> 16u) : vec3(0.0);
    vec2 ndc = ((in_pos - pc.view.xy) / pc.view.zw) * 2.0 - 1.0;
    float w = max(in_w, 1e-6);
    // положение в видовом пространстве: обратная перспектива по PGXP w — та же
    // выкладка, что у перепроецирования кадра B (18.09: нужна теням)
    // 19.10.2026: и свету светящихся текстур (spare.x — их число), и бликам материалов (spare.y): прежде точка была только
    // в кадре с тенью лампы, вспышкой или отражением, и без них свет и блики гасли целиком
    const bool needView = sh.cfg.x > 0.5 || sh.flp.w > 0.0 || sh.rfc.w > 0.5 || sh.spare.x > 0.5 || sh.spare.y > 0.5 || sh.lmc.x > 0.5;
    v_view = (needView && in_w >= 1.5)     // 25.09: и для вспышки; вечер — и отражению
           ? vec3((in_pos.x - pc.wp.x) * w / pc.wp.w, (in_pos.y - pc.wp.y) * w / pc.wp.z, w)
           : vec3(0.0);
    if (pc.wt.w > 0.5 && in_w >= 1.5) {
        // 17.09.2026: frame warp (depth-carrying vertices only; 2D/HUD arrive with w = 1 and stay put)
        vec3 p = vec3((in_pos.x - pc.wp.x) * w / pc.wp.w, (in_pos.y - pc.wp.y) * w / pc.wp.z, w);
        bool actor = (int(round(in_info.w)) & 16) != 0;
        // 06.12.2026: шкала здоровья над динозавром (gpu_vk_raster.cpp dcvk_hpbars_dma, F_HUDW - бит 26): in_uv - путь от вершины до
        // точки корня его скелета в единицах вида кадра A. Строка корня (или его пара) ведёт эту точку, шкала идёт за ней без поворота
        const vec3 hoff = ((int(round(in_info.w)) & 67108864) != 0) ? vec3(in_uv, 0.0) : vec3(0.0);
        p += hoff;
        const vec3 pa = p;                                          // her point of frame A
        bool arw = false;                                           // 29.10.2026 (разбор 2): вершину сдвинула строка актёра
        const bool pairs = sh.pq.x > 0.5;
        const bool hturn = !pairs && actor && sh.hc.w > 0.5 && !(pc.wd.w > 0.5);
        vec3 nB = v_cn;                                             // 10.11 ночь: нормаль персонажа - с костями и строками актёров
        if (pairs) {
            // 26.10.2026: ПАРЫ КУСКОВ - кусок модели идёт свою долю пути к тому же куску следующего такта (свои строки матрицы);
            // вершина без метки или кусок без пары стоит, как в кадре A
            const int idx = int(in_pair & 0x1FFFu) - 1;
            if (idx >= 0 && int((in_pair & 0xFFFFu) >> 13) == int(sh.pq.y + 0.5) && idx < int(sh.pq.z + 0.5)) {
                const int r = idx * 3;
                p = vec3(dot(sh.pr[r].xyz, pa) + sh.pr[r].w, dot(sh.pr[r + 1].xyz, pa) + sh.pr[r + 1].w,
                         dot(sh.pr[r + 2].xyz, pa) + sh.pr[r + 2].w);
            }
        } else if (actor && pc.wd.w > 0.5) {
            // 20.09.2026: AIMING - she turns with the camera, so her picture of frame A stays where it is
            // (rotating her with the world made the arm and the gun zigzag every other presented frame)
            // 25.10.2026: her bones still go their share of the way to the next pose, relative to her body
            if (in_rep.w < -0.5) {
                const int bi = int(-in_rep.w + 0.5) - 1;
                if (bi >= 0 && bi < 16 && sh.bt[bi].w > 0.5) { p = qrot(sh.bq[bi], p) + sh.bt[bi].xyz; nB = qrot(sh.bq[bi], nB); }
            }
        } else {
            // 19.10.2026: HER OWN TURN between the game's ticks - about her vertical axis by her share of the turn from
            // this tick to the next (walking after the camera she turned back with the world here, then jumped ahead
            // on the tick: the shake while turning the camera; standing she turned in steps of the tick)
            // 20.10.2026: HER ARMS, HANDS (WITH THE GUN) AND HEAD between the game's ticks - the share of the way from this
            // tick's pose to the next one, relative to her body (in_rep.w = -(bone + 1); the arm with the gun strobed while
            // aiming up and down: the camera moved every frame, the pose only every tick)
            if (actor && in_rep.w < -0.5) {
                const int bi = int(-in_rep.w + 0.5) - 1;
                if (bi >= 0 && bi < 16 && sh.bt[bi].w > 0.5) { p = qrot(sh.bq[bi], p) + sh.bt[bi].xyz; nB = qrot(sh.bq[bi], nB); }   // 25.10: all 15 bones
            }
            // 29.10.2026: ВРАГИ И NPC - узел актёра (in_rep.w = -(65 + слот * 24 + узел), без F_ACTOR) идёт долей пути от позы этого
            // такта к позе следующего (gpu_vk_raster.cpp actor_warp_make): pr[2r] - кватернион, pr[2r + 1] - перенос, w > 0.5 - есть;
            // её доворот и ход пивота им не добавляются, дальше - только камера
            if (!actor && sh.pq.w > 0.5 && in_rep.w < -64.5) {
                const int ar = int(-in_rep.w + 0.5) - 65;
                // 30.10.2026: строки 240..275 - куски туннеля (piece_warp_make), тот же счёт
                if (ar >= 0 && ar < 276 && sh.pr[ar * 2 + 1].w > 0.5) {
                    p = qrot(sh.pr[ar * 2], p) + sh.pr[ar * 2 + 1].xyz; arw = true; nB = qrot(sh.pr[ar * 2], nB);
                }
            }
            if (hturn) p = sh.hc.xyz + qrot(sh.hq, p - sh.hc.xyz);
            if (actor) p += pc.wd.xyz;                              // Regina rides with the camera pivot
            p = qrot(pc.wq, p) + pc.wt.xyz;
        }
        p -= hoff;                                                  // 06.12: шкала здоровья - снова её вершина, лицом к камере
        // clip space without dividing by the new depth: the GPU clips what went behind the camera
        vec2 cxy = vec2(((pc.wp.x - pc.view.x) / pc.view.z * 2.0 - 1.0) * p.z + 2.0 * pc.wp.w * p.x / pc.view.z,
                        ((pc.wp.y - pc.view.y) / pc.view.w * 2.0 - 1.0) * p.z + 2.0 * pc.wp.z * p.y / pc.view.w);
        // 04.11.2026 (игрок, слот 0: у стены в кадрах между тактами стена пропадала целиком): с тонкой камерой (K < 20) вершины
        // кадра A лежат до плоскости 12 и в кадре B уходят за камеру; min() ломал линейность z - видеокарта резала треугольник
        // не у камеры, а глубоко в нём. Постоянное z = K режет ровно по w = K. K 128 (DC_CAM_THIN=0) - как было
        float zw = (DC_DEPTH_K < 20.0) ? DC_DEPTH_K : min(DC_DEPTH_K, p.z * 0.999);
        zw *= 1.0 + in_color.a * 2e-7;
        if ((int(round(in_info.w)) & 2) != 0) zw *= 1.0002;
        gl_Position = vec4(cxy, zw, p.z);
        v_uv = in_uv;
        v_color = in_color.rgb;
        v_info = ivec4(round(in_info));
        if (DC_TWZ_AO_K > 1.0 && in_color.a < -4000.5) v_info.w |= 33554432;   // ⭐ 01.12: twin_lose запекания (F_TWZ)
        v_uvp = in_uv;
        // 18.09 вечер: видовая точка кадра B отдаётся в ЕГО пространстве (уже
        // повёрнутая). Отдавать её в старом нельзя: интерполируется она по
        // НОВОЙ проекции, и внутри крупных полигонов пола значения разъезжались
        // — по кадру шли чёрные квадраты. Фрагментная ступень вернёт её назад
        // тем же кватернионом: карта теней снята в старом пространстве.
        // 29.10.2026 (разбор 2): карта теней снята с позы кадра A - вершина, сдвинутая строкой актёра, отдаёт для тени свою точку
        // кадра A через камеру (shadowViewPoint снимет камеру), иначе тень на теле ехала бы и прыгала назад раз в такт. Только когда
        // фрагмент берёт тень (как dc_raster.frag: лампы в кадре и не F_CHAR или DC_SHADOW_SELF=1); без неё - сдвинутая (вспышка, свет)
        // 04.11.2026 (слот 19): wt.w > 1.5 - карта лампы снята с заслонившими на эту же долю пути (dc_shadow.vert): точка тени -
        // сдвинутая, как у всех (иначе на движущемся куске тень стояла бы на месте такта)
        const bool arsh = arw && sh.cfg.x > 0.5 && ((int(round(in_info.w)) & 8388608) == 0 || sh.cfg2.x > 0.5) && pc.wt.w < 1.5;
        const vec3 pv = arsh ? qrot(pc.wq, pa) + pc.wt.xyz : p;
        if (needView) v_view = (pairs || hturn) ? pa : pv;  // 19.10: her point of frame A as is (dc_raster.frag shadowViewPoint)
        // 10.11 ночь: нормаль - в том же пространстве, что точка для фрагментной ступени (камеру она снимает сама): точка кадра A -
        // нормаль кадра A, иначе - повёрнутая костями и строкой актёра
        v_cn = (pairs || hturn || arsh) ? v_cn : nB;
        lmVertex(pa);                                        // 15.11.2026: место в карте света - по точке кадра A
                                                             // 26.10: и у пар кусков - камера кадра B единичная
        // 18.09.2026 (вечер): v_view здесь НЕ обнуляется. Кадр B рисует вершины
        // прошлого кадра, и v_view посчитан выше в ЕГО видовом пространстве —
        // ровно там, где снята карта теней. Обнуление гасило тень на каждом
        // втором кадре, и тень мигала ровно при движении камеры.
        return;
    }
    // Depth = K/w (2026-08-16). The previous depth (linear in view-w) was
    // NOT screen-linearly interpolatable: hardware interpolates z/w, and a
    // quantity linear in w interpolated across a polygon with a large depth
    // span lands off its true per-pixel value — a wall quad's interpolated
    // depth could beat a pipe standing in front of it at some camera angles
    // ("труба уходит в стену"), and at distance the error exceeded the
    // separation between surfaces entirely (per-pixel flicker growing with
    // range). K/w IS affine in 1/w, so z_clip = K (constant) divided by
    // w_clip = w interpolates to the EXACT per-pixel K/w everywhere: near
    // (small w) -> depth ~1, far -> ~0, GREATER_OR_EQUAL keeps the nearer
    // surface; truly coplanar decals still share w -> equal depth -> draw
    // order resolves, no z-fight. D32_SFLOAT keeps 1/w precision at range.
    // Geometry nearer than w=K clamps to depth ~1 and resolves by order.
    // PAINTER TIEBREAKER (in_color.a = per-triangle submit order): later
    // primitives get ~2e-7 more depth per step, so coplanar decals drawn
    // after their base surface (opaque wall signs, floor hatches, blood)
    // win the tie exactly like PS1 painter order, while real surface
    // separations stay orders of magnitude larger than the accumulated
    // bias. Semi prims additionally get +0.02% (decals over geometry).
    float zc = min(DC_DEPTH_K, w * 0.999);
    // (2026-08-30: tried step 6e-7 w/cap for wall attachments — made the
    // room-name sign sink DEEPER: its wall is drawn later, so a bigger step
    // favors the wall. Reverted; the attachment fix needs prim-dump data.)
    zc *= 1.0 + in_color.a * 2e-7;
    if ((int(round(in_info.w)) & 2) != 0) zc *= 1.0002;
    // 06.12.2026 ночь: не дальше глубины 1 (DC_DEPTH_CAP, выше) - иначе плоский полигон поздно в кадре видеокарта отсекает
    if (DC_DEPTH_CAP > 0.5) zc = min(zc, w);
    // 05.11.2026 ночь: полоса быстрых слотов (флаг F_UIEDGE, бит 13) идёт конвейером 11 - у него проверка глубины; глубина 1
    // (ближе всего) - проверка проходит всегда, интерфейс поверх мира
    if ((int(round(in_info.w)) & 8192) != 0) zc = w;
    gl_Position = vec4(ndc * w, zc, w);
    v_uv = in_uv;
    v_color = in_color.rgb;
    v_info = ivec4(round(in_info));
    // 02.11.2026: плоский полигон без глубины PGXP (меню, текст, HUD) - бит 24: фильтр текстур его не берёт (dc_raster.frag texFilt)
    if (in_w < 1.5) v_info.w |= 16777216;
    if (DC_TWZ_AO_K > 1.0 && in_color.a < -4000.5) v_info.w |= 33554432;   // ⭐ 01.12: twin_lose запекания (F_TWZ, aoMaskOut)
    v_uvp = in_uv;
    lmVertex(vec3((in_pos.x - pc.wp.x) * w / pc.wp.w, (in_pos.y - pc.wp.y) * w / pc.wp.z, w));   // 15.11.2026: место в карте света
}
