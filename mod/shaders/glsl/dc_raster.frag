#version 460
#ifndef DC_SAFE
#extension GL_EXT_nonuniform_qualifier : require
#endif
// DC GPU raster backend — fragment stage.
// PS1 texel pipeline transplanted from the CPU fast spans (gpu_sw_renderer.c)
// and dc.rchit: CLUT decode from the VRAM snapshot, texture window, color
// modulation ((t8 * mod8) >> 7 with saturation), 4x4 ordered dither, and the
// per-texel semi-transparency split: the SAME primitive carries opaque
// (bit15=0) and blended (bit15=1) texels, so semi prims render in two passes
// selected by pc.params.x — pass 0 keeps opaque texels (blending off, depth
// write on), pass 1 keeps bit15 texels (pipeline blend state on, no depth
// write). Blend math itself lives in the pipeline blend state.

layout(binding = 0) uniform usampler2D vramTex;
// Hi-res font atlas (DC_FONT_HIRES, default x4): the game's 4bpp font page
// (768,0) rebuilt from the TTF at S times the texel density. Per texel:
//   a = coverage (body + outline), r = body share of that coverage,
//   g = grey index / 15 for the body (vertical gradient), b = 1 -> cell is
//   NOT ours: fall through to the VRAM texel path.
// Colours still come from the primitive's CLUT (body index by g, outline
// index 1), so palette-driven text colours and flashes keep working.
layout(binding = 1) uniform sampler2D fontHi;
// Previous hi-res frame (15.09.2026, gpu_vk_raster.cpp s_prevImg): the briefing terminal lays a
// half-transparent copy of the PREVIOUS frame (15 bpp quads over the display buffer) on every
// frame. From the 1x VRAM that copy carried the software raster's picture - the doctor's bust
// squeezed by the widescreen GTE - over our hi-res bust: two busts. With prevMap.z = 1 a 15 bpp
// texel inside prevRect takes its COLOUR from our previous hi-res frame; transparency and bit 15
// still come from VRAM.
layout(binding = 2) uniform sampler2D prevTex;

// 25.09.2026: MSAA «по выборкам» (dc_raster_ss.frag.spv, -DDC_SAMPLE_SHADING): гладкие входы берутся в точке каждой
// выборки, шейдер работает на выборку — сглаживаются и края прозрачных текселей (решётки, сетки).
#ifdef DC_SAMPLE_SHADING
layout(location = 0) sample  in vec2 v_uv;
layout(location = 1) sample  in vec3 v_color;
#else
layout(location = 0)      in vec2 v_uv;
layout(location = 1)      in vec3 v_color;
#endif
layout(location = 2) flat in ivec4 v_info;   // tpage, clut_x, clut_y, flags
layout(location = 3) flat in vec2  v_uvp;    // stable prim identity (UV of provoking vertex)
#ifdef DC_SAMPLE_SHADING
layout(location = 4) sample  in vec3 v_view;
#else
layout(location = 4)      in vec3  v_view;   // положение в видовом пространстве (тени)
#endif
// 25.09.2026 вечер: СВЕЧЕНИЕ ИСТОЧНИКОВ И ОТРАЖЕНИЯ (gpu_vk_raster.cpp fx_geom_pass). Этот же текст, собранный с
// DC_FX_PASS (dc_fx.frag.spv, вершины — dc_fx.vert), рисует проходы свечения (1) и отражения (2) — цвет текселя как обычно,
// а вывод — свой (см. конец разбора текселя). Основной проход берёт готовое отражение с биндинга 5 на полу «блестит».
// 24.10.2026: число мест в массиве repTex задаёт программа (gpu_vk_raster.cpp s_trepCap, константа специализации): у Intel
// в фрагментном шейдере не больше 64 сэмплеров, 512 мест ломали драйвер на первом кадре. Без константы - 512, как было.
layout(constant_id = 0) const int DC_REP_N = 512;
// 25.10.2026: ЛЁГКИЕ КОНВЕЙЕРЫ ПО ОПЦИЯМ (gpu_vk_raster.cpp RasterSpec): программа собирает конвейеры растра с опциями меню -
// что опция выключила, того в шейдере нет вовсе (меньше регистров: основной проход слабой карты быстрее). Картинка та же:
// без опции эти ветки и так не шли (их выключатели ниже остались). Без констант - всё, как было.
layout(constant_id = 1) const bool DC_F_SHADOW = true;   // GRAPHICS -> Shadows: тени ламп и луна (без опции sh.cfg.x = 0)
layout(constant_id = 2) const bool DC_F_MATER  = true;   // GRAPHICS -> Materials: отражение пола, блики, свет светящихся текстур
                                                         // (без опции rfc.w, spare.y, spare.x/w = 0), рельеф металла
// 30.10.2026 (план скорости, пункт 15): без Materials рельеф металла у вспышки (поздний вызов metalRelief в блоке вспышки)
// держит производные текстуры живыми через весь шейдер. В кадре без вспышки программа берёт конвейеры с false
// (gpu_vk_raster.cpp s_pipesNF): вызова нет, регистров меньше (RGA, gfx1035: 75 -> 62). Ветка там и так не идёт (flp.w = 0).
layout(constant_id = 4) const bool DC_F_FLASH_RELIEF = true;
// 15.11.2026 (игрок о слабых ПК: «пиксель дороже. Так сделаем, чтобы было, как в старой игре»; gpu_vk_raster.cpp s_pipesNF,
// бит 8 опций, DC_RASTER_LEAN): СВЕТ ВСПЫШКИ И СВОЙ СВЕТ КОМНАТЫ (relight). В кадре, где нет ни вспышки, ни карты relight, эти
// ветки и так не идут, но держат в шейдере свои входы и регистры. С false их в шейдере нет вовсе: остаётся тексель × цвет
// вершины и то, что включено опциями. Картинка та же бит в бит. Без константы - всё, как было.
layout(constant_id = 5) const bool DC_F_LIGHTS = true;
// 15.11.2026 (игрок: «Тени только на динамических объектах... Вся статика, вся комната, прочее, оно с запеченным светом»;
// gpu_vk_raster.cpp DC_SHADOW_OCC_FIRST): ТЕНЬ ЛАМПЫ - СНАЧАЛА «ЕСТЬ ЛИ ЗАСЛОНИВШИЙ». Свет комнаты запечён, лампа только
// отнимает там, где персонаж перекрыл путь до неё; а доля света ламп (12 расчётов lampE) считалась у каждой точки комнаты.
// С true точка сначала спрашивает карты теней ламп (вне конуса тел - сразу «нет») и долю света считает только там, где
// тень есть. Результат тот же: без заслонившего потеря света равна нулю. false - прежний порядок.
layout(constant_id = 6) const bool DC_F_OCC1 = true;
// 15.11.2026 (gpu_vk_raster.cpp DC_LM_VERTEX): место в карте света даёт вершинная ступень (dc_raster.vert lmVertex, v_lmuv /
// v_lmrc / v_lmst) - пиксель таблицу полигона не читает. false (и без константы) - прежний путь: таблицу читает каждая точка
layout(constant_id = 7) const bool DC_F_LMVS = false;
// 28.10.2026: полная маска выборок конвейера MSAA (2x - 3, 4x - 15, 8x - 255) для одного текселя на пиксель (main,
// DC_SAMPLE_LOOP). 0 - тексель на каждую выборку, как было (DC_MSAA_FAST=0).
#ifdef DC_SAMPLE_LOOP
layout(constant_id = 3) const int DC_MS_FULL = 0;
#endif
// 17.11.2026 (игрок, слот 7, ST109: «на полу ... очень тонкие зазоры ... В студии этого нет»): КРАЙ ПОЛИГОНА ПРИ MSAA БЕЗ
// «MSAA texture smoothing» (этот вариант - шейдер раз на пиксель). Пиксель на краю полигона покрыт частью выборок, а UV
// берётся в его центре, который лежит уже вне полигона: координата выходит за край, и у плиток пола с зеркальной текстурой
// (у общего края у обеих плиток u = 64) читается тексель соседней (63) - светлая точка или тёмный штрих на каждый тексель
// вдоль шва, на полу и стенах всей комнаты. Студия рисует без MSAA - там чисто. С константой (число выборок MSAA,
// gpu_vk_raster.cpp RasterSpec msEdge) у пикселя, покрытого частью выборок, UV берётся в середине покрытых выборок
// (стандартные места выборок Vulkan, сдвиг по производным): середина покрытых выборок лежит внутри полигона, тексель - свой.
// Пиксель, покрытый целиком, полоса слотов (F_UIEDGE, у неё свой край uiMlaa) и прочие варианты шейдера - как было.
// 0 (DC_MS_EDGE_UV=0) - как было.
layout(constant_id = 8) const int DC_MS_EDGE = 0;
// 08.12.2026 (игрок: «Спекулер, там, это вот все, что есть, когда материалы включаешь, опции материалов» - из HD): у текстуры из
// паков рельеф и зерно металла - по самой HD-картинке (metalRelief). false (gpu_vk_raster.cpp RasterSpec matHd, DC_MAT_HD=0) -
// по текселям игры под ней, как было
layout(constant_id = 9) const bool DC_MAT_HD = true;
#if !defined(DC_SAMPLE_SHADING) && !defined(DC_SAMPLE_LOOP) && !defined(DC_FX_PASS)
const vec2 MS_POS2[2] = vec2[2](vec2(0.75, 0.75), vec2(0.25, 0.25));
const vec2 MS_POS4[4] = vec2[4](vec2(0.375, 0.125), vec2(0.875, 0.375), vec2(0.125, 0.625), vec2(0.625, 0.875));
const vec2 MS_POS8[8] = vec2[8](vec2(0.5625, 0.3125), vec2(0.4375, 0.6875), vec2(0.8125, 0.5625), vec2(0.3125, 0.1875),
                                vec2(0.1875, 0.8125), vec2(0.0625, 0.4375), vec2(0.6875, 0.9375), vec2(0.9375, 0.0625));
#endif
// 25.10.2026: DC_SAFE - the safe shaders (gpu_vk_raster.cpp s_rasterSafe: the driver did not build the pipelines, or it cannot
// index a texture array per pixel): no non-uniform indexing, the array has one place, textures from mods are off
#ifdef DC_SAFE
#define DC_REPI(i) 0
#else
#define DC_REPI(i) nonuniformEXT(i)
#endif
#ifdef DC_FX_PASS
layout(location = 5) in float v_rfd;             // высота над полом (проход отражения)
// 06.10.2026: меш из mods отражается и заслоняет свечение своей картинкой (dc_mesh_fx.vert; у потока dc_fx.vert даёт −1)
layout(location = 6) flat in int v_rep;
layout(location = 7) in vec2 v_repuv;
layout(binding = 8) uniform sampler2D repTex[DC_REP_N];
#else
// 05.10.2026: ТЕКСТУРЫ PNG ИЗ MODS (gpu_vk_raster.cpp TEXREP): номер картинки в массиве и место в ней; цвет — из картинки,
// прозрачность — её альфа, полупрозрачность текселя (бит 15) — как у текселя игры под ней
layout(location = 5) flat in int v_rep;
#ifdef DC_SAMPLE_SHADING
layout(location = 6) sample in vec2 v_repuv;
#else
layout(location = 6) in vec2 v_repuv;
#endif
layout(location = 7) in float v_glint;           // 12.10.2026: блеск предметов — место вдоль диагонали предмета 1..2, 0 — не предмет
layout(binding = 8) uniform sampler2D repTex[DC_REP_N];
layout(binding = 5) uniform sampler2D reflTex;   // отражение пола — цель прохода отражения (половинное разрешение)
layout(binding = 6) uniform sampler2D moonPF;    // 25.09 ночь: лунная тень, сглаженная заранее: rg — размытая (доля, доля·глубина), ba — резкая
layout(binding = 7) uniform sampler2DArray shadowPF;   // 27.09 (2): пирамида карт теней ламп — r доля заслонённого, g доля × расстояние / 4096
// 09.11.2026: ЗАПЕЧЁННЫЙ СВЕТ ЛАМП КОМНАТЫ (gpu_vk_raster.cpp lm_*): номер полигона модели комнаты (0 - нет), свет в текселе
// карты (rgb), какие лампы тексель видят (маска, бит b - лампа b запекания), где полигон в карте (4 текселя на номер)
layout(location = 8) flat in uint v_lmid;
layout(binding = 9) uniform sampler2D lmTex;
layout(binding = 10) uniform usampler2D lmMask;
layout(binding = 11) uniform sampler2D lmPoly;
// 15.11.2026 (DC_F_LMVS): место в карте света из вершины - см. dc_raster.vert
layout(location = 10)      in vec2  v_lmuv;
layout(location = 11) flat in vec4  v_lmrc;
layout(location = 12) flat in uvec4 v_lmst;
// 10.11.2026 ночь: гладкая нормаль вершины персонажа (вид кадра A; dc_raster.vert v_cn, gpu_vk_raster.cpp rl_chr_frame); 0 - нет
#ifdef DC_SAMPLE_SHADING
layout(location = 9) sample in vec3 v_cn;
#else
layout(location = 9) in vec3 v_cn;
#endif
#endif

// 18.09.2026: карта теней — глубина сцены, снятая из точки лампы игры.
// Слой на лампу: ламп в кадре может быть несколько, их тени умножаются.
layout(binding = 3) uniform sampler2DArray shadowMap;
layout(binding = 4, std140) uniform ShadowUBO {
    mat4 vp[4];       // видовая точка нашей камеры -> отсечённое пространство лампы
    vec4 par[4];      // x — сила, y/z — A и B (глубина карты -> расстояние), w — размер источника в UV·расстояние
    vec4 lpos[4];     // xyz — лампа в видовом пространстве, w — её радиус
    vec4 cfg;         // x — число ламп, y — смещение (мировых единиц), z — 1/размер карты, w — отладка
    vec4 cfg2;        // x — тень на самом персонаже (0 — выкл), y — её множитель смещения
    vec4 flp;         // 25.09: вспышка выстрела/взрыва — точка в видовом пространстве, w = радиус (0 — нет)
    vec4 flc;         //        цвет × яркость, w = «обтекание» (сколько света заходит за край грани)
    vec4 mdir;        // 25.09 вечер: ЛУНА — направление на неё в видовом пространстве, w = её слой карты (-1 — луны нет)
    vec4 mcol;        //        цвет × сила света, w = «обтекание» (27.09 вечер: w < 0 — персонажи по граням, обтекание −1 − w)
    vec4 rfp;         // 25.09 вечер: ОТРАЖЕНИЯ — плоскость пола в видовом пространстве: xyz нормаль (к камере), w = d (n·p = d)
    vec4 rfc;         //        x (не занято с 25.09 ночи), y (не занято), z допуск по высоте над плоскостью, w > 0.5 — включено
    vec4 rfm0;        // 25.09 ночь: МАТЕРИАЛЫ пола — x/y кафель: сила, размытие; z/w металл: сила, размытие (пиксели цели)
    vec4 rfm1;        //        x/y глянец (мокрый пол): сила, размытие; z — металл окрашивает отражение своим цветом (0..1);
                      //        w — 27.09: металл светлеет только от отражённого (без постоянной доли отблеска)
    vec4 mpf;         // 25.09 ночь: ЛУНА ГЛАДКОЙ ТЕНЬЮ — x > 0.5 вкл (биндинг 6), y зазор до полного размытия, z смещение, w ширина перехода (ед.)
    vec4 spare;       // x — число источников света от светящихся текстур (25.09 поздно); y > 0.5 — блики материалов, z — ламп для них
    vec4 glp[8];      //        их точки в видовом пространстве кадра A, w = радиус
    vec4 glc[8];      //        цвет × сила, w = «обтекание»
    vec4 msp;         // 25.09 ночь: БЛИКИ МАТЕРИАЛОВ — x/y кафель: степень, сила; z/w металл: степень, сила
    vec4 msp2;        //        x/y глянец: степень, сила; z — металл в свой цвет (0..1); w — доля бликов от светящихся текстур
    vec4 spp[4];      //        лампы игры для бликов: точка в видовом пространстве кадра A, w = радиус
    vec4 spc[4];      //        их цвет × сила
    vec4 senv;        //        xyz — «вверх» комнаты (к потолку) в видовом пространстве, w > 0.5 — есть
    vec4 msp3;        //        отблеск окружения: x кафель, y металл, z глянец (доля от 120 уровней)
    vec4 vcfg;        // 27.09: объёмный свет (dc_vol_common.glsl) — здесь не читается, только ради раскладки блока
    vec4 v2r[3];
    vec4 r2v[3];
    vec4 vspare;
    vec4 vlp[8];
    vec4 vlc[8];
    vec4 lsh[4];      // 27.09: ТЕНИ ОТ ЛАМП-ТЕКСТУР — эллипс мягкости слоя карты: xy — первый столбец, zw — второй (1 0 0 1 — круг)
    // 27.09 (2): ТЕНИ БЕЗ ЗЕРНА И ДОЛЯ СВЕТА (игрок: «тени шумные и не совсем точные, от нескольких источников сложение не
    // реалистично») — пирамида карты (биндинг 7) вместо выборок с поворотом; тень лампы отнимает только её долю света
    vec4 spf;         //        x > 0.5 — новый путь, y — доля общего (запечённого) света комнаты, z — смещение (ед.), w — переход (ед.)
    vec4 spw;         //        сила света лампы каждого слоя (для доли)
    vec4 sps;         //        x — ламп «только свет» (без своей тени), y — обтекание граней, z/w — запас
    vec4 skA[4];      //        полуоси полутени слоя в плоскости карты (UV · расстояние): xy — длинная, zw — короткая
    vec4 slp[8];      //        лампы без своей тени: точка в виде кадра A + радиус
    vec4 slw[2];      //        их сила
    // 27.09 вечер: ШЕРОХОВАТЫЙ МЕТАЛЛ (см. ниже) — x шероховатость (0 — гладкий, как было), y сила рельефа из текстуры,
    // z матовость ржавчины и грязи, w зерно текселя; все 0 — как было
    vec4 mrg;
    vec4 veilV[4];    // 28.09 (6): пелена игры (dc_vol_common.glsl); 08.12.2026: её читает блок бликов (specUnderVeil, DC_SPEC_VEIL)
    // 12.10.2026: БЛЕСК ПРЕДМЕТОВ — x сила (0 — выкл), y где полоса (0..1 вдоль диагонали предмета), z общий отсвет, w полуширина
    vec4 glint;
    vec4 rfx;         // 04.11.2026: x - до скольких единиц над плоскостью проход отражения отбрасывает пол (0 - 3, как было);
                      // 20.11.2026 ночь: y = 1 - тени разных ламп умножаются (DC_SHADOW_MUL; «ДОЛЯ СВЕТА»);
                      // 08.12.2026 ночь: z = 1 - блики материалов гаснут под пеленой игры (DC_SPEC_VEIL, specUnderVeil); w - запас
    // 19.10.2026: СВЕТ СВЕТЯЩИХСЯ ТЕКСТУР, источники 9..16 (первые 8 — glp/glc; сколько здесь — spare.w): точка вида кадра A +
    // радиус и цвет × сила + обтекание, как у glp/glc. Пыль берёт только первые 8; дымка - все по своей доле (28.10, ghz).
    vec4 glp2[8];
    vec4 glc2[8];
    vec4 hq;          // 19.10.2026: её доворот в кадрах между тактами (dc_raster.vert); здесь нужен только hc.w
    vec4 hc;
    vec4 rsv536[801]; // 536..3739: её скелет, пары кусков (dc_raster.vert) - здесь не читается, только ради раскладки
    // 28.10.2026: источники 17..32 (gpu_vk_raster.cpp gl_room_out, SH_UBO_GL3; сколько всего за первыми 8 - spare.w) и доля
    // дымки всех 32 мест (dc_vol_common.glsl ghz) - здесь не читается
    vec4 glp3[16];
    vec4 glc3[16];
    vec4 ghz[8];
    // 09.11.2026: лампы игры для бликов 5..16 (первые 4 - spp/spc; сколько всего - spare.z, до 16): точка вида кадра A + радиус
    // блика и цвет × сила, как у spp/spc (gpu_vk_raster.cpp SH_UBO_SPEC)
    vec4 spp2[12];
    vec4 spc2[12];
    // 09.11.2026: ЗАПЕЧЁННЫЙ СВЕТ ЛАМП КОМНАТЫ (gpu_vk_raster.cpp SH_UBO_LM): x > 0.5 - карта этого кадра, y - множитель силы
    // запечённого, z - сколько поправок, w - доля карты (новая входит за 0.5 с); lmb.x - биты источников 0..31 (glP), чей свет
    // уже в карте; поправки - лампы, чей свет сейчас не такой, как при запекании: точка вида кадра A + радиус и разница цвета,
    // w - номер лампы запекания (бит маски). 10.11.2026: lmb.y = 1 - карта RELIGHT (свой свет комнаты вместо нарисованного,
    // lm_relight_frame), lmb.z = 1 - свет светящихся текстур на ней прибавлять, lmb.w = 1 - луну прибавлять
    vec4 lmc;
    uvec4 lmb;
    vec4 lmdp[8];
    vec4 lmdc[8];
    // 09.11.2026: ФОРМА ЛАМП ИЗ lights.json СТУДИИ (gpu_vk_raster.cpp SH_UBO_SPA): половина оси капсулы в виде кадра A; номер оси
    // + 1 - в w цвета лампы блика (spc: × 65536, остаток - радиус сферы источника)
    vec4 spa[7];
    // ⭐ 27.11.2026 (игрок, слот 64: «все динамические объекты сразу же на них они действуют. В зависимости от дальности своей»):
    // СЛОИ КАРТЫ 4..7 - хвост блока за 16 КБ (gpu_vk_raster.cpp SH_UBO_L4): матрица, параметры, точка лампы, эллипс мягкости,
    // полуоси полутени и сила света - как у слоёв 0..3 (vp, par, lpos, lsh, skA, spw); читать через shVP..shSpw
    mat4 vp4[4];
    vec4 par4[4];
    vec4 lpos4[4];
    vec4 lsh4[4];
    vec4 skA4[4];
    vec4 spw4;
    // ⭐ 29.11.2026 (игрок, слот 64: «С тенями на стенах ты не решил... Свет просто светит. Тень распространяется на полигоны»):
    // КУБИЧЕСКИЕ КАРТЫ ЛАМП (gpu_vk_raster.cpp SH_UBO_CVP..; pt_renderer.c sh_cube_on). У лампы слота i шесть граней по осям
    // комнаты (+X -X +Y -Y +Z -Z), грань fi = i * 6 + f: cvp - её матрица, cskA - полуоси полутени в её плоскости (UV грани ·
    // расстояние), ctile - четверть слоя карты под неё (слой * 4 + четверть; < 0 - в грани заслонивших нет), cC - три строки «вид
    // кадра A -> комната минус точка карты» лампы, ccfg: x > 0.5 - кубический режим, y - предел уровня пирамиды, zw - A и B глубины.
    // 29.11.2026 (окна граней по группам, pt_renderer.c CW_K): cvp и cskA - по ЧЕТВЕРТЯМ слоёв (матрица окна), ctile[грань] =
    // первая четверть + 64 * сколько их
    mat4 cvp[48];
    vec4 cskA[48];
    vec4 ctile[12];
    vec4 cC[24];
    vec4 ccfg;
} sh;
mat4  shVP(int i)   { return (i < 4) ? sh.vp[clamp(i, 0, 3)]   : sh.vp4[clamp(i - 4, 0, 3)]; }
vec4  shPar(int i)  { return (i < 4) ? sh.par[clamp(i, 0, 3)]  : sh.par4[clamp(i - 4, 0, 3)]; }
vec4  shLpos(int i) { return (i < 4) ? sh.lpos[clamp(i, 0, 3)] : sh.lpos4[clamp(i - 4, 0, 3)]; }
vec4  shLsh(int i)  { return (i < 4) ? sh.lsh[clamp(i, 0, 3)]  : sh.lsh4[clamp(i - 4, 0, 3)]; }
vec4  shSkA(int i)  { return (i < 4) ? sh.skA[clamp(i, 0, 3)]  : sh.skA4[clamp(i - 4, 0, 3)]; }
float shSpw(int i)  { return (i < 4) ? sh.spw[clamp(i, 0, 3)]  : sh.spw4[clamp(i - 4, 0, 3)]; }
vec4 glP(int i) { return (i < 8) ? sh.glp[min(i, 7)] : (i < 16) ? sh.glp2[clamp(i - 8, 0, 7)] : sh.glp3[clamp(i - 16, 0, 15)]; }
vec4 glC(int i) { return (i < 8) ? sh.glc[min(i, 7)] : (i < 16) ? sh.glc2[clamp(i - 8, 0, 7)] : sh.glc3[clamp(i - 16, 0, 15)]; }
vec4 spP(int i) { return (i < 4) ? sh.spp[min(i, 3)] : sh.spp2[clamp(i - 4, 0, 11)]; }
vec4 spC(int i) { return (i < 4) ? sh.spc[min(i, 3)] : sh.spc2[clamp(i - 4, 0, 11)]; }

#ifndef DC_FX_PASS
#ifndef DC_LEAN
// ===== 10.11.2026 ночь: СВЕТ ЛАМП КОМНАТЫ НА ПЕРСОНАЖАХ (relight; gpu_vk_raster.cpp rl_chr_frame, rl_chr_row) =====
// Игрок: «давай на персонажах тоже включи. Эффект света. Только нормали сгладь для освещения у персонажей. Сделай smooth normals...
// по принципу материалов остальных... именно диффуз текстуру... Кожа, одежда, волосы, там, глаза. У динозавров... кожа их. Как у
// ящериц». Те же лампы, что запечены в модель комнаты (строка lmdp[1].z образа lmPoly): ambient + отражённый + направленные + лампы
// с конусом, формулой запекания (rl_texel: спад 1 - d/R, косинус, пучок), без теней стен; по гладкой нормали v_cn. Текстура × свет
// вместо света игры в вершинах (как полигон комнаты, до 255/128), мягкость терминатора и блик - по материалу текселя.
vec3 rlX(vec3 p) { return vec3(dot(sh.v2r[0].xyz, p) + sh.v2r[0].w, dot(sh.v2r[1].xyz, p) + sh.v2r[1].w, dot(sh.v2r[2].xyz, p) + sh.v2r[2].w); }
vec3 rlR(vec3 n) { return vec3(dot(sh.v2r[0].xyz, n), dot(sh.v2r[1].xyz, n), dot(sh.v2r[2].xyz, n)); }
vec4 rlRow(int x, int row) { return texelFetch(lmPoly, ivec2(x, row), 0); }
float rlEdge(float a, float i, float o) {
    if (a <= i) return 1.0;
    if (a >= o) return 0.0;
    const float t = (o - a) / max(o - i, 1e-6);
    return t * t * (3.0 - 2.0 * t);
}
// пучок лампы-прожектора в точке (r = точка - центр лампы), как rl_spot_at
float rlSpot(int b, int row, vec3 r) {
    const vec4 t2 = rlRow(10 + b * 8, row), t3 = rlRow(11 + b * 8, row), t4 = rlRow(12 + b * 8, row), t5 = rlRow(13 + b * 8, row);
    const float z = dot(r, t2.xyz);
    if (z <= 0.0) return 0.0;
    const float x = dot(r, t3.xyz), y = dot(r, t4.xyz);
    const bool rect = t5.z > 0.5;
    vec2 io, oo;
    for (int i = 0; i < 2; i++) {
        const float an = (rect && i == 1) ? t3.w : t2.w, ar = (rect && i == 1) ? t5.y : t5.x;
        const float a = clamp(an, 1.0, 89.0), sf = clamp(t4.w, 0.0, a), h = max(ar, 0.0) * 0.5;
        oo[i] = h + z * tan(radians(a));
        io[i] = h + z * tan(radians(a - sf));
    }
    if (!rect) return rlEdge(length(vec2(x, y)), io.x, oo.x);
    return rlEdge(abs(x), io.x, oo.x) * rlEdge(abs(y), io.y, oo.y);
}
// цвет точки персонажа (0..255): alb8 - тексель (диффуз), vp / eyeVp - точка и глаз кадра A, nV - гладкая нормаль (вид кадра A)
vec3 rlChrLit(vec3 alb8, bool regina, vec3 vp, vec3 eyeVp, vec3 nV) {
    const int row = int(sh.lmdp[1].z + 0.5);
    const vec3 P = rlX(vp), V = normalize(rlX(eyeVp) - P), N = normalize(rlR(nV));
    // материал по цвету текселя: 1 - кожа (оттенок от красного к жёлтому, умеренная насыщенность), 2 - волосы (у неё: красные,
    // насыщенные), 0 - одежда (у неё всё прочее), 3 - кожа ящера (у прочих всё, что не кожа человека)
    const vec3 a = alb8 / 255.0;
    const float mx = max(a.r, max(a.g, a.b)), mn = min(a.r, min(a.g, a.b));
    const float sat = mx > 0.02 ? (mx - mn) / mx : 0.0, lum = dot(a, vec3(0.299, 0.587, 0.114));
    const float hue = (a.r >= a.g && a.r >= a.b && mx - mn > 0.01) ? (a.g - a.b) / (mx - mn) : -1.0;
    float wr = 0.3, ks = 0.0, shn = 8.0, rim = 0.0;
    if (sh.lmdp[1].w > 0.5) {
        if (hue >= 0.15 && hue <= 0.8 && sat >= 0.12 && sat <= 0.7 && mx >= 0.2) {
            wr = 0.5; ks = 0.10; shn = 20.0;                  // кожа: свет заходит за край мягко, блик широкий и слабый
        } else if (regina && hue >= 0.0 && hue < 0.15 && sat > 0.35 && mx > 0.15) {
            wr = 0.35; ks = 0.22; shn = 40.0;                 // волосы: блик уже и ярче
        } else if (regina) {
            wr = 0.2; ks = 0.05; shn = 10.0; rim = 0.12;      // одежда: матовая, лёгкий ворс по краю
        } else {
            wr = 0.25; ks = 0.12 + 0.25 * lum; shn = 32.0;    // кожа ящера: плотная, чешуя блестит по светлому
        }
    }
    ks *= sh.lmdp[2].x;
    const vec4 r0 = rlRow(0, row), r1 = rlRow(1, row);
    vec3 E = r0.rgb + r1.rgb, S = vec3(0.0);
    const float nv = max(dot(N, V), 0.0), fres = 1.0 + 1.5 * pow(1.0 - nv, 4.0), rimK = rim * pow(1.0 - nv, 3.0);
    const int nd = int(r1.w + 0.5);
    for (int d = 0; d < 2; d++) {
        if (d >= nd) break;
        const vec3 c = rlRow(2 + d * 2, row).rgb, L = rlRow(3 + d * 2, row).xyz;
        const float ndl = dot(N, L);
        E += c * (clamp((ndl + wr) / (1.0 + wr), 0.0, 1.0) + rimK);
        if (ks > 0.0 && ndl > 0.0) S += c * (pow(max(dot(N, normalize(L + V)), 0.0), shn) * min(ndl * 4.0, 1.0));
    }
    const int nb = int(r0.w + 0.5);
    for (int b = 0; b < 64; b++) {
        if (b >= nb) break;
        if (((uint(sh.lmdp[0][b >> 4] + 0.5) >> uint(b & 15)) & 1u) == 0u) continue;   // лампа не достаёт до персонажей
        const vec4 t0 = rlRow(8 + b * 8, row);
        const vec3 toL = t0.xyz - P;
        const float d2 = dot(toL, toL);
        if (d2 >= t0.w * t0.w) continue;
        const float dd = sqrt(d2);
        const vec3 L = dd > 1e-3 ? toL / dd : N;
        const vec4 t1 = rlRow(9 + b * 8, row);
        float att = 1.0 - dd / t0.w;
        if (int(t1.w + 0.5) == 2) att *= rlSpot(b, row, P - t0.xyz);
        if (att <= 0.0) continue;
        const float ndl = dot(N, L);
        E += t1.rgb * (att * (clamp((ndl + wr) / (1.0 + wr), 0.0, 1.0) + rimK));
        if (ks > 0.0 && ndl > 0.0) S += t1.rgb * (att * pow(max(dot(N, normalize(L + V)), 0.0), shn) * min(ndl * 4.0, 1.0));
    }
    const float g = sh.lmdp[1].y;
    return min(alb8 * clamp(E * g, vec3(0.0), vec3(255.0 / 128.0)) + S * (ks * fres * g * 128.0), vec3(255.0));
}
// ===== 11.11.2026 (задача E): МЕСТО КОМНАТЫ БЕЗ КАРТЫ - ТЕ ЖЕ ЛАМПЫ (gpu_vk_raster.cpp rl_chr_frame, lmdp[2].y = 1) =====
// Игрок: «при включенном том освещении освещение игровое ты соответственно выключи». То, что в комнате едет или крутится (лифт,
// ящик, створка; pt_renderer.c md_put - номер 65535), и места, появившиеся после входа, в карту не запечены, и на них оставался свет
// игры в вершинах. Теперь - формула запекания (rl_texel): ambient + отражённый (средний карты, как у персонажей) + направленные и
// лампы по косинусу со спадом 1 - d/R и пучком; плоская нормаль полигона, все лампы комнаты, без теней стен; текстура × свет
vec3 rlObjLit(vec3 alb8, vec3 vp, vec3 nV) {
    const int row = int(sh.lmdp[1].z + 0.5);
    const vec3 P = rlX(vp), N = normalize(rlR(nV));
    const vec4 r0 = rlRow(0, row), r1 = rlRow(1, row);
    vec3 E = r0.rgb + r1.rgb;
    const int nd = int(r1.w + 0.5);
    for (int d = 0; d < 2; d++) {
        if (d >= nd) break;
        E += rlRow(2 + d * 2, row).rgb * max(dot(N, rlRow(3 + d * 2, row).xyz), 0.0);
    }
    const int nb = int(r0.w + 0.5);
    for (int b = 0; b < 64; b++) {
        if (b >= nb) break;
        const vec4 t0 = rlRow(8 + b * 8, row);
        const vec3 toL = t0.xyz - P;
        const float d2 = dot(toL, toL);
        if (d2 >= t0.w * t0.w) continue;
        const float dd = sqrt(d2);
        const float ndl = dd > 1e-3 ? dot(N, toL / dd) : 1.0;
        if (ndl <= 0.0) continue;
        const vec4 t1 = rlRow(9 + b * 8, row);
        float att = 1.0 - dd / t0.w;
        if (int(t1.w + 0.5) == 2) att *= rlSpot(b, row, P - t0.xyz);
        if (att > 0.0) E += t1.rgb * (att * ndl);
    }
    return min(alb8 * clamp(E, vec3(0.0), vec3(255.0 / 128.0)), vec3(255.0));
}
#endif
#endif

layout(push_constant) uniform PC {
    vec4 view;
    vec4 params;      // pass, body fade (1 = solid), fade dither cell px, flags
    vec4 prevRect;    // previous frame's display rect in draw space: x, y, w, h
    vec4 prevMap;     // active share of the image x, y; z = 1 -> use prevTex; w unused
    vec4 wq;          // (поля вершинной ступени: перепроецирование кадра B)
    vec4 wt;
    vec4 wd;
    vec4 wp;
} pc;

layout(location = 0) out vec4 out_color;

// 09.10.2026: MSAA «ПО ВЫБОРКАМ» СО СВЕТОМ НА ПИКСЕЛЬ (dc_raster_sl.frag.spv, -DDC_SAMPLE_LOOP). Прежний вариант (dc_raster_ss,
// шейдер на каждую выборку) считал всё четыре раза на пиксель — и тени ламп (до десятков выборок пирамиды на лампу), и луну,
// и свет, хотя по выборкам меняется только тексель. Здесь шейдер идёт один раз на пиксель: тексель (цвет, прозрачность,
// полупрозрачность) — в точке каждой покрытой выборки (interpolateAtSample), прозрачные снимаются маской gl_SampleMask — края
// решёток, сеток и букв сглажены, как прежде; свет, тени, луна, вспышки, отражения и блики — один раз, по среднему цвету.
// Входы текселя — через переменные: в прочих вариантах это просто входы.
vec2 g_uv;              // UV текселя
vec3 g_col;             // цвет вершины
vec2 g_ruv;             // место в картинке PNG из mods
vec2 g_dUx, g_dUy;      // производные UV по пикселю
vec2 g_dRx, g_dRy;      // производные места в картинке PNG (цикл выборок: выборка с явными производными)
#ifdef DC_SAMPLE_LOOP
#define TEX_D(smp, uv, dx, dy) textureGrad(smp, uv, dx, dy)
#define TEX_0(smp, uv) textureLod(smp, uv, 0.0)
#else
#define TEX_D(smp, uv, dx, dy) texture(smp, uv)
#define TEX_0(smp, uv) texture(smp, uv)
#endif

// flags bits (must match gpu_sw_renderer.c dcvk_mirror_textri)
const int F_TEXTURED = 1;
const int F_SEMI     = 2;
const int F_RAW      = 4;
const int F_TWIN     = 8;    // F_BLIT: VRAM refresh quad (upload/copy mirror)
const int F_ACTOR    = 16;   // primitive from the character assembler (Path B)
const int F_HIFONT   = 64;   // textured with the game's font page: sample fontHi first
const int F_HIFONT2  = 128;  // ...from the title-strip page (704,0): lower half of fontHi
const int F_DITHER   = 256;  // room poly with a dither mask over a drawn mesh: fine checker only (pt_renderer.c rl_emit_poly)
const int F_DLATT    = 512;  // ...checker-only texture: procedural chain-link (period MESH_P); bits 10..21 = cell colour 4:4:4
const int F_DPH      = 4194304;  // bit 22: checker phase (which parity of u+v is punched)
const int F_SUBST    = 1024;     // red grille -> sample the page's chain-link window inside the checker zone
const int F_CHAR     = 8388608;  // bit 23, 18.09: полигон персонажа (Регина, NPC, звери) — окклюдер тени
const int F_GLASS    = 2097152;  // bit 21, 01.10 вечер: стекло (gpu_sw_renderer.c dc_glass_prim; проход params.x = 2, конвейер 11)
const int F_FLAT2D   = 16777216; // bit 24, 02.11.2026: плоский полигон без глубины PGXP (dc_raster.vert) - меню, текст, HUD
const int F_UIEDGE   = 8192;     // bit 13, 05.11.2026: полоса быстрых слотов (dc_quickslots.c qb_quad) - края по MLAA (uiMlaa)
const int F_SMOOTHN  = 4096;     // bit 12, 13.11.2026: вещь комнаты с гладкими нормалями (pt_renderer.c DC_SMOOTH_EDGES); не у F_DLATT/F_SUBST/F_UIEDGE
const int F_BLOODDEC = 32768;    // bit 15, 14.11.2026: пятна пола ST204 - кровь (pt_renderer.c bdec): проход крови, цвет - цвет вершины
const int F_OPAQ0    = 16384;    // bit 14, 13.11.2026: Opaque студии (polygon_uv.json, pt_renderer.c po_find) - тексель 0000 = 8000, чёрный цвет; не у F_DITHER/F_UIEDGE
const int F_HUDW     = 67108864; // bit 26, 06.12.2026: шкала здоровья над динозавром (gpu_vk_raster.cpp dcvk_hpbars_dma) - без света, теней и бликов мира
#ifdef DC_FX_PASS
const int F_REFLBODY = 1048576;  // bit 20, 21.11.2026: вещь комнаты, у которой стоит живое существо (pt_renderer.c rb_tick) - в отражении своим цветом; не у F_DITHER/F_DLATT/F_SUBST/F_UIEDGE
#endif
// 02.11.2026 (игрок: «добавь еще сглаживание линейное... чтобы не пиксельно было, а мыльно»): Texture Filtering из GRAPHICS -
// params.w бит 2, только 3D: плоские полигоны - точками, как на консоли; бит 512 (DC_TEX_FILTER_2D=1) - и они, как до 02.11
bool texFilt() {
    const int pw = int(pc.params.w + 0.5);
    return (pw & 2) != 0 && ((pw & 512) != 0 || (v_info.w & F_FLAT2D) == 0);
}

// 29.09 поздно (игрок: «назначь сам материалы текстурам: металл, бумага, бетон (матовая), кафель, жидкость (кровь),
// экран»): материал текстуры — биты 21..22 и 20 страницы (gpu.c dc_tex_class): 0 нет, 1 кафель, 2 металл, 3 глянец,
// 4 бумага, 5 бетон (матовая), 6 жидкость (кровь), 7 экран. У рабицы (F_SUBST) биты 16..23 — окно рабицы, у нетекстурных
// материала нет. DC_MAT_EXT=0 (gpu.c) — номера 4..7 сюда не доходят, всё как было.
int texMat(int flags, int info) {
    if ((flags & F_TEXTURED) == 0 || (flags & F_SUBST) != 0) return 0;
    return ((info >> 21) & 3) | (((info >> 20) & 1) << 2);
}
// блик и отблеск: бумага и бетон — матовые (0), жидкость — как глянец (3), экран — стекло, слабый узкий блик как кафель (1)
int texMatShade(int m) { return (m == 6) ? 3 : (m == 7) ? 1 : (m >= 4) ? 0 : m; }

// 4x4 Bayer threshold matrix, 0..15
const int bayer4[16] = int[16]( 0,  8,  2, 10,
                               12,  4, 14,  6,
                                3, 11,  1,  9,
                               15,  7, 13,  5);

uint vramFetch(int x, int y) {
    return texelFetch(vramTex, ivec2(x & 1023, y & 511), 0).r;
}

// 31.10.2026: КАРТА РЕШЁТКИ (pt_renderer.c dc_dithc_stage) - строки 512..1023 текстуры VRAM, 8 мест по 256x256. Слово:
// 0 вне зоны и прозрачный, 1 в зоне, 2 вне построенного окна (считать по соседям, как было), 0x8000 | цвет - вне зоны.
uint dithcFetch(int s, int u, int v) {
    return texelFetch(vramTex, ivec2((s & 3) * 256 + (u & 255), 512 + (s >> 2) * 256 + (v & 255)), 0).r;
}

uint sampleTexel(int u, int v, int tpage, int cx, int cy) {
    int tpx = (tpage & 15) * 64;
    int tpy = ((tpage >> 4) & 1) * 256;
    int mode = (tpage >> 7) & 3;
    if (mode == 0) {
        uint w = vramFetch(tpx + (u >> 2), tpy + v);
        uint nib = (w >> ((u & 3) * 4)) & 0xFu;
        return vramFetch(cx + int(nib), cy);
    } else if (mode == 1) {
        uint w = vramFetch(tpx + (u >> 1), tpy + v);
        uint b = (w >> ((u & 1) * 8)) & 0xFFu;
        return vramFetch(cx + int(b), cy);
    }
    return vramFetch(tpx + u, tpy + v);
}

uint sampleWin(int u, int v, int iy, int iz, int tpage) {
    u &= 255; v &= 255;
    int twmx = (iy >> 10) & 31, twox = (iy >> 15) & 31;
    int twmy = (iz >> 10) & 31, twoy = (iz >> 15) & 31;
    if ((twmx | twmy) != 0) {
        u = (u & ~(twmx * 8)) | ((twox & twmx) * 8);
        v = (v & ~(twmy * 8)) | ((twoy & twmy) * 8);
    }
    return sampleTexel(u, v, tpage, iy & 0x3FF, iz & 0x3FF);
}

// 31.10.2026: HD-ТЕКСТУРА ИЗ mods И АНИМАЦИЯ ЛИЦ. Строки 1024..1535 текстуры VRAM - маска лиц (gpu.c dc_facehd_stage):
// бит на полубайт слова VRAM, который анимация лица (глаза, рот) сейчас изменила. Такой тексель берётся родным из VRAM.
bool faceLive(int u, int v, int iy, int iz, int tpage) {
    u &= 255; v &= 255;
    int twmx = (iy >> 10) & 31, twox = (iy >> 15) & 31;
    int twmy = (iz >> 10) & 31, twoy = (iz >> 15) & 31;
    if ((twmx | twmy) != 0) {
        u = (u & ~(twmx * 8)) | ((twox & twmx) * 8);
        v = (v & ~(twmy * 8)) | ((twoy & twmy) * 8);
    }
    int mode = (tpage >> 7) & 3;
    int wx = (tpage & 15) * 64 + (mode == 0 ? (u >> 2) : mode == 1 ? (u >> 1) : u);
    uint m = texelFetch(vramTex, ivec2(wx & 1023, 1024 + ((((tpage >> 4) & 1) * 256 + v) & 511)), 0).r;
    if (mode == 0) return ((m >> uint(u & 3)) & 1u) != 0u;
    if (mode == 1) return ((m >> uint((u & 1) * 2)) & 3u) != 0u;
    return m != 0u;
}

vec3 t5to8(uint t) {
    return vec3(float(t & 31u), float((t >> 5) & 31u), float((t >> 10) & 31u)) * 8.0;
}

// FINE MESH ONLY (14.09.2026 evening): is texel (u,v) inside the dither
// checker zone? An opaque texel with >= 2 transparent 4-neighbours (the
// checker's own texels and the drawn bars sitting in it), or a transparent
// texel with >= 2 opaque texels within radius 2 (checker holes and the small
// drawn holes of the mesh). A solid frame / panel and a big real hole are not.
bool dzone(int u, int v, uint texel, int iy, int iz, int tp) {
    if (texel != 0u) {
        int tr = 0;
        if (sampleWin(u - 1, v, iy, iz, tp) == 0u) tr++;
        if (sampleWin(u + 1, v, iy, iz, tp) == 0u) tr++;
        if (sampleWin(u, v - 1, iy, iz, tp) == 0u) tr++;
        if (sampleWin(u, v + 1, iy, iz, tp) == 0u) tr++;
        return tr >= 2;
    }
    int op = 0;
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
            if ((dx != 0 || dy != 0) && sampleWin(u + dx, v + dy, iy, iz, tp) != 0u) op++;
    return op >= 2;
}

const int dither4[16] = int[16](-4, 0, -3, 1, 2, -2, 3, -1,
                                -3, 1, -4, 0, 3, -1, 2, -2);

// 25.09.2026 — МАСКА ЗАТЕНЕНИЯ УГЛОВ (SSAO) В АЛЬФЕ. params.w бит 128: в этом кадре работает SSAO; бит 256: draw
// непрозрачный с записью глубины (конвейер 0). Такой пишет альфу 1 — «эту точку закрасила 3D-геометрия», плоские
// непрозрачные (интерфейс, текст, экраны) — 0; полупрозрачные альфу не меняют (смешение альфы ZERO/ONE). Без бита 128
// альфа 1, как было. Проход умножения (dc_ssao_comp.frag) возвращает альфу в 1.
// 01.10.2026: доля затенения у ячейки «третьей энергии» (1 — обычная точка). Альфа 0.5..1 = «затенять с долей»:
// dc_ssao_z.frag кладёт долю в g, dc_ssao_comp.frag гасит затенение этой долей.
float g_aoCell = 1.0;
// ⭐ 01.12.2026 (слот 87, ST506, игрок: «Надо, чтобы все было как в студии со статикой»): полигон, проигравший двойнику в
// запекании студии (twin_lose), стоит на месте и позади только по глубине теста (gpu_vk_raster.cpp twz_seq, в 1.002 раза дальше,
// как студия S45). Проход глубины SSAO восстанавливает w из глубины теста и видел бы у его краёв ступеньку 0,2 % (тёмная полоса
// у шва с соседкой в той же плоскости). params.w бит 2048 (DC_TWZ_AO): такая точка (dc_raster.vert, бит 25 флагов) пишет в альфу
// метку - 254 у обычной, 64..126 у ячейки «третьей энергии» (доля 0..1); dc_ssao_z*.frag снимает отступ и берёт долю. Ячейка
// без метки за неё себя не выдаёт (254 -> 253). Без бита - как было.
const int F_TWZ = 33554432;
float aoMaskOut() {
    int pw = int(pc.params.w + 0.5);
    if ((pw & 128) == 0) return 1.0;
    if ((pw & 256) == 0) return 0.0;
    float a = (g_aoCell >= 0.999) ? 1.0 : 0.5 + 0.5 * g_aoCell;
    if ((pw & 2048) != 0) {
        if ((v_info.w & F_TWZ) != 0) return (g_aoCell >= 0.999) ? 254.0 / 255.0 : (64.0 + 62.0 * g_aoCell) / 255.0;
        if (a < 1.0 && abs(a * 255.0 - 254.0) < 0.5) a = 253.0 / 255.0;
    }
    return a;
}

// TEXEL COORDINATE SNAP (15.09.2026 late night, player, slot 0: "the lamp - double polygons z-fighting"). Not
// twins: the lamp's bottom is mapped onto ONE texture row (v = 222 at every vertex), exactly on a
// texel boundary. Perspective-correct interpolation lands on 221.99998 in some pixels and 222.00001
// in the next, int() picks row 221 (dark) or 222 (light) - grey-white noise. The console
// interpolates in fixed point: exactly 222. Round to 1/256 texel before truncating - far below a
// texel, far above the float error. pc.params.w bit 64, DC_UV_SNAP=0 - as before.
const int P_UVSNAP = 64;
// 05.11.2026: Texture Filtering = Sharp Bilinear (gpu_vk_raster.cpp tex_filt_bits) - square texels, a one-pixel smooth step
// between neighbours; where a texel is smaller than a pixel it is plain bilinear.
const int P_TEXSHARP = 1024;
vec2 texelUV() {
    if ((int(pc.params.w + 0.5) & P_UVSNAP) == 0) return g_uv;
    return floor(g_uv * 256.0 + 0.5) / 256.0;
}

// ===== КРОВЬ: ПРОЗРАЧНОСТЬ ОТ ЯРКОСТИ (13.11.2026, игрок, слот 5, ST113; разбор - в main у прохода крови) =====
// Палитра крови - лесенка от почти чёрного к красному (ST113: CLUT 912,507, индексы 2..14 - (8,0,0)..(128,8,0), 0/1/15 -
// прозрачные). bloodPal: x - яркость светлейшего цвета палитры (8..248), y = 1 - палитра красная (у светлейшего цвета ведёт
// красный, зелёный и синий в среднем меньше 0.6 красного); не красная (вода, слизь) - y = 0, как было. pcol - сам светлейший
// цвет (один тон крови для всего пятна).
const float BLOOD_A_MAX = 1.0;     // светлейший цвет палитры - кровь непрозрачна («белое» маски)
const float BLOOD_A_GAMMA = 0.75;  // доля яркости в прозрачность; < 1 - середина лужи плотнее, края всё так же тают (1.0 - пятнами)
vec2 bloodPal(const int cx, const int cy, const int tp, out vec3 pcol) {
    pcol = vec3(0.0);
    if (((tp >> 7) & 3) != 0) return vec2(248.0, 0.0);
    float pm = 0.0;
    vec3 pc8 = vec3(0.0);
    for (int i = 0; i < 16; i++) {
        const uint c = vramFetch(cx + i, cy);
        if (c == 0u) continue;
        const vec3 c8 = t5to8(c);
        const float m = max(c8.r, max(c8.g, c8.b));
        if (m > pm) { pm = m; pc8 = c8; }
    }
    const bool red = pm >= 8.0 && pc8.r >= pm - 0.5 && (pc8.g + pc8.b) * 0.5 < 0.6 * pc8.r;
    pcol = pc8;
    return vec2(max(pm, 8.0), red ? 1.0 : 0.0);
}
float bloodTexA(const uint t, const float inv) {
    if (t == 0u) return 0.0;
    const vec3 c = t5to8(t);
    return BLOOD_A_MAX * pow(clamp(max(c.r, max(c.g, c.b)) * inv, 0.0, 1.0), BLOOD_A_GAMMA);
}
// прозрачность пикселя: доля яркости текселя от светлейшего цвета палитры, плавно (билинейно) между соседними текселями;
// прозрачный тексель - 0. Палитра не красная - -1 (вызывающий оставляет половину, как у PS1). pcol - тон крови (bloodPal).
float bloodAlpha(out vec3 pcol) {
    const int iy = v_info.y, iz = v_info.z, tp = v_info.x;
    const vec2 pal = bloodPal(iy & 0x3FF, iz & 0x3FF, tp, pcol);
    if (pal.y < 0.5 && (v_info.w & F_BLOODDEC) == 0) return -1.0;   // 14.11: пятна ST204 - серая палитра, но кровь
    const float inv = 1.0 / pal.x;
    const vec2 tuv = texelUV() - 0.5;
    const vec2 f0 = floor(tuv);
    const vec2 d = tuv - f0;
    const int u0 = int(f0.x), v0 = int(f0.y);
    const float a00 = bloodTexA(sampleWin(u0, v0, iy, iz, tp), inv);
    const float a10 = bloodTexA(sampleWin(u0 + 1, v0, iy, iz, tp), inv);
    const float a01 = bloodTexA(sampleWin(u0, v0 + 1, iy, iz, tp), inv);
    const float a11 = bloodTexA(sampleWin(u0 + 1, v0 + 1, iy, iz, tp), inv);
    return mix(mix(a00, a10, d.x), mix(a01, a11, d.x), d.y);
}

// ===== МЯГКАЯ ТЕНЬ ОТ ЛАМП ИГРЫ (18.09.2026, вечер) ====================
// Карта глубины снята ИЗ ТОЧКИ ЛАМПЫ и держит только подвижное. Фрагмент
// переводится в пространство лампы и сравнивается с картой. Край не просто
// сглажен: сначала ищется, НАСКОЛЬКО ДАЛЕКО от приёмника стоит заслонивший,
// и ширина полутени берётся от этого расстояния — у ног тень резкая, к
// своему концу расходится и тает. Так ведёт себя тень от лампы, а не от
// математической точки.
const vec2 SH_DISK[12] = vec2[12](
    vec2( 0.000,  1.000), vec2( 0.866,  0.500), vec2( 0.866, -0.500),
    vec2( 0.000, -1.000), vec2(-0.866, -0.500), vec2(-0.866,  0.500),
    vec2( 0.000,  0.520), vec2( 0.450,  0.260), vec2( 0.450, -0.260),
    vec2( 0.000, -0.520), vec2(-0.450, -0.260), vec2(-0.450,  0.260));

vec2 shRot(vec2 v, vec2 r) { return vec2(v.x * r.x - v.y * r.y, v.x * r.y + v.y * r.x); }
// 27.09: форма мягкости слоя (лампа-текстура — вытянутая полоса, панель): выборки диска растянуты эллипсом её осей в карте
vec2 shShape(int idx, vec2 v) {
    vec4 e = shLsh(idx);
    if (abs(e.x) + abs(e.y) + abs(e.z) + abs(e.w) < 1e-4) return v;     // старый блок без формы — круг
    return vec2(e.x * v.x + e.z * v.y, e.y * v.x + e.w * v.y);
}

// поворот вектора кватернионом и обратный к нему (кадр B, см. dc_raster.vert)
vec3 qrotf(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
vec3 shadowViewPoint() {
    if (pc.wt.w <= 0.5) return v_view;                       // обычный кадр
    if ((v_info.w & F_ACTOR) != 0 && pc.wd.w > 0.5) return v_view;   // 20.09: в прицеливании её вершины кадр B не трогает
    if ((v_info.w & F_ACTOR) != 0 && sh.hc.w > 0.5) return v_view;   // 19.10: при её довороте вершинная ступень отдала точку кадра A
    vec3 p = qrotf(vec4(-pc.wq.xyz, pc.wq.w), v_view - pc.wt.xyz);
    if ((v_info.w & F_ACTOR) != 0) p -= pc.wd.xyz;           // её вершины ехали с пивотом
    return p;
}
// 10.11.2026 (игрок, слот 42, ST107: «когда я двигал камерой... решетки, которые сверху и на стене... было визуально заметно вот
// этот вот след») - ГЛАЗ КАДРА B. Точку кадра B shadowViewPoint возвращает в пространство кадра A, а взгляд (блики материалов,
// рельеф металла, отблеск окружения, сторона двустороннего полигона) брался от начала координат - от глаза кадра A: между тактами
// блеск решёток стоял на месте, хотя камера уже ушла, и догонял её рывком на такте. Глаз кадра B в пространстве кадра A - та точка,
// которую shadowViewPoint даёт для v_view = 0. Бит 4 prevMap.w - прежний глаз (DC_WARP_EYE=0, gpu_vk_raster.cpp)
vec3 viewEye() {
    if (pc.wt.w <= 0.5) return vec3(0.0);                    // обычный кадр: глаз в начале координат
    if ((int(pc.prevMap.w + 0.5) & 4) != 0) return vec3(0.0);
    if ((v_info.w & F_ACTOR) != 0 && pc.wd.w > 0.5) return vec3(0.0);
    if ((v_info.w & F_ACTOR) != 0 && sh.hc.w > 0.5) return vec3(0.0);
    vec3 p = qrotf(vec4(-pc.wq.xyz, pc.wq.w), -pc.wt.xyz);
    if ((v_info.w & F_ACTOR) != 0) p -= pc.wd.xyz;
    return p;
}

// 0 — фрагмент вне поля зрения лампы, 1 — в нём, 2 — грань от лампы отвёрнута
int shadowProbe(int idx, vec3 P, vec3 N) {
    vec4 lp = shVP(idx) * vec4(P, 1.0);
    if (lp.w <= 0.0) return 0;
    vec3 nd = lp.xyz / lp.w;
    vec2 uv = nd.xy * 0.5 + 0.5;
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0 || nd.z <= 0.0 || nd.z >= 1.0) return 0;
    vec3 toL = shLpos(idx).xyz - P;
    float Ld = length(toL);
    return (Ld > 1e-3 && dot(N, toL / Ld) > 0.03) ? 1 : 2;
}

float shadowLit(int idx, vec3 P, vec3 N, vec2 rot, float biasK) {
    vec4 lp = shVP(idx) * vec4(P, 1.0);
    if (lp.w <= 0.0) return 1.0;
    vec3 nd = lp.xyz / lp.w;
    vec2 uv = nd.xy * 0.5 + 0.5;
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0 || nd.z <= 0.0 || nd.z >= 1.0)
        return 1.0;
    vec3 toL = shLpos(idx).xyz - P;
    float Ld = length(toL);
    float ndl = (Ld > 1e-3) ? dot(N, toL / Ld) : 0.0;
    if (ndl <= 0.03) return 1.0;            // грань отвёрнута от лампы — её света там и так нет
    float A = shPar(idx).y, B = shPar(idx).z;
    float zr = B / max(A - nd.z, 1e-6);     // расстояние лампа -> фрагмент, в единицах комнаты
    float bias = sh.cfg.y * biasK * (1.0 + 3.0 * (1.0 - ndl));   // смещение тоже в единицах комнаты
    float kp = shPar(idx).w;               // размер источника, пересчитанный в UV·расстояние
    float texel = sh.cfg.z;
    float srad = clamp(kp / zr, texel, 0.06);
    // 1) кто заслонил и насколько он дальше от лампы, чем приёмник
    float zb = 0.0, nb = 0.0;
    for (int i = 0; i < 12; i += 2) {
        float d = texture(shadowMap, vec3(uv + shShape(idx, shRot(SH_DISK[i], rot)) * srad, float(idx))).r;
        if (d >= 1.0) continue;
        float z = B / max(A - d, 1e-6);
        if (z < zr - bias) { zb += z; nb += 1.0; }
    }
    if (nb < 0.5) return 1.0;               // никто не заслоняет
    zb /= nb;
    // 2) ширина полутени растёт с зазором «заслонивший -> приёмник»
    float pen = clamp(kp * (zr - zb) / (zb * zr), texel, srad);
    float lit = 0.0;
    for (int i = 0; i < 12; i++) {
        float d = texture(shadowMap, vec3(uv + shShape(idx, shRot(SH_DISK[i], rot)) * pen, float(idx))).r;
        float z = B / max(A - d, 1e-6);
        lit += (d < 1.0 && z < zr - bias) ? 0.0 : 1.0;
    }
    lit /= 12.0;
    // 3) тень тает с удалением от того, кто её отбросил, и по краю поля лампы.
    //    rr — расстояние, на котором свет лампы сходит на нет (радиус из
    //    таблицы игры, умноженный на DC_SHADOW_FADE): там же гаснет и тень.
    float rr = max(shLpos(idx).w, 1.0);                  /* докуда тень вообще видна */
    if (sh.cfg2.w > 0.0) {                                /* 20.11.2026 вечер: только при DC_SHADOW_GAPFADE=1 (см. shadowOccPF) */
        float rgap = max(rr * sh.cfg2.w, 1.0);            /* на чём она распыляется к концу */
        lit = mix(1.0, lit, clamp(1.0 - (zr - zb) / rgap, 0.0, 1.0));
    }
    lit = mix(1.0, lit, clamp((rr - Ld) / (rr * 0.45), 0.0, 1.0));
    vec2 e = min(uv, 1.0 - uv);
    lit = mix(1.0, lit, smoothstep(0.0, 0.03, min(e.x, e.y)));
    return lit;
}

// ===== ЛУНА ГЛАДКОЙ ТЕНЬЮ (25.09 ночь, игрок: «тень от этого источника света очень шумная») =====
// Тень луны широкая и мягкая, и 12 выборок с поворотом на пиксель давали в её полутени зерно, а поиск заслонившего
// (6 выборок по большому кругу) — дыры прямо в тени. Здесь слой луны заранее ужат и размыт (gpu_vk_raster.cpp, проходы
// после карты теней): в каждой точке — доля заслонённого и средняя глубина заслонивших, резко (ba) и размыто (rg).
// Выборка — две билинейные, шума нет вовсе. Поверхность дальше заслонивших (глубже по лучу луны) в тени; у ног — резкая
// доля, к концу тени (зазор растёт) — размытая. mpf.x = 0 (DC_MOON_PF=0) — прежний путь shadowLit.
#ifdef DC_FX_PASS
float moonLitPF(int idx, vec3 P, vec3 N) { return 1.0; }
#else
float moonLitPF(int idx, vec3 P, vec3 N) {
    vec4 lp = shVP(idx) * vec4(P, 1.0);
    if (lp.w <= 0.0) return 1.0;
    vec3 nd = lp.xyz / lp.w;
    vec2 uv = nd.xy * 0.5 + 0.5;
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0 || nd.z <= 0.0 || nd.z >= 1.0)
        return 1.0;
    float ndl = dot(N, sh.mdir.xyz);
    if (ndl <= 0.03) return 1.0;            // грань отвёрнута от луны — её света там и так нет
    vec4 m = texture(moonPF, uv);
    if (m.r < 0.002 && m.b < 0.002) return 1.0;
    float A = shPar(idx).y, B = shPar(idx).z;
    float zr = B / max(A - nd.z, 1e-6);
    float z1 = B / max(A - m.g / max(m.r, 1e-4), 1e-6);    // средняя глубина заслонивших: размыто
    float z0 = B / max(A - m.a / max(m.b, 1e-4), 1e-6);    //                                 резко
    float bias = sh.mpf.z * (1.0 + 3.0 * (1.0 - ndl));
    float in1 = smoothstep(bias, bias + sh.mpf.w, zr - z1);
    float in0 = smoothstep(bias, bias + sh.mpf.w, zr - z0);
    float t = smoothstep(0.0, sh.mpf.y, zr - z1);           // у ног резко, к концу тени — размыто
    float occ = mix(m.b * in0, m.r * in1, t);
    vec2 e = min(uv, 1.0 - uv);
    occ *= smoothstep(0.0, 0.03, min(e.x, e.y));
    return 1.0 - clamp(occ, 0.0, 1.0);
}
#endif

// ===== ТЕНИ БЕЗ ЗЕРНА (27.09 (2), игрок: «тени выглядят очень шумными и не совсем точными. От нескольких источников сложение
// не реалистично работает») =====
// Шум давали 12 выборок с поворотом на пиксель по кругу, растянутому до размера лампы-текстуры (у полосы 1006 ед. — полосы и
// зерно), и поиск заслонившего по 6 точкам. Теперь слой лампы заранее ужат в пирамиду (gpu_vk_raster.cpp spf_run: доля
// заслонённого и доля × расстояние до заслонившего, уровни 1024 -> 4), и это тот же PCSS, только каждая «выборка» — гладкое
// среднее по окну нужного размера: (1) заслонившие вокруг — окно размером с лампу, видимую из точки; (2) полутень — от зазора
// «заслонивший -> точка», зазор уточняется по окну самой полутени (у ног резко); (3) доля заслонённого — кубическим B-сплайном
// по двум соседним уровням. Вытянутая лампа (полоса) — до 5 таких выборок вдоль её длинной оси. Ни зерна, ни полос.
#ifdef DC_FX_PASS
float shadowOccPF(int idx, vec3 P, float biasK) { return 0.0; }
float shadowOccCube(int idx, vec3 P, float biasK) { return 0.0; }
#else
vec2 pfCubic(vec2 uv, float layer, int lv) {
    vec2 ts = vec2(textureSize(shadowPF, lv).xy);
    vec2 p = uv * ts - 0.5;
    vec2 i = floor(p), f = p - i;
    vec2 f2 = f * f, f3 = f2 * f;
    vec2 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) * (1.0 / 6.0);
    vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) * (1.0 / 6.0);
    vec2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) * (1.0 / 6.0);
    vec2 w3 = f3 * (1.0 / 6.0);
    vec2 g0 = w0 + w1, g1 = w2 + w3;
    vec2 h0 = (i - 0.5 + w1 / g0) / ts;       // пара текселей i-1, i одной билинейной выборкой
    vec2 h1 = (i + 1.5 + w3 / g1) / ts;       // пара i+1, i+2
    float l = float(lv);
    vec2 a = textureLod(shadowPF, vec3(h0.x, h0.y, layer), l).rg;
    vec2 b = textureLod(shadowPF, vec3(h1.x, h0.y, layer), l).rg;
    vec2 c = textureLod(shadowPF, vec3(h0.x, h1.y, layer), l).rg;
    vec2 d = textureLod(shadowPF, vec3(h1.x, h1.y, layer), l).rg;
    return g0.y * (g0.x * a + g1.x * b) + g1.y * (g0.x * c + g1.x * d);
}
// гладкое окно уровня lod (дробный — смесь двух соседних уровней)
vec2 pfSmooth(vec2 uv, float layer, float lod, int nlv) {
    lod = clamp(lod, 0.0, float(nlv - 1));
    int l0 = int(lod);
    float t = lod - float(l0);
    vec2 v = pfCubic(uv, layer, l0);
    if (t > 0.01 && l0 + 1 < nlv) v = mix(v, pfCubic(uv, layer, l0 + 1), t);
    return v;
}
// окно радиуса r (тексели уровня 0) -> уровень пирамиды: уровень L размывает примерно на σ = 0.85·2^L текселей
float pfLod(float r) { return log2(max(r, 1e-4) * (1.0 / 1.7)); }

// доля заслонённого света лампы слоя idx в точке P: 0 — ничто не заслоняет, 1 — лампу не видно вовсе
float shadowOccPF(int idx, vec3 P, float biasK) {
    vec4 lp = shVP(idx) * vec4(P, 1.0);
    if (lp.w <= 0.0) return 0.0;
    vec3 nd = lp.xyz / lp.w;
    vec2 uv = nd.xy * 0.5 + 0.5;
    if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0 || nd.z <= 0.0 || nd.z >= 1.0) return 0.0;
    const float A = shPar(idx).y, B = shPar(idx).z;
    const float zr = B / max(A - nd.z, 1e-6);                  // лампа -> точка, единицы комнаты
    const int nlv = textureQueryLevels(shadowPF);
    const float R0 = float(textureSize(shadowPF, 0).x);
    const float lay = float(idx);
    const vec4 k = shSkA(idx);                                // полуоси лампы в плоскости карты, UV · расстояние
    const float la = length(k.xy), lb = length(k.zw);
    const float lmax = float(nlv - 1);
    // 1) заслонившие вокруг: окно — лампа, видимая из точки (как поиск PCSS), одна выборка пирамиды
    vec2 m = textureLod(shadowPF, vec3(uv, lay), clamp(pfLod(max(la, lb) / zr * R0), 0.0, lmax)).rg;
    if (m.r < 0.002) return 0.0;
    float zb = m.g / m.r * 4096.0;
    // 2) полутень от зазора «заслонивший -> точка»; зазор уточняется по окну самой полутени — у ног заслоняют ступни, а не
    //    всё тело, и тень там резкая
    float g = max(zr - zb, 0.0) / max(zb * zr, 1.0);
    for (int it = 0; it < 2; it++) {
        vec2 m2 = textureLod(shadowPF, vec3(uv, lay), clamp(pfLod(lb * g * R0), 0.0, lmax)).rg;
        if (m2.r < 0.002) break;
        zb = m2.g / m2.r * 4096.0;
        g = max(zr - zb, 0.0) / max(zb * zr, 1.0);
    }
    const float bias = sh.spf.z * biasK, tw = max(sh.spf.w, 1.0);
    // 3) доля заслонённого по окну полутени; у вытянутой лампы — выборки вдоль её длинной оси
    const float rMaj = la * g * R0, rMin = lb * g * R0;       // полуоси полутени, тексели уровня 0
    int n = 1; float span = 0.0;
    if (rMaj > rMin * 1.5) { n = (rMaj > rMin * 3.5) ? 5 : 3; span = rMaj - rMin; }
    const float stp = (n > 1) ? 2.0 * span / float(n - 1) : 0.0;
    const float lod = pfLod(max(rMin, stp * 0.6));
    const vec2 dirA = (la > 1e-9) ? k.xy / la : vec2(1.0, 0.0);
    float occ = 0.0;
    for (int t = 0; t < 5; t++) {
        if (t >= n) break;
        const vec2 q = uv + dirA * ((-span + stp * float(t)) / R0);
        const vec2 v = pfSmooth(q, lay, lod, nlv);
        if (v.r < 0.002) continue;
        occ += v.r * smoothstep(bias, bias + tw, zr - v.g / v.r * 4096.0);   // заслонившие перед точкой, а не за ней
    }
    occ /= float(n);
    // 4) тень распыляется к концу (зазор до заслонившего, «spread») и гаснет у края карты.
    //    20.11.2026 вечер (игрок, слот 15: «тень динозавра на тень Регины ложится... отдельной маской... там не тень, а свет
    //    наоборот... это не мультиплай, это просто есть тень или нет... один градиент у всего»): карта помнит только БЛИЖНЕГО к
    //    лампе заслонившего - где тень динозавра легла на тень Регины, зазор брался до динозавра, и распыление по нему светлило
    //    тень Регины. Теперь распыления по зазору нет: тень одной лампы - объединение всех заслонивших, сила одна (мягчает она
    //    полутенью, гаснет - со светом самой лампы, долей). cfg2.w > 0 (DC_SHADOW_GAPFADE=1) - как было.
    if (sh.cfg2.w > 0.0) {
        const float rgap = max(shLpos(idx).w * sh.cfg2.w, 1.0);
        occ *= clamp(1.0 - (zr - zb) / rgap, 0.0, 1.0);
    }
    const vec2 e = min(uv, 1.0 - uv);
    occ *= smoothstep(0.0, 0.03, min(e.x, e.y));
    return clamp(occ, 0.0, 1.0);
}
// ⭐ 29.11.2026 (слот 64): КУБИЧЕСКАЯ КАРТА ЛАМПЫ (см. у cvp в блоке) - та же выборка, что у shadowOccPF (заслонившие вокруг,
// полутень от зазора, доля заслонённого), только грань выбирается по направлению «лампа -> точка» (главная ось), выборки идут в
// её четверти слоя, окно размытия не выходит за четверть (точка выборки не ближе 3.5 · 2^уровень текселей к краю грани; запас
// у грани - тангенс 1.35 против 1), и края карты больше нет: у лампы карта во все стороны на весь её свет
vec2 cubeUV(vec2 q0, vec2 u, float l, float Rt) {
    const float m = min(0.49, 3.5 * exp2(ceil(l)) / Rt);
    return (q0 + clamp(u, vec2(m), vec2(1.0 - m))) * 0.5;
}
float shadowOccCube(int idx, vec3 P, float biasK) {
    const vec4 P1 = vec4(P, 1.0);
    const int li = clamp(idx, 0, 7);
    const vec3 d = vec3(dot(sh.cC[li * 3], P1), dot(sh.cC[li * 3 + 1], P1), dot(sh.cC[li * 3 + 2], P1));
    const vec3 ad = abs(d);
    const int f = (ad.x >= ad.y && ad.x >= ad.z) ? ((d.x >= 0.0) ? 0 : 1)
                : (ad.y >= ad.z)                  ? ((d.y >= 0.0) ? 2 : 3)
                                                  : ((d.z >= 0.0) ? 4 : 5);
    const int fi = li * 6 + f;
    const float tf = sh.ctile[fi >> 2][fi & 3];
    if (tf < -0.5) return 0.0;                                  // в этой грани заслонивших нет
    // 29.11.2026: у грани окна по группам заслонивших (pt_renderer.c CW_K) - четверти t0..t0+tn-1 от мелкого к крупному, в каждой
    // все заслонившие (окно их только режет). Точке - первое окно, где вокруг неё помещается окно размытия (запас band у края),
    // иначе первое, куда она попала; ни в одно - в этой стороне заслонивших нет, точка освещена
    const int code = int(tf + 0.5), t0 = code & 63, tn = code >> 6;
    const int nlv = textureQueryLevels(shadowPF);
    const float Rt = 0.5 * float(textureSize(shadowPF, 0).x);  // тексели уровня 0 на четверть
    const float lmax = clamp(sh.ccfg.y, 0.0, float(nlv - 1));
    const float inner = 1.0 - 7.0 * exp2(ceil(lmax)) / Rt;      // 1 - 2 band (band = 3.5 * 2^предел / Rt, как у cubeUV)
    int t = -1, tIn = -1;
    vec3 nd = vec3(0.0);
    for (int kk = 0; kk < 4; kk++) {
        if (kk >= tn) break;
        const vec4 lpk = sh.cvp[clamp(t0 + kk, 0, 47)] * P1;
        if (lpk.w <= 0.0) continue;
        const vec3 n3 = lpk.xyz / lpk.w;
        const float e = max(abs(n3.x), abs(n3.y));
        if (e > 1.0 || n3.z <= 0.0 || n3.z >= 1.0) continue;
        if (tIn < 0) { tIn = t0 + kk; nd = n3; }
        if (e <= inner) { t = t0 + kk; nd = n3; break; }
    }
    if (t < 0) t = tIn;
    if (t < 0) return 0.0;
    const vec2 uvF = nd.xy * 0.5 + 0.5;                          // UV окна
    const vec2 q0 = vec2(float(t & 1), float((t >> 1) & 1));    // его четверть слоя
    const float lay = float(t >> 2);
    const float A = sh.ccfg.z, B = sh.ccfg.w;
    const float zr = B / max(A - nd.z, 1e-6);                  // вдоль оси грани, единицы комнаты
    const vec4 k = sh.cskA[clamp(t, 0, 47)];
    const float la = length(k.xy), lb = length(k.zw);
    // 1) заслонившие вокруг: окно - лампа, видимая из точки
    const float l1 = clamp(pfLod(max(la, lb) / zr * Rt), 0.0, lmax);
    vec2 m = textureLod(shadowPF, vec3(cubeUV(q0, uvF, l1, Rt), lay), l1).rg;
    if (m.r < 0.002) return 0.0;
    float zb = m.g / m.r * 4096.0;
    // 2) полутень от зазора «заслонивший -> точка», зазор уточняется по окну самой полутени
    float g = max(zr - zb, 0.0) / max(zb * zr, 1.0);
    for (int it = 0; it < 2; it++) {
        const float l2 = clamp(pfLod(lb * g * Rt), 0.0, lmax);
        vec2 m2 = textureLod(shadowPF, vec3(cubeUV(q0, uvF, l2, Rt), lay), l2).rg;
        if (m2.r < 0.002) break;
        zb = m2.g / m2.r * 4096.0;
        g = max(zr - zb, 0.0) / max(zb * zr, 1.0);
    }
    const float bias = sh.spf.z * biasK, tw = max(sh.spf.w, 1.0);
    // 3) доля заслонённого по окну полутени; у вытянутой лампы - выборки вдоль её длинной оси
    const float rMaj = la * g * Rt, rMin = lb * g * Rt;
    int n = 1; float span = 0.0;
    if (rMaj > rMin * 1.5) { n = (rMaj > rMin * 3.5) ? 5 : 3; span = rMaj - rMin; }
    const float stp = (n > 1) ? 2.0 * span / float(n - 1) : 0.0;
    const float lod = clamp(pfLod(max(rMin, stp * 0.6)), 0.0, lmax);
    const vec2 dirA = (la > 1e-9) ? k.xy / la : vec2(1.0, 0.0);
    float occ = 0.0;
    for (int s = 0; s < 5; s++) {
        if (s >= n) break;
        const vec2 q = cubeUV(q0, uvF + dirA * ((-span + stp * float(s)) / Rt), lod, Rt);
        const vec2 v = pfSmooth(q, lay, lod, nlv);
        if (v.r < 0.002) continue;
        occ += v.r * smoothstep(bias, bias + tw, zr - v.g / v.r * 4096.0);
    }
    occ /= float(n);
    if (sh.cfg2.w > 0.0) {                                      // DC_SHADOW_GAPFADE=1 - как у shadowOccPF
        const float rgap = max(shLpos(idx).w * sh.cfg2.w, 1.0);
        occ *= clamp(1.0 - (zr - zb) / rgap, 0.0, 1.0);
    }
    return clamp(occ, 0.0, 1.0);
}
#endif
// 29.11.2026: доля заслонённого света лампы слота idx - по кубической карте (ccfg.x) или по подогнанной, как было
float shadowOcc(int idx, vec3 P, float biasK) {
    return (sh.ccfg.x > 0.5) ? shadowOccCube(idx, P, biasK) : shadowOccPF(idx, P, biasK);
}
// сила света лампы в точке (для доли света): спад (1 - (d/R)^2)^2 и косинус с обтеканием wr
float lampE(vec3 L, float R, float pw, vec3 P, vec3 N, float wr) {
    vec3 toL = L - P;
    float d = length(toL);
    if (pw <= 0.0 || d >= R) return 0.0;
    float x = d / R, a = 1.0 - x * x;
    float ndl = (d > 1e-3) ? dot(N, toL / d) : 1.0;
    return pw * a * a * clamp((ndl + wr) / (1.0 + wr), 0.0, 1.0);
}

// 05.11.2026 (игрок: «иконок при быстрой смене оружия... там тоже ты можешь взять полутона. Чтобы они не выглядели такими
// обрубленными, вырезанными»): ПОЛОСА БЫСТРЫХ СЛОТОВ (dc_quickslots.c qb_quad) - плашки, значки оружия и цифры, тексели игры
// в 3-7 раз крупнее точки экрана, края - ступеньками. Сглаживание MLAA прямо в текселях: у границы текселя, ближней к точке,
// берётся пролёт этой границы (до 16 текселей в каждую сторону); если на конце пролёта ступенька в один тексель (край уходит
// на соседний ряд и идёт дальше), линия края идёт от середины ступеньки к середине пролёта - лесенка становится прямой.
// Настоящий угол (перпендикулярный край длиннее текселя) и бугор (ступеньки на обоих концах в одну сторону) не трогаются -
// форма значков и цифр остаётся. Переход - на ширину точки экрана (производные UV); у прозрачного края доля 1/4..3/4 -
// тексель полупрозрачного прохода (режим 0 видеочипа, половина на половину), меньше - пусто. Окно квада: начало - UV первой
// вершины (у обоих треугольников квада она одна), ширина - биты 14..19 флагов, высота - биты 15..20 поля CLUT x; вне окна -
// прозрачно (соседний значок страницы не лезет в край). Первая проба 05.11 - xBR (Hyllian): пологие края плашек выходили
// пилой, «1» и «4» оплывали - заменён. DC_QS_BAR_SMOOTH=0 (dc_quickslots.c) - флага нет, как было.
// 05.11.2026 вечер (игрок: «у этих вот иконок черные вот эти края, черные точки, это на самом деле прозрачность»): тёмные
// края плашек нарисованы художником под тёмный фон инвентаря (там их не видно), а на полосе поверх мира и светлых плашек это
// чёрные точки и рамка. ⭐ 05.11 ночь (игрок: «тебе нужно превратить его было в градиент прозрачности, по сути... И обводку
// вокруг значков оружия самого не нужно было вырезать»): правило - бит 21 поля CLUT y (dc_quickslots.c qb_quad), только
// плашки: край сглажен под чёрное (тексель = цвет x покрытие), у текселя с пустотой сверху или снизу НЕПРОЗРАЧНОСТЬ = яркость /
// яркость соседа с другой стороны (до 1), цвет - без затемнения (тексель / доля); доля едет в битах 16..23 текселя (uxP).
// Полоса идёт конвейером 11 (предумноженная альфа, gpu_vk_raster.cpp dcvk_push_tri) - доля края MLAA и эта прозрачность
// ложатся плавно, без «пусто / половина / целиком» режима 0. Значки (с чёрной обводкой) и цифры (с тенью) - как есть, только
// MLAA. DC_QS_BAR_DARK=0 - правила нет.
int g_uxMode = 0;
float g_uxA = 1.0;          // 05.11 ночь: непрозрачность точки полосы (texelPath -> вывод прохода 2)
uint uxRaw(int u, int v, ivec4 rc, int tpage, int cx, int cy) {
    if (u < rc.x || v < rc.y || u >= rc.z || v >= rc.w) return 0u;
    return sampleTexel(u, v, tpage, cx, cy);
}
float uxLum(uint t) { return float(t & 31u) + float((t >> 5) & 31u) + float((t >> 10) & 31u); }
uint uxT(int u, int v, ivec4 rc, int tpage, int cx, int cy) {
    const uint t = uxRaw(u, v, rc, tpage, cx, cy);
    if (t == 0u || g_uxMode != 2) return t;
    const uint a = uxRaw(u, v - 1, rc, tpage, cx, cy), b = uxRaw(u, v + 1, rc, tpage, cx, cy);
    uint r = t;
    if (a == 0u && b != 0u) r = b;
    else if (b == 0u && a != 0u) r = a;
    else return t;
    const float c = uxLum(t) / max(uxLum(r), 1.0);
    if (c >= 1.0) return t;
    const uint al = uint(clamp(floor(c * 255.0 + 0.5), 1.0, 254.0));
    const vec3 q = min(floor(vec3(float(t & 31u), float((t >> 5) & 31u), float((t >> 10) & 31u)) / c + 0.5), vec3(31.0));
    return (t & 0x8000u) | uint(q.r) | (uint(q.g) << 5) | (uint(q.b) << 10) | (al << 16);
}
bool uxNe(uint a, uint b) {                // разные цвета: сумма разниц каналов в долях 5 бит от 5.4; прозрачный - от всех
    if (a == b) return false;
    if (a == 0u || b == 0u) return true;
    const vec3 d = abs(vec3(float(a & 31u), float((a >> 5) & 31u), float((a >> 10) & 31u))
                     - vec3(float(b & 31u), float((b >> 5) & 31u), float((b >> 10) & 31u)));
    return d.r + d.g + d.b >= 5.4;
}
vec4 uxP(uint t) {                         // цвет с долей, предумноженный (прозрачный - 0; доля плашки - биты 16..23, uxT)
    if (t == 0u) return vec4(0.0);
    const uint al = (t >> 16) & 255u;
    const float a = al != 0u ? float(al) / 255.0 : 1.0;
    return vec4(t5to8(t) * a, a);
}
bool uxEH(int u, int y, ivec4 rc, int tp, int cx, int cy) {    // край между рядами y-1 и y в столбце u
    return uxNe(uxT(u, y - 1, rc, tp, cx, cy), uxT(u, y, rc, tp, cx, cy));
}
bool uxEV(int x, int v, ivec4 rc, int tp, int cx, int cy) {    // край между столбцами x-1 и x в ряду v
    return uxNe(uxT(x - 1, v, rc, tp, cx, cy), uxT(x, v, rc, tp, cx, cy));
}
// ступенька на конце x пролёта по границе рядов y: -0.5 вверх, +0.5 вниз, 0 - нет её или это угол
float uxEndH(int x, int y, ivec4 rc, int tp, int cx, int cy) {
    const bool up = uxEV(x, y - 1, rc, tp, cx, cy), dn = uxEV(x, y, rc, tp, cx, cy);
    if (up == dn) return 0.0;
    if (up) return uxEV(x, y - 2, rc, tp, cx, cy) ? 0.0 : -0.5;
    return uxEV(x, y + 1, rc, tp, cx, cy) ? 0.0 : 0.5;
}
// то же на конце y пролёта по границе столбцов x: -0.5 влево, +0.5 вправо
float uxEndV(int x, int y, ivec4 rc, int tp, int cx, int cy) {
    const bool lf = uxEH(x - 1, y, rc, tp, cx, cy), rt = uxEH(x, y, rc, tp, cx, cy);
    if (lf == rt) return 0.0;
    if (lf) return uxEH(x - 2, y, rc, tp, cx, cy) ? 0.0 : -0.5;
    return uxEH(x + 1, y, rc, tp, cx, cy) ? 0.0 : 0.5;
}
float uxLine(float h0, float h1, float t) {     // сдвиг края по пролёту (t 0..1): от середины ступенек к середине пролёта
    if (h0 * h1 > 0.0) return 0.0;               // бугор - как есть
    return h0 * max(0.0, 1.0 - 2.0 * t) + h1 * max(0.0, 2.0 * t - 1.0);
}
const int UX_RUN = 16;
vec4 uiMlaa(vec2 uv, ivec4 rc, int tp, int cx, int cy, vec2 w) {
    const int u = int(floor(uv.x)), v = int(floor(uv.y));
    const vec4 own = uxP(uxT(u, v, rc, tp, cx, cy));
    float cH = 0.0, cV = 0.0;
    vec4 nH = own, nV = own;
    const int y = (uv.y - float(v)) < 0.5 ? v : v + 1;      // граница рядов, ближняя к точке
    if (uxEH(u, y, rc, tp, cx, cy)) {
        int a = u, b = u + 1;
        for (int k = 0; k < UX_RUN; k++) { if (!uxEH(a - 1, y, rc, tp, cx, cy)) break; a--; }
        for (int k = 0; k < UX_RUN; k++) { if (!uxEH(b, y, rc, tp, cx, cy)) break; b++; }
        const float h0 = uxEH(a - 1, y, rc, tp, cx, cy) ? 0.0 : uxEndH(a, y, rc, tp, cx, cy);
        const float h1 = uxEH(b, y, rc, tp, cx, cy) ? 0.0 : uxEndH(b, y, rc, tp, cx, cy);
        const float yl = float(y) + uxLine(h0, h1, (uv.x - float(a)) / float(b - a));
        if (v == y) { cH = clamp((yl - uv.y) / w.y + 0.5, 0.0, 1.0); nH = uxP(uxT(u, y - 1, rc, tp, cx, cy)); }
        else        { cH = clamp((uv.y - yl) / w.y + 0.5, 0.0, 1.0); nH = uxP(uxT(u, y, rc, tp, cx, cy)); }
    }
    const int x = (uv.x - float(u)) < 0.5 ? u : u + 1;      // граница столбцов, ближняя к точке
    if (uxEV(x, v, rc, tp, cx, cy)) {
        int a = v, b = v + 1;
        for (int k = 0; k < UX_RUN; k++) { if (!uxEV(x, a - 1, rc, tp, cx, cy)) break; a--; }
        for (int k = 0; k < UX_RUN; k++) { if (!uxEV(x, b, rc, tp, cx, cy)) break; b++; }
        const float h0 = uxEV(x, a - 1, rc, tp, cx, cy) ? 0.0 : uxEndV(x, a, rc, tp, cx, cy);
        const float h1 = uxEV(x, b, rc, tp, cx, cy) ? 0.0 : uxEndV(x, b, rc, tp, cx, cy);
        const float xl = float(x) + uxLine(h0, h1, (uv.y - float(a)) / float(b - a));
        if (u == x) { cV = clamp((xl - uv.x) / w.x + 0.5, 0.0, 1.0); nV = uxP(uxT(x - 1, v, rc, tp, cx, cy)); }
        else        { cV = clamp((uv.x - xl) / w.x + 0.5, 0.0, 1.0); nV = uxP(uxT(x, v, rc, tp, cx, cy)); }
    }
    return cH >= cV ? mix(own, nH, cH) : mix(own, nV, cV);
}

// ===== РАЗБОР ТЕКСЕЛЯ (09.10.2026: вынесен из main в texelPath) ===================================================
// Цвет текселя × цвет вершины (rgb8), «альбедо» для света (alb8) и «смешивается ли точка» (blend_this). false — точка
// прозрачна или не этого прохода (прежде здесь был discard). Входы — через g_uv / g_col / g_ruv: в варианте DC_SAMPLE_LOOP
// они взяты в точке выборки, в прочих — как пришли. Текст разбора — прежний.
bool texelPath(const int flags, const int pass_blend, out vec3 rgb8, out vec3 alb8, out bool blend_this) {
    rgb8 = vec3(0.0);
    alb8 = vec3(0.0);          // 25.09: «альбедо» для вспышки — цвет текселя (или вершины у нетекстурированных)
    blend_this = false;
    bool texel_blend = false;

    if ((flags & F_DITHER) != 0) {
        // CHAIN-LINK, NO CHECKER (14.09.2026 evening, player's two frames: "replace
        // mesh 1 (checker) with mesh 2 (the yard fence's diamond wire); where 2
        // already exists, remove 1"). A drawn lattice punched with a checker: keep
        // the wire texels (colour differs from the cell colour), the cells and the
        // punched texels are see-through. A checker-only texture: a procedural
        // diamond wire of period MESH_P in the texture's own colour, see-through
        // between the wires. Outside the checker zone (frame, panels): as drawn.
        int iy = v_info.y, iz = v_info.z;
        vec2 tuv = texelUV();
        int u = int(tuv.x), v = int(tuv.y);
        int zc = (flags >> 10) & 4095;
        vec3 cell8 = vec3(float(zc & 15), float((zc >> 4) & 15), float((zc >> 8) & 15)) * 17.0;
        // 31.10.2026: место карты решётки 1..8 (0 - нет): у F_DLATT биты 20..23 поля CLUT x, у F_SUBST биты 16..19 флагов.
        // Слово карты вместо текселя и dzone (до ~50 чтений VRAM); слово 2 и место 0 - тексель и зона по соседям, как было
        const int ds = ((flags & F_DLATT) != 0) ? ((iy >> 20) & 15) : ((flags & F_SUBST) != 0) ? ((flags >> 16) & 15) : 0;
        const uint dw = (ds > 0) ? dithcFetch(ds - 1, u, v) : 2u;
        const bool dmap = dw != 2u;
        uint texel = dmap ? ((dw == 1u) ? 0u : dw) : sampleWin(u, v, iy, iz, v_info.x);
        vec3 t8;
        if ((flags & F_DLATT) != 0) {
            // PURE CHECKER (14.09.2026 evening, final): a fine dither grille whose
            // "low-res underlay" is drawn both as colour and as extra holes. Inside
            // the checker zone draw ONE native-phase checker in the cell colour
            // (punched parity see-through, the other parity filled whatever the
            // texel), outside it (frame) the texture as drawn.
            int ph = ((flags & F_DPH) != 0) ? 1 : 0;
            if (dmap ? (dw == 1u) : dzone(u, v, texel, iy, iz, v_info.x)) {
                if (((u + v) & 1) == ph) return false;
                t8 = cell8;
            } else {
                if (texel == 0u) return false;
                t8 = t5to8(texel);
            }
            texel_blend = false;
        } else if ((flags & F_SUBST) != 0) {
            // CHAIN-LINK INSTEAD OF THE FINE DITHER GRILLE (14.09.2026 evening, player's
            // markup: green = chain-link is right, red = the fine grille is wrong): inside
            // the checker zone sample a clean 64x64 window of the page's chain-link with
            // its own CLUT; outside the zone (frame) the texture as drawn.
            // 15.09: packing (pt_renderer.c rl_emit_poly): window wu/16, wv/16 in tpage bits
            // 16..19 / 20..23, chain-link CLUT (x/16-48, y-496) in bits 20..23 of the CLUT
            // fields, scale x4 in flags bits 11..15 - the chain-link runs at S x the
            // grille's UV rate so its cells match the real chain-link next to it.
            if (dmap ? (dw == 1u) : dzone(u, v, texel, iy, iz, v_info.x)) {
                int scx = (((iy >> 20) & 15) + 48) * 16, scy = ((iz >> 20) & 15) + 496;
                int wu = ((v_info.x >> 16) & 15) * 16, wv = ((v_info.x >> 20) & 15) * 16;
                float sc = float((flags >> 11) & 31) * 0.25;
                if (sc <= 0.0) sc = 1.0;
                int su = int(floor(g_uv.x * sc)) & 63, sv = int(floor(g_uv.y * sc)) & 63;
                uint t2 = sampleTexel(wu + su, wv + sv, v_info.x, scx, scy);
                if (t2 == 0u) return false;
                t8 = t5to8(t2);
            } else {
                if (texel == 0u) return false;
                t8 = t5to8(texel);
            }
            texel_blend = false;
        } else {
            // WIRE ON REAL HOLES + CHECKER (val 2): every opaque texel is wire (or
            // frame) and stays, unless it is an isolated speck; a punched texel ON
            // a wire line (two opaque neighbours on opposite sides) is filled from
            // them, every other transparent texel is a real hole.
            uint n[8];
            n[0] = sampleWin(u - 1, v, iy, iz, v_info.x); n[1] = sampleWin(u + 1, v, iy, iz, v_info.x);
            n[2] = sampleWin(u, v - 1, iy, iz, v_info.x); n[3] = sampleWin(u, v + 1, iy, iz, v_info.x);
            n[4] = sampleWin(u - 1, v - 1, iy, iz, v_info.x); n[5] = sampleWin(u + 1, v + 1, iy, iz, v_info.x);
            n[6] = sampleWin(u - 1, v + 1, iy, iz, v_info.x); n[7] = sampleWin(u + 1, v - 1, iy, iz, v_info.x);
            if (texel != 0u) {
                int cnt = 0;
                for (int i = 0; i < 8; i++) if (n[i] != 0u) cnt++;
                if (cnt == 0) return false;
                t8 = t5to8(texel);
                texel_blend = (texel & 0x8000u) != 0u;
            } else {
                vec3 acc = vec3(0.0); float cnt = 0.0;
                for (int i = 0; i < 8; i += 2)
                    if (n[i] != 0u && n[i + 1] != 0u) { acc += t5to8(n[i]) + t5to8(n[i + 1]); cnt += 2.0; }
                if (cnt == 0.0) return false;
                t8 = acc / cnt;
                texel_blend = false;
            }
        }
        rgb8 = min(t8 * g_col / 128.0, vec3(255.0));
        alb8 = t8;
    } else if ((flags & F_TWIN) != 0) {
        // F_BLIT — VRAM refresh quad (upload/copy mirrored in stream order):
        // raw 15bpp fetch at absolute VRAM coords, no CLUT, no transparency.
#ifndef DC_FX_PASS
        if (v_rep >= 0) {
            // 05.10: залит экран из mods — его картинка PNG (любого размера) вместо залитых пикселей
            rgb8 = TEX_D(repTex[DC_REPI(v_rep)], g_ruv, g_dRx, g_dRy).rgb * 255.0;
        } else
#endif
        {
        uint texel = vramFetch(int(g_uv.x), int(g_uv.y));
        rgb8 = vec3(float(texel & 31u), float((texel >> 5) & 31u),
                    float((texel >> 10) & 31u)) * 8.0;
        }
    } else if ((flags & F_TEXTURED) != 0) {
        int iy = v_info.y, iz = v_info.z;
        int pw = int(pc.params.w + 0.5);
        bool true_color = (pw & 1) != 0;
        bool tex_filter = texFilt();              // 02.11.2026: только 3D (texFilt)
        vec3 t8;
        bool hifont_done = false;
        if (v_rep >= 0) {                     // 06.10.2026: и в проходах свечения/отражения (меш из mods)
            vec4 rc = TEX_D(repTex[DC_REPI(v_rep & 4095)], g_ruv, g_dRx, g_dRy);
            vec2 ruv = texelUV();
            // 31.10.2026: слот +4096 - тексель, изменённый анимацией лица, родной (выборка картинки - до ветки, в общем потоке)
            if (v_rep < 4096 || !faceLive(int(ruv.x), int(ruv.y), iy, iz, v_info.x)) {
                if (rc.a < 0.5) return false;
                uint rtx = sampleWin(int(ruv.x), int(ruv.y), iy, iz, v_info.x);
                texel_blend = (rtx & 0x8000u) != 0u;
                t8 = rc.rgb * 255.0;
                hifont_done = true;   // дальше — как у готового текселя
            }
        } else
        if ((flags & F_HIFONT) != 0) {
            // page-relative texel -> atlas coordinate (the atlas covers the
            // whole 256x256 page, bilinear across the S x S sub-texels)
            // the image holds two pages stacked: font page on top, title strips below
            float pageOff = ((flags & F_HIFONT2) != 0) ? 256.0 : 0.0;
            vec2 fuv = vec2(mod(g_uv.x, 256.0) / 256.0, (mod(g_uv.y, 256.0) + pageOff) / 512.0);
            vec4 hf = TEX_D(fontHi, fuv, g_dUx * vec2(1.0 / 256.0, 1.0 / 512.0), g_dUy * vec2(1.0 / 256.0, 1.0 / 512.0));
            if (hf.b < 0.5) {
                if (hf.a < 0.5) return false;                 // crisp edge at S x density
                int gi = clamp(int(hf.g * 15.0 + 0.5), 1, 15);
                vec3 body = t5to8(vramFetch((iy & 0x3FF) + gi, iz & 0x3FF));
                vec3 outl = t5to8(vramFetch((iy & 0x3FF) + 1,  iz & 0x3FF));
                t8 = mix(outl, body, clamp(hf.r, 0.0, 1.0));
                texel_blend = false;
                hifont_done = true;
            }
        }
        bool prev_done = false;
        if (!hifont_done && pc.prevMap.z > 0.5 && ((v_info.x >> 7) & 3) == 2) {
            // 15 bpp texel = a copy of the display buffer? colour from the previous hi-res frame
            vec2 cuv = g_uv;
            float dome = 1.0;
            if (pc.prevMap.z > 2.5) {
                // 21.09.2026: SMOOTH SCENE-CAPTURE CELL. The game warps the captured piece with four quads sharing a displaced
                // centre vertex - a piecewise-linear pyramid whose creases (and the flat x1.078 tint of the whole cell) read as
                // rectangles at 1080p. Here the cell is ONE undisplaced quad (g_uv = position inside the cell, texels) and the
                // displacement is a smooth dome: D * smoothstep(1 - r), zero with zero slope at the rim. Inverse by fixed point:
                // find p with p + D f(p) = this fragment. Cell size rides in the tpage high bits, D in the CLUT fields.
                vec2 hs = vec2(float(((v_info.x >> 9) & 63) * 4), float(((v_info.x >> 15) & 63) * 4)) * 0.5;
                vec2 dn = (vec2(float(v_info.y), float(v_info.z)) - 32768.0) / 16.0 / hs;
                float dl = length(dn);
                if (dl > 0.62) dn *= 0.62 / dl;                 // keep the map one-to-one (max slope of the dome is 1.5)
                vec2 sp = g_uv / hs - 1.0;
                vec2 p = sp;
                for (int it = 0; it < 20; it++) {
                    float u1 = clamp(1.0 - length(p), 0.0, 1.0);
                    dome = u1 * u1 * (3.0 - 2.0 * u1);
                    p = sp - dn * dome;
                }
                cuv = (p + 1.0) * hs;
                // 01.10.2026 (player, slot 6: "visual jitter"): SSAO is computed from the UNdisplaced depth of the world, so
                // under a dome its dark creases and halos (Regina's outline!) lie beside the displaced picture and swim at
                // 30 Hz. Fade the occlusion out where the picture is shifted by more than ~2 output pixels (prevMap.w bit 2).
                if ((int(pc.prevMap.w + 0.5) & 2) != 0) {
                    float tpo = max(length(g_dUy), 1e-4);          // PS1 pixels per output pixel
                    float sh = length(dn * hs) * dome / tpo;      // this fragment's shift, output pixels
                    g_aoCell = clamp(1.0 - sh * 0.5, 0.0, 1.0);
                }
            }
            vec2 P = vec2(float((v_info.x & 15) * 64), float(((v_info.x >> 4) & 1) * 256)) + cuv;
            vec2 q = (P - pc.prevRect.xy) / pc.prevRect.zw;
            if (q.x >= 0.0 && q.y >= 0.0 && q.x < 1.0 && q.y < 1.0) {
                if (pc.prevMap.z > 1.5) {
                    // 21.09.2026: SCENE CAPTURE (gpu_vk_raster.cpp Scap) - the game copied a piece of THIS frame into a
                    // scratch texture and draws it back warped (the "Third Energy" space distortion). prevTex holds our own
                    // frame as drawn so far; the VRAM copy is the software raster's picture (no room in it - black), so
                    // its zero texels must not punch holes. Bilinear by hand: the sampler is NEAREST.
                    vec2 ts = vec2(textureSize(prevTex, 0));
                    vec2 st = q * pc.prevMap.xy * ts - 0.5;
                    vec2 fr = fract(st);
                    vec2 b0 = (floor(st) + 0.5) / ts, b1 = b0 + 1.0 / ts;
                    vec3 c00 = TEX_0(prevTex, b0).rgb, c10 = TEX_0(prevTex, vec2(b1.x, b0.y)).rgb;
                    vec3 c01 = TEX_0(prevTex, vec2(b0.x, b1.y)).rgb, c11 = TEX_0(prevTex, b1).rgb;
                    t8 = mix(mix(c00, c10, fr.x), mix(c01, c11, fr.x), fr.y) * 255.0;
                    texel_blend = true;               // the frame is drawn with the mask bit set: a semi prim blends whole
                    if ((int(pc.prevMap.w + 0.5) & 1) != 0) {   // 01.10: no tint at all - only the transparent displacement
                        t8 = t8 / max(g_col / 128.0, vec3(0.01));
                    } else if (pc.prevMap.z > 2.5) {  // smooth cell: the cell's tint fades out with the dome (no bright box)
                        vec3 m = max(g_col / 128.0, vec3(0.01));
                        t8 = t8 * mix(vec3(1.0), m, dome) / m;
                    }
                } else {
                    uint texel = sampleWin(int(g_uv.x), int(g_uv.y), iy, iz, v_info.x);
                    if (texel == 0u) return false;            // transparent in VRAM = transparent here
                    texel_blend = (texel & 0x8000u) != 0u;
                    t8 = TEX_0(prevTex, q * pc.prevMap.xy).rgb * 255.0;
                }
                prev_done = true;
            }
        }
        if (hifont_done || prev_done) {
            // done above
        } else if ((flags & F_UIEDGE) != 0) {
            // 05.11.2026: полоса быстрых слотов - края по MLAA (uiMlaa выше); окно квада, переход - в точку экрана
            const ivec2 o = ivec2(floor(v_uvp + 0.5));
            const ivec4 rc = ivec4(o.x, o.y, o.x + ((flags >> 14) & 63) + 1, o.y + ((iy >> 15) & 63) + 1);
            const vec2 w = max(abs(g_dUx) + abs(g_dUy), vec2(1e-3));
            g_uxMode = (iz >> 20) & 3;                // 05.11 вечер: тёмное - прозрачность (uxT)
            const vec4 xc = uiMlaa(g_uv, rc, v_info.x, iy & 0x3FF, iz & 0x3FF, w);
            if (pass_blend == 2) {                    // 05.11 ночь: проход с настоящей альфой (конвейер 11) - доля как есть
                if (xc.a < 0.004) return false;
                t8 = xc.rgb / xc.a;
                g_uxA = min(xc.a, 1.0);
                texel_blend = true;
            } else {
                if (xc.a < 0.25) return false;
                t8 = xc.rgb / xc.a;
                texel_blend = xc.a < 0.75;            // край - половина на половину с тем, что под ним
            }
        } else if (tex_filter) {
            // DuckStation "Bilinear": filter AFTER palette decode, masking
            // fully-transparent texels out of the weight sum.
            float fu = g_uv.x - 0.5, fv = g_uv.y - 0.5;
            int u0 = int(floor(fu)), v0 = int(floor(fv));
            float du = fract(fu), dv = fract(fv);
            if ((int(pc.params.w + 0.5) & P_TEXSHARP) != 0) {
                const vec2 tpp = abs(g_dUx) + abs(g_dUy);           // texels per screen pixel (pixel derivatives)
                if (tpp.x + tpp.y > 1e-6) {
                    const vec2 k = clamp(tpp, vec2(1e-3), vec2(1.0));
                    du = clamp((du - 0.5) / k.x + 0.5, 0.0, 1.0);
                    dv = clamp((dv - 0.5) / k.y + 0.5, 0.0, 1.0);
                }
            }
            uint t00 = sampleWin(u0,     v0,     iy, iz, v_info.x);
            uint t10 = sampleWin(u0 + 1, v0,     iy, iz, v_info.x);
            uint t01 = sampleWin(u0,     v0 + 1, iy, iz, v_info.x);
            uint t11 = sampleWin(u0 + 1, v0 + 1, iy, iz, v_info.x);
            if ((flags & F_OPAQ0) != 0) {             // 13.11.2026: Opaque студии - 0000 как 8000 (чёрный цвет, не дыра)
                if (t00 == 0u) t00 = 0x8000u;
                if (t10 == 0u) t10 = 0x8000u;
                if (t01 == 0u) t01 = 0x8000u;
                if (t11 == 0u) t11 = 0x8000u;
            }
            float w00 = (1.0 - du) * (1.0 - dv) * (t00 != 0u ? 1.0 : 0.0);
            float w10 = du * (1.0 - dv)         * (t10 != 0u ? 1.0 : 0.0);
            float w01 = (1.0 - du) * dv         * (t01 != 0u ? 1.0 : 0.0);
            float w11 = du * dv                 * (t11 != 0u ? 1.0 : 0.0);
            float ws = w00 + w10 + w01 + w11;
            if (ws < 0.25) return false;              // mostly transparent
            t8 = (t5to8(t00) * w00 + t5to8(t10) * w10 +
                  t5to8(t01) * w01 + t5to8(t11) * w11) / ws;
            // semi bit from the dominant contributor
            uint dom = t00; float wd = w00;
            if (w10 > wd) { dom = t10; wd = w10; }
            if (w01 > wd) { dom = t01; wd = w01; }
            if (w11 > wd) { dom = t11; wd = w11; }
            texel_blend = (dom & 0x8000u) != 0u;
        } else {
            vec2 tuv = texelUV();
            uint texel = sampleWin(int(tuv.x), int(tuv.y), iy, iz, v_info.x);
            if (texel == 0u && (flags & F_OPAQ0) != 0) texel = 0x8000u;   // 13.11.2026: Opaque студии - чёрный цвет, как 8000
            if (texel == 0u) return false;            // fully transparent texel
            texel_blend = (texel & 0x8000u) != 0u;
            t8 = t5to8(texel);
        }
        alb8 = t8;
        if ((flags & F_RAW) != 0) {
            rgb8 = t8;
        } else {
            rgb8 = min(t8 * g_col / 128.0, vec3(255.0));
            // DuckStation "true colour": keep the full 8-bit result, no
            // ordered dither — at high internal resolution the dither grid
            // reads as noise instead of smoothing 5-bit banding.
            if (!true_color) {
                int d = dither4[(int(gl_FragCoord.y) & 3) * 4 + (int(gl_FragCoord.x) & 3)];
                rgb8 = clamp(rgb8 + vec3(float(d)), vec3(0.0), vec3(255.0));
            }
        }
    } else {
        // untextured: Gouraud color; whole prim blends when semi
        texel_blend = true;
        rgb8 = g_col;
        alb8 = g_col;
        if ((int(pc.params.w + 0.5) & 1) == 0) {
            int d = dither4[(int(gl_FragCoord.y) & 3) * 4 + (int(gl_FragCoord.x) & 3)];
            rgb8 = clamp(rgb8 + vec3(float(d)), vec3(0.0), vec3(255.0));
        }
    }

    bool semi = (flags & F_SEMI) != 0;
    blend_this = semi && texel_blend;
    // two-pass split: pass 0 draws non-blend texels, pass 1 draws blend texels (01.10 вечер: pass 2 — стекло, все тексели)
    if (pass_blend != 2 && (pass_blend == 0 ? blend_this : !blend_this)) return false;
    return true;
}

#ifndef DC_FX_PASS
// 27.09 вечер: ШЕРОХОВАТЫЙ МЕТАЛЛ - рельеф из текстуры, блеск и шероховатость текселя (см. main). 25.10.2026: текст блока main
// без изменений, main зовёт его там, где рельеф нужен.
void metalRelief(const vec3 alb8, const vec3 v_vpt, const vec3 v_nrm, const vec3 dVx, const vec3 dVy, const vec2 dUx,
                 const vec2 dUy, const vec2 dRx, const vec2 dRy, inout vec3 mN, inout float mShine, inout float mRough) {
        const vec2 tuv = texelUV();
        const int tu = int(floor(tuv.x)), tv = int(floor(tuv.y));
        const int iy = v_info.y, iz = v_info.z;
        const vec3 LW = vec3(0.299, 0.587, 0.114) / 255.0;
        // 08.12.2026 (игрок: «Спекулер, там, это вот все, что есть, когда материалы включаешь» - из HD): у текстуры из паков (v_rep)
        // высоты рельефа - яркость самой HD-картинки: соседи на шаг её текселя (у дали - на точку экрана) вдоль осей u и v игры.
        // Место в картинке линейно по UV игры: A = J_R * inv(J_U) по производным, au и av - UV картинки на тексель игры вдоль u и v.
        // Перепад яркости между соседями - та же мера наклона, что у текселей игры; прозрачный сосед - как сама точка (как у игры).
        // Зерно - по текселям картинки (у дали - клетками в точку экрана). DC_MAT_HD = false - по текселям игры, как было
        bool useHd = false;
        vec2 hu = vec2(0.0), hv = vec2(0.0);
        ivec2 hcell = ivec2(0);
        // +4096 у номера - сверка с маской живых лиц (gpu_vk_raster.cpp trep_tri: при HD-лицах - у всех картинок паков), сама картинка -
        // младшие 12 бит; тексель живого лица - родной, как у цвета (выше, ветка v_rep >= 0)
        const int ri = v_rep & 4095;
        if (DC_MAT_HD && v_rep >= 0 && (v_rep < 4096 || !faceLive(tu, tv, iy, iz, v_info.x))) {
            const float det = dUx.x * dUy.y - dUy.x * dUx.y;
            if (abs(det) > 1e-12) {
                const vec2 hts = vec2(textureSize(repTex[DC_REPI(ri)], 0));
                const vec2 au = (dRx * dUy.y - dRy * dUx.y) / det, av = (dRy * dUx.x - dRx * dUy.x) / det;
                const float lu = length(au * hts), lv = length(av * hts);                 // текселей картинки на тексель игры
                const float fp = max(1.0, max(length(dRx * hts), length(dRy * hts)));     // и на точку экрана (не меньше одного)
                if (lu > 1e-3 && lv > 1e-3) {
                    hu = au * (fp / lu); hv = av * (fp / lv);
                    hcell = ivec2(floor(g_ruv * hts / exp2(ceil(log2(fp)))));
                    useHd = true;
                }
            }
        }
        if (sh.mrg.y > 0.0) {
            const float hC = dot(alb8, LW);
            float hL, hR, hU, hD;
            if (useHd) {
                const vec3 LH = vec3(0.299, 0.587, 0.114);
                const vec4 q0 = textureGrad(repTex[DC_REPI(ri)], g_ruv - hu, dRx, dRy);
                const vec4 q1 = textureGrad(repTex[DC_REPI(ri)], g_ruv + hu, dRx, dRy);
                const vec4 q2 = textureGrad(repTex[DC_REPI(ri)], g_ruv - hv, dRx, dRy);
                const vec4 q3 = textureGrad(repTex[DC_REPI(ri)], g_ruv + hv, dRx, dRy);
                hL = (q0.a >= 0.5) ? dot(q0.rgb, LH) : hC; hR = (q1.a >= 0.5) ? dot(q1.rgb, LH) : hC;
                hU = (q2.a >= 0.5) ? dot(q2.rgb, LH) : hC; hD = (q3.a >= 0.5) ? dot(q3.rgb, LH) : hC;
            } else {
                const uint n0 = sampleWin(tu - 1, tv, iy, iz, v_info.x), n1 = sampleWin(tu + 1, tv, iy, iz, v_info.x);
                const uint n2 = sampleWin(tu, tv - 1, iy, iz, v_info.x), n3 = sampleWin(tu, tv + 1, iy, iz, v_info.x);
                hL = (n0 != 0u) ? dot(t5to8(n0), LW) : hC; hR = (n1 != 0u) ? dot(t5to8(n1), LW) : hC;
                hU = (n2 != 0u) ? dot(t5to8(n2), LW) : hC; hD = (n3 != 0u) ? dot(t5to8(n3), LW) : hC;
            }
            // базис текстуры без касательных вершин (производные точки и UV): T — куда растёт u, B — куда растёт v
            const vec3 c2 = cross(dVy, v_nrm), c1 = cross(v_nrm, dVx);
            vec3 T = c2 * dUx.x + c1 * dUy.x, B = c2 * dUx.y + c1 * dUy.y;
            const float tb = max(dot(T, T), dot(B, B));
            if (tb > 1e-24) {
                const float im = inversesqrt(tb);
                const float s = 1.5 * sh.mrg.y;                    // перепад яркости 0.2 между соседями — наклон ~17°
                vec3 n = normalize(v_nrm - (T * ((hR - hL) * s) + B * ((hD - hU) * s)) * im);
                if (dot(n, normalize(-v_vpt)) > 0.05) mN = n;       // рельеф не разворачивает грань от камеры
            }
        }
        const vec3 a = alb8 / 255.0;
        const float amx = max(max(a.r, a.g), a.b), amn = min(min(a.r, a.g), a.b);
        const float sat = (amx - amn) / max(amx, 1e-3);
        const float rust = clamp((a.r - max(a.g, a.b)) * 5.0, 0.0, 1.0) * smoothstep(0.12, 0.35, sat);   // рыжее — ржавчина
        const float grime = 1.0 - smoothstep(0.05, 0.28, dot(a, vec3(0.299, 0.587, 0.114)));             // тёмное — грязь
        const uint hh = useHd ? ((uint(hcell.x & 4095) * 73856093u) ^ (uint(hcell.y & 4095) * 19349663u) ^ (uint(ri & 0x1FF) * 83492791u))
                              : ((uint(tu & 255) * 73856093u) ^ (uint(tv & 255) * 19349663u) ^ (uint(v_info.x & 0x1FF) * 83492791u));
        const float grain = float((hh >> 7) & 1023u) / 1023.0;
        mShine = max((1.0 - clamp(sh.mrg.z, 0.0, 1.0) * max(rust, 0.7 * grime)) * (1.0 + sh.mrg.w * (grain - 0.5)), 0.0);
        mRough = clamp(sh.mrg.x, 0.0, 1.0);
}
#endif

// ===== БЛИКИ ПОД ПЕЛЕНОЙ ИГРЫ (08.12.2026 ночь, DC_SPEC_VEIL; gpu_vk_raster.cpp spec_veil_on, veil_collect) =====
// Игрок (слот 33, шахта большого лифта ST60F): «пока они едут, спускаются на этом лифте, там есть движок, когда свет
// включается, движок текстур или полигонов, стен». Свет в шахте игра включает затемнением: полноэкранный квад «вычитание»
// (B - F), серость 224 -> 8 за 36 кадров. Основа пола под ним чёрная, а пиксель с бликом (до 255) - нет: блики проступали на
// чёрном раньше пола. Полосы пелены на строке пикселя (vspare.x - сколько, veilV[i] = строка от, строка до (точки цели),
// множитель, вычитание в долях 255) применяются к основе пикселя (base - без добавок материала); добавка (full - base)
// гаснет в той же доле, что основа: где у консоли основа чёрная - чёрный и блик, где основа видна наполовину - блик тоже.
// Вне полос и под одним «средним» (B/2 + F/2: добавка и так гаснет вдвое вместе с кадром) - без изменений.
vec3 specUnderVeil(vec3 base, vec3 full) {
    const int nv = int(sh.vspare.x + 0.5);
    if (nv <= 0) return full;
    vec3 b = base;
    float m = 1.0, s = 0.0;
    bool hit = false;
    for (int i = 0; i < 4; i++) {
        if (i >= nv) break;
        const vec4 V = sh.veilV[i];
        if (gl_FragCoord.y < V.x || gl_FragCoord.y >= V.y) continue;
        b = max(b * V.z - vec3(V.w * 255.0), vec3(0.0));
        m *= V.z; s += V.w; hit = true;
    }
    if (!hit || (s <= 0.0 && m > 0.0)) return full;
    if (m <= 0.0) return base;                  // почти чёрная полоса (вычитание >= 0.9) - добавки нет совсем
    const vec3 kf = clamp(b / max(base * m, vec3(1e-3)), vec3(0.0), vec3(1.0));
    return base + (full - base) * kf;
}

void main() {
    int flags = v_info.w;
    int pass_blend = int(pc.params.x + 0.5);
    g_uv = v_uv; g_col = v_color; g_ruv = v_repuv;
#ifdef DC_SAMPLE_LOOP
    g_dRx = dFdx(v_repuv); g_dRy = dFdy(v_repuv);   // производные — здесь, в однородном потоке (в цикле выборок их нет)
    gl_SampleMask[0] = gl_SampleMaskIn[0];          // пути с ранним выходом пишут кадр всем покрытым выборкам
#endif
#if !defined(DC_SAMPLE_SHADING) && !defined(DC_SAMPLE_LOOP) && !defined(DC_FX_PASS)
    if (DC_MS_EDGE > 1) { g_dRx = dFdx(v_repuv); g_dRy = dFdy(v_repuv); }   // 17.11.2026: край MSAA (DC_MS_EDGE), однородный поток
#endif

#ifdef DC_FX_PASS
    // 25.09 вечер: проход отражения — только то, что выше пола (пол и всё под ним не отражается и не заслоняет)
    const int fxMode = int(pc.prevMap.w + 0.5);
    if (fxMode == 2 && v_rfd < (sh.rfx.x > 0.0 ? sh.rfx.x : 3.0)) discard;   // 04.11.2026: порог - gpu_vk_raster.cpp s_rfCull (слот 23)
    vec3 v_vpt = vec3(0.0);              /* ниже в этом варианте не читаются: выход — сразу после разбора текселя */
    const vec3 eyeV = vec3(0.0);
    vec3 v_nrm = vec3(0.0, 0.0, -1.0);
    vec3 dVx = vec3(0.0), dVy = vec3(0.0);
    vec2 dUx = vec2(0.0), dUy = vec2(0.0);
#else
    // нормаль поверхности из производных видовой точки (18.09: по ней тень
    // не ложится на грани, отвёрнутые от лампы, и берётся смещение по наклону)
    vec3 v_vpt = ((v_info.w & F_HUDW) != 0) ? vec3(0.0) : shadowViewPoint();   /* кадр B возвращает её в своё пространство; 06.12: шкала здоровья (F_HUDW) - без света мира */
    const vec3 eyeV = viewEye();         /* 10.11.2026: и глаз кадра B - туда же (взгляд = eyeV - v_vpt) */
    vec3 v_nrm = vec3(0.0, 0.0, -1.0);
    // 27.09 вечер: производные точки и UV — здесь, в однородном потоке (рельеф металла ниже; после discard и в ветвлениях
    // по текселю производные не определены)
    const vec3 dVx = dFdx(v_vpt), dVy = dFdy(v_vpt);
    const vec2 dUx = dFdx(v_uv), dUy = dFdy(v_uv);
    const vec2 dRx = dFdx(v_repuv), dRy = dFdy(v_repuv);   // 08.12.2026: и места в HD-картинке паков (рельеф металла по ней)
    {
        vec3 nrm = cross(dVx, dVy);
        float nl = length(nrm);
        if (nl > 1e-9) { nrm /= nl; v_nrm = (dot(nrm, v_vpt - eyeV) > 0.0) ? -nrm : nrm; }
    }
    // 13.11.2026 ночь (игрок, слот 5, ST113: «сгладь нормальный ... трупа лежачего ... hard edges ... А надо smooth edges»): вещь из
    // списка DC_SMOOTH_EDGES - вместо нормали грани гладкая нормаль вершины (gpu_vk_raster.cpp sm_nrm_frame, вид кадра A, как
    // v_vpt): блики, отражение, свет светящихся текстур, тени и луна идут по ней плавно, без граней. Сторону она держит наружу;
    // если смотрим на изнанку (нормаль грани к глазу с ней врозь) - разворот, как у нормали грани. DC_SMOOTH_NORMALS=0 - как было
    if ((flags & F_SMOOTHN) != 0 && (flags & (F_DLATT | F_SUBST | F_UIEDGE)) == 0 && dot(v_cn, v_cn) > 0.25) {
        const vec3 sn = normalize(v_cn);
        v_nrm = (dot(sn, v_nrm) < 0.0) ? -sn : sn;
    }

    // Wireframe overlay (DC_WIREFRAME): flat green edges over the finished
    // image. Everything below is skipped - no texturing, no discards - so an
    // edge always shows, including the polygons that texture out to nothing.
    if ((int(pc.params.w + 0.5) & 32) != 0) {
        // vertex colour, not hardcoded green (2026-08-30): the overlay now
        // carries meaning - red enemy boxes, a green targeted one, a yellow
        // aim ray - and painting them all green erased it.
        out_color = vec4(clamp(v_color.rgb / 255.0, 0.0, 1.0), aoMaskOut());
        return;
    }

    // SHORT-BOOM BODY FADE (params.y, 1 = solid; params.z = cell size). When
    // the camera is pushed in close, the character blocks the view - the RE
    // remakes dissolve her there, this is that dissolve. There is no alpha to
    // dissolve WITH (PS1 semi-transparency is fixed halves/quarters and only
    // acts on bit-15 texels, which none of hers are), so it is a per-fragment
    // discard on an ordered 4x4 grid in SCREEN space: identical holes in her
    // front and back faces, so the room shows through them rather than her
    // own insides. 16 levels + the continuous ramp from the solver = smooth.
    if (pc.params.y < 0.999 && (flags & F_ACTOR) != 0) {
        int sc = int(max(pc.params.z, 1.0));
        ivec2 g = ivec2(gl_FragCoord.xy) / sc;
        float thr = (float(bayer4[(g.y & 3) * 4 + (g.x & 3)]) + 0.5) / 16.0;
        if (pc.params.y <= thr) discard;
    }

    // DC_DBG_PRIM: 1 = mosaic per prim identity; 2 = characters green / world
    // black; 3 = per-primitive colour, actor only; 4 = like 2 but the REAL
    // texture path runs first, so every discard the normal renderer performs
    // (transparent texel, bilinear coverage) shows up as a hole in the green
    // silhouette. Mode 2 answers "did the polygon rasterize", mode 4 answers
    // "did the polygon SURVIVE texturing" — the difference is the texture-side
    // dropout that grows as polygons minify with distance.
    int dbg = (int(pc.params.w + 0.5) >> 2) & 7;
    {
        if (dbg != 0 && dbg != 4 && (flags & F_TWIN) == 0) {     /* 28.09: режим 4 — после выборки текстуры (ниже) */
            if (pass_blend == 1) discard;        // single opaque pass
            if (dbg == 2) {
                // Actor green, other GEOMETRY dark blue, background stays
                // black — a black pixel INSIDE the body is a real hole
                // (nothing rasterized there), blue is just equipment/world.
                // Backface actor prims render DARK green: culling them
                // (tried) turned every silhouette-edge prim whose winding
                // breathes through zero into a fake blinking hole, while
                // bright green would hide real holes behind the backfaces.
                // Dark green = "inner surface here", still clearly not a
                // hole and clearly not the front mesh.
                if ((flags & 32) != 0) {
                    out_color = ((flags & 16) != 0) ? vec4(0.0, 0.35, 0.0, aoMaskOut())
                                                    : vec4(0.0, 0.0, 0.45, aoMaskOut());
                    return;
                }
                out_color = ((flags & 16) != 0) ? vec4(0.0, 1.0, 0.0, aoMaskOut())
                                                : vec4(0.0, 0.0, 0.45, aoMaskOut());
                return;
            }
            // dbg 3 = per-PRIMITIVE identity colour, ACTOR only, world black:
            // every body polygon keeps one stable colour frame to frame, so a
            // polygon that blinks, swaps with its neighbour, or loses the
            // depth test shows up as a colour change — invisible in the flat
            // green view where the whole body is one colour.
            uint h = (uint(v_uvp.x) * 73856093u) ^ (uint(v_uvp.y) * 19349663u) ^
                     (uint(v_info.x) * 83492791u) ^ (uint(v_info.z) * 2654435761u);
            vec3 idc = vec3(float((h >> 16) & 255u),
                            float((h >> 8) & 255u),
                            float(h & 255u)) / 255.0;
            out_color = vec4(0.25 + 0.75 * idc, aoMaskOut());
            return;
        }
    }
#endif

    vec3 rgb8;
    vec3 alb8 = vec3(0.0);       // 25.09: «альбедо» для вспышки — цвет текселя (или вершины у нетекстурированных)
    bool blend_this = false;
    g_dUx = dUx; g_dUy = dUy;
#ifdef DC_SAMPLE_LOOP
    {   // 09.10: тексель в точке каждой покрытой выборки; прозрачные и чужого прохода снимаются маской, свет ниже — один раз
        // по среднему цвету оставшихся (свет линеен по цвету текселя: тень — множитель, луна, вспышки, свет — прибавки)
        // 28.10.2026: ОДИН ТЕКСЕЛЬ НА ПИКСЕЛЬ. При 3-5x точка текстуры PS1 закрывает несколько пикселей: внутри полигона все
        // выборки читают один и тот же тексель, и цикл делал одну работу N раз. Покрыты все выборки и у всех одна целая точка
        // текстуры (как её берёт texelPath) - texelPath один раз: тексель выборки 0, цвет вершин в центре (среднее цвета по
        // выборкам и есть центр). Края полигона, фильтрация, PNG из mods, шрифт, решётки и купол - по выборкам, как раньше.
        const int cov = gl_SampleMaskIn[0];
        bool one = false;
        if (DC_MS_FULL != 0 && cov == DC_MS_FULL && (flags & F_DITHER) == 0 && v_rep < 0) {
            const bool twin = (flags & F_TWIN) != 0;
            if (!twin && (flags & F_TEXTURED) == 0) one = true;            // без текстуры - только цвет вершин
            else if ((flags & F_UIEDGE) != 0) one = true;                  // 05.11: полоса слотов - долю края считает uiMlaa
            else if (twin || ((flags & F_HIFONT) == 0 && !texFilt()
                              && !(pc.prevMap.z > 0.5 && ((v_info.x >> 7) & 3) == 2))) {
                g_uv = interpolateAtSample(v_uv, 0);
                const ivec2 t0 = ivec2(twin ? g_uv : texelUV());
                one = true;
                for (int s = 1; (DC_MS_FULL >> s) != 0; s++) {
                    g_uv = interpolateAtSample(v_uv, s);
                    if (ivec2(twin ? g_uv : texelUV()) != t0) { one = false; break; }
                }
                g_uv = interpolateAtSample(v_uv, 0);
            }
        }
        // texelPath в шейдере один (два вызова - две копии кода, больше регистров): один тексель - один проход цикла
        vec3 rAcc = vec3(0.0), aAcc = vec3(0.0);
        float uAcc = 0.0;                                                  // 05.11 ночь: доля полосы слотов (g_uxA)
        int nKeep = 0, keep = 0;
        for (int m = one ? 1 : cov; m != 0; m &= m - 1) {                   // 28.10: только покрытые выборки, по порядку
            const int s = findLSB(m);
            if (!one) {
                g_uv = interpolateAtSample(v_uv, s);
                g_col = interpolateAtSample(v_color, s);
                g_ruv = interpolateAtSample(v_repuv, s);
            }
            vec3 r, a; bool bt;
            if (!texelPath(flags, pass_blend, r, a, bt)) continue;
            rAcc += r; aAcc += a; uAcc += g_uxA; nKeep++; keep |= one ? cov : 1 << s;
            blend_this = bt;
        }
        if (nKeep == 0) discard;
        const float inv = 1.0 / float(nKeep);
        rgb8 = rAcc * inv; alb8 = aAcc * inv; g_uxA = uAcc * inv;
        gl_SampleMask[0] = keep;
        g_uv = v_uv; g_col = v_color; g_ruv = v_repuv;   // дальше (рельеф металла) — точка пикселя
    }
#else
#if !defined(DC_SAMPLE_SHADING) && !defined(DC_FX_PASS)
    // 17.11.2026: КРАЙ ПОЛИГОНА ПРИ MSAA (DC_MS_EDGE выше): покрыта часть выборок - UV в середине покрытых, тексель свой
    if (DC_MS_EDGE > 1 && (flags & F_UIEDGE) == 0) {
        const int msAll = (1 << DC_MS_EDGE) - 1;
        const int msCov = gl_SampleMaskIn[0] & msAll;
        if (msCov != 0 && msCov != msAll) {
            vec2 so = vec2(0.0);
            float sn = 0.0;
            for (int m = msCov; m != 0; m &= m - 1) {
                const int s = findLSB(m);
                so += (DC_MS_EDGE == 2) ? MS_POS2[s & 1] : (DC_MS_EDGE == 4) ? MS_POS4[s & 3] : MS_POS8[s & 7];
                sn += 1.0;
            }
            so = so / sn - vec2(0.5);
            g_uv = v_uv + dUx * so.x + dUy * so.y;
            g_ruv = v_repuv + g_dRx * so.x + g_dRy * so.y;
        }
    }
#endif
    if (!texelPath(flags, pass_blend, rgb8, alb8, blend_this)) discard;
#endif
#ifdef DC_ZPRE
    // 15.11.2026 (gpu_vk_raster.cpp DC_ZFIRST): ПРОХОД «СНАЧАЛА ГЛУБИНА» - dc_raster_zpre / dc_raster_sl_zpre. Всё выше - общий
    // текст с основным проходом: те же отбрасывания и та же маска выборок; ниже у непрозрачного прохода (params.x = 0)
    // отбрасываний нет. Цвет не пишется (маска записи цвета у конвейера 0), свет и материалы не считаются.
    out_color = vec4(0.0);
    return;
#endif
#ifndef DC_FX_PASS
    // 05.11.2026 ночь: полоса быстрых слотов проходом 2 конвейера 11 (gpu_vk_raster.cpp dcvk_push_tri) - предумноженная альфа:
    // доля края MLAA и прозрачность тёмных краёв плашек (uxT) - плавно. Свет и прочее интерфейсу не нужны.
    if (pass_blend == 2 && (flags & F_UIEDGE) != 0) {
        const vec3 uc = ((int(pc.params.w + 0.5) & 1) != 0) ? clamp(rgb8 / 255.0, 0.0, 1.0)
                                                             : floor(clamp(rgb8, 0.0, 255.0) / 8.0) / 31.0;
        const float ua = clamp(g_uxA, 0.0, 1.0);
        out_color = vec4(uc * ua, ua);
        return;
    }
#endif
#ifndef DC_FX_PASS
    // 28.09.2026: DC_DBG_PRIM=4 — как 2 (Регина зелёная, прочая геометрия синяя, фон чёрный), но ПОСЛЕ настоящей выборки
    // текстуры: пиксель, который обычная отрисовка выбрасывает (прозрачный тексель), остаётся дырой в силуэте.
    if (((int(pc.params.w + 0.5) >> 2) & 7) == 4 && (flags & F_TWIN) == 0) {
        if (pass_blend == 1) discard;
        out_color = ((flags & 16) != 0) ? vec4(0.0, 1.0, 0.0, aoMaskOut()) : vec4(0.0, 0.0, 0.45, aoMaskOut());
        return;
    }
#endif

#ifdef DC_FX_PASS
    // 25.09 вечер: вывод проходов свечения и отражения. Сложение (pass 1 — полупрозрачные «сложение»: лазеры, ореолы,
    // вспышки) — свой цвет × вклад (prevRect.x), альфа не трогается. Непрозрачное: свечение — текстура «светится» (бит 23
    // страницы с 25.09 ночи; биты 21..22 — материал пола) своим цветом ярче порога (prevRect.z) × вклад (prevRect.y), прочее —
    // чёрный заслон; отражение — персонажи и «светится» своим цветом (альфа 1), прочее — заслон «отражать нечего» (0).
    {
        const bool texOK = (flags & F_TEXTURED) != 0 && (flags & F_SUBST) == 0;
        const bool glowTex = texOK && ((v_info.x >> 23) & 1) != 0;
        const bool charP = (flags & (F_ACTOR | F_CHAR)) != 0;
        if (pass_blend == 1) {
            // свечение: только ядро ярче порога (prevRect.w) — лазеры и ореолы; тусклый большой конус света не светится.
            // 25.09 ночь (игрок, слот 13: «на текстуру лазеров свечение почему-то не действует»): полупрозрачное из списка
            // «светится» — без порога яркости (слой лазера — белый тексель × цвет вершины 20,0,0, ядро 0.15 < порога 0.55)
            // и со своим вкладом prevMap.x (glow_mark).
            float k = pc.prevRect.x;
            if (fxMode == 1) {
                if (glowTex) k = pc.prevMap.x;
                else k *= smoothstep(pc.prevRect.w, pc.prevRect.w + 0.3, max(max(rgb8.r, rgb8.g), rgb8.b) / 255.0);
                // 25.09 ночь: нетекстурное «сложение» (жёлтое стекло смотрового окна ST303 — теперь квадом в 3D, заливки)
                // не источник света — не светится; лазеры, огоньки и вспышки игры текстурные
                if ((flags & F_TEXTURED) == 0) k = 0.0;
            }
            out_color = vec4(rgb8 / 255.0 * k, 0.0);
            return;
        }
        if (fxMode == 1) {
            vec3 e = vec3(0.0);
            if (glowTex) {
                float lum = max(max(rgb8.r, rgb8.g), rgb8.b) / 255.0;
                e = rgb8 / 255.0 * smoothstep(pc.prevRect.z, pc.prevRect.z + 0.25, lum) * pc.prevRect.y;
            }
            // 25.09 ночь (3), игрок: «эмиссив уменьши в 3 раза, а свет от светящихся текстур верни как было»: альфа — метка
            // «здесь сама светящаяся текстура»; размытие несёт её до G1, сложение с кадром (dc_glow_comp.frag) кладёт на неё
            // только долю ореола glow_self — лампа не выбеливается, вокруг ореол полной силой
            out_color = vec4(e, (glowTex && pc.prevRect.y > 0.0) ? 1.0 : 0.0);
        } else {
            // 21.11.2026 вечер (слот 33, ST307): вещь комнаты, у которой стоит живое существо (мёртвый раптор, которого едят компи), -
            // своим цветом, как персонажи: её перевёрнутая копия была заслоном и резала их отражения на обрывки
            const bool bodyP = (flags & F_REFLBODY) != 0 && (flags & (F_DITHER | F_DLATT | F_SUBST | F_UIEDGE)) == 0;
            out_color = (charP || glowTex || bodyP) ? vec4(rgb8 / 255.0, 1.0) : vec4(0.0);
        }
        return;
    }
#endif

    // ===== ШЕРОХОВАТЫЙ МЕТАЛЛ (27.09 вечер, игрок, слот 3: «материал металла как будто пластик а не металл. нет
    // шероховатости, нет матовости») ===== Блик, отблеск окружения и отражение пола считались по гладкой нормали грани —
    // весь металл блестел ровно, как пластмасса. Теперь у металла (материал 2, выбор в приложении):
    //  * РЕЛЬЕФ ИЗ САМОЙ ТЕКСТУРЫ: яркость текселя — высота, нормаль наклоняется по разности соседей (u±1, v±1) в базисе
    //    текстуры (T, B из производных видовой точки и UV) — блик и отблеск ломаются по рисунку рифлёнки, царапин, заклёпок;
    //  * МАТОВОСТЬ ПО ТЕКСЕЛЮ: ржавчина (рыжий оттенок) и грязь (тёмное) почти не блестят и не отражают, чистый металл — как
    //    был; зерно — разброс блеска по текселям (привязан к текселю, не плывёт);
    //  * ШЕРОХОВАТОСТЬ: блик шире и мягче, отблеск и отражение на полу слабее и мутнее, отражение дрожит по рельефу.
    // mrg (UBO 436..439): x шероховатость, y сила рельефа, z матовость ржавчины/грязи, w зерно; все 0 — как было
    // (DC_METAL_ROUGH=0 / галка F8 «металл шероховатый»).
    vec3 mN = v_nrm;          // нормаль с рельефом (у металла; прочим — нормаль грани)
    float mShine = 1.0;       // блеск текселя: 1 — чистый металл, меньше — ржавчина, грязь
    float mRough = 0.0;       // шероховатость (0 — как было)
    // 15.11.2026 (gpu_vk_raster.cpp DC_LM_DARK): источники кадра, до которых полигону комнаты заведомо далеко (так пометила
    // запечённая карта света) - их пропускает и свет светящихся текстур, и блик от них
    uint lmDarkSkip = 0u;
    // 15.11.2026 (DC_F_LMVS): источники света светящихся текстур и лампы бликов, достающие до полигона (dc_raster.vert)
    uint lmGlMask = 0xFFFFFFFFu, lmSpMask = 0xFFFFFFFFu;
#ifndef DC_LEAN   // 25.10.2026: the last safe level (s_rasterSafe 2) - only the texel, item glint and glass
#ifndef DC_FX_PASS
    // 25.10.2026: рельеф считается там, где он нужен: с материалами - здесь, как было; без них (DC_F_MATER = false) его читает
    // только вспышка выстрела (mN) - там, когда вспышка есть
    const bool metalHere = !blend_this && v_vpt.z > 1.0 && (flags & (F_ACTOR | F_CHAR)) == 0 && (flags & F_TEXTURED) != 0 &&
        (flags & (F_SUBST | F_DITHER | F_TWIN)) == 0 && texMat(flags, v_info.x) == 2 &&
        (sh.mrg.x > 0.0 || sh.mrg.y > 0.0 || sh.mrg.z > 0.0 || sh.mrg.w > 0.0);
    if (DC_F_MATER && metalHere) metalRelief(alb8, v_vpt - eyeV, v_nrm, dVx, dVy, dUx, dUy, dRx, dRy, mN, mShine, mRough);
#endif

    // ===== 10.11.2026 RELIGHT: СВОЙ СВЕТ КОМНАТЫ ВМЕСТО НАРИСОВАННОГО (gpu_vk_raster.cpp lm_relight_frame, lmb.y = 1) =====
    // Игрок: «ты автоматически попробуй свет везде расставить и подменить типы... Как это в игре сделано. Текстурами и фейковым
    // светом. Так ты сделай реальным светом». Полигон модели комнаты берёт свет из карты: лампы файла комнаты (RoomBake\lights),
    // ambient и направленные, тени от стен - как вид Lit студии: тексель × свет, до 255/128. Новая карта входит за 0.5 с (lmc.w).
    // Персонажи, двери и всё, что едет, полупрозрачное, светящиеся текстуры, экраны и полигоны без карты - нарисованный свет.
    // Тени персонажей ложатся поверх (ниже), вспышка выстрела прибавляется, как была
    bool relit = false;
    bool rlOwn = false;                   // 11.11: свет пикселя - лампы relight (персонаж или место комнаты без карты)
#ifndef DC_FX_PASS
    if (DC_F_LIGHTS && sh.lmb.y != 0u && sh.lmc.x > 0.5 && v_lmid > 0u && v_vpt.z > 1.0 && !blend_this && (flags & F_TEXTURED) != 0 &&
        (flags & (F_ACTOR | F_CHAR | F_RAW | F_TWIN | F_DITHER | F_SUBST | F_GLASS | F_FLAT2D | F_HIFONT | F_HIFONT2 | F_UIEDGE)) == 0 &&
        ((v_info.x >> 23) & 1) == 0 && texMat(flags, v_info.x) != 7) {
        const ivec2 tb = ivec2(int(v_lmid & 255u) * 4, int(v_lmid >> 8u));
        const vec4 t0 = v_lmid == 65535u ? vec4(0.0) : texelFetch(lmPoly, tb, 0);   // 65535 - место, которое едет: карты нет
        if (t0.w <= 0.5 && sh.lmdp[2].y > 0.5) {
            rgb8 = mix(rgb8, rlObjLit(alb8, v_vpt, v_nrm), sh.lmc.w);       // 11.11 (задача E): те же лампы (rlObjLit выше)
            rlOwn = true;
        }
        if (t0.w > 0.5) {
            const vec4 t3 = texelFetch(lmPoly, tb + ivec2(3, 0), 0);
            const vec3 pr = vec3(dot(sh.v2r[0].xyz, v_vpt) + sh.v2r[0].w, dot(sh.v2r[1].xyz, v_vpt) + sh.v2r[1].w,
                                 dot(sh.v2r[2].xyz, v_vpt) + sh.v2r[2].w);
            const vec3 eyeR = vec3(dot(sh.v2r[0].xyz, eyeV) + sh.v2r[0].w, dot(sh.v2r[1].xyz, eyeV) + sh.v2r[1].w,
                                   dot(sh.v2r[2].xyz, eyeV) + sh.v2r[2].w);
            if (t3.w < 0.0 || dot(t3.xyz, eyeR - pr) > 0.0) {             // t3.w < 0 - двусторонний: свет обеих сторон
                const vec4 t1 = texelFetch(lmPoly, tb + ivec2(1, 0), 0);
                const vec4 t2 = texelFetch(lmPoly, tb + ivec2(2, 0), 0);
                const vec3 rel = pr - t0.xyz;
                const vec2 st = clamp(vec2(dot(rel, t1.xyz), dot(rel, t2.xyz)), vec2(0.0), vec2(t0.w, abs(t3.w)));
                const vec3 E = textureLod(lmTex, (vec2(t1.w, t2.w) + st) / vec2(textureSize(lmTex, 0)), 0.0).rgb;
                rgb8 = mix(rgb8, min(alb8 * clamp(E, vec3(0.0), vec3(255.0 / 128.0)), vec3(255.0)), sh.lmc.w);
                relit = true;
            }
        }
    }
    // 10.11.2026 ночь: персонажи - свет тех же ламп по гладкой нормали (rlChrLit выше); нетекстурные и «как есть» - свет игры
    if (DC_F_LIGHTS && sh.lmb.y != 0u && sh.lmc.x > 0.5 && sh.lmdp[1].x > 0.5 && v_vpt.z > 1.0 && !blend_this && (flags & (F_ACTOR | F_CHAR)) != 0 &&
        (flags & F_TEXTURED) != 0 && (flags & (F_RAW | F_SUBST | F_FLAT2D)) == 0 && dot(v_cn, v_cn) > 0.25) {
        rgb8 = mix(rgb8, rlChrLit(alb8, (flags & F_ACTOR) != 0, v_vpt, eyeV, normalize(v_cn)), sh.lmc.w);
        rlOwn = true;
    }
#endif

    // ===== ТЕНЬ ОТ ЛАМПЫ ИГРЫ (18.09.2026) =============================
    // Свет комнаты запечён в вершинах, поэтому лампа ничего не добавляет: она
    // только ОТНИМАЕТ там, где подвижное перекрыло путь до неё. Карта глубины
    // снята из точки лампы по треугольникам персонажа.
    // Ламп может быть несколько: их тени УМНОЖАЮТСЯ, поэтому там, где тени
    // пересекаются, темнее, чем под одной. 27.09 (2): новый путь (spf.x) —
    // тени без зерна, лампы складываются по доле света (см. «ДОЛЯ СВЕТА»).
    float litMoon = 1.0;                  // 25.09 вечер: видна ли отсюда луна (её слой карты) — для лунного света ниже
    if (DC_F_SHADOW && sh.cfg.x > 0.5) {
        int nL = min(int(sh.cfg.x + 0.5), 8);   // 27.11.2026 (слот 64): до 8 слоёв карты
        int dbg = int(sh.cfg.w + 0.5);
        vec3 vpt = v_vpt;
        if (vpt.z > 1.0) {
            // угол поворота выборки — от координат пикселя: узор не крутится
            // между кадрами (иначе полутень бы кипела), но кольца не видно
            float ang = fract(sin(dot(floor(gl_FragCoord.xy), vec2(12.9898, 78.233))) * 43758.5453) * 6.2831853;
            vec2 rot = vec2(cos(ang), sin(ang));
            if (dbg == 2) {
                int cov = 0;                       // 0 вне поля ламп, 1 лицом, 2 отвёрнут
                for (int i = 0; i < nL; i++) { int p = shadowProbe(i, vpt, v_nrm); if (p == 1) { cov = 1; break; } if (p == 2) cov = 2; }
                rgb8 = (cov == 1) ? vec3(40.0, 200.0, 40.0)
                     : (cov == 2) ? vec3(200.0, 40.0, 40.0)
                                  : vec3(200.0, 200.0, 40.0);
            } else {
                // ТЕНЬ НА САМОМ ПЕРСОНАЖЕ (18.09 вечер). Модель низкополигональная,
                // нормали здесь берутся из производных, и её собственные грани
                // ловили тень пятнами — игрок: «рандомно полигоны резко затенены».
                // По умолчанию персонаж свою тень не получает (cfg2.x = 0);
                // DC_SHADOW_SELF=1 возвращает её с увеличенным смещением.
                bool actor = (flags & (F_ACTOR | F_CHAR)) != 0;
                float shade = 1.0;
                if (!actor || sh.cfg2.x > 0.5) {
                    float bk = actor ? sh.cfg2.y : 1.0;
                    int mL = (sh.mdir.w > -0.5) ? int(sh.mdir.w + 0.5) : -1;
                    if (sh.spf.x > 0.5) {
                        // 27.09 (2): ДОЛЯ СВЕТА. Тень лампы отнимает только то, что эта лампа сюда приносит. Свет в точке —
                        // общий свет комнаты (spf.y) + лампы рядом (со своей тенью и без неё): тень одной лампы из нескольких
                        // светлее, где заслонены все — темнее всего. Прежде тени умножались, и каждая была тёмной, как одна.
                        const float wr = actor ? 0.5 : sh.sps.y;
                        // 15.11.2026 (DC_F_OCC1, см. у констант): сначала - заслонён ли в этой точке свет хоть одной лампы
                        float occ4[8] = float[8](0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
                        bool anyOcc = !DC_F_OCC1;
                        if (DC_F_OCC1) {
                            for (int i = 0; i < nL; i++) {
                                if (i == mL || shPar(i).x <= 0.0) continue;   // у такой лампы доля света - ноль (Ei ниже)
                                occ4[i] = shadowOcc(i, vpt, bk);   // 29.11.2026: кубическая карта или подогнанная
                                if (occ4[i] > 0.0) anyOcc = true;
                            }
                        }
                        // ⭐ 20.11.2026 ночь (игрок: «есть два источника света, они расположены в разных местах, и между ними встает
                        // персонаж, то эти два источника света, естественно, ослабляют тени, исходящие от персонажа, от каждого из
                        // них. Они, это мультипликация, но на ослабление тени. Там, где... источники пересекаются и накладываются»):
                        // каждая тень по-прежнему - лишь доля света своей лампы (свет других ламп её ослабляет), а там, где тени
                        // разных ламп легли друг на друга, они УМНОЖАЮТСЯ: (1 - доля A) x (1 - доля B), а не 1 - A - B. Тени одной
                        // лампы от двух тел - одна карта, объединение (20.11 вечер). rfx.y = 0 (DC_SHADOW_MUL=0) - сумма, как было.
                        const bool shMul = sh.rfx.y > 0.5;
                        float keep = 1.0;
                        float lost = 0.0;
                        if (anyOcc) {
                            float Et = sh.spf.y;
                            float Ei[8] = float[8](0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
                            for (int i = 0; i < nL; i++) {
                                if (i == mL || shPar(i).x <= 0.0) continue;
                                Ei[i] = lampE(shLpos(i).xyz, shLpos(i).w, shSpw(i), vpt, v_nrm, wr);
                                Et += Ei[i];
                            }
                            const int nlo = int(sh.sps.x + 0.5);
                            for (int j = 0; j < 8; j++) {
                                if (j >= nlo) break;
                                Et += lampE(sh.slp[j].xyz, sh.slp[j].w, sh.slw[j >> 2][j & 3], vpt, v_nrm, wr);
                            }
                            for (int i = 0; i < nL; i++) {
                                if (i == mL) continue;
                                const float share = shPar(i).x * Ei[i] / max(Et, 1e-4);
                                if (share < 0.003) continue;
                                const float oi = share * (DC_F_OCC1 ? occ4[i] : shadowOcc(i, vpt, bk));
                                lost += oi;
                                keep *= 1.0 - clamp(oi, 0.0, 1.0);
                            }
                        }
                        shade = shMul ? keep : clamp(1.0 - lost, 0.0, 1.0);
                        if (mL >= 0 && mL < nL) {          // луна — как была: свой слабый свет и своя гладкая тень
                            const float li = (sh.mpf.x > 0.5) ? moonLitPF(mL, vpt, v_nrm) : shadowLit(mL, vpt, v_nrm, rot, bk);
                            litMoon = li;
                            shade *= 1.0 - shPar(mL).x * (1.0 - li);
                        }
                    } else
                    for (int i = 0; i < nL; i++) {
                        float li = (i == mL && sh.mpf.x > 0.5) ? moonLitPF(i, vpt, v_nrm)   // 25.09 ночь: луна без шума
                                                               : shadowLit(i, vpt, v_nrm, rot, bk);
                        if (i == mL) litMoon = li;
                        shade *= 1.0 - shPar(i).x * (1.0 - li);
                    }
                }
                if (dbg == 7) {
                    // кто помечен как персонаж: зелёный — Регина, красный — прочие
                    if ((flags & F_ACTOR) != 0)      rgb8 = vec3(40.0, 220.0, 40.0);
                    else if ((flags & F_CHAR) != 0)  rgb8 = vec3(230.0, 40.0, 40.0);
                } else if (dbg == 6) {
                    // восстановленная видовая точка: канал = 128 + координата/40
                    rgb8 = clamp(vec3(128.0) + vpt / 40.0, vec3(0.0), vec3(255.0));
                } else if (dbg == 5) {
                    // куда фрагмент попадает в карте (R,G) и стоит ли там кто-то (синий)
                    vec4 lp = sh.vp[0] * vec4(vpt, 1.0);
                    vec3 nd = lp.xyz / max(lp.w, 1e-6);
                    vec2 suv = nd.xy * 0.5 + 0.5;
                    bool inside = suv.x > 0.0 && suv.x < 1.0 && suv.y > 0.0 && suv.y < 1.0;
                    float d = inside ? texture(shadowMap, vec3(suv, 0.0)).r : 1.0;
                    rgb8 = vec3(255.0 * clamp(suv.x, 0.0, 1.0),
                                255.0 * clamp(suv.y, 0.0, 1.0),
                                (d < 0.9999) ? 255.0 : 0.0);
                } else if (dbg == 8) {
                    // 28.11.2026 (слот 64): где кончается поле карты луны - внутри зелёным, за краем красным (поверх множителя тени)
                    const int mLd = (sh.mdir.w > -0.5) ? int(sh.mdir.w + 0.5) : -1;
                    bool inM = false;
                    if (mLd >= 0) {
                        vec4 lpm = shVP(mLd) * vec4(vpt, 1.0);
                        if (lpm.w > 0.0) { vec2 mu = lpm.xy / lpm.w * 0.5 + 0.5; inM = mu.x > 0.0 && mu.x < 1.0 && mu.y > 0.0 && mu.y < 1.0; }
                    }
                    rgb8 = vec3(255.0 * shade) * (inM ? vec3(0.55, 1.0, 0.55) : vec3(1.0, 0.45, 0.45));
                } else if (dbg == 9) {
                    // 29.11.2026 (слот 64): кубические карты - слой 0 целиком в левом квадрате экрана (четверти - грани), светлое - ближе
                    const vec2 mq = gl_FragCoord.xy / 1080.0;
                    if (mq.x < 1.0 && mq.y < 1.0) {
                        const float dd = texture(shadowMap, vec3(mq, 0.0)).r;
                        const float zz = (dd >= 1.0) ? 1e9 : sh.ccfg.w / max(sh.ccfg.z - dd, 1e-6);
                        rgb8 = vec3(255.0 * clamp(1.0 - zz / 24000.0, 0.0, 1.0), (dd < 1.0) ? 60.0 : 0.0, 0.0);
                    }
                } else if (dbg == 10) {
                    // 29.11.2026 (слот 64): доля заслонённого по кубической карте - лампа слота 0 красным, 1 зелёным, 2 синим
                    rgb8 = rgb8 * 0.35 + 255.0 * vec3(shadowOcc(0, vpt, 1.0), shadowOcc(1, vpt, 1.0), shadowOcc(2, vpt, 1.0));
                } else if (dbg == 4) {
                    rgb8 = vec3(255.0 * shade);     // чистый множитель тени
                } else if (dbg == 3) {
                    // сама карта слоя 0 во весь экран: белое — что в неё попало
                    vec2 m = gl_FragCoord.xy / 1080.0;
                    rgb8 = (m.x < 1.0)
                         ? vec3(255.0 * (1.0 - texture(shadowMap, vec3(m, 0.0)).r))
                         : rgb8;
                } else if (dbg == 1) {
                    vec4 lp = sh.vp[0] * vec4(vpt, 1.0);
                    vec3 nd = (lp.w > 0.0) ? lp.xyz / lp.w : vec3(-1.0);
                    vec2 suv = nd.xy * 0.5 + 0.5;
                    float sd0 = (suv.x > 0.0 && suv.x < 1.0 && suv.y > 0.0 && suv.y < 1.0)
                              ? texture(shadowMap, vec3(suv, 0.0)).r : 1.0;
                    rgb8 = vec3(255.0 * (1.0 - sd0), 255.0 * clamp(nd.z, 0.0, 1.0), 0.0);
                } else if (texMat(flags, v_info.x) != 7) {
                    rgb8 *= shade;          // 29.09 поздно: экран светится сам — тень лампы его не гасит
                }
            }
        } else if (dbg == 2) {
            rgb8 = vec3(40.0, 40.0, 220.0);        // глубины нет — тень сюда лечь не может
        }
    }

    // ===== ЛУННЫЙ СВЕТ (25.09 вечер, игрок: «сделай во всех 13 комнатах слабый директион свет») =====
    // Направленный источник на бесконечности (pt_renderer.c, луна в комнатах с небом): поверхность, обращённая к луне,
    // получает свой цвет × слабый голубоватый свет по нормали из производных; где луну заслонил персонаж (её слой карты
    // теней), света нет — отсюда и лёгкая тень. Только то, у чего есть глубина, и не смешиваемые тексели.
    if (DC_F_SHADOW && sh.mdir.w > -0.5 && sh.cfg.x > 0.5 && v_vpt.z > 1.0 && !blend_this && int(sh.cfg.w + 0.5) == 0) {
        // 27.09 вечер (игрок: «грани четкие видны вблизи - из-за включенных теней наших»): нормаль из производных — плоская
        // нормаль полигона, и на персонаже луна ложилась на каждый полигон своей ровной долей — лицо и руки гранились. Теперь
        // (mcol.w ≥ 0 — DC_MOON_CHR_SMOOTH=1) персонаж берёт среднюю нормаль видимой стороны (половина луча к камере): свет луны
        // на нём ровный и плавно зависит только от того, с какой стороны мы смотрим. mcol.w < 0 — по граням, как было
        // (обтекание = −1 − mcol.w).
        const bool chrL = (flags & (F_ACTOR | F_CHAR)) != 0;
        const bool mSm = sh.mcol.w >= 0.0;
        float mndl = (chrL && mSm) ? 0.5 * dot(normalize(eyeV - v_vpt), sh.mdir.xyz) : dot(v_nrm, sh.mdir.xyz);
        float mwr = mSm ? sh.mcol.w : (-1.0 - sh.mcol.w);
        if (chrL) mwr = max(mwr, 0.5);   // персонажи: грани грубые, свет их обтекает
        float mlam = clamp((mndl + mwr) / (1.0 + mwr), 0.0, 1.0);
        const float mRl = ((relit || rlOwn) && sh.lmb.w == 0u) ? 1.0 - sh.lmc.w : 1.0;   // 10.11 (relight): направленный свет уже в карте
        rgb8 = min(rgb8 + alb8 * sh.mcol.rgb * (mlam * litMoon * mRl), vec3(255.0));
    }

    // ===== ВСПЫШКА ВЫСТРЕЛА / ВЗРЫВА КАК СВЕТ (25.09.2026) =====
    // Точечный источник на кадр-два (pt_renderer.c dc_flash_frame): поверхность получает свой цвет × свет со спадом
    // (1 - d/R)^2 и по нормали из производных — грань, отвёрнутая от вспышки, почти не светится. Складывается ПОСЛЕ тени
    // лампы (это другой источник). Только то, у чего есть глубина (не интерфейс и не текст), и не смешиваемые тексели.
    if (DC_F_LIGHTS && sh.flp.w > 0.0 && v_vpt.z > 1.0 && !blend_this) {
        vec3 toF = sh.flp.xyz - v_vpt;
        float fd = length(toF);
        if (fd < sh.flp.w) {
#ifndef DC_FX_PASS
            if (!DC_F_MATER && DC_F_FLASH_RELIEF && metalHere) metalRelief(alb8, v_vpt - eyeV, v_nrm, dVx, dVy, dUx, dUy, dRx, dRy, mN, mShine, mRough);
#endif
            float fa = 1.0 - fd / sh.flp.w;
            fa *= fa;
            // 28.09: персонаж (flc.w ≥ 0) — средняя нормаль видимой стороны, как у луны: без граней полигонов
            const bool fChr = (flags & (F_ACTOR | F_CHAR)) != 0, fSm = sh.flc.w >= 0.0;
            float ndl = (fd <= 1e-3) ? 1.0 : (fChr && fSm) ? 0.5 * dot(normalize(eyeV - v_vpt), toF / fd)
                                                          : dot(mN, toF / fd);   /* 27.09 вечер: у металла — с рельефом */
            float wr = fSm ? sh.flc.w : (-1.0 - sh.flc.w);
            if (fChr) wr = max(wr, 0.5);   // персонажи: грани грубые, свет их обтекает
            float lam = clamp((ndl + wr) / (1.0 + wr), 0.0, 1.0);
            rgb8 = min(rgb8 + alb8 * sh.flc.rgb * (fa * lam), vec3(255.0));
        }
    }

    // ===== СВЕТ ОТ СВЕТЯЩИХСЯ ТЕКСТУР (25.09 поздно, игрок: «от светящихся текстур тоже должен быть эффект — реальный свет,
    // настраиваемый, того цвета, какого текстура») ===== До 8 точечных источников (gpu_vk_raster.cpp gl_lights_build: группы
    // треугольников «светится», цвет самой текстуры): альбедо × цвет × (1 − d/R)² × косинус, как у вспышки. Сама
    // светящаяся текстура своим светом не подсвечивается. Только то, у чего есть глубина, и не смешиваемые тексели.
    {
        const int ngl = int(sh.spare.x + 0.5) + int(sh.spare.w + 0.5);   /* 19.10: и источники 9..16 (glp2/glc2); 28.10: до 32 */
        const bool glowSelf = (flags & F_TEXTURED) != 0 && (flags & F_SUBST) == 0 && ((v_info.x >> 23) & 1) != 0;
        if (DC_F_MATER && (ngl > 0 || sh.lmc.x > 0.5) && v_vpt.z > 1.0 && !blend_this && !glowSelf) {
            const bool chr = (flags & (F_ACTOR | F_CHAR)) != 0;
            uint lmSkip = 0u;              // источники, чей свет этот пиксель уже взял из карты
            float lmKeep = 1.0;            // их доля живого света, пока новая карта входит
#ifndef DC_FX_PASS
            // 09.11.2026 (пункт 3 игрока): полигон модели комнаты - свет светильников и тени от стен из карты, посчитанной один
            // раз при запекании (gpu_vk_raster.cpp lm_bake); только лицевая сторона (запекалась она), лампы, чей свет сейчас не
            // такой, как при запекании, - поправкой по маске видимости
            if (DC_F_LMVS && sh.lmc.x > 0.5 && sh.lmb.y == 0u && !chr && v_lmid > 0u && v_lmid < 65535u) {
                // 15.11.2026 (DC_LM_VERTEX): место в карте пришло из вершины - одно чтение карты
                if (v_lmst.x == 1u) {
                    const vec2 ac = clamp(v_lmuv, v_lmrc.xy, v_lmrc.zw);
                    vec3 add = textureLod(lmTex, ac / vec2(textureSize(lmTex, 0)), 0.0).rgb * sh.lmc.y;
                    const int nd = int(sh.lmc.z + 0.5);
                    if (nd > 0) {                              // поправки ламп, чей свет сейчас не такой, как при запекании
                        const uvec2 mk = texelFetch(lmMask, ivec2(ac), 0).rg;
                        for (int k = 0; k < 8; k++) {
                            if (k >= nd) break;
                            const vec4 dc = sh.lmdc[k];
                            const int b = int(dc.w + 0.5);
                            const uint seen = b < 32 ? ((mk.x >> uint(b)) & 1u) : ((mk.y >> uint(b - 32)) & 1u);
                            if (seen == 0u) continue;
                            const vec4 dp = sh.lmdp[k];
                            const vec3 toL = dp.xyz - v_vpt;
                            const float d2 = dot(toL, toL);
                            if (d2 >= dp.w * dp.w) continue;
                            const float d = sqrt(d2);
                            float fa = 1.0 - d / dp.w;
                            fa *= fa;
                            const float ndl = (d <= 1e-3) ? 1.0 : dot(mN, toL / d);
                            add += dc.rgb * (fa * clamp((ndl + 0.25) / 1.25, 0.0, 1.0));
                        }
                    }
                    rgb8 = min(rgb8 + alb8 * max(add, vec3(0.0)) * sh.lmc.w, vec3(255.0));
                    lmSkip = sh.lmb.x;
                    lmKeep = 1.0 - sh.lmc.w;
                } else if (v_lmst.x == 3u && sh.lmc.x > 1.5) {  // лампы карты не достают (DC_LM_DARK, см. ниже)
                    lmSkip = sh.lmb.x;
                    lmKeep = 0.0;
                    lmDarkSkip = sh.lmb.x;
                }
                if (v_lmst.x == 1u || v_lmst.x == 2u) { lmGlMask = v_lmst.y; lmSpMask = v_lmst.z; }
            }
            if (!DC_F_LMVS && sh.lmc.x > 0.5 && sh.lmb.y == 0u && !chr && v_lmid > 0u && v_lmid < 65535u) {   // 10.11: lmb.y = 1 - карта relight (выше); 11.11: 65535 - карты нет
                const ivec2 tb = ivec2(int(v_lmid & 255u) * 4, int(v_lmid >> 8u));
                const vec4 t0 = texelFetch(lmPoly, tb, 0);
                if (t0.w > 0.5) {
                    const vec4 t3 = texelFetch(lmPoly, tb + ivec2(3, 0), 0);
                    const vec3 pr = vec3(dot(sh.v2r[0].xyz, v_vpt) + sh.v2r[0].w, dot(sh.v2r[1].xyz, v_vpt) + sh.v2r[1].w,
                                         dot(sh.v2r[2].xyz, v_vpt) + sh.v2r[2].w);
                    const vec3 eyeR = vec3(dot(sh.v2r[0].xyz, eyeV) + sh.v2r[0].w, dot(sh.v2r[1].xyz, eyeV) + sh.v2r[1].w,
                                           dot(sh.v2r[2].xyz, eyeV) + sh.v2r[2].w);
                    if (dot(t3.xyz, eyeR - pr) > 0.0) {
                        const vec4 t1 = texelFetch(lmPoly, tb + ivec2(1, 0), 0);
                        const vec4 t2 = texelFetch(lmPoly, tb + ivec2(2, 0), 0);
                        const vec3 rel = pr - t0.xyz;
                        const vec2 st = clamp(vec2(dot(rel, t1.xyz), dot(rel, t2.xyz)), vec2(0.0), vec2(floor(t0.w), t3.w));   // 15.11: дробная часть t0.w - признак плоского полигона
                        const vec2 ac = vec2(t1.w, t2.w) + st;
                        vec3 add = textureLod(lmTex, ac / vec2(textureSize(lmTex, 0)), 0.0).rgb * sh.lmc.y;
                        const uvec2 mk = texelFetch(lmMask, ivec2(ac), 0).rg;
                        const int nd = int(sh.lmc.z + 0.5);
                        for (int k = 0; k < 8; k++) {
                            if (k >= nd) break;
                            const vec4 dc = sh.lmdc[k];
                            const int b = int(dc.w + 0.5);
                            const uint seen = b < 32 ? ((mk.x >> uint(b)) & 1u) : ((mk.y >> uint(b - 32)) & 1u);
                            if (seen == 0u) continue;
                            const vec4 dp = sh.lmdp[k];
                            const vec3 toL = dp.xyz - v_vpt;
                            const float d2 = dot(toL, toL);
                            if (d2 >= dp.w * dp.w) continue;
                            const float d = sqrt(d2);
                            float fa = 1.0 - d / dp.w;
                            fa *= fa;
                            const float ndl = (d <= 1e-3) ? 1.0 : dot(mN, toL / d);
                            add += dc.rgb * (fa * clamp((ndl + 0.25) / 1.25, 0.0, 1.0));
                        }
                        rgb8 = min(rgb8 + alb8 * max(add, vec3(0.0)) * sh.lmc.w, vec3(255.0));
                        lmSkip = sh.lmb.x;
                        lmKeep = 1.0 - sh.lmc.w;
                    }
                } else if (t0.w < -0.5 && sh.lmc.x > 1.5) {
                    // 15.11.2026 (игрок: «весь свет, материалы нужно запечь. Пусть они будут запеченными и не будут считаться»;
                    // gpu_vk_raster.cpp DC_LM_DARK): ПОЛИГОН, ДО КОТОРОГО НЕ ДОСТАЁТ НИ ОДИН ЗАПЕЧЁННЫЙ СВЕТИЛЬНИК (в таблице карты
                    // t0.w = -1; запас - допуски карты по месту и радиусу лампы, кадр это проверяет: lmc.x = 2). Свет этих
                    // источников на нём - ноль в любой точке, и перебирать их незачем; прежде такой полигон (их большинство)
                    // обходил все источники кадра, и каждый оказывался мимо
                    lmSkip = sh.lmb.x;
                    lmKeep = 0.0;
                    lmDarkSkip = sh.lmb.x;
                }
            }
#endif
            // 10.11 (relight): свет светильников на таком полигоне - в лампах комнаты; пока карта входит - уходит вместе с нарисованным
            if ((relit || rlOwn) && sh.lmb.z == 0u) { lmSkip = 0xFFFFFFFFu; lmKeep = 1.0 - sh.lmc.w; }
            // 15.11.2026 (DC_LM_DARK, DC_LM_VERTEX): обходятся только источники, которым есть что дать этой точке - не взятые из
            // карты и достающие до полигона (маска вершинной ступени). Порядок обхода и результат те же
            const uint glAll = (ngl >= 32) ? 0xFFFFFFFFu : ((1u << uint(max(ngl, 0))) - 1u);
            for (uint gm = glAll & lmGlMask & ((lmKeep < 0.001) ? ~lmSkip : 0xFFFFFFFFu); gm != 0u; gm &= gm - 1u) {
                const int i = findLSB(gm);
                float lk = 1.0;
                if (((lmSkip >> uint(i)) & 1u) != 0u) lk = lmKeep;
                const vec4 gP = glP(i);
                vec3 toL = gP.xyz - v_vpt;
                const float d2 = dot(toL, toL);
                if (d2 >= gP.w * gP.w) continue;           /* 28.10: мимо шара - без корня (ламп до 32) */
                const vec4 gC = glC(i);
                float d = sqrt(d2);
                float fa = 1.0 - d / gP.w;
                fa *= fa;
                // 28.09 (игрок, слот 12: «от дымки света такое же затенение граней, как было от теней»): у персонажа
                // (glc.w ≥ 0) — средняя нормаль видимой стороны (половина луча к камере), как у луны: плоская нормаль
                // полигона гранила руки, спину, волосы. glc.w < 0 — по граням, как было (обтекание −1 − w)
                const bool gSm = gC.w >= 0.0;
                float ndl = (d <= 1e-3) ? 1.0 : (chr && gSm) ? 0.5 * dot(-normalize(v_vpt), toL / d)
                                                              : dot(mN, toL / d);   /* 27.09 вечер: у металла — с рельефом */
                float gw = gSm ? gC.w : (-1.0 - gC.w);
                float wr = chr ? max(gw, 0.5) : gw;
                float lam = clamp((ndl + wr) / (1.0 + wr), 0.0, 1.0);
                rgb8 = min(rgb8 + alb8 * gC.rgb * (fa * lam * lk), vec3(255.0));
            }
        }
    }
#endif   // DC_LEAN

#ifndef DC_FX_PASS
#ifndef DC_LEAN
    // ===== ОТРАЖЕНИЕ НА ПОЛУ (25.09 вечер, игрок: «на кафеле и металле отражались бы лазеры, лампы и Регина») =====
    // Пол из списка «блестит» (бит 21 страницы, выбор в приложении; rfc.w = 2 — любой пол, проверка) берёт картинку
    // прохода отражения в своей точке экрана: персонажи там со своим цветом и альфой 1 (подмешиваются), светящееся —
    // сложением (альфа 0). Только грань, смотрящая вверх, на уровне плоскости пола (± допуск rfc.z) — ступени, столы и стены
    // не зеркалят; к краю допуска и к прямому взгляду сверху отражение слабее.
    // 25.09 ночь (игрок: «сделай настройку понятнее и чтобы указывать мог что есть что») — МАТЕРИАЛ пола, биты 21..22
    // страницы (выбор в приложении): 1 кафель — неярко и чётко, 2 металл — мутно и в цвет самого металла, 3 глянец (мокрый
    // пол) — сильно и почти зеркально. Сила и размытие у каждого свои (rfm0/rfm1). rfc.w = 2 — любой пол как кафель.
    if (DC_F_MATER && sh.rfc.w > 0.5 && v_vpt.z > 1.0 && !blend_this && (flags & (F_ACTOR | F_CHAR)) == 0) {
        // 29.09 поздно: жидкость (кровь) отражает как глянец; бумага, бетон и экран пол не зеркалят
        int mat = texMat(flags, v_info.x);
        mat = (mat == 7) ? 0 : texMatShade(mat);
        if (mat == 0 && sh.rfc.w > 1.5) mat = 1;
        float hgt = abs(dot(v_vpt, sh.rfp.xyz) - sh.rfp.w);
        if (mat != 0 && dot(v_nrm, sh.rfp.xyz) > 0.85 && hgt < sh.rfc.z) {
            float mstr  = (mat == 1) ? sh.rfm0.x : (mat == 2) ? sh.rfm0.z : sh.rfm1.x;
            float mblur = (mat == 1) ? sh.rfm0.y : (mat == 2) ? sh.rfm0.w : sh.rfm1.y;
            vec2 rs = vec2(textureSize(reflTex, 0));
            vec2 ruv = gl_FragCoord.xy * 0.5 / rs;
            if (mat == 2) {                   // 27.09 вечер: шероховатый металл — мутнее, слабее, дрожит по рельефу
                mblur *= 1.0 + 2.5 * mRough;
                mstr *= mShine * (1.0 - 0.5 * mRough);
                ruv += (mN.xy - v_nrm.xy) * (16.0 * sh.mrg.y) / rs;
            }
            vec4 r = texture(reflTex, ruv);
            if (mblur > 0.05) {
                // два шестиугольника (половина и полный радиус, второй повёрнут на 30°) — без «двойников» креста
                vec2 o1 = vec2(mblur * 0.5) / rs, o2 = vec2(mblur) / rs;
                r *= 0.2;
                for (int j = 0; j < 6; j++) {
                    float a = float(j) * 1.0471976;
                    r += texture(reflTex, ruv + vec2(cos(a), sin(a)) * o1) * (0.8 / 12.0)
                       + texture(reflTex, ruv + vec2(cos(a + 0.5235988), sin(a + 0.5235988)) * o2) * (0.8 / 12.0);
                }
            }
            if (mat == 2) {                   // металл: отражение окрашено цветом самого металла
                float mx = max(max(alb8.r, alb8.g), max(alb8.b, 1.0));
                r.rgb *= mix(vec3(1.0), alb8 / mx, clamp(sh.rfm1.z, 0.0, 1.0));
            }
            float cv = clamp(dot(normalize(eyeV - v_vpt), sh.rfp.xyz), 0.0, 1.0);
            float k = clamp(mstr * mix(1.0, 0.55, cv) * (1.0 - hgt / sh.rfc.z), 0.0, 1.0);
            rgb8 = min(rgb8 * (1.0 - k * clamp(r.a, 0.0, 1.0)) + r.rgb * 255.0 * k, vec3(255.0));
        }
    }

    // ===== БЛИКИ МАТЕРИАЛОВ (25.09 ночь, игрок, слот 13: «материал металла кажется не работает» — металлом отмечена кодовая
    // панель на стене, а материал давал только отражение на полу) ===== Поверхность с материалом (биты 21..22 страницы) под
    // ЛЮБЫМ углом — стена, предмет, пол — получает блик Блинна-Фонга от ламп игры (spp/spc: таблица ламп комнаты, pt_renderer.c
    // dc_spec_frame) и от света светящихся текстур (glp/glc): металл — широкий блик в свой цвет, кафель — узкий и слабый,
    // глянец — узкий и сильный. Блик идёт вместе с камерой — по нему металл и читается металлом. Только то, у чего есть
    // глубина, не смешиваемые тексели, не персонажи.
    if (DC_F_MATER && sh.spare.y > 0.5 && v_vpt.z > 1.0 && !blend_this && (flags & (F_ACTOR | F_CHAR)) == 0) {
        const int smat = texMatShade(texMat(flags, v_info.x));   // 29.09 поздно: жидкость — глянец, экран — стекло (кафель)
        if (smat != 0) {
            float shin = (smat == 1) ? sh.msp.x : (smat == 2) ? sh.msp.z : sh.msp2.x;
            float kstr = (smat == 1) ? sh.msp.y : (smat == 2) ? sh.msp.w : sh.msp2.y;
            // 27.09 вечер: шероховатый металл — блик шире и мягче (степень ниже), слабее; ржавчина и грязь не блестят;
            // нормаль с рельефом текстуры (у прочих материалов mN = нормаль грани, mShine = 1, mRough = 0)
            const vec3 N = mN;
            if (smat == 2) {
                shin = max(shin * (1.0 - 0.65 * mRough), 2.0);
                kstr *= mShine * (1.0 - 0.3 * mRough);
            }
            vec3 tint = vec3(1.0);
            if (smat == 2) {
                float mx = max(max(alb8.r, alb8.g), max(alb8.b, 1.0));
                tint = mix(vec3(1.0), alb8 / mx, clamp(sh.msp2.z, 0.0, 1.0));
            }
            const vec3 V = normalize(eyeV - v_vpt);
            vec3 acc = vec3(0.0);
            const int nsp = int(sh.spare.z + 0.5);
            const float sal = sqrt(2.0 / (max(shin, 0.0) + 2.0));   // 09.11.2026: ширина лепестка как шероховатость (лампы с формой)
            /* 09.11.2026: все лампы комнаты сразу (до 16), было 4 выбранных; 15.11.2026 (DC_LM_VERTEX): из них - достающие до полигона */
            for (uint sm = ((1u << uint(clamp(nsp, 0, 16))) - 1u) & lmSpMask; sm != 0u; sm &= sm - 1u) {
                const int i = findLSB(sm);
                const vec4 sP = spP(i);
                const vec4 sC = spC(i);
                vec3 toL = sP.xyz - v_vpt;          // к точке источника, по которой лепесток
                vec3 toN = toL;                     // к ближней к пикселю точке источника: досягаемость и горизонт
                float en = 1.0;                     // большой источник - лепесток шире, пик ниже (яркость та же)
                // 09.11.2026 (студия, lights.json): форма лампы в w цвета - остаток от 65536 - радиус сферы источника, частное - номер
                // оси капсулы + 1 (spa); точка лепестка - ближняя к отражённому лучу точка отрезка, потом сферы (Karis 2013); w = 0 -
                // точка, как было
                if (sC.w > 0.5) {
                    const vec3 Rv = reflect(-V, N);
                    const float cs = floor(sC.w / 65536.0 + 1e-4);
                    const float sr = sC.w - cs * 65536.0;
                    if (cs > 0.5) {
                        const vec3 ax = sh.spa[clamp(int(cs + 0.5) - 1, 0, 6)].xyz;
                        const vec3 L0 = toL - ax, Ld = 2.0 * ax;
                        const float ll = max(dot(Ld, Ld), 1e-6);
                        toN = L0 + clamp(-dot(L0, Ld) / ll, 0.0, 1.0) * Ld;
                        const float rl = dot(Rv, Ld);
                        toL = L0 + clamp((dot(Rv, L0) * rl - dot(L0, Ld)) / max(ll - rl * rl, 1e-6), 0.0, 1.0) * Ld;
                        en *= sal / min(sal + length(ax) / (2.0 * max(length(toL), 1.0)), 1.0);
                    }
                    if (sr > 0.5) {
                        const vec3 cr = dot(toL, Rv) * Rv - toL;
                        toL += cr * clamp(sr / max(length(cr), 1e-3), 0.0, 1.0);
                        const float sa = sal / min(sal + sr / (2.0 * max(length(toL), 1.0)), 1.0);
                        en *= sa * sa;
                    }
                }
                const float d2 = dot(toN, toN);
                if (d2 >= sP.w * sP.w || d2 < 1e-6) continue;
                float d = sqrt(d2);
                float ndl = dot(N, toN / d);
                if (ndl <= 0.0) continue;
                const float tl = length(toL);
                vec3 L = (sC.w > 0.5 && tl > 1.0) ? toL / tl : toN / d;
                float s = pow(max(dot(N, normalize(L + V)), 0.0), shin);
                float fa = 1.0 - d / sP.w;
                acc += sC.rgb * (s * fa * en * min(1.0, ndl * 4.0));
            }
            const int ngs = int(sh.spare.x + 0.5) + int(sh.spare.w + 0.5);   /* 19.10: и источники 9..16; 28.10: до 32 */
            if (sh.msp2.w > 0.0) {
                // 15.11.2026 (DC_LM_DARK, DC_LM_VERTEX): только источники, достающие до полигона; порядок тот же
                for (uint gm = ((ngs >= 32) ? 0xFFFFFFFFu : ((1u << uint(max(ngs, 0))) - 1u)) & lmGlMask & ~lmDarkSkip; gm != 0u; gm &= gm - 1u) {
                    const int i = findLSB(gm);
                    const vec4 gP = glP(i);
                    vec3 toL = gP.xyz - v_vpt;
                    const float d2 = dot(toL, toL);
                    if (d2 >= gP.w * gP.w || d2 < 1e-6) continue;
                    const vec3 gCol = glC(i).rgb;
                    float d = sqrt(d2);
                    vec3 L = toL / d;
                    float ndl = dot(N, L);
                    if (ndl <= 0.0) continue;
                    float s = pow(max(dot(N, normalize(L + V)), 0.0), shin);
                    float fa = 1.0 - d / gP.w;
                    acc += gCol * (s * fa * fa * min(1.0, ndl * 4.0) * sh.msp2.w);
                }
            }
            // отблеск окружения: отражённый луч смотрит к потолку (светлая комната, лампы) — светлее, к полу — нет; под
            // скользящим углом сильнее (Френель). Лампа видна в блике редко (честный блик — только при удачном угле), а по
            // этому отсвету, гуляющему при движении камеры, металл и читается металлом.
            // 25.09 ночь (3), игрок (слот 1, ST10C, стеллажи «металл»): «металл пересвечивает текстуры — сделай его более
            // реалистичным и чтобы не пересвечивал». Было: прибавка до 96 уровней под скользящим углом — поднимала чёрное
            // (22 -> 50) и выбеливала светлое, узор пропадал. Теперь МЕТАЛЛ отражает окружение СВОИМ цветом — усилением
            // собственного цвета (у металла отражение и есть его цвет): немного всегда, сильнее, когда отражённый луч смотрит к
            // потолку, и под скользящим углом; усиление «экраном» — чёрное остаётся чёрным, светлое почти не трогается. Прибавки
            // (блики ламп, отблеск кафеля и глянца) тоже «экраном»: чем светлее тексель, тем меньше прибавка — до белого не
            // доходит. msp3.w > 0.5 — прежняя формула (DC_SPEC_OLD=1).
            const bool oldSpec = sh.msp3.w > 0.5;
            float env = 0.0, envMul = 1.0;
            if (sh.senv.w > 0.5) {
                const vec3 Rr = reflect(-V, N);
                const float h = clamp(dot(Rr, sh.senv.xyz), -1.0, 1.0);          // +1 — отражается потолок, -1 — пол
                float kenv = (smat == 1) ? sh.msp3.x : (smat == 2) ? sh.msp3.y : sh.msp3.z;
                if (smat == 2) kenv *= mShine * (1.0 - 0.3 * mRough);          // 27.09 вечер: ржавчина/грязь, шероховатость
                if (smat == 2 && !oldSpec) {
                    // металл светлеет своим цветом: немного всегда (шероховатый металл ловит свет комнаты под любым углом),
                    // сильнее, когда отражает потолок, и под скользящим углом; «экран» ниже — светлое почти не трогается
                    const float fres = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 3.0);
                    if (sh.rfm1.w > 0.5) {
                        // 27.09 (игрок: «металл допустим слишком светлым становится. Исправь материал»): постоянная доля
                        // (+24% всегда) поднимала весь металл — стеллажи ST10C светлели целиком, тёмное на 45%. Теперь металл
                        // светлеет только там, где отражённый луч смотрит к потолку (верх полок, пол под углом), и немного
                        // под скользящим углом; вертикальный металл при камере сверху отражает пол — остаётся своим цветом
                        envMul = 1.0 + kenv * (0.35 * smoothstep(0.0, 0.9, h) + 0.15 * fres);
                    } else {
                        envMul = 1.0 + kenv * (0.3 + 0.5 * smoothstep(-0.4, 0.9, h) + 0.2 * fres);
                    }
                } else {
                    const float upk = h * 0.5 + 0.5;
                    const float fres = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 3.0);
                    env = kenv * (0.25 + 0.75 * fres) * (0.6 + 0.4 * upk) * 120.0;
                }
            }
            const vec3 add = tint * (acc * (kstr * 255.0) + vec3(env));
            const vec3 c0 = min(rgb8, vec3(255.0));   // 08.12.2026: основа пикселя до добавок материала (specUnderVeil)
            if (oldSpec) {
                rgb8 = min(rgb8 + add, vec3(255.0));
            } else {
                vec3 c = min(rgb8, vec3(255.0));
                c = (envMul >= 1.0) ? c + c * (envMul - 1.0) * (1.0 - c / 255.0) : c * envMul;
                rgb8 = clamp(c + min(add, vec3(255.0)) * (1.0 - c / 255.0), vec3(0.0), vec3(255.0));
            }
            // 08.12.2026 ночь (DC_SPEC_VEIL): под затемнением и полосами игры добавка гаснет в доле основы пикселя
            if (sh.rfx.z > 0.5) rgb8 = specUnderVeil(c0, rgb8);
        }
    }

#endif   // DC_LEAN
    // ===== БЛЕСК ПРЕДМЕТОВ (12.10.2026, игрок: «оверлей поверх предметов, который раз в 5 секунд волной их выделяет, добавляет
    // немножко свечения, поблескивание, как в Resident Evil, чтобы предмет было легче найти»; GAME -> Item Highlight) =====
    // Предметы (секции таблицы типа 2), которые рисует наш обход комнаты, несут в v_glint место точки вдоль диагонали предмета
    // в виде камеры (1 — левый верхний край, 2 — правый нижний; pt_renderer.c rl_glint_*); раз в период по ним проходит полоса
    // света (glint.y — где она, glint.w — полуширина) и общий лёгкий отсвет (glint.z). Сложение «экраном»: светлое не выбеливается.
    if (sh.glint.x > 0.0 && v_glint > 0.5) {
        const float gd = (v_glint - 1.0 - sh.glint.y) / max(sh.glint.w, 1e-3);
        const float gk = sh.glint.x * (exp(-gd * gd) + 0.22 * sh.glint.z);
        const vec3 gc = min(rgb8, vec3(255.0));
        rgb8 = clamp(gc + vec3(255.0, 244.0, 214.0) * gk * (1.0 - 0.6 * gc / 255.0), vec3(0.0), vec3(255.0));
    }

    // ===== ПОДСВЕТКА ТЕКСТУРЫ ИЗ ПРИЛОЖЕНИЯ (29.09 поздно, игрок: «если выделить текстуру в редакторе — отдельным
    // инструментом, именно для пометки, — она будет дебагом мигать. Не ярко, просто чтобы видно было») ===== Бит 19 страницы
    // (gpu.c dc_tex_class, список dc_highlight_user.cfg — его пишет приложение, инструмент «Найти в игре»): мягкое мигание
    // тёплым цветом 1.2 Гц. rfc.x — время (с), rfc.y — сила (DC_HL_TEX, 0 — выкл). У 15-битных страниц биты 9..20 — глиф
    // шрифта, у рабицы (F_SUBST) — окно: им нет.
#ifndef DC_LEAN
    if (sh.rfc.y > 0.0 && (flags & F_TEXTURED) != 0 && (flags & F_SUBST) == 0 && ((v_info.x >> 19) & 1) != 0 &&
        ((v_info.x >> 7) & 3) != 2) {
        const float pulse = 0.5 + 0.5 * sin(sh.rfc.x * 7.5398);
        rgb8 = mix(rgb8, vec3(255.0, 222.0, 110.0), clamp(sh.rfc.y, 0.0, 1.0) * pulse);
    }
#endif

    // ===== СТЕКЛО (01.10 вечер, игрок, слот 26, ST507: «сделай нормальное стекло. Сейчас эти два элемента будто просто поверх
    // рисуются») ===== Капсула и пробирка в отсеках у игры — непрозрачный синий цилиндр и плоская «средняя» полупрозрачность
    // PS1, которая не зависит ни от угла, ни от света. Свой проход (конвейер 11, params.x = 2, флаг F_GLASS, после всего
    // непрозрачного, с проверкой глубины): прозрачность по Френелю — по центру видно то, что за стеклом, к краям плотнее;
    // цвет — тон текстуры с освещением сцены, блик ключевого света сверху-слева, отсвет окружения на скользящих углах; красные
    // метки капсулы почти непрозрачны. Выход — предумноженная альфа (смешивание S + D·(1 − α)).
    if (pass_blend == 2 && (flags & F_GLASS) != 0) {
        const vec3 tint = clamp(rgb8 / 255.0, 0.0, 1.0);
        const vec3 gN = v_nrm;
        const vec3 gV = (length(v_vpt - eyeV) > 1e-3) ? normalize(eyeV - v_vpt) : vec3(0.0, 0.0, -1.0);
        const float ndv = clamp(abs(dot(gN, gV)), 0.0, 1.0);
        const float fres = pow(1.0 - ndv, 3.0);
        const vec3 al = clamp(alb8 / 255.0, 0.0, 1.0);           // метка — по цвету самой текстуры (материал листа его не трогает)
        const float mx = max(al.r, max(al.g, al.b)), mn = min(al.r, min(al.g, al.b));
        const float label = smoothstep(0.16, 0.34, mx - mn) * step(max(al.g, al.b) * 1.4, al.r);   // красные метки
        float ga = clamp(0.22 + 0.62 * fres, 0.0, 0.88);
        ga = max(ga, 0.92 * label);
        const vec3 gL = normalize(vec3(-0.45, -0.75, -0.48));   // вид: x вправо, y вниз, z вперёд — свет слева сверху, от камеры
        const float spec = pow(max(dot(gN, normalize(gL + gV)), 0.0), 32.0) * 0.55;   // грани плоские: блик мягкий, без белых квадратов
        const vec3 gR = reflect(-gV, gN);
        const float sky = clamp(-gR.y * 0.5 + 0.5, 0.0, 1.0);   // отражённый луч к потолку — светлее
        const vec3 env = mix(vec3(0.05, 0.06, 0.08), vec3(0.62, 0.68, 0.74), sky) * (0.25 + 0.75 * fres);
        const vec3 body = tint * (0.70 + 0.55 * fres);
        const vec3 gc = body * ga + env * 0.45 * (1.0 - label) + vec3(spec) * (1.0 - 0.6 * label);
        out_color = vec4(clamp(gc, 0.0, 1.0), clamp(ga, 0.0, 1.0));
        return;
    }

    // ===== КРОВЬ (13.11.2026, игрок, слот 5, ST113: «Найди в текстурах игры декали крови и у них ... переход с белого в черный
    // это прозрачность, а не просто маска. То есть ты должен градиентом прозрачности это сделать ... А то сейчас она просто,
    // супер обрезанный выглядит») ===== Полупрозрачная «средняя» текстура материала 6 (жидкость) приходит своим проходом
    // (конвейер 11, params.x = 2, gpu_vk_raster.cpp dcvk_push_tri; DC_BLOOD_ALPHA=0 - как было). У PS1 каждый её тексель -
    // половина на половину с полом, палитра - лесенка от почти чёрного к красному, край пятна - тёмный тексель и сразу дыра:
    // тёмная обводка и срез ступеньками. Теперь прозрачность - доля яркости текселя от светлейшего цвета палитры (bloodAlpha,
    // плавно между текселями): светлое - плотная кровь, тёмное тает в пол. Цвет - один тон крови на всё пятно: светлейший цвет
    // палитры × цвет вершины (свет комнаты); с цветом самого текселя тёмные тексели ложились на пол серой грязью, а не тающей
    // кровью (сверено макетом mock_alpha2 и кадром слота 5). Палитра не красная (вода, слизь) - половина на половину и цвет
    // текселя, как было; непрозрачный тексель (бит 15 = 0) - целиком, своим цветом.
    // Выход - предумноженная альфа (S + D·(1 − α)), альфа цели (маска SSAO) не трогается.
    if (pass_blend == 2 && (flags & (F_GLASS | F_UIEDGE)) == 0) {
        vec3 c8b = rgb8;
        float ba = 1.0;
        if (blend_this) {
            vec3 pcol;
            ba = bloodAlpha(pcol);
            if (ba < 0.0) ba = 0.5;
            else c8b = ((flags & F_BLOODDEC) != 0) ? min(g_col, vec3(255.0))      // 14.11: пятна ST204 - тон крови вершины
                     : ((flags & F_RAW) != 0) ? pcol : min(pcol * g_col / 128.0, vec3(255.0));
        }
        if (ba < 0.002) discard;
        const vec3 bc = ((int(pc.params.w + 0.5) & 1) != 0) ? clamp(c8b / 255.0, 0.0, 1.0)
                                                             : floor(clamp(c8b, 0.0, 255.0) / 8.0) / 31.0;
        out_color = vec4(bc * ba, ba);
        return;
    }
#endif

    if ((int(pc.params.w + 0.5) & 1) != 0) {
        // true colour: full 8-bit output, no 5-bit quantization
        out_color = vec4(rgb8 / 255.0, aoMaskOut());
    } else {
        // 5-bit truncation like the CPU path, back to normalized
        vec3 c5 = floor(rgb8 / 8.0);
        out_color = vec4(c5 / 31.0, aoMaskOut());
    }
}
