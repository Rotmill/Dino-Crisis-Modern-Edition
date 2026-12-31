#version 460
// 15.12.2026 evening: [[unroll]] of the lamp light loop of the shadow share (DC_F_EUNR)
#extension GL_EXT_control_flow_attributes : require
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
// 15.12.2026 вечер (отзыв «1.08 не держит 60 на RTX 5070 Ti»): DC_F_PRES - маска «где тени лампы точно нет» (shCubeMask,
// gpu_vk_raster.cpp DC_SHADOW_PRESENCE). Замер: проверка окон дороже, чем экономит (ST10F основной проход 0.552 мс с ней
// против 0.494 без неё на худшем угле, ST403 0.355 против 0.351) - по умолчанию false, и её кода в шейдере нет вовсе.
// true (DC_SHADOW_PRESENCE=1) - с маской, как в сборке 1F33ED54
layout(constant_id = 10) const bool DC_F_PRES = false;
// 15.12.2026 вечер: DC_F_EUNR - цикл силы света ламп в доле света развёрнут на 8 шагов: те же действия в том же порядке,
// картинка та же бит в бит, а массив Ei и поля ламп идут по постоянным номерам (в регистрах). ST10F основной проход
// 0.494 -> 0.455 мс на худшем угле, 0.484 -> 0.452 на угле сейва. false (gpu_vk_raster.cpp DC_SHADOW_LOOP_UNROLL=0) - цикл, как было
layout(constant_id = 11) const bool DC_F_EUNR = true;
// ⭐ 15.12.2026 ночь (тот же отзыв; игрок: «нужно производительность, чтобы была лучше, чем в 1.07, а не хуже»): DC_F_SHLEAN - в блоке
// теней только то, что выполняют кадры игры: нет отладочных видов (DC_SHADOW_DBG), прежнего пути с зерном (spf.x = 0), прежней
// зернистой тени луны (mpf.x = 0) и подогнанных карт (ccfg.x = 0). Эти ветки не шли, но их код ехал в шейдере у каждой точки
// комнаты (драйвер NVIDIA, WORKS\WORK_2026-12-15_FPS108\pstats: 458496 байт кода против 371456, -19%; регистров в обоих 80 -
// их держат луна и массив Ei; ST10F 1200p, основной проход 0.449 -> 0.419 мс). Проверка картинки: shlab\leanchk (12 сохранений
// и настроек, 96 кадров, ни одного расхождения). Набор с константой берётся, пока ни одна из этих веток кадру не нужна (gpu_vk_raster.cpp
// lean_frame_note, бит 16 опций), иначе - полный, как было. Кадр с кубическими картами без пирамиды (ни одна грань не задета) в
// прежнем пути получал от ламп ровно 1 (слои чистые) - здесь его лампы пропускаются, луна - как там. Картинка та же.
// false (DC_SHADOW_LEAN=0) - всё в шейдере, как было
layout(constant_id = 12) const bool DC_F_SHLEAN = false;
layout(constant_id = 14) const bool DC_F_NOARR = false;
layout(constant_id = 15) const bool DC_F_FLATNV = false;
layout(constant_id = 16) const bool DC_F_AOB = false;
// 22.12.2026 (speed): DC_F_SCN - a lamp is asked for its shadow only where one of the bodies can throw it (shCastCone below,
// gpu_vk_raster.cpp scn_frame, DC_SHADOW_CAST_CONE=0): outside the planes its answer is exactly 0, the picture is the same
layout(constant_id = 17) const bool DC_F_SCN = false;
// ⭐ 22.12.2026 (форк, скорость; логи i3-7100U + HD 620: сборка этого шейдера 26-32 с): ЧАСТИ, КОТОРЫЕ НУЖНЫ НЕ ВСЕМ - константы конвейера
// (gpu_vk_raster.cpp mkRasterPipes): чего в наборе нет, того нет и в коде драйвера. Счёт в остальном тот же. Без них (по умолчанию) всё здесь.
// 18 - полоса быстрых слотов (uiMlaa): 0 - нет, 1 - как все тексели, 2 - только она (свой маленький конвейер, один на все опции)
// 19 - отладочные виды DC_DBG_PRIM; 20 - свой свет комнаты (relight: Lighting = Full); 21 - линии: 0 - по биту 32, 1 - только они, 2 - нет
layout(constant_id = 18) const int DC_F_UIB = 1;
layout(constant_id = 19) const bool DC_F_DBG = true;
layout(constant_id = 20) const bool DC_F_RELIT = true;
layout(constant_id = 21) const int DC_F_WIRE = 0;
// 22 - персонажи (F_ACTOR, F_CHAR): у полигонов нашей комнаты их нет, её конвейер (RP_ROOM) - без их кода (rlChrLit): меньше регистров
layout(constant_id = 22) const bool DC_F_CHR = true;
// 23 - карта студии: место в карте и лампы полигона из вершин (dc_raster.vert lmVertex, v_lmst.x бит 8)
layout(constant_id = 23) const bool DC_F_LMVR = false;
// 22.12.2026 (speed, gpu_vk_raster.cpp cls_frame): false - the pipeline of the room's triangles whose material does nothing (none, paper,
// concrete): no highlights, no metal relief, no reflection code in it. true - as it was
layout(constant_id = 24) const bool DC_F_TMAT = true;
// 20.12.2026 (скорость): окно грани кубической карты без матрицы - клип окна x, y = (cwx · d, cwy · d) / max|d|, d = точка
// минус лампа в осях комнаты (gpu_vk_raster.cpp cube_lite_rows, DC_SHADOW_CUBE_LITE). false - матрицей окна, как было
layout(constant_id = 13) const bool DC_F_CWLITE = false;
// 23.12.2026 (the player: "is it possible now to add path tracing as an option? ... clean, without the noise"): rays for what is alive (gpu_vk_rt.inl). The shadows
// of the characters are read from the picture the rays made of this very frame instead of the shadow maps. false - no such code in the shader
#ifdef DC_RT
layout(constant_id = 25) const bool DC_F_RT = true;       // the files dc_raster*_rt.frag.spv (-DDC_RT), taken only with the option on
#endif
// 24.12.2026 (the player: "why do the light on the characters only and Full change the light on the character so much?"; on the offer to light the characters in
// Characters by the same calculation as in Full and to leave the rooms their painted light: "yes, do it"): THE CHARACTERS IN LIGHTING: CHARACTERS. rlChrLit below
// without a light map on the screen: the row of the lamps and its parameters are in the tail of the block (chrow, chp; gpu_vk_raster.cpp chl_frame). The room has
// its painted light and pipelines without this code. false - with the room's map (Full) or none (DC_LIGHT_CHARS_FULL=0 - the game's own light on them, as in 1.08)
layout(constant_id = 26) const bool DC_F_CHRL = false;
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
layout(location = 10, component = 2) in float v_lmsd;      // 22.12.2026: карта студии - больше 0: видна освещённая сторона
layout(location = 11) flat in vec4  v_lmrc;
layout(location = 12) flat in uvec4 v_lmst;
#ifndef DC_SAFE
layout(binding = 14) uniform sampler2D aoTex;
layout(location = 13)      in vec2  v_aouv;
layout(location = 14) flat in vec4  v_aorc;
#endif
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
    vec4 vcfg;        // 27.09: объёмный свет (dc_vol_common.glsl); 30.12.2026: y - how blue the water is, z - how sharp its waves are (waterC, waterN)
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
    // ⭐ 15.12.2026 (отзыв «1.08 не держит 60 на RTX 5070 Ti, 1.07 держала»): ГДЕ ТЕНИ ЛАМПЫ ТОЧНО НЕТ (gpu_vk_raster.cpp SH_UBO_CWR,
    // cube_pres_rects; shCubeMask ниже). cwr[грань] - прямоугольник направлений «лампа -> точка» (u, v - две другие оси комнаты,
    // делённые на ось грани), в который целиком попадают все окна этой грани; cpres.x > 0.5 - растр пропускает лампы вне него
    vec4 cwr[48];
    vec4 cpres;
    // ⭐ 16.12.2026 ночь (игрок, слот 0 ST10C: «Регина слишком ярко подсвечивается... светотень на ней неправильно»): ТЕНИ СТЕН НА
    // ПЕРСОНАЖАХ (gpu_vk_raster.cpp SH_UBO_CHVH.., rl_chr_vis; rlChrVis ниже). chvH = (сколько персонажей, сколько высот, сколько мест
    // ламп, -); chvA[c] = x, z середины персонажа, y верхней и нижней высоты (комната, Y вниз); chvB[c] = его рамка x0, z0, x1, z1;
    // chvS - лампа b -> место + 1 (0 - видна целиком); chvV - видимость лампы места j с высоты k персонажа c, число (c * 8 + k) * 8 + j.
    // Читать только при lmdp[2].z > 0.5
    vec4 chvH;
    vec4 chvA[4];
    vec4 chvB[4];
    vec4 chvS[16];
    vec4 chvV[64];
    // ⭐ 16.12.2026 ночь: ТЕНИ СТАТИКИ НА ПЕРСОНАЖАХ ПО ПИКСЕЛЯМ (gpu_vk_raster.cpp SH_UBO_CSH.., cs_record; rlChrCube, rlChrOrt ниже).
    // Читать только при lmdp[2].w > 0.5. csh = (вкл, тангенс половины поля грани куба, сторона слоя атласа, мягкость); на лампу (все
    // лампы комнаты, до 32): cshN - ближние плоскости 6 граней куба (лампа * 6 + грань; у прямой карты большой грани - [лампа * 6]);
    // cshP - у куба x - сторона граней в текселях, y - размер лампы, у большой грани - половины карты по su, sv и её стороны в
    // текселях; cshA - слой атласа, угол блока в слое (x, y), вид: 1 - куб (грани блоком 3 x 2), 2 - прямая карта большой грани, 0 - нет
    vec4 csh;
    vec4 cshN[48];
    vec4 cshP[32];
    vec4 cshA[32];
    // 20.12.2026: cwx[окно] = (строка клипа x по d, длина 1-й полуоси лампы), cwy[окно] = (строка y, длина 2-й). Читать при DC_F_CWLITE
    vec4 cwx[48];
    vec4 cwy[48];
    // 21.12.2026: shlb - the relight lamp of each shadow layer (its number in the lamp row + 1, 0 - none): the beam of a spot in the
    // layer's share of the light (shBeam; gpu_vk_raster.cpp SH_UBO_SHLB, dcvk_shadow_lampidx)
    vec4 shlb[2];
    // 22.12.2026: where a lamp's shadow can lie at all (gpu_vk_raster.cpp SH_UBO_SCNC.., scn_frame): scnc.x - entries (-1 - not known); an entry:
    // scnp - four side planes, scnz - the near plane (view point of frame A); scnl - by lamps: its entries from x to y, z - asked at
    // every point. Read with DC_F_SCN
    vec4 scnc;
    mat4 scnp[24];
    vec4 scnz[24];
    vec4 scnl[8];
    vec4 lmmv_[16];   // 7248: 23.12.2026 - dc_raster.vert lmmv
    vec4 lmlm[32];    // 23.12.2026 (gpu_vk_raster.cpp lm_ride_ubo): the room's lamps 0..31 that ride with their piece (a lift's shaft): the move, w - what is left of the light
    vec4 rtc;         // 7440: 23.12.2026 - rays: x > 0.5 - the pictures of this frame are ready (gpu_vk_raster.cpp SH_UBO_RTC), y - and the characters are in them, z - and the flash of a shot, w - and what the shiny surfaces show
    vec4 rtc2;        // 7456: Full - how much of the baked shade of the corners stays: x - on the light of the lamps (a power), y - on the light thrown by the walls; without his map: z - from where the bright rolls off, w - the rest of the room's tone on the characters
    vec4 rtc_[2];     // 29.12.2026: rtc_[0].x > 0.5 - Lighting: Shadows Only: no light of ours on the characters; the scenery that runs past (rlFar): rtc_[0].y, z - where it ends along its way, w - the dark begins (0 - none runs); rtc_[1].xy - the way, z - without the rays too, w - black
    // 7456: 24.12.2026 (DC_F_CHRL, gpu_vk_raster.cpp SH_UBO_CHP): the light of the characters in Characters: chp[0..2] - as lmdp[0..2] in Full (which lamps reach them; on,
    // the strength, -, bits; the highlights, -, the walls' shadows by heights, by pixels), chp[3]: x - its share, y, z - the moon and the glowing textures are added
    // to it; chrow - the row of the lamps: texels 0..519, then 712..718 (rlRow)
    vec4 chp[4];
    vec4 chrow[528];
    vec4 cht[33];     // 29.12.2026 (gpu_vk_raster.cpp cht_frame): the tone of the characters in Characters: [0].x - how many; each: x, z of its place, whose (1 - Regina, 2 + k - entry k of the creatures' table); the lamps' part, what is added to all sides; the way of the added light; its strength
} sh;
vec4 rlLampMv(int b) { return b < 32 ? sh.lmlm[clamp(b, 0, 31)] : vec4(0.0, 0.0, 0.0, 1.0); }
float rlLeft() { return sh.lmmv_[0].z > 2.5 ? 1.0 : 1.0 - sh.lmmv_[0].x; }      // 29.12.2026: what is left of the light no burning lamp gives (the ambient, the bounce) while lamps are out by the story - gpu_vk_lampride.inl lr_share
float rlLeftRt() { return 1.0 - sh.lmmv_[0].y; }    // ... and of the light of the rays
float rlFillRt() { const float z = sh.lmmv_[0].z; return z > 2.0 && z < 2.5 ? (z - 2.0) * 2.5 : 0.0; }      // 30.12.2026: ... and how much of the ambient of the room the rays get then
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
// 29.12.2026. His words (slot 51, ST611, Path Tracing; the chase on the boat ST60C): "the whole corridor, all its length, is lit alike, and so the light of it all is flat. It must go gradually into the dark there in the distance, a gradient into black, like a
// fog and not a fog"; "the edges go into the dark by a sharp step". What runs past for ever (pt_belt.inl) has lamps and light all along; without the rays its paint goes dark towards its ends, the light of the rays does not know the paint, and the row of
// the game itself just ends. Now the picture goes into black by the way from the eye along the row: from rtc_[0].w to rtc_[1].w, or to the end of the row where that is nearer
float rlFar(vec3 p, vec3 eye) {
    const float se = dot(rlX(eye).xz, sh.rtc_[1].xy), s = dot(rlX(p).xz, sh.rtc_[1].xy), a = sh.rtc_[0].w;
    const float z = max(min(sh.rtc_[1].w, abs((s > se ? sh.rtc_[0].z : sh.rtc_[0].y) - se)), a + 4000.0), t = clamp((abs(s - se) - a) / (z - a), 0.0, 1.0);
    return pow(1.0 - t, 1.5);
}
vec4 rlRow(int x, int row) {
    if (DC_F_CHRL) return sh.chrow[clamp(x >= 712 ? x - 192 : x, 0, 527)];   // 24.12.2026: Characters - no map, the row is in the block
    return texelFetch(lmPoly, ivec2(x, row), 0);
}
vec4 rlPar(int i) { return DC_F_CHRL ? sh.chp[i] : sh.lmdp[i]; }
// 29.12.2026: Lighting: Characters - the character is as bright as the game lights it: x - the lamps' part, yzw - what is added (to all sides and from the side the game's light comes from). Each body has its own; whose the polygon is -
// the row of its bone in v_glint (-65 - 24 k - bone, gpu_vk_raster.cpp ACTW_NMAX); without the row - by the place, between those near it
vec4 chToneOf(int i, vec3 N) { const vec4 t = sh.cht[2 + i * 4]; return vec4(t.x, t.yzw + sh.cht[4 + i * 4].rgb * max(dot(N, sh.cht[3 + i * 4].xyz), 0.0)); }
vec4 chTone(bool regina, vec3 P, vec3 N) {
    const int own = regina ? 1 : v_glint < -64.5 ? 2 + int(floor((-v_glint - 64.75) / 24.0)) : 0;
    vec4 s = vec4(0.0); float ws = 0.0;
    for (int i = 0; i < 8; i++) {
        if (float(i) + 0.5 > sh.cht[0].x) break;
        const vec4 a = sh.cht[1 + i * 4];
        const int id = int(a.z + 0.5);
        if (own > 0 && id == own) return chToneOf(i, N);
        if (regina || id == 1) continue;
        const vec2 d = P.xz - a.xy;
        float w = 1.0 / (4.0e4 + dot(d, d)); w *= w;
        s += chToneOf(i, N) * w; ws += w;
    }
    return ws > 0.0 ? s / ws : vec4(1.0, 0.0, 0.0, 0.0);
}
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
// ⭐ 16.12.2026 ночь (игрок через студию: «я хочу, чтобы на нее падала тень... Тень, которую дают источники света... И на всех
// персонажей в сцене»): КУБ ГЛУБИНЫ ЗАСЛОНЯЮЩИХ СТАТИКИ ИЗ ЛАМПЫ (gpu_vk_raster.cpp cs_record): слой = лампа * 6 + грань, грани по
// осям комнаты (таблица - как CS_FACE), глубина грани - перспектива от ближней плоскости cshN до радиуса лампы
layout(binding = 12) uniform sampler2DArrayShadow chrShC;
layout(binding = 13) uniform sampler2DArray chrShR;
const vec3 csF[6] = vec3[6](vec3(1.0, 0.0, 0.0), vec3(-1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, -1.0, 0.0), vec3(0.0, 0.0, 1.0), vec3(0.0, 0.0, -1.0));
const vec3 csR[6] = vec3[6](vec3(0.0, 0.0, -1.0), vec3(0.0, 0.0, 1.0), vec3(1.0, 0.0, 0.0), vec3(1.0, 0.0, 0.0), vec3(1.0, 0.0, 0.0), vec3(-1.0, 0.0, 0.0));
const vec3 csU[6] = vec3[6](vec3(0.0, -1.0, 0.0), vec3(0.0, -1.0, 0.0), vec3(0.0, 0.0, 1.0), vec3(0.0, 0.0, -1.0), vec3(0.0, -1.0, 0.0), vec3(0.0, -1.0, 0.0));
// 16.12 ночь, шаг 3 (игрок: «ступенчатый градиент... при ходьбе особенно видно... похоже на мусор, а не на тень»): было - поиск
// заслоняющего и 12 выборок, разбросанных до 24 текселей: каждая давала свою ступень, а поиск менял ширину скачком. Теперь мягкость -
// крупность текселя карты (cs_record: у мягкой лампы грани меньше), а фильтр - сетка 4 x 4 сравнений с билинейной смесью вплотную, по
// текселю: переход гладкий и при движении не ползёт. st - точка в текселях карты (rw x rh в углу слоя), full - сторона слоя
float rlChrPcf16(vec2 st, vec2 lo, vec2 hi, float full, float layer, float ref) {
    float v = 0.0;
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++) {
            const vec2 q = clamp(st + vec2(float(i) - 1.5, float(j) - 1.5), lo + 0.5, hi - 0.5);
            v += texture(chrShC, vec4(q / full, layer, ref));
        }
    return v * (1.0 / 16.0);
}
// ⭐ 17.12.2026 (игрок: «посмотри, как это всё оптимизировать, без потери качества визуального»): ТОТ ЖЕ ФИЛЬТР 4 x 4 ЗА 9 ВЫБОРОК.
// 16 билинейных выборок через тексель дают по оси веса (1 - g, 1, 1, 1, g) / 4 на 5 текселей (g - дробь точки). Их же дают три
// билинейные: пара (1 - g, 1) - одной выборкой с весом 2 - g в доле 1 / (2 - g), средний тексель - в его центре, пара (1, g) - с
// весом 1 + g в доле g / (1 + g); по двум осям 3 x 3 = 9 (I. Castano, The Witness, 2013). Сравнение с глубиной - до смешивания, как
// и было: результат тот же (до точности дроби выборки у видеокарты). sh.csh.w < 0 - 16 выборок, как было (DC_ROOM_RELIGHT_CHARS_PCF9=0)
float g_csDiff = 0.0;                                                   // проверка 5: наибольшее расхождение с 4 x 4
float rlChrPcf9(vec2 st, vec2 lo, vec2 hi, float full, float layer, float ref) {
    const vec2 u = st - 2.0, b0 = floor(u), g = u - b0;
    const vec2 wa = 2.0 - g, wc = 1.0 + g;
    const vec2 pa = b0 + 0.5 + 1.0 / wa, pc = b0 + 3.5 + g / wc;
    const vec3 px = vec3(pa.x, b0.x + 2.5, pc.x), py = vec3(pa.y, b0.y + 2.5, pc.y);
    const vec3 wx = vec3(wa.x, 1.0, wc.x), wy = vec3(wa.y, 1.0, wc.y);
    const vec2 lo5 = lo + 0.5, hi5 = hi - 0.5;
    float v = 0.0;
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            const vec2 q = clamp(vec2(px[i], py[j]), lo5, hi5);
            v += wx[i] * wy[j] * texture(chrShC, vec4(q / full, layer, ref));
        }
    return v * (1.0 / 16.0);
}
float rlChrPcf(vec2 st, vec2 lo, vec2 hi, float full, float layer, float ref) {
    if (sh.csh.w < 0.0) return rlChrPcf16(st, lo, hi, full, layer, ref);
    const float v = rlChrPcf9(st, lo, hi, full, layer, ref);
    if (sh.csh.x > 3.5 && sh.csh.x < 4.5) g_csDiff = max(g_csDiff, abs(v - rlChrPcf16(st, lo, hi, full, layer, ref)));
    return v;
}
// доля света лампы b в точке персонажа P (комната), N - его гладкая нормаль, C и R - точка и радиус лампы, ca - её место в атласе
float rlChrCube(int b, vec4 ca, vec3 P, vec3 N, vec3 C, float R) {
    const float rc = sh.cshP[b].x;
    vec3 D = P - C;
    const vec3 Ab = abs(D);
    const int f = (Ab.x >= Ab.y && Ab.x >= Ab.z) ? (D.x >= 0.0 ? 0 : 1) : (Ab.y >= Ab.z ? (D.y >= 0.0 ? 2 : 3) : (D.z >= 0.0 ? 4 : 5));
    const int fi = b * 6 + f;
    const float n = sh.cshN[fi >> 2][fi & 3];
    float z = dot(D, csF[f]);
    if (z <= n || z >= R) return 1.0;                                   // в коробке лампы (как у луча запекания) или за её радиусом
    const float T = sh.csh.y;
    D += N * min(3.0 * T * z / rc, 40.0);                               // по нормали - полтора текселя, не дальше 4 см (пол у ступни)
    z = max(dot(D, csF[f]), n + 1.0);
    const vec2 o = ca.yz + vec2(float(f % 3), float(f / 3)) * rc;        // грань в блоке 3 x 2
    const vec2 st = o + (vec2(dot(D, csR[f]), dot(D, csU[f])) / (2.0 * T * z) + 0.5) * rc;
    const float Ad = R / (R - n), Bd = -R * n / (R - n);
    return rlChrPcf(st, o, o + rc, sh.csh.z, ca.x, Ad + Bd / z);
}
// 16.12 ночь, шаг 2: доля света большой грани b (S152) в точке P - прямая карта глубины вдоль пучка (слой l, gpu_vk_raster.cpp
// cs_record); шаг 3: мягкость - крупность её текселя (по конусу пучка), фильтр - тот же rlChrPcf
float rlChrOrt(int b, int row, vec4 ca, vec3 P, vec3 N, vec4 t0) {
    const vec3 sd = rlRow(10 + b * 8, row).xyz, su = rlRow(11 + b * 8, row).xyz, sv = rlRow(12 + b * 8, row).xyz;
    const vec4 q = sh.cshP[b];                                          // половины карты по su, sv; её стороны в текселях
    const int ni = b * 6;
    const float n = sh.cshN[ni >> 2][ni & 3], R = t0.w;
    vec3 D = P - t0.xyz;
    float z = dot(D, sd);
    if (z <= n || z >= R) return 1.0;                                   // в теле грани (как у луча запекания) или за её радиусом
    D += N * min(3.0 * max(q.x / q.z, q.y / q.w), 40.0);                // по нормали - полтора текселя, не дальше 4 см
    z = max(dot(D, sd), n + 1.0);
    const vec2 st = (vec2(dot(D, su) / q.x, dot(D, sv) / q.y) * 0.5 + 0.5) * q.zw;
    if (any(lessThan(st, vec2(0.0))) || any(greaterThan(st, q.zw))) return 1.0;
    return rlChrPcf(ca.yz + st, ca.yz, ca.yz + q.zw, sh.csh.z, ca.x, (z - n) / (R - n));
}
// ⭐ 16.12.2026 ночь: видна ли лампа b из точки персонажа P (комната): её место (chvS), персонаж - чья рамка ближе по x, z, высота -
// между двумя ближними замерами по его оси (gpu_vk_raster.cpp rl_chr_vis: лучи от лампы через модель комнаты, как у тени на стене)
float rlChrVisSlot(int j, vec3 P) {
    const int nc = int(sh.chvH.x + 0.5), nh = int(sh.chvH.y + 0.5);
    if (nc <= 0 || nh <= 0) return 1.0;
    int c = 0;
    float bd = 1e30;
    for (int i = 0; i < 4; i++) {
        if (i >= nc) break;
        const vec4 B = sh.chvB[i];
        const vec2 d = max(max(B.xy - P.xz, P.xz - B.zw), vec2(0.0));
        const float dd = dot(d, d);
        if (dd < bd) { bd = dd; c = i; }
    }
    const vec4 A = sh.chvA[c];
    const float t = clamp((P.y - A.z) / max(A.w - A.z, 1.0), 0.0, 1.0) * float(nh - 1);
    const int k0 = min(int(floor(t)), nh - 1), k1 = min(k0 + 1, nh - 1);
    const int i0 = (c * 8 + k0) * 8 + j, i1 = (c * 8 + k1) * 8 + j;
    return mix(sh.chvV[i0 >> 2][i0 & 3], sh.chvV[i1 >> 2][i1 & 3], t - float(k0));
}
float rlChrVis(int b, vec3 P) {
    const int j = int(sh.chvS[b >> 2][b & 3] + 0.5) - 1;
    return j < 0 ? 1.0 : rlChrVisSlot(j, P);
}
// 21.12.2026 (his "big lamps aimed one way, and no light of them on Regina ... look at all the kinds of lights"): the walls' shadow of
// directional light d on a character - rays from her heights toward the light (gpu_vk_raster.cpp rl_chr_vis, its place: only what is
// between); the slot of d in chvH.w (4 bits a light, slot + 1); 1 - not measured (DC_ROOM_RELIGHT_CHARS_DIR_SHADOW=0 - through walls)
float rlChrVisDir(int d, vec3 P) {
    const int j = ((int(sh.chvH.w + 0.5) >> (4 * d)) & 15) - 1;
    return j < 0 ? 1.0 : rlChrVisSlot(j, P);
}
// 21.12.2026: UE's cosine of a source of form factor sinA2 = sin^2 of its half angle past the surface's horizon (Hill's approximation,
// UE SphereHorizonCosWrap): a big source lights the faces at its side and a little past their horizon, a small one - Lambert's
float rlHorizonWrap(float nol, float sinA2) {
    const float sa = sqrt(clamp(sinA2, 0.0, 1.0));
    if (nol >= sa) return nol;
    if (nol <= -sa) return nol + sa;                  // past it - negative, the material's soft edge goes on from 0 (rlChrLit)
    return (sa + nol) * (sa + nol) / (4.0 * max(sa, 1e-4));
}
// the vector form factor of one edge of a polygon (unit ways to its ends from the point): theta / sin(theta) by the cubic fit of
// Hill and Heitz (Real-Time Area Lighting: a Journey from Research to Production, 2016) - steady for short edges, no acos
vec3 rlEdgeFF(vec3 v1, vec3 v2) {
    const float x = dot(v1, v2), y = abs(x);
    const float a = 0.8543985 + (0.4965155 + 0.0145206 * y) * y;
    const float b = 3.4175940 + (4.1616724 + y) * y;
    const float v = a / b;
    const float ts = (x > 0.0) ? v : 0.5 * inversesqrt(max(1.0 - x * x, 1e-7)) - v;
    return cross(v1, v2) * ts;
}
// a quad's vector form factor (corners minus the point): its way - the mean way of the light, its length - the form factor
// (Lambert's polygon formula, as UE's rect lights; Baum, Rushmeier, Winget 1989)
vec3 rlQuadFF(vec3 q0, vec3 q1, vec3 q2, vec3 q3) {
    const vec3 a = normalize(q0), b = normalize(q1), c = normalize(q2), d = normalize(q3);
    return (rlEdgeFF(a, b) + rlEdgeFF(b, c) + rlEdgeFF(c, d) + rlEdgeFF(d, a)) * 0.15915494;
}
// ⭐ 21.12.2026 (his "the light and shade should be clearer ... big lamps aimed one way, and no light of them on Regina"): A SPOT'S FACE
// AS SEEN FROM THE POINT. After 20.12 night (rlFaceL) a face lit a character from its nearest point only: under a big panel the light
// came straight from above, her back, chest and sides took next to nothing; before it - from the face's middle (the overlight). Now the
// face lights her as UE's rect lights: the part of the face whose beam reaches P (the beam's half angles to the middle of its soft
// edge from P's depth, as the studio's lm_vis_face_tx; a round face or beam - the square of the smaller circle's area) is a quad, its
// vector form factor gives the mean way of its light (L) and its form factor (the result, 0..1) - the cosine past the horizon
// (rlHorizonWrap). The strength and the falloff stay the map's (from the middle, rlSpot). 0 - no face or P behind it (L untouched)
float rlFaceFF(int b, int row, vec3 P, vec3 C, inout vec3 L) {
    const vec4 t5 = rlRow(13 + b * 8, row);
    if (!(t5.x > 0.0)) return 0.0;
    const vec4 t2 = rlRow(10 + b * 8, row), t3 = rlRow(11 + b * 8, row), t4 = rlRow(12 + b * 8, row);
    const vec3 r = P - C;
    const float z = dot(r, t2.xyz);
    if (!(z > 1.0)) return 0.0;
    const vec2 c = vec2(dot(r, t3.xyz), dot(r, t4.xyz));
    const bool rect = t5.z > 0.5;
    const vec2 h = vec2(t5.x, rect ? t5.y : t5.x) * 0.5;
    const float a0 = clamp(t2.w, 1.0, 89.0), a1 = clamp(rect ? t3.w : t2.w, 1.0, 89.0);
    const float sf = clamp(t4.w, 0.0, 89.0);
    const vec2 reach = z * vec2(tan(radians(max(a0 - 0.5 * min(sf, a0), 0.5))), tan(radians(max(a1 - 0.5 * min(sf, a1), 0.5))));
    vec2 lo, hi;
    if (rect) {
        lo = max(-h, c - reach); hi = min(h, c + reach);
    } else {
        const float rf = h.x, rb = reach.x, dd = length(c);
        vec2 m = vec2(0.0);
        float rr = rf;
        if (rf >= dd + rb) { m = c; rr = rb; }                       // the beam's circle inside the face
        else if (rb < dd + rf) {                                      // the two circles cross: between them, the smaller one's size
            rr = min(rf, rb) * 0.5;
            m = dd > 1e-3 ? c * clamp((dd * dd + rf * rf - rb * rb) / (2.0 * dd * dd), 0.0, 1.0) : vec2(0.0);
        }
        rr *= 0.8862269;                                              // sqrt(pi) / 2: the half side of the square of its area
        lo = m - rr; hi = m + rr;
    }
    if (any(greaterThan(lo, hi))) return 0.0;
    const vec3 su = t3.xyz, sv = t4.xyz, sz = -z * t2.xyz;            // corner - P = (x - c.x) su + (y - c.y) sv - z sd
    const vec3 q0 = su * (lo.x - c.x) + sv * (lo.y - c.y) + sz;
    const vec3 q1 = su * (hi.x - c.x) + sv * (lo.y - c.y) + sz;
    const vec3 q2 = su * (hi.x - c.x) + sv * (hi.y - c.y) + sz;
    const vec3 q3 = su * (lo.x - c.x) + sv * (hi.y - c.y) + sz;
    vec3 F = rlQuadFF(q0, q1, q2, q3);
    if (dot(F, sz) < 0.0) F = -F;                                     // toward the face
    const float f = length(F);
    if (!(f > 1e-6)) return 0.0;
    L = F / f;
    return min(f, 1.0);
}
// 20.12.2026 night (his "all the characters are overlit", slot ST10B): a lamp with a face (a spot with an area; ST10B - a ceiling
// strip 14.1 x 0.8 m) lit the characters and the room's places without a map from its MIDDLE: under the strip, 3 m from its middle,
// the light came at 58 deg from the vertical straight into her back, and her upright faces and the chairs' backs were brighter than
// the table under the lamp. Now the way of its light is to the NEAREST point of the face; the falloff and the beam stay from the
// middle, as the baked map counts them. b - the lamp, C - its middle, Lc - the way to the middle (the answer for a lamp with no face).
// lmdp[1].w bit 4 (gpu_vk_raster.cpp rl_chr_frame; DC_ROOM_RELIGHT_AREA_NEAR=0 - from the middle, as before)
vec3 rlFaceL(int b, int row, vec3 P, vec3 C, vec3 Lc) {
    const vec4 t5 = rlRow(13 + b * 8, row);
    if (!(t5.x > 0.0)) return Lc;
    const vec3 su = rlRow(11 + b * 8, row).xyz, sv = rlRow(12 + b * 8, row).xyz;
    const vec3 r = P - C;
    vec2 q = vec2(dot(r, su), dot(r, sv));
    const vec2 h = vec2(t5.x, t5.z > 0.5 ? t5.y : t5.x) * 0.5;
    if (t5.z > 0.5) q = clamp(q, -h, h);
    else { const float l = length(q); if (l > h.x) q *= h.x / l; }
    const vec3 toQ = (C + su * q.x + sv * q.y) - P;
    const float lq = length(toQ);
    return lq > 1e-3 ? toQ / lq : Lc;
}
// 20.12.2026 (студия S170 / S173, его «Передай игре»): светит ли направленный d в точке P (мм комнаты) - как карта студии (rl_texel):
// от своего места - только за плоскостью через место поперёк хода света, (место - P) . L > 0; область - куб с границей включительно
// или сфера |P - c|^2 <= r^2; край резкий. Тексели 712 + d * 3 строки ламп (gpu_vk_raster.cpp rl_chr_row, RL_DA_AT): (from, место),
// (вид области: 1 куб, 2 сфера; 3 числа), (3 числа, 0). Нули (нет ключей, DC_LIGHTS_DIR_AREA=0) - везде, как было
bool rlDirIn(int d, int row, vec3 P, vec3 L) {
    const vec4 a0 = rlRow(712 + d * 3, row);
    if (a0.x > 0.5 && !(dot(a0.yzw - P, L) > 0.0)) return false;
    const vec4 a1 = rlRow(713 + d * 3, row);
    if (a1.x > 0.5) {
        const vec4 a2 = rlRow(714 + d * 3, row);
        if (a1.x < 1.5) return all(greaterThanEqual(P, a1.yzw)) && all(lessThanEqual(P, a2.xyz));
        const vec3 r = P - a1.yzw;
        return dot(r, r) <= a2.x * a2.x;
    }
    return true;
}
// ⭐ 21.12.2026 (his slot 3, ST112: "walk forward a little, back, to the door and back - the shadow lies too strangely, it simply cuts
// Regina off"): A DIRECTIONAL LIGHT'S PLACE AND AREA FOR A CHARACTER - THE WHOLE BODY AT ONCE. Per point (rlDirIn) the plane of its
// place (his moon in ST112: 50 deg up, the plane across her from the head to the feet over 2 m of the walk) cut her body in two along
// a slanted line. Now a point of a character takes the test at the middle of its character (the nearest frame by x, z of this frame's
// characters, as rlChrVis; gpu_vk_raster.cpp rl_chr_vis), soft over 30 cm each way: she steps into the light as a whole. lmdp[1].w bit
// 8 (DC_ROOM_RELIGHT_CHARS_DIR_BODY=0 - per point, as before); no characters measured this frame - per point
float rlDirGate(int d, int row, vec3 P, vec3 L) {
    const int nc = int(sh.chvH.x + 0.5);
    if ((int(rlPar(1).w + 0.5) & 8) == 0 || nc <= 0 || rlPar(2).z < 0.5) return rlDirIn(d, row, P, L) ? 1.0 : 0.0;
    int c = 0;
    float bd = 1e30;
    for (int i = 0; i < 4; i++) {
        if (i >= nc) break;
        const vec4 B = sh.chvB[i];
        const vec2 dv = max(max(B.xy - P.xz, P.xz - B.zw), vec2(0.0));
        const float q = dot(dv, dv);
        if (q < bd) { bd = q; c = i; }
    }
    const vec4 A = sh.chvA[c];
    const vec3 Q = vec3(A.x, 0.5 * (A.z + A.w), A.y);
    const float W = 300.0;
    float g = 1.0;
    const vec4 a0 = rlRow(712 + d * 3, row);
    if (a0.x > 0.5) g *= smoothstep(-W, W, dot(a0.yzw - Q, normalize(L)));   // L - the light's vector, its length its strength
    const vec4 a1 = rlRow(713 + d * 3, row);
    if (a1.x > 0.5) {
        const vec4 a2 = rlRow(714 + d * 3, row);
        const float o = (a1.x < 1.5) ? length(max(max(a1.yzw - Q, Q - a2.xyz), vec3(0.0))) : max(length(Q - a1.yzw) - a2.x, 0.0);
        g *= 1.0 - smoothstep(0.0, W, o);
    }
    return g;
}
// ⭐ 21.12.2026 (his "I want the light and shade on the characters as realistic, with the same intensity and contrast as on the
// locations I baked ... with no overlight - going into white and past it"). THE LIGHT OF A CHARACTER AS THE BAKED MAP'S.
// 1. The core of the soft edge (bit 256): the map is Lambert's; the squared soft edge (bit 2) was darker than it at middle angles
//    (cloth 0.34 against 0.5 at 60 deg) - a face half turned to a lamp got 2/3 of what the wall beside it gets. Now the larger of
//    Lambert's and the soft edge: the core as the map, the softness only past the line of the shade.
float rlDif(float ndl, float wr, float rimK, bool sq, bool core) {
    const float wl = clamp((ndl + wr) / (1.0 + wr), 0.0, 1.0);
    if (!sq) return wl + rimK;
    return (core ? max(wl * wl, ndl) : wl * wl) + rimK * wl;
}
// 3. No overlight (texel 718.y of the lamps' row - the knee, 0..255; 0 - a hard clip at 255, as before): over the knee the brightest
//    channel rolls off toward 255 and never reaches it, the other two keep their share - the colour of skin, cloth, hair stays, it
//    does not go into white (a clip of each channel alone made bright skin white-yellow)
vec3 rlShoulder(vec3 c, float knee) {
    if (!(knee > 0.0)) return min(c, vec3(255.0));
    const float m = max(c.r, max(c.g, c.b));
    if (!(m > knee)) return max(c, vec3(0.0));
    const float w = max(255.0 - knee, 1.0);
    return max(c, vec3(0.0)) * ((knee + w * (1.0 - exp(-(m - knee) / w))) / m);
}
// цвет точки персонажа (0..255): alb8 - тексель (диффуз), vp / eyeVp - точка и глаз кадра A, nV - гладкая нормаль (вид кадра A)
#ifdef DC_RT
#define DC_RTSH
layout(binding = 16) uniform sampler2DArray rtSh;   // the room: which part of each lamp's source the bodies hide, layer 0 - lamps 0..3, 1 - 4..7 (the last - the flash of a shot);
                                                    // a character: layer 0 - what of the lamps' light is hidden from it (r, g, b, the highlights)
layout(binding = 17) uniform usampler2D rtG;        // the points they were counted for
layout(binding = 18) uniform sampler2D rtF;         // a character: the light of the walls on it, a >= 0
layout(binding = 19) uniform sampler2D rtR;         // a shiny surface: what it shows x its share, the share (dc_rt_refl.comp)
layout(binding = 20) uniform sampler2D rtD;         // Full: the whole light of the point - the lamps with every shadow and what the walls throw (dc_rt_fullc.comp), a - 0 it is not there, 1.. - it is, 2.. - with the tone of its polygon; the rest / 0.9 - the part of the lamps in it
bool g_rtFull = false;                              // ... this fragment is lit by it
float g_rtDir = 0.0;                                // ... the part of the lamps in that light
vec3 rtRoll(vec3 c, float knee) {                   // over the knee the light rolls off toward white and never reaches it (Reinhard's curve from the knee on), the colour stays; a very strong light goes white, as on film
    c = max(c, vec3(0.0)); const float m = max(c.r, max(c.g, c.b));
    if (!(m > knee)) return c;
    const float w = 255.0 - knee, t = (m - knee) / w, y = knee + w * t / (1.0 + t);
    return mix(c * (y / m), vec3(y), 0.6 * smoothstep(380.0, 1500.0, m));
}
bool rtLin() { return DC_F_RT && sh.rtc.x > 2.5; }     // 23.12.2026: Full without his map: the light of the rays alone, by the exposure of the room; may be brighter than a texel x 2 - then it rolls off (rlShoulder)
vec4 g_rt0 = vec4(0.0), g_rt1 = vec4(0.0), g_rtF = vec4(0.0, 0.0, 0.0, -1.0);
bool g_rtGot = false;
ivec2 g_rtAt = ivec2(-1);
float g_rtOwn = 0.0;                                                    // how much of its texel glows by itself (the studio's emissive areas): the reflection takes nothing of that
vec3 g_iw = vec3(0.0);                              // 1 / depth here and its steps to the next pixels (the step is the same all over a polygon)
void rtTake(bool chr) {
    if (g_rtGot) return;
    g_rtGot = true;
    const ivec2 px = ivec2(gl_FragCoord.xy), sz = textureSize(rtG, 0);
    ivec2 at = px;
    const uvec2 g0 = texelFetch(rtG, px, 0).xy;
    const float z0 = uintBitsToFloat(g0.x);
    if (!(z0 > 0.0) || ((g0.y >> 25) & 1u) != uint(chr) || abs(1.0 / z0 - g_iw.x) > g_iw.x * 0.002) {   // an edge: the middle of the pixel belongs to another polygon - the neighbour that lies on this one
        float bd = 1e30;
        for (int y = -1; y <= 1; y++)
            for (int x = -1; x <= 1; x++) {
                const ivec2 q = clamp(px + ivec2(x, y), ivec2(0), sz - 1);
                const uvec2 g = texelFetch(rtG, q, 0).xy;
                const float z = uintBitsToFloat(g.x);
                if (!(z > 0.0)) continue;
                const float d = abs(1.0 / z - (g_iw.x + g_iw.y * float(x) + g_iw.z * float(y))) + (((g.y >> 25) & 1u) != uint(chr) ? 1.0 : 0.0);
                if (d < bd) { bd = d; at = q; }
            }
        if (bd >= 1.0) return;                      // nothing of its kind around: no shadow, the walls' light as one colour
    }
    g_rtAt = at;
    g_rt0 = texelFetch(rtSh, ivec3(at, 0), 0); g_rt1 = texelFetch(rtSh, ivec3(at, 1), 0);
    if (chr) { g_rtF = texelFetch(rtF, at, 0); g_rtF.rgb *= rlLeftRt();
        if (rlFillRt() > 0.0 && g_rtF.a > -0.5) g_rtF.rgb = pow(pow(max(g_rtF.rgb, vec3(0.0)), vec3(2.2)) + pow(rlRow(0, textureSize(lmPoly, 0).y - 1).rgb * rlFillRt(), vec3(2.2)), vec3(1.0 / 2.2)); }      // 30.12.2026: a body in the same
}
#endif
#ifdef DC_RTSH
vec3 rtCol(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }      // dc_rt_lamps.glsl litCol
float rtFall(float d, float R, float hl, float s) {      // dc_rt_lamps.glsl litFall
    const float x = d / R, w = max(1.0 - x * x * x * x, 0.0), d0 = 0.3 * R, s2 = max(s * s, 62500.0);
    return min(0.4637 * w * w * (d0 * d0 + d0 * hl + s2) / (d * d + d * hl + s2), 12.0);
}
float rtDif(float ndl, float wr, float rimK) {           // rlDif where the light is summed linear: Lambert's as on the walls, the soft edge and the fuzz of the cloth as bright on the screen as rlDif makes them (dc_rt_lamps.glsl cDif)
    const float wl = clamp((ndl + wr) / (1.0 + wr), 0.0, 1.0);
    return pow(pow(max(pow(wl * wl, 2.2), ndl), 1.0 / 2.2) + rimK * wl, 2.2);
}
#define RT_SP(x, y) (ex > 0.0 ? pow((x) * (y), 2.2) : (x) * (y))          // a highlight as wide on the screen as in the numbers of the game
#else
#define RT_SP(x, y) x * y          // without the rays - the very text it was
#endif
vec3 rlChrLit(vec3 alb8, bool regina, vec3 vp, vec3 eyeVp, vec3 nV) {
    const int row = int(rlPar(1).z + 0.5);
    const vec3 P = rlX(vp), V = normalize(rlX(eyeVp) - P), N = normalize(rlR(nV));
    // материал по цвету текселя: 1 - кожа (оттенок от красного к жёлтому, умеренная насыщенность), 2 - волосы (у неё: красные,
    // насыщенные), 0 - одежда (у неё всё прочее), 3 - кожа ящера (у прочих всё, что не кожа человека)
    const vec3 a = alb8 / 255.0;
    const float mx = max(a.r, max(a.g, a.b)), mn = min(a.r, min(a.g, a.b));
    const float sat = mx > 0.02 ? (mx - mn) / mx : 0.0, lum = dot(a, vec3(0.299, 0.587, 0.114));
    const float hue = (a.r >= a.g && a.r >= a.b && mx - mn > 0.01) ? (a.g - a.b) / (mx - mn) : -1.0;
    float wr = 0.3, ks = 0.0, shn = 8.0, rim = 0.0;
    // 20.12.2026 night: lmdp[1].w is bits now - 1 materials, 2 the soft edge squared (sq, below), 4 a lamp's face lights from its
    // nearest point (anr, rlFaceL)
    const int cw = int(rlPar(1).w + 0.5);
    const bool sq = (cw & 2) != 0, anr = (cw & 4) != 0;
    // 21.12.2026: 16 - a capsule lights as a line (capm), 32 - a spot's face by the form factor of its lit part (ffm), 64 - a directional
    // light's way of unit length in the soft edge, its strength apart (dun); 8 - its place and area for the whole body (rlDirGate)
    const bool capm = (cw & 16) != 0, ffm = (cw & 32) != 0, dun = (cw & 64) != 0;
    // 21.12.2026 (rlDif, rlShoulder above): 128 - the strength of the shadows as the map's (texel 718.x - the room's look "shadow",
    // below the loops), 256 - Lambert's core of the soft edge
    const vec4 tLook = rlRow(718, row);
    const bool shs = (cw & 128) != 0 && tLook.w > 0.5 && tLook.x != 1.0, core = (cw & 256) != 0;
    vec3 Dl = vec3(0.0), Bk = vec3(0.0);                                // the lamps' own light and the light their shadows take
    if ((cw & 1) != 0) {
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
    ks *= rlPar(2).x;
    const vec4 r0 = rlRow(0, row), r1 = rlRow(1, row);
    vec3 E = (r0.rgb + r1.rgb) * rlLeft(), S = vec3(0.0);
#ifdef DC_RTSH
    // 23.12.2026 (the player: "is it possible now to add path tracing as an option? ... clean, without the noise"): with the rays the lamps' shadows on a character
    // are the picture of the rays (its own body, another one, the walls - dc_rt_shadow.comp), the light of the walls - what it sees around (dc_rt_fill.comp)
    const bool rtc = DC_F_RT && sh.rtc.y > 0.5 && g_rtF.a > -0.5;
    float ex = 0.0;                                                     // Full without his map: the exposure of the room - her light is summed as the room's, linear (E - the lamps alone then)
    if (rtc && rtLin() && g_rtAt.x >= 0) { const vec4 d = texelFetch(rtD, g_rtAt, 0); if (d.a > 0.1 && d.a < 0.5) ex = d.r; }
    else if (rtc && sh.rtc2.w > 0.5) ex = texelFetch(rtD, ivec2(0), 0).r;      // 24.12.2026: Partial - she is lit as in Full, the room keeps his map: the picture there is one point, the exposure (gpu_vk_rt_full.inl rtf_light)
    if (rtc) E = ex > 0.0 ? vec3(0.0) : r0.rgb * rlLeft() + g_rtF.rgb;
#else
    const bool rtc = false; const float ex = 0.0;
#endif
    const vec3 E0 = E;
    const float nv = max(dot(N, V), 0.0), fres = 1.0 + 1.5 * pow(1.0 - nv, 4.0), rimK = rim * pow(1.0 - nv, 3.0);
    const int nd = int(r1.w + 0.5);
    const bool chv = rlPar(2).z > 0.5;                                // 16.12 ночь: тени стен (rlChrVis)
    for (int d = 0; d < 2; d++) {
        if (d >= nd) break;
        const vec3 c0 = rlRow(2 + d * 2, row).rgb, L0 = rlRow(3 + d * 2, row).xyz;
        // 20.12.2026: место и область направленного (S170, S173); 21.12.2026 - у персонажа целиком (rlDirGate) и тени стен на нём
        // (rlChrVisDir: лучи с его высот к свету, только то, что между ним и местом)
        const float g0 = rlDirGate(d, row, P, L0);
        if (!(g0 > 0.0)) continue;                                      // its area: no light of it here (not a shadow)
        const float vd = (chv && !rtc) ? rlChrVisDir(d, P) : 1.0;       // the walls' shadow of it
        if (!(vd > 0.0) && !shs) continue;
        // ⭐ 21.12.2026 (his "the light and shade should be clearer ... no directional light on Regina"): the directional's vector is
        // its way times its strength (lights.json "dir", ST112's moon 0.06 long), and the soft edge below took it as a unit way: a face
        // turned to the moon got ((0.06 + wr) / (1 + wr))^2 of its colour, a face turned away nearly as much - skin (wr 0.5) took
        // 0.26 lit and 0.16 unlit instead of 0.11 and 0: a flat fill, no way of the light. Now the soft edge takes the unit way and the
        // strength multiplies the light (bit 64, DC_ROOM_RELIGHT_CHARS_DIR_UNIT=0 - as before)
        const float ls = length(L0);
        const vec3 L = (dun && ls > 1e-6) ? L0 / ls : L0;
        vec3 c = (dun && ls > 1e-6) ? c0 * (ls * g0) : c0 * g0;
#ifdef DC_RTSH
        if (ex > 0.0) c = rtCol(c);
#endif
        const float ndl = dot(N, L);
        // 20.12.2026 night (his "all the characters are overlit"): the soft edge (wrap) ADDED light - the mean over all sides was
        // (1 + wr) of Lambert's (skin x1.5, hair x1.35, cloth x1.2) and a face at 90 deg to the lamp got 17..33 % of the light
        // instead of none; the rim was added by every lamp on any side. Now the wrap is squared, as Valve's half-Lambert: the mean
        // over all sides is (1 + wr) / 6 - not above Lambert's 1 / 4, the edge stays soft, a face turned to the lamp keeps its full
        // light; the rim only where the lamp lights. lmdp[1].w bit 2 (DC_ROOM_RELIGHT_CHARS_SOFT2=0 - as before)
#ifdef DC_RTSH
        const float dif = ex > 0.0 ? rtDif(ndl, wr, rimK) : rlDif(ndl, wr, rimK, sq, core);
#else
        const float dif = rlDif(ndl, wr, rimK, sq, core);
#endif
        E += c * (dif * vd);
        if (shs) { Dl += c * (dif * vd); Bk += c * (dif * (1.0 - vd)); }   // the map: its light, its shadow's share as a lamp's
        if (ks > 0.0 && ndl > 0.0 && vd > 0.0) S += c * (vd * RT_SP(pow(max(dot(N, normalize(L + V)), 0.0), shn), min(ndl * 4.0, 1.0)));
    }
    const int nb = int(r0.w + 0.5);
    const bool csv = rlPar(2).w > 0.5;                                // 16.12 ночь: тени статики по пикселям (rlChrCube)
    float csDbg = 1.0;                                                  // проверка (csh.x = 2): самая тёмная доля света ламп
    float csOrt = 0.0;                                                  // проверка: была ли прямая карта большой грани (зеленоватый)
    float csRay = 1.0;                                                  // проверка 2 (csh.x = 3): те же лампы лучами по оси, как было
    for (int b = 0; b < 64; b++) {
        if (b >= nb) break;
        if (((uint(rlPar(0)[b >> 4] + 0.5) >> uint(b & 15)) & 1u) == 0u) continue;   // лампа не достаёт до персонажей
        const vec4 lmv = rlLampMv(b);                                  // 23.12.2026: a lamp on a piece that moves
        if (!(lmv.w > 0.0)) continue;
        const vec4 t0 = rlRow(8 + b * 8, row) + vec4(lmv.xyz, 0.0);
        // ⭐ 21.12.2026 (his "look at all the kinds of lights ... maybe they are made wrong"): A CAPSULE LIGHTS AS A LINE, as the
        // studio's map since S168 (his ST30A capsule 10.4 m: "it should give its light evenly along all its length"): the characters
        // took it as a point at its middle - in ST30A, ST30D (10.4 m), ST402 (27 m), ST111 (2.5 m) they were lit only by its middle.
        // Now the falloff is by the distance to its segment (the studio's rl_cap_t), the way and the size of its light - from its two
        // ends (UE LineIrradiance: the mean of the ways, the angle between them - the source's size past the horizon, rlHorizonWrap).
        // Texel 6 of the lamp: its axis and half length (gpu_vk_raster.cpp rl_chr_row; bit 16, DC_ROOM_RELIGHT_CHARS_CAPSULE=0 - a point)
        const vec4 t6 = capm ? rlRow(14 + b * 8, row) : vec4(0.0);
        const bool cap = t6.w > 0.5;
        vec3 toL = t0.xyz - P, capA = vec3(0.0), capB = vec3(0.0);
        if (cap) {
            capA = toL - t6.xyz * t6.w; capB = toL + t6.xyz * t6.w;
            const vec3 ab = capB - capA;
            toL = capA + ab * clamp(-dot(capA, ab) / max(dot(ab, ab), 1e-6), 0.0, 1.0);
        }
        const float d2 = dot(toL, toL);
        if (d2 >= t0.w * t0.w) continue;
        const float dd = sqrt(d2);
        vec3 L = dd > 1e-3 ? toL / dd : N;
        float sinA2 = 0.0;                                              // 21.12.2026: the source's size seen from P (0 - a point)
        if (cap) {
            const vec3 m = 0.5 * (normalize(capA) + normalize(capB));
            const float lm = length(m);
            if (lm > 1e-4) L = m / lm;
            sinA2 = clamp(1.0 - lm * lm, 0.0, 1.0);
        }
        vec4 t1 = rlRow(9 + b * 8, row) * vec4(vec3(lmv.w), 1.0);
        float att = 1.0 - dd / t0.w;
#ifdef DC_RTSH
        if (ex > 0.0) { const vec4 ar = rlRow(13 + b * 8, row); t1.rgb = rtCol(rlRow(9 + b * 8, row).rgb) * pow(lmv.w, 2.2); att = rtFall(dd, t0.w, cap ? t6.w : 0.0, max(ar.x, ar.y) * 0.5); }
#endif
        if (int(t1.w + 0.5) == 2) {
            att *= rlSpot(b, row, P - t0.xyz);
            if (att > 0.0) {
                // 21.12.2026: a face by the form factor of its part that lights P (rlFaceFF; bit 32, DC_ROOM_RELIGHT_AREA_FF=0 - the
                // nearest point as 20.12 night, if DC_ROOM_RELIGHT_AREA_NEAR)
                float ff = 0.0;
                if (ffm) { vec3 Lf = L; ff = rlFaceFF(b, row, P, t0.xyz, Lf); if (ff > 0.0) { L = Lf; sinA2 = ff; } }
                if (!(ff > 0.0) && anr) L = rlFaceL(b, row, P, t0.xyz, L);   // 20.12 night: a lamp's face - from its nearest point
            }
        }
        if (att <= 0.0) continue;
        const float ndl = dot(N, L);
        const float ndlE = sinA2 > 0.0 ? rlHorizonWrap(ndl, sinA2) : ndl;   // 21.12.2026: a big source past the horizon
#ifdef DC_RTSH
        const float dif = ex > 0.0 ? rtDif(ndlE, wr, rimK) : rlDif(ndlE, wr, rimK, sq, core);
#else
        const float dif = rlDif(ndlE, wr, rimK, sq, core);              // 20.12 night: the soft edge squared (see above); 21.12 - core
#endif
        const bool lit = dif > 0.0 || (ks > 0.0 && ndl > 0.0);
        if (!lit && !(csv && sh.csh.x > 1.5)) continue;                // света этой лампы в точке нет - и тень не нужна (в проверке - всё равно
                                                                        // доля, иначе материал текселя рябит белым)
        const vec4 ca = (csv && !rtc && b < 32) ? sh.cshA[b] : vec4(0.0);      // шаг 4: место лампы в атласе (все лампы комнаты)
        float cvis = -1.0, vis = 1.0;
        if (ca.w > 0.5 && ca.w < 1.5) { cvis = rlChrCube(b, ca, P - lmv.xyz, N, t0.xyz - lmv.xyz, t0.w); vis = cvis; }
        else if (ca.w > 1.5) { cvis = rlChrOrt(b, row, ca, P - lmv.xyz, N, t0 - vec4(lmv.xyz, 0.0)); vis = cvis; csOrt = 1.0; }
        else if (chv && !rtc) vis = rlChrVis(b, P);
        if (!rtc && dot(lmv.xyz, lmv.xyz) > 0.25) vis = mix(vis, 1.0, smoothstep(0.0, 600.0, length(lmv.xyz)));   // the walls' shadows were taken from the lamp's place of the bake
        if (csv && sh.csh.x > 1.5 && (sh.csh.x < 15.5 || ca.w > 1.5)) {   // проверка; csh.x > 16 - только прямые карты больших граней
            if (cvis >= 0.0) csDbg = min(csDbg, cvis);
            if (chv) csRay = min(csRay, rlChrVis(b, P));
        }
        if (!lit) continue;
        if (shs && dif > 0.0) Bk += t1.rgb * (att * (1.0 - vis) * dif);   // 21.12.2026: the light its shadow takes (the map's bk)
        att *= vis;
        if (att <= 0.0) continue;
        E += t1.rgb * (att * dif);
        if (shs) Dl += t1.rgb * (att * dif);
        if (ks > 0.0 && ndl > 0.0) S += t1.rgb * (att * RT_SP(pow(max(dot(N, normalize(L + V)), 0.0), shn), min(ndl * 4.0, 1.0)));
    }
    // ⭐ 21.12.2026 2. THE SHADOWS AS STRONG AS THE MAP'S (bit 128; DC_ROOM_RELIGHT_CHARS_SHSTR=0 - as before). The map's look
    // "shadow" s (_base.json 3; relight_game.inc rl_finish): in a lamp's shadow the fill - the ambient and the reflected light - is
    // taken down by f = (light / (light + the light the shadows take))^(s - 1), the lamps' own light stays; s < 1 gives (1 - s) of
    // the shadows' share back. The characters took the fill whole: in the walls' shadow they stayed 2-4 times as bright as the floor
    // under them (s 3: the floor in a full shadow keeps 1/16 of its fill). Now the same rule at each point of theirs: in the shadow
    // they are as dark as the floor beside them, in the light the same as before
    vec2 shDbg = vec2(0.0, 1.0);                                        // DC_ROOM_RELIGHT_CHARS_SHMAP_DBG=7: the share taken, the fill's factor
#ifdef DC_RTSH
    if (rtc) {                                                          // 23.12.2026: what the rays found hidden goes from the lamps' whole light
        const vec3 Da = E - E0, hd = clamp(g_rt0.rgb, vec3(0.0), vec3(1.0));
        E = E0 + Da * (1.0 - hd); S *= 1.0 - clamp(g_rt0.a, 0.0, 1.0);
        if (ex > 0.0) {                                                 // (the tone of the room is in the lamps of this row already)
            E = pow(E * pow(ex, 2.2) + pow(max(g_rtF.rgb, vec3(0.0)), vec3(2.2)), vec3(1.0 / 2.2)); S = pow(max(S, vec3(0.0)), vec3(1.0 / 2.2)) * ex; }
        Dl = Da * (1.0 - hd); Bk = Da * hd;
    }
#endif
    if (shs && !(ex > 0.0)) {
        const float s = clamp(tLook.x, 0.0, 10.0);
        if (s < 1.0) E += (1.0 - s) * Bk;
        else {
            const float le = dot(E, vec3(0.299, 0.587, 0.114)), lb = dot(Bk, vec3(0.299, 0.587, 0.114));
            if (lb > 1e-6 && le >= 0.0) {
                const float f = pow(le / (le + lb), s - 1.0);
                E = Dl + max(E - Dl, vec3(0.0)) * f;
                shDbg = vec2(lb / (le + lb), f);
            }
        }
    }
    if (DC_F_CHRL && sh.cht[0].x > 0.5) { const vec4 tn = chTone(regina, P, N); E = max(E * tn.x + tn.yzw, vec3(0.0)); S *= tn.x; }      // 29.12.2026: as bright as the game lights it
    const float g = rlPar(1).y;
    const float cdm = mod(sh.csh.x, 16.0);
    // 21.12.2026: DC_ROOM_RELIGHT_CHARS_SHMAP_DBG=6 - the light alone on a grey texture (128 - the texture as it is), its highlights apart
    if (csv && cdm > 5.5) return vec3(255.0 * shDbg.x, 255.0 * shDbg.y, 64.0);   // 21.12.2026 (4): DC_ROOM_RELIGHT_CHARS_SHMAP_DBG=7
    if (csv && cdm > 4.5) return min(vec3(128.0) * clamp(E * g, vec3(0.0), vec3(255.0 / 128.0)), vec3(255.0));
    if (csv && cdm > 3.5) return vec3(min(255.0, g_csDiff * 255.0 * 64.0), 255.0, 0.0);   // DC_ROOM_RELIGHT_CHARS_SHMAP_DBG=5: зелёный, красный - разница x64
    if (csv && cdm > 2.5) return vec3(255.0 * csRay, 255.0 * csRay, 96.0 + 159.0 * csRay);   // DC_ROOM_RELIGHT_CHARS_SHMAP_DBG=2, 4
    if (csv && cdm > 1.5) return vec3((255.0 - 60.0 * csOrt) * csDbg, 255.0 * csDbg, 96.0 + (159.0 - 60.0 * csOrt) * csDbg);   // DC_ROOM_RELIGHT_CHARS_SHMAP_DBG=1
#ifdef DC_RTSH
    if (ex > 0.0) return rtRoll(alb8 * max(E * g, vec3(0.0)) + S * (ks * fres * g * 128.0), sh.rtc2.z);
#endif
    // 21.12.2026: 3. no overlight - the knee (rlShoulder; texel 718.y, DC_ROOM_RELIGHT_CHARS_KNEE=0 - a hard clip, as before)
    return rlShoulder(alb8 * clamp(E * g, vec3(0.0), vec3(255.0 / 128.0)) + S * (ks * fres * g * 128.0), tLook.w > 0.5 ? tLook.y : 0.0);
}
// ===== 11.11.2026 (задача E): МЕСТО КОМНАТЫ БЕЗ КАРТЫ - ТЕ ЖЕ ЛАМПЫ (gpu_vk_raster.cpp rl_chr_frame, lmdp[2].y = 1) =====
// Игрок: «при включенном том освещении освещение игровое ты соответственно выключи». То, что в комнате едет или крутится (лифт,
// ящик, створка; pt_renderer.c md_put - номер 65535), и места, появившиеся после входа, в карту не запечены, и на них оставался свет
// игры в вершинах. Теперь - формула запекания (rl_texel): ambient + отражённый (средний карты, как у персонажей) + направленные и
// лампы по косинусу со спадом 1 - d/R и пучком; плоская нормаль полигона, все лампы комнаты, без теней стен; текстура × свет
// ⭐ 21.12.2026 (6) (его слот 16, ST408: «почти все трубы белые? Они же должны быть цветными. Красная, зеленая, синяя»; «Цвет - это не
// то же самое, что рисовать вертексами затенение... Мне нужны цвета оригинальные»): МЕСТО НА ЖИВЫХ ЛАМПАХ ДЕРЖИТ ЦВЕТ СВОЕЙ ОКРАСКИ. Игра
// красит цвет материала в вершинах вместе со своим светом (трубы ST408: серая текстура, вершины красные, зелёные, синие). Модель комнаты
// берёт его тоном материала (RoomBake\tint, в карте), а место без номера карты (65535: отложенные куски DC_ROOM_RELIGHT_OBJ, то, что
// едет) шло текселем × свет - серым. Теперь его свет идёт через цвет окраски без её яркости (нарисованный цвет / его ярчайший канал, как
// группы тона rl_tint_feat; почти чёрный - темнее пропорционально). Бит 512 lmdp[1].w; DC_ROOM_RELIGHT_OBJ_TONE=0 - тексель × свет, как было
vec3 rlPaintTone(vec3 col) {
    const vec3 pc = col / 128.0;
    const float mx = max(pc.r, max(pc.g, pc.b));
    return clamp(pc / max(mx, 0.03), vec3(0.0), vec3(1.0));
}
// 26.12.2026 (his crates of ST402, the batteries of ST10F, the shelf of ST30C, the keys of ST300): ONE LAW OF LIGHT FOR WHAT IS NOT IN THE MAP AT ITS PLACE (pt_renderer.c s_rl_law, gpu_vk_raster.cpp lt_make). What the live light
// of the lamps is multiplied by: rgb; a: 1 - the polygon is known to the map (0xF000 | its number, or a number without a place in it): the map over the live light at its home, 0 - it is not: the paint of the game by the measure of
// the room (texel 718.z), -1 - there is no measure: as before (the hue of the paint alone)
vec4 rlLawTone(uint id, vec3 col) {
    const int row = int(sh.lmdp[1].z + 0.5), tr = int(rlRow(719, row).y + 0.5);
    if (tr <= 0) return vec4(1.0, 1.0, 1.0, -1.0);
    if (id == 61440u) return vec4(col / 128.0, 1.0);                         // the scenery that runs past (pt_belt.inl): what the studio bakes is the light without the game's paint; col - how far it has gone into the dark
    if (id != 65535u) {
        const uint k = id >= 61440u ? (id & 4095u) : id;
        const vec4 t = texelFetch(lmPoly, ivec2(int(k & 1023u), tr + int(k >> 10u)), 0);
        if (t.a > 0.5) return vec4(t.rgb, 1.0);
    }
    const float c = rlRow(718, row).z;
    return c > 0.0 ? vec4(col * (c / 128.0), 0.0) : vec4(1.0, 1.0, 1.0, -1.0);
}
bool g_rlRuns = false;      // 30.12.2026: a piece of the scenery that runs past - of the light as much as the studio's map has of it at home (gpu_vk_raster.cpp lt_way_make: texel 719 z, w; texel 7 of every lamp)
vec3 rlObjLit(vec3 alb8, vec3 vp, vec3 nV, vec3 tn, vec3 ta) {
    const int row = int(sh.lmdp[1].z + 0.5);
    const vec3 P = rlX(vp), N = normalize(rlR(nV));
    const vec4 r0 = rlRow(0, row), r1 = rlRow(1, row);
    vec3 E = (r0.rgb + r1.rgb) * rlLeft();
    const int nd = int(r1.w + 0.5);
    for (int d = 0; d < 2; d++) {
        if (d >= nd) break;
        const vec3 L = rlRow(3 + d * 2, row).xyz;
        if (!rlDirIn(d, row, P, L)) continue;                           // 20.12.2026: место и область направленного (S170, S173)
        E += rlRow(2 + d * 2, row).rgb * max(dot(N, L), 0.0);
    }
    const vec4 wy = g_rlRuns ? rlRow(719, row) : vec4(0.0);
    if (wy.w > 0.5) E *= wy.z;
    const int nb = int(r0.w + 0.5);
    const bool anr = (int(sh.lmdp[1].w + 0.5) & 4) != 0;               // 20.12 night: a lamp's face lights from its nearest point (rlFaceL)
    const bool capm = (int(sh.lmdp[1].w + 0.5) & 16) != 0;             // 21.12.2026: a capsule as a line, as in the studio's map (S168)
    for (int b = 0; b < 64; b++) {
        if (b >= nb) break;
        const vec4 lmv = rlLampMv(b);                                  // 23.12.2026: a lamp on a piece that moves
        if (!(lmv.w > 0.0)) continue;
        const vec4 t0 = rlRow(8 + b * 8, row) + vec4(lmv.xyz, 0.0);
        const vec4 t6 = capm ? rlRow(14 + b * 8, row) : vec4(0.0);
        const bool cap = t6.w > 0.5;
        vec3 toL = t0.xyz - P, capA = vec3(0.0), capB = vec3(0.0);
        if (cap) {                                                      // the falloff by the distance to its segment (rl_cap_t)
            capA = toL - t6.xyz * t6.w; capB = toL + t6.xyz * t6.w;
            const vec3 ab = capB - capA;
            toL = capA + ab * clamp(-dot(capA, ab) / max(dot(ab, ab), 1e-6), 0.0, 1.0);
        }
        const float d2 = dot(toL, toL);
        if (d2 >= t0.w * t0.w) continue;
        const float dd = sqrt(d2);
        vec3 L = dd > 1e-3 ? toL / dd : N;
        float sinA2 = 0.0;
        if (cap) {                                                      // the way and the size from its two ends (rlChrLit)
            const vec3 m = 0.5 * (normalize(capA) + normalize(capB));
            const float lm = length(m);
            if (lm > 1e-4) L = m / lm;
            sinA2 = clamp(1.0 - lm * lm, 0.0, 1.0);
        }
        if (!anr && !cap && dot(N, L) <= 0.0) continue;
        const vec4 t1 = rlRow(9 + b * 8, row);
        float att = 1.0 - dd / t0.w;
        if (int(t1.w + 0.5) == 2) {
            att *= rlSpot(b, row, P - t0.xyz);
            if (anr && att > 0.0) L = rlFaceL(b, row, P, t0.xyz, L);
        }
        const float ndl = cap ? max(rlHorizonWrap(dot(N, L), sinA2), 0.0) : dot(N, L);
        if (wy.w > 0.5) att *= rlRow(15 + b * 8, row).x;
        if (att > 0.0 && ndl > 0.0) E += t1.rgb * (att * ndl * lmv.w);
    }
    const vec4 tLook = rlRow(718, row);                                 // 21.12.2026: no overlight - the knee (rlShoulder)
    return rlShoulder(alb8 * clamp(E * tn + ta, vec3(0.0), vec3(255.0 / 128.0)), tLook.w > 0.5 ? tLook.y : 0.0);
}
// ===== 25.12.2026: WHAT STANDS WHILE THE WALLS RIDE PAST (gpu_vk_lampride.inl; the studio's S194, view3d.cpp rlFollow) =====
// The player, of the lifts: "maybe you simply make the lift a dynamic object? That is, bake no light on the lifts themselves, but count them as dynamic objects". The platform and the cabin keep the
// map - the shadows of their own sides, the shade of the corners - times what the lamps give there now over what they give at home: S - what does not change (the ambient, the directional lights,
// the lamps at home and lit), H - the lamps that ride or are out, at their home places, W - the same where they are now, as lit as they are. The part of a lamp - as in rlObjLit; N - the plain
// normal of the polygon in the map, not turned to the eye: a grid has one light on both sides. Asked only while some lamp is not at home (v_lmst.x bit 32). DC_LAMP_RIDE_FOLLOW=0 - the map as baked
float rlLampPart(int b, int row, vec3 P, vec3 N, vec3 mv) {
    const vec4 t0 = rlRow(8 + b * 8, row) + vec4(mv, 0.0);
    const vec4 t6 = (int(sh.lmdp[1].w + 0.5) & 16) != 0 ? rlRow(14 + b * 8, row) : vec4(0.0);
    const bool cap = t6.w > 0.5;
    vec3 toL = t0.xyz - P, capA = vec3(0.0), capB = vec3(0.0);
    if (cap) {
        capA = toL - t6.xyz * t6.w; capB = toL + t6.xyz * t6.w;
        const vec3 ab = capB - capA;
        toL = capA + ab * clamp(-dot(capA, ab) / max(dot(ab, ab), 1e-6), 0.0, 1.0);
    }
    const float d2 = dot(toL, toL);
    if (d2 >= t0.w * t0.w) return 0.0;
    const float dd = sqrt(d2);
    vec3 L = dd > 1e-3 ? toL / dd : N;
    float sinA2 = 0.0;
    if (cap) {
        const vec3 m = 0.5 * (normalize(capA) + normalize(capB));
        const float lm = length(m);
        if (lm > 1e-4) L = m / lm;
        sinA2 = clamp(1.0 - lm * lm, 0.0, 1.0);
    }
    float att = 1.0 - dd / t0.w;
    if (int(rlRow(9 + b * 8, row).w + 0.5) == 2) {
        att *= rlSpot(b, row, P - t0.xyz);
        if (att > 0.0 && (int(sh.lmdp[1].w + 0.5) & 4) != 0) L = rlFaceL(b, row, P, t0.xyz, L);
    }
    const float ndl = cap ? max(rlHorizonWrap(dot(N, L), sinA2), 0.0) : dot(N, L);
    return att > 0.0 && ndl > 0.0 ? att * ndl : 0.0;
}
vec3 rlFollow(vec3 vp, vec3 n) {
    const int row = textureSize(lmPoly, 0).y - 1;
    const vec3 P = rlX(vp), N = normalize(n);
    const vec4 r0 = rlRow(0, row);
    vec3 S = r0.rgb + vec3(0.01), W = vec3(0.0), H = vec3(0.0);
    const int nd = int(rlRow(1, row).w + 0.5), nb = int(r0.w + 0.5);
    for (int d = 0; d < 2; d++) {
        if (d >= nd) break;
        const vec3 L = rlRow(3 + d * 2, row).xyz;
        if (rlDirIn(d, row, P, L)) S += rlRow(2 + d * 2, row).rgb * max(dot(N, L), 0.0);
    }
    for (int b = 0; b < 64; b++) {
        if (b >= nb) break;
        const vec4 lmv = rlLampMv(b);
        const vec3 c = rlRow(9 + b * 8, row).rgb;
        const float h = rlLampPart(b, row, P, N, vec3(0.0));
        if (lmv.w > 0.999 && dot(lmv.xyz, lmv.xyz) < 0.01) { S += c * h; continue; }
        H += c * h;
        if (lmv.w > 0.0) W += c * (rlLampPart(b, row, P, N, lmv.xyz) * lmv.w);
    }
    return min((S + W) / (S + H), vec3(2.0));
}
// ===== 26.12.2026: WHAT STANDS WHILE A LAMP IS OUT BY THE STORY (gpu_vk_lampride.inl lr_switch; his slot 24, the generator of ST600) ===== The map holds the light of all lamps in one. S - what the ambient and the burning lamps give at the
// point, H - what the ones that are out gave, both without the walls between; the light of the map is s S + h H, each with its own share seen from the point (0 - in a shade), found by the colours of the three; what is left is E - h H. Lamps
// of one colour cannot be told apart by it: then both shares are the same (the weight L), as in rlFollow
vec3 rlOut(vec3 E, vec3 vp, vec3 n) {
    const int row = textureSize(lmPoly, 0).y - 1;
    const vec3 P = rlX(vp), N = normalize(n);
    const vec4 r0 = rlRow(0, row), r1 = rlRow(1, row);
    vec3 S = r0.rgb + r1.rgb + vec3(0.01), W = vec3(0.0), H = vec3(0.0);
    const int nd = int(r1.w + 0.5), nb = int(r0.w + 0.5);
    for (int d = 0; d < 2; d++) {
        if (d >= nd) break;
        const vec3 D = rlRow(3 + d * 2, row).xyz;
        if (rlDirIn(d, row, P, D)) S += rlRow(2 + d * 2, row).rgb * max(dot(N, D), 0.0);
    }
    for (int b = 0; b < 64; b++) {
        if (b >= nb) break;
        const vec4 lmv = rlLampMv(b);
        const vec3 c = rlRow(9 + b * 8, row).rgb;
        const float h = rlLampPart(b, row, P, N, vec3(0.0));
        if (lmv.w > 0.999 && dot(lmv.xyz, lmv.xyz) < 0.01) { S += c * h; continue; }
        H += c * h;
        if (lmv.w > 0.0) W += c * (rlLampPart(b, row, P, N, lmv.xyz) * lmv.w);
    }
    const vec3 A = r0.rgb + r1.rgb + vec3(0.01);                      // 29.12.2026: S less A - the light of what burns: it stays as it is, the rest goes down (rlLeft)
    const float hh = dot(H, H), ss = dot(S, S), es = dot(E, S);
    if (hh < 1e-6) { const vec3 B = min(min(es / ss, 1.0) * (S - A), E); return (E - B) * rlLeft() + B + W; }
    const float m = dot(S, H), eh = dot(E, H), L = 0.03 * (ss + 2.0 * m + hh);
    const float det = max((ss + L) * (hh + L) - (m - L) * (m - L), 1e-9);
    float s = (es * (hh + L) - eh * (m - L)) / det, h = (eh * (ss + L) - es * (m - L)) / det;
    if (s < 0.0) { s = 0.0; h = eh / hh; }
    if (h < 0.0) { h = 0.0; s = es / ss; }
    const vec3 T = max(E - h * H, 0.5 * min(s, 1.0) * S), B = min(min(s, 1.0) * (S - A), T);
    return (T - B) * rlLeft() + B + min(h, 1.0) * W;
}
// ===== 26.12.2026: A PIECE ON ITS WAY UNDER THE LAMPS OF THE ROOM (gpu_vk_raster.cpp dc_lmst_carry) ===== E - the light of the map at this point of the piece at home. L0 - what the lamps give live there, L1 - where the point is now.
// Where the map has less than the lamps (a shade) - the same share of what they give now; where it has more (a glow, the bounce) - as much more
vec3 rlLiveAt(vec3 P, vec3 N, int row, bool now) {
    const vec4 r0 = rlRow(0, row), r1 = rlRow(1, row);
    vec3 E = (r0.rgb + r1.rgb) * (now ? rlLeft() : 1.0);
    const int nd = int(r1.w + 0.5), nb = int(r0.w + 0.5);
    for (int d = 0; d < 2; d++) {
        if (d >= nd) break;
        const vec3 L = rlRow(3 + d * 2, row).xyz;
        if (rlDirIn(d, row, P, L)) E += rlRow(2 + d * 2, row).rgb * max(dot(N, L), 0.0);
    }
    for (int b = 0; b < 64; b++) {
        if (b >= nb) break;
        const vec4 lmv = now ? rlLampMv(b) : vec4(0.0, 0.0, 0.0, 1.0);
        if (lmv.w > 0.0) E += rlRow(9 + b * 8, row).rgb * (rlLampPart(b, row, P, N, lmv.xyz) * lmv.w);
    }
    return E;
}
vec3 rlCarry(vec3 E, vec3 vp, vec3 n, uint mv) {
    const int row = textureSize(lmPoly, 0).y - 1;
    const vec3 P = rlX(vp), N = normalize(n), Y = vec3(0.299, 0.587, 0.114);
    const vec3 L0 = rlLiveAt(P - sh.lmmv_[int(mv & 15u)].xyz, N, row, false), L1 = rlLiveAt(P, N, row, true);
    const float k = 0.02 * dot(E, Y) / max(dot(L0, Y), 1e-4);
    return mix(mix(L1 * min((E + k) / (L0 + 0.02), vec3(1.0)), L1 + E - L0, greaterThan(E, L0)), sh.lmmv_[0].z > 1.5 ? rlOut(E, vp, n) : E, clamp((sh.lmmv_[int(mv & 15u)].w - 0.5) / 0.09, 0.0, 1.0));      // 27.12.2026: near its home a round thing keeps the light of it (dc_lmst_carry)
}
// 20.12.2026 (2) (его слова через студию: «Тень персонажа от Луны — это как раз-таки directional light, который я делаю. Это одно
// и то же»): луна - его направленный 0 (pt_renderer.c moon_his, rfx.w = 1): её тень ложится только там, где этот свет есть - в
// его области и за плоскостью его места (rlDirIn по текселям 712..714 строки карты), вектор - направление луны (mdir) в комнате
float moonGate(vec3 vp) {
    if (!DC_F_RELIT || sh.rfx.w < 0.5 || sh.lmb.y == 0u || sh.lmc.x <= 0.5) return 1.0;
    return rlDirIn(0, textureSize(lmPoly, 0).y - 1, rlX(vp), rlR(sh.mdir.xyz)) ? 1.0 : 0.0;
}
// ⭐ 21.12.2026 (his slot 13, ST10B: "the shadows are broken ... they go out at a certain moment"; "look at all the kinds of lights"):
// THE BEAM OF A SPOT IN ITS SHADOW'S SHARE. The share of the light a layer's shadow takes away (lampE: falloff and cosine) knew no
// beam: a spot's shadow fell where the spot does not shine (sideways of a lamp aimed down) and kept its strength past the beam's soft
// edge, while the map's light there faded. Now the share takes the beam at the point (rlSpot, as the map), its shadow fades with its
// light. i - the layer, its relight lamp in shlb (gpu_vk_raster.cpp dcvk_shadow_lampidx; DC_SHADOW_BEAM_SHARE=0 - none, as before)
float shBeam(int i, vec3 vp) {
    const int b = int(sh.shlb[clamp(i, 0, 7) >> 2][clamp(i, 0, 7) & 3] + 0.5) - 1;
    if (!DC_F_RELIT || b < 0 || sh.lmb.y == 0u || sh.lmc.x <= 0.5) return 1.0;
    const int row = textureSize(lmPoly, 0).y - 1;
    if (int(rlRow(9 + b * 8, row).w + 0.5) != 2) return 1.0;
    return rlSpot(b, row, rlX(vp) - rlRow(8 + b * 8, row).xyz);
}
#endif
#endif
#if defined(DC_FX_PASS) || defined(DC_LEAN)
float moonGate(vec3 vp) { return 1.0; }
float shBeam(int i, vec3 vp) { return 1.0; }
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

#ifdef DC_RTGB
layout(location = 0) out uvec2 out_g;   // 23.12.2026: the points buffer of the rays (dc_rt_common.glsl gBuf): the depth of the point, its normal in the room | bits << 24
layout(location = 1) out vec4 out_f;    // a character: the light of the walls on it, a - how far the smooth body stands off its flat face (mm); others: a = -1 (-2 - a metal with a relief, x, y) - 4 x the number of its move,
                                        // z - its polygon of the light map + 1024 as a half (r82, dc_rt_scale.glsl idAt)
layout(location = 15) in vec3 v_hp;
layout(location = 16) in vec3 v_hm0;
layout(location = 17) in vec3 v_hm1;
layout(location = 18) in vec3 v_hw;
layout(location = 19) in vec4 v_fill;
layout(location = 20) flat in uint v_lmn;
vec4 out_color;
uint rtOct(vec3 n) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    const vec2 p = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    const uvec2 q = uvec2(clamp(round((p + 1.0) * 2047.0), 0.0, 4094.0));
    return q.x | (q.y << 12);
}
#else
layout(location = 0) out vec4 out_color;
#endif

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
#define TEX_D(smp, uv, dx, dy) textureGrad(smp, uv, (dx) * exp2(sh.scnc.w), (dy) * exp2(sh.scnc.w))      // 24.12.2026: scnc.w - DLSS: the frame is drawn smaller than shown, log2 of how much; 0 - without it
#define TEX_0(smp, uv) textureLod(smp, uv, 0.0)
#else
#define TEX_D(smp, uv, dx, dy) texture(smp, uv, sh.scnc.w)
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
const int F_RSEMI    = 262144;   // bit 18, 23.12.2026: a see-through polygon of the room - it melts at the camera (pt_renderer.c rl_semi_fade_on)
const int F_RSEMI0   = 524288;   // bit 19: ... in the average mode, by the pipeline with a real alpha (gpu_vk_raster.cpp soft0)
const int F_HUDW     = 67108864; // bit 26, 06.12.2026: шкала здоровья над динозавром (gpu_vk_raster.cpp dcvk_hpbars_dma) - без света, теней и бликов мира
// bit 16, 19.12.2026: a room polygon that may glow by itself under P_GLOWSELF (pt_renderer.c gs_anim): its texture is a glowing
// texture of the library (not a line bound to a room - one colour or shared window, ST10F railings) and the game does not
// change its colours (a blinking or pulsing light keeps the game's paint). Only without F_SUBST / F_DLATT (their bits 16..)
const int F_GLOWOK = 65536;
// bit 11, 24.12.2026: THE SKY (pt_renderer.c sky_sync) - a picture above the room, not a part of it: its texel x the colours of its corners, as the game draws it; no light, no shadow, no shade of the
// corners, no ray. In a grille, a checker mask, the strip of the slots and a body the bit is data or not theirs
const int F_SKY = 2048;
bool isSky(int f) { return (f & F_SKY) != 0 && (f & (F_ACTOR | F_CHAR | F_DITHER | F_DLATT | F_SUBST | F_UIEDGE)) == 0; }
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
    if (!DC_F_TMAT) return 0;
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

// ⭐ 22.12.2026 (форк, скорость; логи игрока: i3-7100U + HD 620 - одна сборка этого шейдера 26-32 с, на каждую опцию меню их 14, весь
// процессор занят): КОД ЧТЕНИЯ ТЕКСЕЛЯ - ОДИН РАЗ. Функции шейдера вклеиваются в каждое место вызова, и пять чтений отсюда
// размножались до 997 (855 из них - края полосы быстрых слотов, uiMlaa ниже) - во всех вариантах шейдера, даже в проходе глубины:
// 163 тысячи инструкций, из которых точка выполняет сотни. Здесь - одно чтение слова и одно чтение палитры на все глубины цвета,
// циклы вместо копий у соседей (dzone, решётка, uiMlaa). Счёт тот же, картинка та же бит в бит.
uint sampleTexel(int u, int v, int tpage, int cx, int cy) {
    const int mode = (tpage >> 7) & 3;                        // 0 - 4 бита, 1 - 8 бит, 2 и 3 - 15 бит (без палитры)
    const int sh = (mode == 0) ? 2 : (mode == 1) ? 1 : 0;     // текселей в слове: 4, 2, 1
    const uint w = vramFetch((tpage & 15) * 64 + (u >> sh), ((tpage >> 4) & 1) * 256 + v);
    if (mode >= 2) return w;
    const uint ix = (mode == 0) ? (w >> ((u & 3) * 4)) & 0xFu : (w >> ((u & 1) * 8)) & 0xFFu;
    return vramFetch(cx + int(ix), cy);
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
    // 22.12.2026: one read in the code for both cases - of an opaque texel its four neighbours, of a transparent one the 5x5 around it
    const bool op = texel != 0u;
    const int r = op ? 1 : 2;
    int n = 0;
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            if ((dx == 0 && dy == 0) || (op && dx != 0 && dy != 0)) continue;
            if ((sampleWin(u + dx, v + dy, iy, iz, tp) == 0u) == op) n++;
        }
    return n >= 2;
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
float g_aoBake = 0.0;   // 20.12.2026: share of the baked AO on this fragment
float g_aoMul = 1.0;    // ... and its factor on the colour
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
#ifndef DC_FX_PASS
    if (v_glint > 0.5) return 128.0 / 255.0;                     // 26.12.2026: a thing to pick up - no shade of the corners on it (its share is 0) and none from it (dc_ssao_z*.frag tells it by this very number)
#endif
    if (isSky(v_info.w)) return 127.0 / 255.0;                   // 24.12.2026: the shade of the corners is not for the sky (the mark of the baked pixel); the haze of the lamps stays before it
    const float cell = g_aoCell * (1.0 - g_aoBake);
    const bool twz = (pw & 2048) != 0 && (v_info.w & F_TWZ) != 0;
    if (g_aoBake >= 0.999 && !twz) return 127.0 / 255.0;
    float a = (cell >= 0.999) ? 1.0 : 0.5 + 0.5 * cell;
    if ((pw & 2048) != 0) {
        if (twz) return (cell >= 0.999) ? 254.0 / 255.0 : (64.0 + 62.0 * cell) / 255.0;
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
// 13.12.2026 (GitHub #38, HD Mod 1.0 put into Third-Party Texture Packs): black specks along the edges of light pools and blood
// pools. The pack draws such a decal a little wider than the game's own texels: at its edge the HD picture is opaque while the
// game's texel under it is transparent (0x0000) - with no semi-transparency bit, so the edge was drawn SOLID in the decal's dark
// rim colour instead of being blended like the rest of it. Bit 4096 of params.w (gpu_vk_raster.cpp, DC_HD_EDGE_BLEND=0 - as
// before): such a pixel takes the bit of the nearest opaque texel of the decal.
const int P_HDEDGE = 4096;
// 19.12.2026 (studio S171, the player: "if the texture is already emissive, show it glowing ... I do not need double emission ...
// overexposure"; asked "in the studio and in the game?" - "both"): bit 8192 of params.w - in Full with a room map a polygon of a
// glowing texture of the game's list glows by itself (the rule after the relight block). gpu_vk_raster.cpp glow_self_bit,
// DC_ROOM_RELIGHT_GLOW_SELF=0 - the painted light on it, as before.
const int P_GLOWSELF = 8192;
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
    if (DC_F_FLATNV && !(v_view.z > 0.0)) return vec3(0.0);   // 20.12.2026: у плоского (2D) фрагмента точки вида нет и в кадре между тактами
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
float shadowOccCubeB(int idx, vec3 P, float biasK) { return 0.0; }
uint shCubeMask(vec3 P, int nL, int mL) { return 0xFFFFFFFFu; }
bool shCastCone(int i, vec3 P) { return true; }                              // 22.12.2026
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
// ⭐ 15.12.2026 (отзыв «1.08 не держит 60 на RTX 5070 Ti, 1.07 держала»): ГДЕ ТЕНИ ЛАМПЫ ТОЧНО НЕТ. Тень кубической карты
// (shadowOccCube) бывает только там, где точка попала в окно своей грани (pt_renderer.c CW_K); вне всех окон грани она ровно 0.
// Процессор (gpu_vk_raster.cpp cube_pres_rects) для каждой грани считает прямоугольник направлений «лампа -> точка», в который
// целиком попадают все её окна (углы их пирамид, с запасом); здесь - та же грань (тот же выбор по главной оси) и проверка «внутри
// ли». Бит лампы - её тень сюда может лечь; у точки на стыке граней (|u| или |v| у 1) бит ставится всегда: грань там могла бы
// выбраться иначе. Мысль та же, что у проекционных карт граней (Olsson et al., 2014) и масок приёмников (Bittner et al., 2011):
// пропускать только то, что заведомо ноль, поэтому картинка та же
uint shCubeMask(vec3 P, int nL, int mL) {
    const vec4 P1 = vec4(P, 1.0);
    uint m = 0u;
    for (int i = 0; i < 8; i++) {
        if (i >= nL) break;
        if (i == mL || shPar(i).x <= 0.0) continue;
        const vec3 d = vec3(dot(sh.cC[i * 3], P1), dot(sh.cC[i * 3 + 1], P1), dot(sh.cC[i * 3 + 2], P1));
        const vec3 ad = abs(d);
        const int f = (ad.x >= ad.y && ad.x >= ad.z) ? ((d.x >= 0.0) ? 0 : 1)
                    : (ad.y >= ad.z)                  ? ((d.y >= 0.0) ? 2 : 3)
                                                      : ((d.z >= 0.0) ? 4 : 5);
        const int a = f >> 1;
        const float da = max((a == 0) ? ad.x : (a == 1) ? ad.y : ad.z, 1e-20);
        const float u = ((a == 0) ? d.y : (a == 1) ? d.z : d.x) / da;
        const float v = ((a == 0) ? d.z : (a == 1) ? d.x : d.y) / da;
        const vec4 r = sh.cwr[i * 6 + f];
        if (!(abs(u) <= 0.9995 && abs(v) <= 0.9995) || (u >= r.x && u <= r.z && v >= r.y && v <= r.w)) m |= 1u << uint(i);
    }
    return m;
}
// 22.12.2026 (speed): can the shadow of lamp i lie at P (see scnc in the block)
bool shCastCone(int i, vec3 P) {
    if (sh.scnc.x < 0.0) return true;
    const vec4 r = sh.scnl[i & 7], P1 = vec4(P, 1.0);
    if (r.z > 0.5) return true;
    const int k1 = min(int(r.y + 0.5), 24);
    for (int k = int(r.x + 0.5); k < k1; k++) {
        const vec4 s = sh.scnp[k] * P1;
        if (min(min(s.x, s.y), min(min(s.z, s.w), dot(sh.scnz[k], P1))) >= 0.0) return true;
    }
    return false;
}
// ⭐ 21.12.2026 (4) (his "see the cubes of the light? That is wrong ... it comes from the lamps that are not points - a long capsule
// or a rectangle ... the shadows fall apart into some cubes"). THE OCCLUDERS OF A BIG LAMP ARE LOOKED FOR AS FAR AS ITS HALF-SHADOW
// REACHES. The search took one sample of level l1 (the lamp as seen from the point, capped at the cube limit): its square reaches
// ~1.5 * 2^l1 texels, the half-shadow of a big lamp - farther (ST10B, the 14 m strip, her patch 1.6 x 0.8 m above her: ~110 texels
// along it, ~60 across, the sample 24). Past the square a point found nothing and was lit at once - her shadow ended in straight
// lines, rounded boxes on the floor. Now, when that sample finds nothing and the lamp's reach is bigger than it, a level up (the
// pyramid keeps it: the cube limit + 1) at the point and on both sides along and across the lamp's axes; what is found there gives
// the occluders' depth, the half-shadow is counted as before and fades out by itself. 0 - nothing within the reach.
// cpres.y bit 8 (DC_SHADOW_CUBE_WIDE=0 - the one sample, as before). k - the lamp's half axes, la / lb their lengths (UV x distance)
vec2 cubeSearchWide(vec2 q0, vec2 uvF, float lay, vec4 k, float la, float lb, float zr, float Rt, float l1, int nlv) {
    const float fp = 1.5 * exp2(l1);                            // texels the first sample reaches
    const float rA = la / zr * Rt, rB = lb / zr * Rt;           // the lamp seen from the point (as l1)
    if (!(max(rA, rB) > fp) || (int(sh.cpres.y + 0.5) & 8) == 0) return vec2(0.0);
    const float lw = min(l1 + 1.0, float(nlv - 1));
    const float fw = 1.5 * exp2(lw);
    vec2 m = textureLod(shadowPF, vec3(cubeUV(q0, uvF, lw, Rt), lay), lw).rg;
    const float lka = length(k.xy);
    const vec2 dA = (lka > 1e-9) ? k.xy / lka : vec2(1.0, 0.0), dB = vec2(-dA.y, dA.x);
    const float oA = 2.2 * rA - fw, oB = 2.2 * rB - fw;         // the half-shadow reaches ~2.2 lamp sizes (an occluder at her height)
    if (oA > 0.5 * fw) {
        m += textureLod(shadowPF, vec3(cubeUV(q0, uvF + dA * (oA / Rt), lw, Rt), lay), lw).rg;
        m += textureLod(shadowPF, vec3(cubeUV(q0, uvF - dA * (oA / Rt), lw, Rt), lay), lw).rg;
    }
    if (oB > 0.5 * fw) {
        m += textureLod(shadowPF, vec3(cubeUV(q0, uvF + dB * (oB / Rt), lw, Rt), lay), lw).rg;
        m += textureLod(shadowPF, vec3(cubeUV(q0, uvF - dB * (oB / Rt), lw, Rt), lay), lw).rg;
    }
    return m;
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
    float zrL = 0.0;
    if (DC_F_CWLITE) {
        const float ma = max(ad.x, max(ad.y, ad.z));       // глубина вдоль оси грани = w клипа окна
        const float rma = 1.0 / ma;
        const float nz = sh.ccfg.z - sh.ccfg.w * rma;      // глубина клипа - общая у всех окон грани
        if (!(nz > 0.0 && nz < 1.0)) return 0.0;
        for (int kk = 0; kk < 4; kk++) {
            if (kk >= tn) break;
            const int tk = clamp(t0 + kk, 0, 47);
            const vec2 n2 = vec2(dot(sh.cwx[tk].xyz, d), dot(sh.cwy[tk].xyz, d)) * rma;
            const float e = max(abs(n2.x), abs(n2.y));
            if (e > 1.0) continue;
            if (tIn < 0) { tIn = t0 + kk; nd = vec3(n2, nz); }
            if (e <= inner) { t = t0 + kk; nd = vec3(n2, nz); break; }
        }
        zrL = ma;
    } else {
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
    }
    if (t < 0) t = tIn;
    if (t < 0) return 0.0;
    const vec2 uvF = nd.xy * 0.5 + 0.5;                          // UV окна
    const vec2 q0 = vec2(float(t & 1), float((t >> 1) & 1));    // его четверть слоя
    const float lay = float(t >> 2);
    const float A = sh.ccfg.z, B = sh.ccfg.w;
    const float zr = DC_F_CWLITE ? zrL : B / max(A - nd.z, 1e-6);                  // вдоль оси грани, единицы комнаты
    const vec4 k = sh.cskA[clamp(t, 0, 47)];
    const float la = DC_F_CWLITE ? sh.cwx[clamp(t, 0, 47)].w : length(k.xy), lb = DC_F_CWLITE ? sh.cwy[clamp(t, 0, 47)].w : length(k.zw);
    // 1) заслонившие вокруг: окно - лампа, видимая из точки
    const float l1 = clamp(pfLod(max(la, lb) / zr * Rt), 0.0, lmax);
    vec2 m = textureLod(shadowPF, vec3(cubeUV(q0, uvF, l1, Rt), lay), l1).rg;
    const vec2 mw = cubeSearchWide(q0, uvF, lay, k, la, lb, zr, Rt, l1, nlv);   // 21.12.2026 (4): a big lamp (cubeOccIn)
    const bool wideS = mw.r > 0.0;
    m += mw;
    if (m.r < 0.002) return 0.0;
    float zb = m.g / m.r * 4096.0;
    // 2) полутень от зазора «заслонивший -> точка», зазор уточняется по окну самой полутени
    float g = max(zr - zb, 0.0) / max(zb * zr, 1.0);
    for (int it = 0; it < 2; it++) {
        const float l2 = clamp(pfLod(lb * g * Rt), 0.0, lmax);
        vec2 m2 = textureLod(shadowPF, vec3(cubeUV(q0, uvF, l2, Rt), lay), l2).rg;
        if (m2.r < 0.002) break;
        zb = wideS ? mix(zb, m2.g / m2.r * 4096.0, clamp(m2.r * 8.0, 0.0, 1.0)) : m2.g / m2.r * 4096.0;
        g = max(zr - zb, 0.0) / max(zb * zr, 1.0);
    }
    const float bias = sh.spf.z * biasK, tw = max(sh.spf.w, 1.0);
    // 3) доля заслонённого по окну полутени; у вытянутой лампы - выборки вдоль её длинной оси
    const float rMaj = la * g * Rt, rMin = lb * g * Rt;
    int n = 1; float span = 0.0;
    if (rMaj > rMin * 1.5) { n = (rMaj > rMin * 3.5) ? 5 : 3; span = rMaj - rMin; }
    const bool taper = (int(sh.cpres.y + 0.5) & 4) != 0 && n > 1;   // 21.12.2026 (4): the raised cosine along the axis (cubeOccIn)
    if (taper) { span *= 1.6; n = 5; }
    const float stp = (n > 1) ? 2.0 * span / float(taper ? n : n - 1) : 0.0;
    const float lod = clamp(pfLod(max(rMin, stp * 0.6)), 0.0, lmax);
    const vec2 dirA = (la > 1e-9) ? k.xy / la : vec2(1.0, 0.0);
    float occ = 0.0, wsum = 0.0;
    for (int s = 0; s < 5; s++) {
        if (s >= n) break;
        float xo = -span + stp * float(s), ws = 1.0;
        if (taper) { const float x = float(2 * s + 1) / float(n) - 1.0; xo = span * x; ws = 0.5 + 0.5 * cos(3.14159265 * x); }
        wsum += ws;
        const vec2 q = cubeUV(q0, uvF + dirA * (xo / Rt), lod, Rt);
        const vec2 v = pfSmooth(q, lay, lod, nlv);
        if (v.r < 0.002) continue;
        occ += ws * v.r * smoothstep(bias, bias + tw, zr - v.g / v.r * 4096.0);
    }
    occ /= max(wsum, 1e-6);
    if (sh.cfg2.w > 0.0) {                                      // DC_SHADOW_GAPFADE=1 - как у shadowOccPF
        const float rgap = max(shLpos(idx).w * sh.cfg2.w, 1.0);
        occ *= clamp(1.0 - (zr - zb) / rgap, 0.0, 1.0);
    }
    if (((int(sh.cpres.y + 0.5) >> (8 + clamp(idx, 0, 7))) & 1) != 0)   // 23.12.2026: a patch of a big lamp - a body right at it hides a part
        occ *= smoothstep(0.04, 0.22, zb / max(zr, 1.0));               // (the ratio is that of the heights below the panel too: one ray)
    return clamp(occ, 0.0, 1.0);
}
// ⭐ 21.12.2026 (his slot 13, ST10B: "walk forward and look at the floor. The shadows are broken ... some kind of cubes, and they go
// out at a certain moment"). Measured from above with one layer (DC_SHADOW_ONLY): Regina's shadow from the 14 m ceiling strip fell
// right (ahead of her), but (1) straight edges cut it - a face of the cube has up to 3 windows of different size, a point took the
// first one where the blur window of the deepest pyramid level fits (inner) or else the first it is in, and the strip's wide
// half-shadow (a patch 1.6 m) needs more than that level in the fine window: across the line where the window changes, the blur
// changes at once; (2) its long half-shadow along the strip was 5 copies of her shadow with a blur of 0.3 of their step - a fan.
// Now (cpres.y bit 1): a window is taken where the reach of the lamp's half-shadow from the point (3 half axes of the lamp by the
// point's distance, + the samples' edge band) fits, the next window the point is in blends in over the last 30 % of that reach, so
// no line; (bit 2) the copies along the long axis are blurred to 0.55 of their step, a long one takes up to 9 (the blur stays under
// the last level). DC_SHADOW_CUBE_BLEND=0, DC_SHADOW_AXIS_FILL=0 - as before.
// the point d (point minus lamp) in window t: its coordinates (xy -1..1 in the window, z - the clip depth) and its distance along the
// face's axis; false - not in the window's depth
bool cubeWinAt(int t, vec4 P1, vec3 d, float maF, out vec3 nd, out float zr) {   // 21.12.2026 (4): maF - along the face's axis
    const int tk = clamp(t, 0, 47);
    nd = vec3(0.0); zr = 0.0;
    if (DC_F_CWLITE) {
        const float ma = maF, rma = 1.0 / max(ma, 1e-20);
        const float nz = sh.ccfg.z - sh.ccfg.w * rma;
        if (!(nz > 0.0 && nz < 1.0)) return false;
        nd = vec3(vec2(dot(sh.cwx[tk].xyz, d), dot(sh.cwy[tk].xyz, d)) * rma, nz);
        zr = ma;
        return true;
    }
    const vec4 lpk = sh.cvp[tk] * P1;
    if (lpk.w <= 0.0) return false;
    nd = lpk.xyz / lpk.w;
    if (nd.z <= 0.0 || nd.z >= 1.0) return false;
    zr = sh.ccfg.w / max(sh.ccfg.z - nd.z, 1e-6);
    return true;
}
// the half axes of the lamp in window t (UV of the window times distance)
vec2 cubeWinAxes(int t) {
    const int tk = clamp(t, 0, 47);
    const vec4 k = sh.cskA[tk];
    return DC_F_CWLITE ? vec2(sh.cwx[tk].w, sh.cwy[tk].w) : vec2(length(k.xy), length(k.zw));
}
// the shadow in window t at its coordinates nd and distance zr - shadowOccCube's steps 1..3; fill - the copies along the axis overlap
float cubeOccIn(int idx, int t, vec3 nd, float zr, float biasK, int nlv, float Rt, float lmax, bool fill) {
    const vec2 uvF = nd.xy * 0.5 + 0.5;
    const vec2 q0 = vec2(float(t & 1), float((t >> 1) & 1));
    const float lay = float(t >> 2);
    const vec4 k = sh.cskA[clamp(t, 0, 47)];
    const vec2 ab = cubeWinAxes(t);
    const float la = ab.x, lb = ab.y;
    const float l1 = clamp(pfLod(max(la, lb) / zr * Rt), 0.0, lmax);
    vec2 m = textureLod(shadowPF, vec3(cubeUV(q0, uvF, l1, Rt), lay), l1).rg;
    // 21.12.2026 (4): a big lamp - the search as far as its half-shadow, at every point (one depth for all: no line where the
    // first sample stops finding them), the local depth of the penumbra's own window comes in by its share
    const vec2 mw = cubeSearchWide(q0, uvF, lay, k, la, lb, zr, Rt, l1, nlv);
    const bool wideS = mw.r > 0.0;
    m += mw;
    if (m.r < 0.002) return 0.0;
    float zb = m.g / m.r * 4096.0;
    float g = max(zr - zb, 0.0) / max(zb * zr, 1.0);
    for (int it = 0; it < 2; it++) {
        const float l2 = clamp(pfLod(lb * g * Rt), 0.0, lmax);
        vec2 m2 = textureLod(shadowPF, vec3(cubeUV(q0, uvF, l2, Rt), lay), l2).rg;
        if (m2.r < 0.002) break;
        zb = wideS ? mix(zb, m2.g / m2.r * 4096.0, clamp(m2.r * 8.0, 0.0, 1.0)) : m2.g / m2.r * 4096.0;
        g = max(zr - zb, 0.0) / max(zb * zr, 1.0);
    }
    const float bias = sh.spf.z * biasK, tw = max(sh.spf.w, 1.0);
    const float rMaj = la * g * Rt, rMin = lb * g * Rt;
    int n = 1; float span = 0.0;
    if (rMaj > rMin * 1.5) { n = (rMaj > rMin * 3.5) ? 5 : 3; span = rMaj - rMin; }
    // ⭐ 21.12.2026 (4) (his "see the cubes of the light? That is wrong ... it comes from the lamps that are not points - a long
    // capsule or a rectangle ... the shadows fall apart into some cubes"): the copies along a long lamp's axis weighed all alike - a
    // box: across the ends of the patch the shadow ended in a straight line (ST10B, the 14 m strip: a 1.6 m patch above her, her
    // shadow on the floor - rounded boxes). A long lamp's light falls off along it smoothly; now the copies take a raised cosine
    // over 1.6 times the span (the same spread as the box), at the middles of equal parts, at least 5 of them: the shadow fades
    // out along the axis with no edge. cpres.y bit 4 (DC_SHADOW_AXIS_TAPER=0 - the box, as before)
    const bool taper = (int(sh.cpres.y + 0.5) & 4) != 0 && n > 1;
    if (taper) { span *= 1.6; n = max(n, 5); }
    float lk = 0.6;
    if (fill && n > 1) {
        const float smax = 1.7 * exp2(lmax) / 1.1;              // the step whose blur (1.1 step) is the last level
        n = clamp(int(ceil(2.0 * span / max(smax, 1.0))) + 1, n, 9);
        lk = 1.1;
    }
    const float stp = (n > 1) ? 2.0 * span / float(taper ? n : n - 1) : 0.0;
    const float lod = clamp(pfLod(max(rMin, stp * lk)), 0.0, lmax);
    const float lka = length(k.xy);
    const vec2 dirA = (lka > 1e-9) ? k.xy / lka : vec2(1.0, 0.0);
    float occ = 0.0, wsum = 0.0;
    for (int s = 0; s < 9; s++) {
        if (s >= n) break;
        float xo = -span + stp * float(s), ws = 1.0;
        if (taper) { const float x = float(2 * s + 1) / float(n) - 1.0; xo = span * x; ws = 0.5 + 0.5 * cos(3.14159265 * x); }
        wsum += ws;
        const vec2 q = cubeUV(q0, uvF + dirA * (xo / Rt), lod, Rt);
        const vec2 v = pfSmooth(q, lay, lod, nlv);
        if (v.r < 0.002) continue;
        occ += ws * v.r * smoothstep(bias, bias + tw, zr - v.g / v.r * 4096.0);
    }
    occ /= max(wsum, 1e-6);
    if (sh.cfg2.w > 0.0) {                                      // DC_SHADOW_GAPFADE=1
        const float rgap = max(shLpos(idx).w * sh.cfg2.w, 1.0);
        occ *= clamp(1.0 - (zr - zb) / rgap, 0.0, 1.0);
    }
    if (((int(sh.cpres.y + 0.5) >> (8 + clamp(idx, 0, 7))) & 1) != 0)   // 23.12.2026: a patch of a big lamp - a body right at it hides a part
        occ *= smoothstep(0.04, 0.22, zb / max(zr, 1.0));               // (the ratio is that of the heights below the panel too: one ray)
    return clamp(occ, 0.0, 1.0);
}
// the shadow of lamp li's face f at the point (window by the half-shadow's reach, blended into the next one - cpres.y bit 1);
// valid - the face has drawn occluders and one of its windows holds the point (else 0 and false)
float cubeOccFace(int idx, int li, int f, vec4 P1, vec3 d, float maF, float biasK, int nlv, float Rt, float lmax, float bandN,
                  bool fill, out bool valid) {
    valid = false;
    const int fi = li * 6 + f;
    const float tf = sh.ctile[fi >> 2][fi & 3];
    if (tf < -0.5) return 0.0;
    const int code = int(tf + 0.5), t0 = code & 63, tn = code >> 6;
    // ⭐ 23.12.2026 (his slot 11, ST202: "cubic gaps and cuts of the shadow happen", and "there are these flickers of shadows in many
    // places ... fix it globally"). Every window holds all the drawn occluders, but its edge cuts those of the OTHER groups. The blend
    // below went to the next window the point is in, whether its half-shadow fits there or not: a point of Regina's shadow near the
    // edge of the finest window took half its answer from the corpse's window, where she is cut off - a lighter corner with straight
    // edges, and it crawled with every tilt of the camera. Now a window gives its share only as far as the half-shadow fits it
    // (1 up to 0.7 of the reach, 0 at 1), the rest goes to the next one that fits, and what fits nowhere is shared by the distance to
    // each window's own edge (to the 4th power: at its edge a window counts for nothing). No line anywhere, the windows' sizes may
    // change from tick to tick. cpres.y bit 32 (DC_SHADOW_CUBE_PICK=0 - as before)
    if ((int(sh.cpres.y + 0.5) & 32) != 0) {
        // two walks over the windows: what is left where none fits, then each one's share as it is met. The two largest shares are looked
        // up, each less the third one's: the third takes the second's place where both weigh nothing, so nothing jumps
        float rest = 1.0, evs = 0.0;
        for (int kk = 0; kk < 4; kk++) {
            if (kk >= tn) break;
            const int tk = clamp(t0 + kk, 0, 47);
            vec3 nk; float zk;
            if (!cubeWinAt(tk, P1, d, maF, nk, zk)) continue;
            const float e = max(abs(nk.x), abs(nk.y));
            if (e >= 1.0) continue;
            valid = true;
            const vec2 ab = cubeWinAxes(tk);
            rest *= smoothstep(0.7, 1.0, e + 6.0 * max(ab.x, ab.y) / max(zk, 1.0) + bandN);   // 3 half axes (UV) = 6 in window units
            const float e1 = (1.0 - e) * (1.0 - e); evs += e1 * e1;
            if (rest < 0.01) break;
        }
        if (!valid) return 0.0;
        const float kev = rest > 0.01 ? rest / max(evs, 1e-20) : 0.0;
        float wA = 0.0, wB = 0.0, wC = 0.0, zA = 0.0, zB = 0.0; int tA = -1, tB = -1; vec3 nA = vec3(0.0), nB = vec3(0.0); rest = 1.0;
        for (int kk = 0; kk < 4; kk++) {
            if (kk >= tn || (rest < 0.01 && kev <= 0.0)) break;
            const int tk = clamp(t0 + kk, 0, 47);
            vec3 nk; float zk;
            if (!cubeWinAt(tk, P1, d, maF, nk, zk)) continue;
            const float e = max(abs(nk.x), abs(nk.y));
            if (e >= 1.0) continue;
            const vec2 ab = cubeWinAxes(tk);
            const float s = smoothstep(0.7, 1.0, e + 6.0 * max(ab.x, ab.y) / max(zk, 1.0) + bandN), e1 = (1.0 - e) * (1.0 - e);
            const float w = rest * (1.0 - s) + kev * e1 * e1;
            rest *= s;
            if (w > wA) { wC = wB; wB = wA; tB = tA; nB = nA; zB = zA; wA = w; tA = tk; nA = nk; zA = zk; }
            else if (w > wB) { wC = wB; wB = w; tB = tk; nB = nk; zB = zk; }
            else wC = max(wC, w);
        }
        if (tA < 0) return 0.0;
        const float ocA = cubeOccIn(idx, tA, nA, zA, biasK, nlv, Rt, lmax, fill);
        const float mB = max(wB - max(wC, 0.03), 0.0) / max(wA + wB - 2.0 * max(wC, 0.03), 1e-4);   // a share under 3 % is not worth a lookup
        return mB > 0.0 ? mix(ocA, cubeOccIn(idx, tB, nB, zB, biasK, nlv, Rt, lmax, fill), min(mB, 0.5)) : ocA;
    }
    int t = -1, t2 = -1, tL = -1;
    vec3 nT = vec3(0.0), n2 = vec3(0.0), nL = vec3(0.0);
    float zT = 0.0, z2 = 0.0, zL = 0.0, need = 0.0;
    for (int kk = 0; kk < 4; kk++) {
        if (kk >= tn) break;
        const int tk = clamp(t0 + kk, 0, 47);
        vec3 nk; float zk;
        if (!cubeWinAt(tk, P1, d, maF, nk, zk)) continue;
        const float e = max(abs(nk.x), abs(nk.y));
        if (e > 1.0) continue;
        tL = tk; nL = nk; zL = zk;
        if (t < 0) {
            const vec2 ab = cubeWinAxes(tk);
            const float q = e + 6.0 * max(ab.x, ab.y) / max(zk, 1.0) + bandN;   // 3 half axes (UV) = 6 in window units
            if (q <= 1.0) { t = tk; nT = nk; zT = zk; need = q; }
        } else if (t2 < 0) { t2 = tk; n2 = nk; z2 = zk; }
    }
    if (t < 0) {                                                // nowhere fits: the last (largest) window the point is in
        if (tL < 0) return 0.0;
        t = tL; nT = nL; zT = zL; t2 = -1;
    }
    valid = true;
    float occ = cubeOccIn(idx, t, nT, zT, biasK, nlv, Rt, lmax, fill);
    const float w = (t2 >= 0) ? smoothstep(0.7, 1.0, need) : 0.0;
    if (w > 0.01) occ = mix(occ, cubeOccIn(idx, t2, n2, z2, biasK, nlv, Rt, lmax, fill), w);
    return occ;
}
float shadowOccCubeB(int idx, vec3 P, float biasK) {
    const vec4 P1 = vec4(P, 1.0);
    const int li = clamp(idx, 0, 7);
    const vec3 d = vec3(dot(sh.cC[li * 3], P1), dot(sh.cC[li * 3 + 1], P1), dot(sh.cC[li * 3 + 2], P1));
    const vec3 ad = abs(d);
    const int a1 = (ad.x >= ad.y && ad.x >= ad.z) ? 0 : (ad.y >= ad.z) ? 1 : 2;   // the face's axis: the largest
    const int f = a1 * 2 + ((d[a1] >= 0.0) ? 0 : 1);
    const int nlv = textureQueryLevels(shadowPF);
    const float Rt = 0.5 * float(textureSize(shadowPF, 0).x);
    const float lmax = clamp(sh.ccfg.y, 0.0, float(nlv - 1));
    const float bandN = 7.0 * exp2(ceil(lmax)) / Rt;           // the samples' band at the window's edge (cubeUV), window units
    const bool fill = (int(sh.cpres.y + 0.5) & 2) != 0;
    bool v1 = false;
    float occ = cubeOccFace(idx, li, f, P1, d, ad[a1], biasK, nlv, Rt, lmax, bandN, fill, v1);
    // ⭐ 21.12.2026 (4) (his "cubes" - after the boxes, a straight line across her shadow 3 m ahead of her in ST10B): THE SEAM OF TWO
    // FACES. A face's map knows the lamp's axes only in its own plane: the 14 m strip's patch along the floor's face is 1.6 m long,
    // seen from the next face (looking along the strip) - a point. Where the point's way from the lamp crosses 45 deg, the shadow
    // went from one face to the other with a step. Now near the seam (the second axis over 0.8 of the first) the shadow of the next
    // face comes in, half and half on the seam itself (so the two sides meet); a face that does not hold the point leaves it to the
    // other. cpres.y bit 16 (DC_SHADOW_CUBE_SEAM=0 - the face of the largest axis alone, as before)
    if ((int(sh.cpres.y + 0.5) & 16) != 0) {
        const int a2 = (a1 == 0) ? ((ad.y >= ad.z) ? 1 : 2) : (a1 == 1) ? ((ad.x >= ad.z) ? 0 : 2) : ((ad.x >= ad.y) ? 0 : 1);
        const float r = ad[a2] / max(ad[a1], 1e-20);
        const float w = 0.5 * smoothstep(0.8, 1.0, r);
        if (w > 0.005) {
            bool v2 = false;
            const float o2 = cubeOccFace(idx, li, a2 * 2 + ((d[a2] >= 0.0) ? 0 : 1), P1, d, ad[a2], biasK, nlv, Rt, lmax, bandN, fill, v2);
            if (v2) occ = v1 ? mix(occ, o2, w) : o2;
        }
    }
    return occ;
}
#endif
// 29.11.2026: доля заслонённого света лампы слота idx - по кубической карте (ccfg.x) или по подогнанной, как было
float shadowOcc(int idx, vec3 P, float biasK) {
    if (sh.ccfg.x > 0.5)                                        // 21.12.2026: windows by the half-shadow's reach, blended (cpres.y bit 1)
        return (DC_F_SHLEAN || (int(sh.cpres.y + 0.5) & 1) != 0) ? shadowOccCubeB(idx, P, biasK) : shadowOccCube(idx, P, biasK);   // 22.12: lean - always
    return DC_F_SHLEAN ? 0.0 : shadowOccPF(idx, P, biasK);     // 15.12 ночь: DC_F_SHLEAN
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
// 22.12.2026: счёт тот же, но в коде один раз (sampleTexel выше): два вида края (между рядами и между столбцами) - один цикл в повёрнутых
// осях, две стороны пролёта и три проверки его конца - циклы. Было 58 тысяч инструкций из 163, стало около двух. Полоса идёт
// только конвейером 11 (gpu_vk_raster.cpp dcvk_push_tri) - в проходах отражения, свечения и глубины этого кода нет вовсе.
#if !defined(DC_FX_PASS) && !defined(DC_ZPRE)
#define DC_UIBAR_CODE
#endif
#ifdef DC_UIBAR_CODE
ivec4 g_uxRc = ivec4(0);                    // окно квада: вне него - прозрачно
ivec3 g_uxPg = ivec3(0);                    // страница, CLUT x, CLUT y
uint uxRaw(ivec2 p) {
    if (p.x < g_uxRc.x || p.y < g_uxRc.y || p.x >= g_uxRc.z || p.y >= g_uxRc.w) return 0u;
    return sampleTexel(p.x, p.y, g_uxPg.x, g_uxPg.y, g_uxPg.z);
}
float uxLum(uint t) { return float(t & 31u) + float((t >> 5) & 31u) + float((t >> 10) & 31u); }
uint uxT(ivec2 p) {
    const uint t = uxRaw(p);
    if (t == 0u || g_uxMode != 2) return t;
    uint a = 0u, b = 0u;                    // тексель сверху и тексель снизу
    for (int i = 0; i < 2; i++) { a = b; b = uxRaw(ivec2(p.x, p.y + 2 * i - 1)); }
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
bool uxE(ivec2 p, ivec2 q) {               // край между двумя соседними текселями
    uint a = 0u, b = 0u;
    for (int i = 0; i < 2; i++) { a = b; b = uxT(i == 0 ? p : q); }
    return uxNe(a, b);
}
ivec2 uxR(int ax, int s, int l) { return ax == 0 ? ivec2(s, l) : ivec2(l, s); }   // место вдоль края s, поперёк l: 0 - край между рядами, 1 - между столбцами
float uxLine(float h0, float h1, float t) {     // сдвиг края по пролёту (t 0..1): от середины ступенек к середине пролёта
    if (h0 * h1 > 0.0) return 0.0;               // бугор - как есть
    return h0 * max(0.0, 1.0 - 2.0 * t) + h1 * max(0.0, 2.0 * t - 1.0);
}
const int UX_RUN = 16;
vec4 uiMlaa(vec2 uv, vec2 w) {
    const ivec2 t = ivec2(int(floor(uv.x)), int(floor(uv.y)));
    const vec4 own = uxP(uxT(t));
    float cB = 0.0;                                             // доля соседа: больший из двух краёв (при равных - между рядами)
    vec4 nB = own;
    for (int ax = 0; ax < 2; ax++) {
        const int s = ax == 0 ? t.x : t.y, l0 = ax == 0 ? t.y : t.x;
        const float fs = ax == 0 ? uv.x : uv.y, fl = ax == 0 ? uv.y : uv.x, wl = ax == 0 ? w.y : w.x;
        const int l = (fl - float(l0)) < 0.5 ? l0 : l0 + 1;     // граница, ближняя к точке: между l-1 и l
        if (!uxE(uxR(ax, s, l - 1), uxR(ax, s, l))) continue;
        int e0 = s, e1 = s + 1;                                 // концы пролёта и ступеньки на них: -0.5 назад, +0.5 вперёд, 0 - нет её или это угол
        float h0 = 0.0, h1 = 0.0;
        for (int sd = 0; sd < 2; sd++) {
            int e = s + sd;
            bool on = true;
            for (int k = 0; k <= UX_RUN; k++) {
                const int c = sd == 0 ? e - 1 : e;
                on = uxE(uxR(ax, c, l - 1), uxR(ax, c, l));
                if (!on || k == UX_RUN) break;
                e += 2 * sd - 1;
            }
            float h = 0.0;
            if (!on) {
                bool up = false;
                for (int j = 0; j < 3; j++) {                   // поперечный край у конца: в ряду l-1, в ряду l, и длиннее ли он текселя
                    const int q = j == 0 ? l - 1 : j == 1 ? l : up ? l - 2 : l + 1;
                    const bool x = uxE(uxR(ax, e - 1, q), uxR(ax, e, q));
                    if (j == 0) up = x;
                    else if (j == 1) { if (x == up) break; }
                    else if (!x) h = up ? -0.5 : 0.5;
                }
            }
            if (sd == 0) { e0 = e; h0 = h; } else { e1 = e; h1 = h; }
        }
        const float ln = float(l) + uxLine(h0, h1, (fs - float(e0)) / float(e1 - e0));
        const float c = clamp((l0 == l ? ln - fl : fl - ln) / wl + 0.5, 0.0, 1.0);
        if (c > cB) { cB = c; nB = uxP(uxT(uxR(ax, s, l0 == l ? l - 1 : l))); }
    }
    return mix(own, nB, cB);
}
#endif

// ===== РАЗБОР ТЕКСЕЛЯ (09.10.2026: вынесен из main в texelPath) ===================================================
// Цвет текселя × цвет вершины (rgb8), «альбедо» для света (alb8) и «смешивается ли точка» (blend_this). false — точка
// прозрачна или не этого прохода (прежде здесь был discard). Входы — через g_uv / g_col / g_ruv: в варианте DC_SAMPLE_LOOP
// они взяты в точке выборки, в прочих — как пришли. Текст разбора — прежний.
const ivec2 WIRE_NB[8] = ivec2[8](ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1), ivec2(-1, -1), ivec2(1, 1), ivec2(-1, 1), ivec2(1, -1));
bool texelPath(const int flags, const int pass_blend, out vec3 rgb8, out vec3 alb8, out bool blend_this) {
    rgb8 = vec3(0.0);
    alb8 = vec3(0.0);          // 25.09: «альбедо» для вспышки — цвет текселя (или вершины у нетекстурированных)
    blend_this = false;
    bool texel_blend = false;

    if (DC_F_UIB != 2 && (flags & F_DITHER) != 0) {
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
        const bool zn = dmap ? (dw == 1u) : ((flags & (F_DLATT | F_SUBST)) != 0 && dzone(u, v, texel, iy, iz, v_info.x));   // 22.12.2026: один вызов на оба вида
        vec3 t8;
        if ((flags & F_DLATT) != 0) {
            // PURE CHECKER (14.09.2026 evening, final): a fine dither grille whose
            // "low-res underlay" is drawn both as colour and as extra holes. Inside
            // the checker zone draw ONE native-phase checker in the cell colour
            // (punched parity see-through, the other parity filled whatever the
            // texel), outside it (frame) the texture as drawn.
            int ph = ((flags & F_DPH) != 0) ? 1 : 0;
            if (zn) {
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
            if (zn) {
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
            int no = 0; vec3 acc = vec3(0.0); float cnt = 0.0; uint pv = 0u;   // 22.12.2026: соседи по одному в цикле, парами через центр
            for (int i = 0; i < 8; i++) {
                const uint q = sampleWin(u + WIRE_NB[i].x, v + WIRE_NB[i].y, iy, iz, v_info.x);
                if (q != 0u) no++;
                if ((i & 1) != 0 && pv != 0u && q != 0u) { acc += t5to8(pv) + t5to8(q); cnt += 2.0; }
                pv = q;
            }
            if (texel != 0u) {
                if (no == 0) return false;
                t8 = t5to8(texel);
                texel_blend = (texel & 0x8000u) != 0u;
            } else {
                if (cnt == 0.0) return false;
                t8 = acc / cnt;
                texel_blend = false;
            }
        }
        rgb8 = min(t8 * g_col / 128.0, vec3(255.0));
        alb8 = t8;
    } else if (DC_F_UIB != 2 && (flags & F_TWIN) != 0) {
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
                if (rtx == 0u && (int(pc.params.w + 0.5) & P_HDEDGE) != 0) {   // 13.12.2026 (#38): the pack's edge past the game's texels
                    const int ru = int(ruv.x), rv = int(ruv.y);
                    const ivec2 nb[8] = ivec2[8](ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1),
                                                 ivec2(-1, -1), ivec2(1, -1), ivec2(-1, 1), ivec2(1, 1));
                    for (int k = 0; k < 8 && rtx == 0u; k++) rtx = sampleWin(ru + nb[k].x, rv + nb[k].y, iy, iz, v_info.x);
                }
                texel_blend = (rtx & 0x8000u) != 0u;
                t8 = rc.rgb * 255.0;
                hifont_done = true;   // дальше — как у готового текселя
            }
        } else
        if (DC_F_UIB != 2 && (flags & F_HIFONT) != 0) {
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
        if (DC_F_UIB != 2 && !hifont_done && pc.prevMap.z > 0.5 && ((v_info.x >> 7) & 3) == 2) {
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
        }
#ifdef DC_UIBAR_CODE
        else if (DC_F_UIB == 2 || (DC_F_UIB == 1 && (flags & F_UIEDGE) != 0)) {
            // 05.11.2026: полоса быстрых слотов - края по MLAA (uiMlaa выше); окно квада, переход - в точку экрана
            const ivec2 o = ivec2(floor(v_uvp + 0.5));
            const ivec4 rc = ivec4(o.x, o.y, o.x + ((flags >> 14) & 63) + 1, o.y + ((iy >> 15) & 63) + 1);
            const vec2 w = max(abs(g_dUx) + abs(g_dUy), vec2(1e-3));
            g_uxMode = (iz >> 20) & 3;                // 05.11 вечер: тёмное - прозрачность (uxT)
            g_uxRc = rc; g_uxPg = ivec3(v_info.x, iy & 0x3FF, iz & 0x3FF);
            const vec4 xc = uiMlaa(g_uv, w);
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
        }
#endif
        else if (tex_filter) {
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

// ===== WATER (29.12.2026; gpu.c dc_water_on - his words are there) =====
// Its picture is a net of light lines round dark cells. The net is taken for the waves: how bright it is - how high the water stands. A quadratic spline over 3 x 3 texels makes the slope run on from texel to texel, so what shines on the
// waves has no squares; the picture closes on 64 texels, its neighbours over the edge are those of the other side.
bool waterHere(const int flags) {
    return ((v_info.x >> 18) & 1) != 0 && ((v_info.x >> 7) & 3) != 2 && (flags & F_TEXTURED) != 0 && (flags & (F_SUBST | F_DITHER | F_TWIN | F_FLAT2D)) == 0;
}
vec3 waterH(const vec2 uv) {                                         // x - how high, 0..1; y, z - how it grows along u and v, a texel
    const vec2 c = floor(uv), f = uv - c - 0.5;
    const vec3 wx = vec3(0.5 * (0.5 - f.x) * (0.5 - f.x), 0.75 - f.x * f.x, 0.5 * (0.5 + f.x) * (0.5 + f.x)), dx = vec3(f.x - 0.5, -2.0 * f.x, f.x + 0.5);
    const vec3 wy = vec3(0.5 * (0.5 - f.y) * (0.5 - f.y), 0.75 - f.y * f.y, 0.5 * (0.5 + f.y) * (0.5 + f.y)), dy = vec3(f.y - 0.5, -2.0 * f.y, f.y + 0.5);
    const ivec2 t = ivec2(c); vec3 o = vec3(0.0);
    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
        const ivec2 q = (t & ~63) | ((t + ivec2(i - 1, j - 1)) & 63);
        const float l = dot(t5to8(sampleWin(q.x, q.y, v_info.y, v_info.z, v_info.x)), vec3(0.299, 0.587, 0.114)) / 255.0;
        o += l * vec3(wx[i] * wy[j], dx[i] * wy[j], wx[i] * dy[j]);
    }
    return o;
}
const float WATER_SLOPE = 3.2;                                       // the slope of the waves: a step of 0.05 between two texels - some 9 degrees
vec3 waterN(const vec3 toP, const vec3 n0, const vec3 h, const vec3 dVx, const vec3 dVy, const vec2 dUx, const vec2 dUy) {      // toP - from the eye to the point
    const vec3 c2 = cross(dVy, n0), c1 = cross(n0, dVx), T = c2 * dUx.x + c1 * dUy.x, B = c2 * dUx.y + c1 * dUy.y;
    const float tb = max(dot(T, T), dot(B, B)), fp = max(length(dUx), length(dUy));                                             // a pixel over more than two texels sees the waves as an even plane
    if (!(tb > 1e-24)) return n0;
    const vec3 n = normalize(n0 - (T * h.y + B * h.z) * (WATER_SLOPE * sh.vcfg.z * clamp(1.5 - 0.5 * fp, 0.0, 1.0) * inversesqrt(tb)));
    return dot(n, normalize(-toP)) > 0.05 ? n : n0;
}
// 30.12.2026, his words: "make the water less blue ... not the faded grey it was, but not as bright and contrasting as now": sh.vcfg.y - from the colour of its picture (0) to the blue of 29.12 (1), sh.vcfg.z - the same for its waves
vec3 waterC(const vec3 a, const float h) {                           // its colour: deep between the waves, lighter on them; as bright on the whole as the picture is
    const float l = max(dot(a, vec3(0.299, 0.587, 0.114)), 1.0), w = smoothstep(0.17, 0.42, h);
    return l * mix(1.0, mix(0.72, 1.25, w), sh.vcfg.z) * mix(a / l, mix(vec3(0.20, 0.82, 2.10), vec3(0.58, 1.10, 1.62), w), sh.vcfg.y);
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
#ifdef DC_RTSH
    if (DC_F_RT) g_iw = vec3(gl_FragCoord.w, dFdx(gl_FragCoord.w), dFdy(gl_FragCoord.w));
#endif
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
    vec3 v_vpt = ((v_info.w & F_HUDW) != 0 || isSky(v_info.w)) ? vec3(0.0) : shadowViewPoint();   /* кадр B возвращает её в своё пространство; 06.12: шкала здоровья (F_HUDW) - без света мира */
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
    // 22.12.2026 (p19): and a polygon of the light map that the bake smooths (dc_raster.vert smoothVertex; it carries no F_SMOOTHN: its bits hold the number)
    if ((((flags & F_SMOOTHN) != 0 && (flags & (F_DLATT | F_SUBST | F_UIEDGE)) == 0) || (v_lmid != 0u && v_lmid < 61440u)) && dot(v_cn, v_cn) > 0.25) {
        const vec3 sn = normalize(v_cn);
        v_nrm = (dot(sn, v_nrm) < 0.0) ? -sn : sn;
    }

    // Wireframe overlay (DC_WIREFRAME): flat green edges over the finished
    // image. Everything below is skipped - no texturing, no discards - so an
    // edge always shows, including the polygons that texture out to nothing.
    if (DC_F_WIRE == 1 || (DC_F_WIRE == 0 && (int(pc.params.w + 0.5) & 32) != 0)) {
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
        int sc = sh.scnc.z > 0.5 ? 1 : int(max(pc.params.z, 1.0));
        ivec2 g = ivec2(gl_FragCoord.xy) / sc;
        float thr = (float(bayer4[(g.y & 3) * 4 + (g.x & 3)]) + 0.5) / 16.0;
        // 24.12.2026: DLSS adds the frames up - other holes every frame, an even see-through instead of a grid. 28.12.2026 (the bot, ST611): the 4 x 4 grid moved on by the golden ratio has frames in which every second point across and down
        // is hers, the very points the ambient occlusion is counted at: once in five frames its dark patch lay on the whole of her. The interleaved gradient noise (J. Jimenez, SIGGRAPH 2014) has the same share of holes on any such lattice
        if (sh.scnc.z > 0.5) thr = fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715))) + sh.scnc.z * 0.61803399);
        if (pc.params.y <= thr) discard;
    }

    // DC_DBG_PRIM: 1 = mosaic per prim identity; 2 = characters green / world
    // black; 3 = per-primitive colour, actor only; 4 = like 2 but the REAL
    // texture path runs first, so every discard the normal renderer performs
    // (transparent texel, bilinear coverage) shows up as a hole in the green
    // silhouette. Mode 2 answers "did the polygon rasterize", mode 4 answers
    // "did the polygon SURVIVE texturing" — the difference is the texture-side
    // dropout that grows as polygons minify with distance.
    const int dbg = DC_F_DBG ? (int(pc.params.w + 0.5) >> 2) & 7 : 0;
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
#ifdef DC_RTGB
    {
        const bool chrG = (flags & (F_ACTOR | F_CHAR)) != 0;
        uint bits = (v_vpt.z > 1.0) ? 1u : 0u;
        if (chrG) bits |= 2u;
        if ((flags & F_ACTOR) != 0) bits |= 4u;
        bits |= uint(clamp(texMat(flags, v_info.x), 0, 7)) << 3;
        vec3 nG = v_nrm;
        const float idG = unpackHalf2x16((v_lmid < 8192u ? v_lmid : 0u) + 1024u).x, mvG = 4.0 * float(v_lmn);
        out_f = vec4(0.0, 0.0, idG, -1.0 - mvG);
        if (chrG && (bits & 1u) != 0u) {
            float hG = 0.0;
            if (dot(v_cn, v_cn) > 1e-6) {                                   // its smooth normal, as rlChrLit gets it below
                const float cnL = length(v_cn);
                nG = v_cn / cnL;
                const vec3 D = v_hw - vec3(dot(vec3(v_hm0.x, v_hm1.x, v_hm1.y), v_hp), dot(vec3(v_hm1.x, v_hm0.y, v_hm1.z), v_hp), dot(vec3(v_hm1.y, v_hm1.z, v_hm0.z), v_hp));
                hG = clamp(dot(D, nG), 0.0, 150.0);
                if (cnL <= 0.5) nG = normalize(mix(dot(v_nrm, v_cn) < 0.0 ? -v_nrm : v_nrm, nG, smoothstep(0.0, 0.5, cnL)));
            }
            out_f = vec4(v_fill.rgb, hG);
        } else if ((bits & 1u) != 0u && waterHere(flags)) {              // 29.12.2026: what water shows breaks on its waves
            const vec3 dW = waterN(v_vpt - eyeV, v_nrm, waterH(texelUV()), dVx, dVy, dUx, dUy) - v_nrm;
            if (dot(dW, dW) > 1e-6) {
                vec3 n = normalize(rlR(v_nrm + dW)); n /= abs(n.x) + abs(n.y) + abs(n.z);
                out_f = vec4(n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0), idG, -2.0 - mvG);
            }
        } else if ((bits & 1u) != 0u && ((bits >> 3) & 7u) == 2u && (flags & F_TEXTURED) != 0 && (flags & (F_SUBST | F_DITHER | F_TWIN)) == 0 && sh.mrg.y > 0.0) {
            // a metal of the room: the relief of its texture (the same as its highlights have) for what it shows (dc_rt_up.comp). Up to three steps of the game's 32 (a
            // hair line, the noise of a painted wall) - not a relief; where a pixel covers more than a texel the relief goes
            vec3 mG = v_nrm; float shG = 1.0, roG = 0.0;
            metalRelief(alb8, v_vpt - eyeV, v_nrm, dVx, dVy, dUx, dUy, dRx, dRy, mG, shG, roG);
            const vec3 dG = mG - v_nrm;
            const float lG = length(dG), fpG = max(length(dUx), length(dUy)), kG = max(lG - 0.16, 0.0) / max(lG, 1e-4) * clamp(1.6 - fpG, 0.0, 1.0);
            if (kG > 0.0) {
                vec3 n = normalize(rlR(v_nrm + dG * kG)); n /= abs(n.x) + abs(n.y) + abs(n.z);
                out_f = vec4(n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0), idG, -2.0 - mvG);
            }
        }
        out_g = uvec2(bits != 0u && gl_FragCoord.w > 0.0 ? floatBitsToUint(1.0 / gl_FragCoord.w) : 0u, rtOct(normalize(rlR(nG))) | (bits << 24));
        if ((bits & 1u) == 0u) out_g = uvec2(0u);
        return;
    }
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
    if (DC_F_UIB == 2 || (DC_F_UIB == 1 && pass_blend == 2 && (flags & F_UIEDGE) != 0)) {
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
    if (DC_F_DBG && ((int(pc.params.w + 0.5) >> 2) & 7) == 4 && (flags & F_TWIN) == 0) {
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
        const bool charP = (DC_F_CHR && (flags & (F_ACTOR | F_CHAR)) != 0);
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
            if (sh.rtc.w > 0.5 && !glowTex) out_color = vec4(0.0);         // 23.12.2026: the bodies are shown by the rays (dc_rt_refl.comp), here they only cover the lamps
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
    const bool metalHere = !blend_this && v_vpt.z > 1.0 && (!DC_F_CHR || (flags & (F_ACTOR | F_CHAR)) == 0) && (flags & F_TEXTURED) != 0 &&
        (flags & (F_SUBST | F_DITHER | F_TWIN)) == 0 && texMat(flags, v_info.x) == 2 &&
        (sh.mrg.x > 0.0 || sh.mrg.y > 0.0 || sh.mrg.z > 0.0 || sh.mrg.w > 0.0);
    if (DC_F_MATER && metalHere) metalRelief(alb8, v_vpt - eyeV, v_nrm, dVx, dVy, dUx, dUy, dRx, dRy, mN, mShine, mRough);
    // 29.12.2026: water - its colour before any light, its waves for all that shines on it
    const bool water = DC_F_MATER && v_vpt.z > 1.0 && (!DC_F_CHR || (flags & (F_ACTOR | F_CHAR)) == 0) && waterHere(flags);
    if (water) {
        const vec3 wh = waterH(texelUV()), wc = waterC(alb8, wh.x);
        rgb8 = min(rgb8 * wc / max(alb8, vec3(1.0)), vec3(255.0)); alb8 = min(wc, vec3(255.0));
        mN = waterN(v_vpt - eyeV, v_nrm, wh, dVx, dVy, dUx, dUy);
    }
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
    bool rlIn = false;                    // 14.12.2026: полигон карты (любой стороной) - как rel студии: там свечение текстур
    // 20.12.2026 (evening; the player: "there are scenes where I picked the very polygons the emissive must glow on ... and you
    // applied it to everything ... to the whole texture, without the selection I made"; "if there already was an emissive, an
    // already glowing material, you just replace it with my parameters ... if not, you leave the emissive as it is"):
    // emRow - the row of parameters (the last of lmPoly); texel 7: x - the areas, y - the first row of the masks of the picked
    // polygons (0 - none; a texel per polygon number, 1024 in a row; 16 bits in each of its 4 numbers, bit k - area k does not
    // glow on the polygon), z - the game's glowing textures under his areas take his parameters, w - a soft edge at the
    // fragment's own point (gpu_vk_raster.cpp rl_em_row, rl_em_off_build).
    // emRepl - a polygon of a glowing texture of the game's list (bit 23 of the page: the painted light, outside the map) that
    // one of his areas glows on (its texture; the polygon among the area's picked ones, or the area has none picked): lit as a
    // polygon of the map with that area's glow instead of the game's paint. The other glowing polygons keep the game's paint
    // The cost: texel 7 is read here only for a polygon of a glowing texture (few), for the others where it was read before (on
    // a polygon of the map, below); the polygon's mask - only when an area has the fragment's texture (emN < 0 - not read yet)
    int emN = -1, emRow = 0, emMaskRow = 0;
    bool emSmooth = false, emRepl = false, emMkGot = false;
    vec4 emMk = vec4(0.0);
    if (DC_F_LIGHTS && DC_F_RELIT && sh.lmb.y != 0u && sh.lmc.x > 0.5 && v_lmid > 0u && v_lmid < 61440u && (flags & F_TEXTURED) != 0 &&
        ((v_info.x >> 23) & 1) != 0) {
        emRow = textureSize(lmPoly, 0).y - 1;
        const vec4 em7 = rlRow(7, emRow);
        emN = int(em7.x + 0.5);
        emMaskRow = int(em7.y + 0.5);
        emSmooth = em7.w > 0.5;
        if (emN > 0 && em7.z > 0.5) {
            const int emTp = v_info.x & 0x19F;
            const int emCl = ((v_info.z & 0x1FF) << 6) | ((v_info.y & 0x3FF) >> 4);
            for (int i = 0; i < 64; i++) {
                if (i >= emN) break;
                const vec4 emK = rlRow(520 + i * 3, emRow);
                if (int(emK.x + 0.5) != emTp || (emK.y >= 0.0 && int(emK.y + 0.5) != emCl)) continue;
                if (emMaskRow > 0) {
                    if (!emMkGot) { emMk = texelFetch(lmPoly, ivec2(int(v_lmid & 1023u), emMaskRow + int(v_lmid >> 10u)), 0); emMkGot = true; }
                    if (((int(emMk[i >> 4] + 0.5) >> (i & 15)) & 1) != 0) continue;
                }
                emRepl = true;
                break;
            }
        }
    }
    // 26.12.2026 (his ST10E: "where the chain-link is put in, it is not lit: a very sharp step between the lit piece of the mesh and the unlit one"): a grate drawn in place of a dithered one kept the game's paint. It takes
    // the light of its polygon like any other. Its upper bits hold the chain-link itself (the scale, the place in the page), not the marks they are elsewhere; the mark of a glow stands only where the page has no window of it.
    // Bit 2048 of lmdp[1].w; DC_ROOM_RELIGHT_GRATES=0 - the game's paint, as before
    const bool grate = (flags & F_DITHER) != 0 && (int(sh.lmdp[1].w + 0.5) & 2048) != 0;
    if (DC_F_LIGHTS && DC_F_RELIT && sh.lmb.y != 0u && sh.lmc.x > 0.5 && v_lmid > 0u && v_vpt.z > 1.0 && !blend_this && (flags & F_TEXTURED) != 0 &&
        (grate ? (flags & (F_ACTOR | F_CHAR | F_RAW | F_TWIN | F_FLAT2D | F_HIFONT | F_HIFONT2)) == 0 && ((flags & F_SUBST) != 0 || ((v_info.x >> 23) & 1) == 0)
               : (flags & (F_ACTOR | F_CHAR | F_RAW | F_TWIN | F_DITHER | F_SUBST | F_GLASS | F_FLAT2D | F_HIFONT | F_HIFONT2 | F_UIEDGE)) == 0 && (((v_info.x >> 23) & 1) == 0 || emRepl) && texMat(flags, v_info.x) != 7)) {
        const ivec2 tb = ivec2(int(v_lmid & 255u) * 4, int(v_lmid >> 8u));
        const bool vr = DC_F_LMVR && (v_lmst.x & 8u) != 0u;    // 22.12.2026: посчитано в вершинах
        if (vr) { lmGlMask = v_lmst.y; lmSpMask = v_lmst.z; }
        const vec4 t0 = vr ? vec4(0.0, 0.0, 0.0, ((v_lmst.x & 3u) != 0u) ? 1.0 : 0.0) : v_lmid >= 61440u ? vec4(0.0) : texelFetch(lmPoly, tb, 0);   // 65535 - место, которое едет: карты нет
#ifdef DC_RT
        vec3 rfE = vec3(0.0); bool rfTone = false;                          // 23.12.2026: path tracing, Full; rfTone - the tone of its polygon is in that light, else the game's paint goes on it
        if (DC_F_RT && sh.rtc.x > 1.5) { rtTake(false); if (g_rtAt.x >= 0) { const vec4 d = texelFetch(rtD, g_rtAt, 0); if (d.a > 0.5) { rfE = d.rgb; g_rtFull = true; rfTone = d.a > 1.95; g_rtDir = clamp(fract(d.a) / 0.9, 0.0, 1.0);
            if (sh.lmmv_[0].y > 0.0) rfE *= rtLin() ? pow(g_rtDir + (1.0 - g_rtDir) * pow(rlLeftRt(), 2.2), 1.0 / 2.2) : g_rtDir + (1.0 - g_rtDir) * rlLeftRt();      // 29.12.2026: lamps are out by the story: the light no burning lamp gives
            if (rlFillRt() > 0.0) {                                       // 30.12.2026: ... and a little of the ambient (gpu_vk_lampride.inl lr_ubo); the shade of the corners falls on it
                const vec3 am = rlRow(0, textureSize(lmPoly, 0).y - 1).rgb * rlFillRt(), was = rfE;
                rfE = rtLin() ? pow(pow(max(rfE, vec3(0.0)), vec3(2.2)) + pow(am, vec3(2.2)), vec3(1.0 / 2.2)) : rfE + am;
                g_rtDir *= clamp(dot(was, vec3(0.299, 0.587, 0.114)) / max(dot(rfE, vec3(0.299, 0.587, 0.114)), 1e-4), 0.0, 1.0);
            } } } }
#endif
        if (t0.w <= 0.5 && sh.lmdp[2].y > 0.5 && !emRepl) {                 // 20.12.2026: emRepl without a patch - the game's paint
            rlOwn = true;
            const vec3 albO = ((int(sh.lmdp[1].w + 0.5) & 512) != 0) ? alb8 * rlPaintTone(g_col) : alb8;   // 21.12.2026 (6): цвет окраски
#ifdef DC_RT
            if (g_rtFull && (rfTone || sh.lmdp[2].y < 1.6)) rgb8 = mix(rgb8, rtLin() ? rtRoll((rfTone ? alb8 : albO) * rfE, sh.rtc2.z) : min((rfTone ? alb8 : albO) * clamp(rfE, vec3(0.0), vec3(255.0 / 128.0)), vec3(255.0)), sh.lmc.w); else
#endif
            {   const vec4 tn = rlLawTone(v_lmid, g_col); g_rlRuns = v_lmid == 61440u;                  // 26.12.2026: one law of light
                if (sh.lmdp[2].y > 1.5 && tn.a < 0.5) rlOwn = false;     // a puzzle on a screen of the game: what the map does not know stays as painted
                else rgb8 = mix(rgb8, rlObjLit(tn.a < -0.5 ? albO : alb8, v_vpt, v_nrm, tn.a > 0.5 ? min(tn.rgb, vec3(1.0)) : tn.rgb, tn.a > 0.5 ? max(tn.rgb - vec3(1.0), vec3(0.0)) : vec3(0.0)), sh.lmc.w); }       // 11.11 (задача E): те же лампы (rlObjLit выше)
        }
        if (t0.w > 0.5) {
            rlIn = true;
            bool lit;
            vec2 lmAt;
            if (vr) {
                lit = v_lmsd > 0.0;
                lmAt = clamp(v_lmuv, v_lmrc.xy, v_lmrc.zw);
            } else {
                const vec4 t3 = texelFetch(lmPoly, tb + ivec2(3, 0), 0);
                // точка и глаз - из вида кадра A в комнату (матрица та же, что у источников света кадра A)
                const vec3 pr = vec3(dot(sh.v2r[0].xyz, v_vpt) + sh.v2r[0].w, dot(sh.v2r[1].xyz, v_vpt) + sh.v2r[1].w,
                                     dot(sh.v2r[2].xyz, v_vpt) + sh.v2r[2].w);
                const vec3 eyeR = vec3(dot(sh.v2r[0].xyz, eyeV) + sh.v2r[0].w, dot(sh.v2r[1].xyz, eyeV) + sh.v2r[1].w,
                                       dot(sh.v2r[2].xyz, eyeV) + sh.v2r[2].w);
                lit = t3.w < 0.0 || dot(t3.xyz, eyeR - pr) > 0.0;
                const vec4 t1 = texelFetch(lmPoly, tb + ivec2(1, 0), 0);
                const vec4 t2 = texelFetch(lmPoly, tb + ivec2(2, 0), 0);
                const vec3 rel = pr - t0.xyz;
                lmAt = vec2(t1.w, t2.w) + clamp(vec2(dot(rel, t1.xyz), dot(rel, t2.xyz)), vec2(0.0), vec2(t0.w, abs(t3.w)));
            }
#ifdef DC_RT
            if (g_rtFull) lit = true;                                       // both sides have a light of their own
#endif
            if (lit) {
                vec3 E = textureLod(lmTex, lmAt / vec2(textureSize(lmTex, 0)), 0.0).rgb;
#ifdef DC_RT
                if (g_rtFull) E = rfTone || (int(sh.lmdp[1].w + 0.5) & 512) == 0 ? rfE : rfE * rlPaintTone(g_col);
                else
#endif
                if ((v_lmst.x >> 8u) != 0u) E = rlCarry(E, v_vpt, texelFetch(lmPoly, tb + ivec2(3, 0), 0).xyz, v_lmst.x >> 8u); else      // 26.12.2026
                if ((v_lmst.x & 32u) != 0u && sh.lmmv_[0].z > 1.5) E = rlOut(E, v_vpt, texelFetch(lmPoly, tb + ivec2(3, 0), 0).xyz); else      // 26.12.2026
                if ((v_lmst.x & 32u) != 0u) E *= rlFollow(v_vpt, texelFetch(lmPoly, tb + ivec2(3, 0), 0).xyz);      // 25.12.2026: it stands, the lamps of the room ride past it
                // 21.12.2026: DC_ROOM_RELIGHT_CHARS_SHMAP_DBG=6 (csh.x 5) - the map's light alone on a grey texture, as the characters'
                const vec3 albM = (sh.csh.x > 4.5 && sh.csh.x < 5.5) ? vec3(128.0) : alb8;
#ifdef DC_RT
                if (g_rtFull && rtLin()) rgb8 = mix(rgb8, rtRoll(albM * E, sh.rtc2.z), sh.lmc.w); else
#endif
                rgb8 = mix(rgb8, min(albM * clamp(E, vec3(0.0), vec3(255.0 / 128.0)), vec3(255.0)), sh.lmc.w);
                relit = true;
            } else {
                // 14.12.2026 (новый свет, Full как «My light» студии S125c; игрок: «свет падает сверху, а полигон светится снизу, должен
                // быть в тени»): обратная сторона полигона карты (не двусторонний) - до неё не доходит ни одна лампа карты: ambient
                // запекания × тексель (строка карты под таблицей, тексель 6; w = 0 - DC_LIGHTS_BACK=0, как было: нарисованный свет);
                // луна и светильники - как раньше (relit не ставится): у студии «then the moon and the fixtures ... as before»
                const vec4 rlBack = rlRow(6, textureSize(lmPoly, 0).y - 1);
                if (rlBack.w > 0.5) {
                    rgb8 = mix(rgb8, min(alb8 * clamp(rlBack.rgb * rlLeft(), vec3(0.0), vec3(255.0 / 128.0)), vec3(255.0)), sh.lmc.w);
                }
            }
            // 14.12.2026 (студия S129, EMISSIVE_FORMAT.md): области текстуры, что светятся сами - на полигоне карты (rlIn): + тексель
            // × power, где середина текселя внутри области (мягкий край - soft текселей внутрь, скругление - round). Строка карты:
            // тексель 7 - сколько, с 520 по три: страница и палитра (-1 - 15 бит); u0 v0 u1 v1; round, soft, power (rl_em_row)
            // 20.12.2026: an area with picked polygons ("polys") glows on them alone (emMk above); a soft area's edge - at the
            // fragment's own point of the page (smooth across texels, as the studio's view), a sharp one - at the texel's middle
            if (rlIn && (!vr || (v_lmst.x & 16u) != 0u)) {
                if (emN < 0) {
                    emRow = textureSize(lmPoly, 0).y - 1;
                    const vec4 em7 = rlRow(7, emRow);
                    emN = int(em7.x + 0.5);
                    emMaskRow = int(em7.y + 0.5);
                    emSmooth = em7.w > 0.5;
                }
                if (emN > 0) {
                    const int emTp = v_info.x & 0x19F;
                    const int emCl = ((v_info.z & 0x1FF) << 6) | ((v_info.y & 0x3FF) >> 4);
                    const vec2 emPs = texelUV(), emPc = floor(emPs) + 0.5;
                    float emE = 0.0;
                    for (int i = 0; i < 64; i++) {
                        if (i >= emN) break;
                        const vec4 emK = rlRow(520 + i * 3, emRow);
                        if (int(emK.x + 0.5) != emTp || (emK.y >= 0.0 && int(emK.y + 0.5) != emCl)) continue;
                        if (emMaskRow > 0) {
                            if (!emMkGot) { emMk = texelFetch(lmPoly, ivec2(int(v_lmid & 1023u), emMaskRow + int(v_lmid >> 10u)), 0); emMkGot = true; }
                            if (((int(emMk[i >> 4] + 0.5) >> (i & 15)) & 1) != 0) continue;
                        }
                        const vec4 emR = rlRow(521 + i * 3, emRow), emQ = rlRow(522 + i * 3, emRow);
                        const vec2 emP = (emSmooth && emQ.y > 0.0) ? emPs : emPc;
                        const vec2 emH = max((emR.zw - emR.xy) * 0.5, vec2(0.0));
                        const float emRd = clamp(emQ.x, 0.0, 1.0) * min(emH.x, emH.y);
                        const vec2 emD = abs(emP - (emR.xy + emR.zw) * 0.5) - (emH - emRd);
                        const float emSd = length(max(emD, vec2(0.0))) + min(max(emD.x, emD.y), 0.0) - emRd;
                        const float emC = emQ.y > 0.0 ? smoothstep(0.0, 1.0, clamp(-emSd / emQ.y, 0.0, 1.0)) : (emSd <= 0.0 ? 1.0 : 0.0);
                        emE = max(emE, emC * emQ.z);
                    }
                    if (emE > 0.0) rgb8 = min(rgb8 + alb8 * (emE * sh.lmc.w), vec3(255.0));
#ifdef DC_RT
                    g_rtOwn = clamp(emE * sh.lmc.w, 0.0, 1.0);
#endif
                }
            }
        }
    }
    // 19.12.2026 (studio S171, the player's "both"): A GLOWING TEXTURE GLOWS BY ITSELF in Full with a room map, as in the studio's
    // view. A polygon of a glowing texture of the game's list (bit 23 of the page, as glowSelf below; rlIn above does not take
    // it) is not darker than its own texel - as an emissive of power 1: the larger of the painted colour and the texel, not
    // their sum, so nothing is overexposed; the emissive areas are not added on it (rlIn), so nothing glows twice. The same
    // exclusions as rlIn; no map of the polygon is needed. Original and Characters (no relight map) - as before. P_GLOWSELF
    if (DC_F_LIGHTS && DC_F_RELIT && (int(pc.params.w + 0.5) & P_GLOWSELF) != 0 && sh.lmb.y != 0u && sh.lmc.x > 0.5 && v_vpt.z > 1.0 &&
        !blend_this && (flags & F_TEXTURED) != 0 && ((v_info.x >> 23) & 1) != 0 &&
        (flags & (F_ACTOR | F_CHAR | F_RAW | F_TWIN | F_DITHER | F_SUBST | F_GLASS | F_FLAT2D | F_HIFONT | F_HIFONT2 | F_UIEDGE)) == 0 &&
        // 19.12.2026 (2, 3): only a room polygon of a glowing library texture the game does not animate (F_GLOWOK; measured: ST103
        // red 255,100,100 <-> 204,80,80, ST10F grey 65 <-> 81, ST108 dim red 20 <-> 30; ST10F railings share a one-colour window
        // of the list), and not paint of pure black (the game's "off")
        (flags & (F_SUBST | F_DLATT)) == 0 && (flags & F_GLOWOK) != 0 && max(g_col.r, max(g_col.g, g_col.b)) >= 0.5 &&
        !rlIn) {                                                            // 20.12.2026: not where his area replaced the game's glow
        rgb8 = mix(rgb8, max(rgb8, alb8), sh.lmc.w);
    }
    // 10.11.2026 ночь: персонажи - свет тех же ламп по гладкой нормали (rlChrLit выше); нетекстурные и «как есть» - свет игры
    // 24.12.2026: in Characters too (DC_F_CHRL above), with no map of the room; also in a frame without a shot, whose pipelines have DC_F_LIGHTS off
    if ((DC_F_CHRL ? sh.chp[1].x > 0.5 : (DC_F_LIGHTS && DC_F_RELIT && sh.lmb.y != 0u && sh.lmc.x > 0.5 && sh.lmdp[1].x > 0.5)) && v_vpt.z > 1.0 && !blend_this && (DC_F_CHR && (flags & (F_ACTOR | F_CHAR)) != 0) &&
        (flags & F_TEXTURED) != 0 && (flags & (F_RAW | F_SUBST | F_FLAT2D)) == 0 &&
        dot(v_cn, v_cn) > (((int(rlPar(1).w + 0.5) & 1024) != 0) ? 1e-6 : 0.25)) {
        vec3 cnN = normalize(v_cn);
        const float cnL = length(v_cn);                                 // 23.12.2026: short between corners that look apart - toward the face's own
        if (cnL <= 0.5) cnN = normalize(mix(dot(v_nrm, v_cn) < 0.0 ? -v_nrm : v_nrm, cnN, smoothstep(0.0, 0.5, cnL)));
#ifdef DC_RTSH
        if (DC_F_RT && sh.rtc.y > 0.5) rtTake(true);
#endif
        rgb8 = mix(rgb8, rlChrLit(alb8, (flags & F_ACTOR) != 0, v_vpt, eyeV, cnN), DC_F_CHRL ? sh.chp[3].x : sh.lmc.w);
        rlOwn = true;
    }
    // 29.12.2026, evening (his slot 20, ST600): LAMPS OUT BY THE STORY IN CHARACTERS - the paint of the room goes down by the share of the light that is out (gpu_vk_lampride.inl lr_ubo). Not what glows by itself: a lamp's glass, a screen, what adds its colour,
    // what the game draws without shading; not the bodies
    if (sh.lmmv_[0].z > 2.5 && v_vpt.z > 1.0 && !rlOwn && !relit && (flags & (F_ACTOR | F_CHAR | F_RAW | F_HIFONT | F_HIFONT2 | F_FLAT2D | F_UIEDGE | F_HUDW | F_GLASS)) == 0 && !isSky(flags) &&
        (!blend_this || ((v_info.x >> 5) & 3) == 0) && ((flags & F_TEXTURED) == 0 || (flags & F_SUBST) != 0 || ((v_info.x >> 23) & 1) == 0) && texMat(flags, v_info.x) != 7) rgb8 *= 1.0 - sh.lmmv_[0].x;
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
        int dbg = DC_F_SHLEAN ? 0 : int(sh.cfg.w + 0.5);   // 15.12.2026 ночь: без отладочных видов (DC_F_SHLEAN)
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
                bool actor = (DC_F_CHR && (flags & (F_ACTOR | F_CHAR)) != 0);
                float shade = 1.0;
                if (!actor || sh.cfg2.x > 0.5) {
                    float bk = actor ? sh.cfg2.y : 1.0;
                    int mL = (sh.mdir.w > -0.5) ? int(sh.mdir.w + 0.5) : -1;
                    const float mGate = (mL >= 0) ? moonGate(vpt) : 1.0;   // 20.12.2026 (2): луна - его направленный: только где он светит
                    if (sh.spf.x > 0.5) {
                        // 27.09 (2): ДОЛЯ СВЕТА. Тень лампы отнимает только то, что эта лампа сюда приносит. Свет в точке —
                        // общий свет комнаты (spf.y) + лампы рядом (со своей тенью и без неё): тень одной лампы из нескольких
                        // светлее, где заслонены все — темнее всего. Прежде тени умножались, и каждая была тёмной, как одна.
                        const float wr = actor ? 0.5 : sh.sps.y;
                        // 15.11.2026 (DC_F_OCC1, см. у констант): сначала - заслонён ли в этой точке свет хоть одной лампы
                        // ⭐ 15.12.2026: pm - лампы, чья тень сюда МОЖЕТ лечь (shCubeMask, кубические карты, DC_SHADOW_PRESENCE); у остальных
                        // она здесь ровно 0 - их доля пропускается, а нет ни одной - нет ни долей света, ни выборок карт (shade = 1, как и вышло бы)
                        const uint pm = (DC_F_PRES && sh.ccfg.x > 0.5 && sh.cpres.x > 0.5) ? shCubeMask(vpt, nL, mL) : 0xFFFFFFFFu;
                        const bool shMul = sh.rfx.y > 0.5;
                        const float shPow = max(sh.sps.z, 1.0);   // 21.12.2026 (5): F8 Shadows -> power (a debug tool), 1 - as it is
                        float keep = 1.0;
                        float lost = 0.0;
#ifdef DC_RTSH
                        if (DC_F_RT && sh.rtc.x > 0.5) {
                            // 23.12.2026: the hidden part of each lamp comes from the rays; its share of the light - as below
                            rtTake(actor);
                            if (max(max(max(g_rt0.x, g_rt0.y), max(g_rt0.z, g_rt0.w)), max(max(g_rt1.x, g_rt1.y), max(g_rt1.z, g_rt1.w))) > 0.001) {
                                float Et = sh.spf.y;
                                float Ei[8] = float[8](0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
                                [[unroll]] for (int i = 0; i < 8; i++) {
                                    if (i < nL && i != mL && !(shPar(i).x <= 0.0)) {
                                        Ei[i] = lampE(shLpos(i).xyz, shLpos(i).w, shSpw(i), vpt, v_nrm, wr) * shBeam(i, vpt);
                                        Et += Ei[i];
                                    }
                                }
                                const int nlo = int(sh.sps.x + 0.5);
                                for (int j = 0; j < 8; j++) {
                                    if (j >= nlo) break;
                                    Et += lampE(sh.slp[j].xyz, sh.slp[j].w, sh.slw[j >> 2][j & 3], vpt, v_nrm, wr);
                                }
                                [[unroll]] for (int i = 0; i < 8; i++) {
                                    const float oc = (i < 4) ? g_rt0[i] : g_rt1[i - 4];
                                    if (!(oc > 0.0)) continue;
                                    const float oi = min(shPar(i).x * Ei[i] / max(Et, 1e-4) * oc * shPow, 1.0);
                                    lost += oi;
                                    keep *= 1.0 - clamp(oi, 0.0, 1.0);
                                }
                            }
                        } else
#endif
                        if (DC_F_NOARR) {
                        float Et = 0.0;
                        bool haveEt = false;
                        for (int i = 0; i < nL; i++) {
                            if (i == mL || shPar(i).x <= 0.0) continue;
                            if ((pm & (1u << uint(i))) == 0u) continue;
                            if (DC_F_SCN && sh.ccfg.x > 0.5) {
                                // 22.12.2026: past the lamp's light, turned away from it (lampE is 0 there), or no body can throw its
                                // shadow here (shadowOcc is 0) - nothing to take away
                                const vec4 lq = shLpos(i);
                                const vec3 tl = lq.xyz - vpt;
                                const float d2 = dot(tl, tl), nt = dot(v_nrm, tl);
                                if (d2 >= lq.w * lq.w || (nt < 0.0 && nt * nt >= wr * wr * d2) || !shCastCone(i, vpt)) continue;
                            }
                            const float Eii = lampE(shLpos(i).xyz, shLpos(i).w, shSpw(i), vpt, v_nrm, wr);
                            if (!(Eii > 0.0)) continue;
                            const float oc = shadowOcc(i, vpt, bk);
                            if (oc > 0.0) {
                                if (!haveEt) {
                                    haveEt = true;
                                    Et = sh.spf.y;
                                    [[unroll]] for (int k = 0; k < 8; k++) {
                                        if (k < nL && k != mL && !(shPar(k).x <= 0.0))
                                            Et += lampE(shLpos(k).xyz, shLpos(k).w, shSpw(k), vpt, v_nrm, wr) * shBeam(k, vpt);   // 21.12.2026: the beam
                                    }
                                    const int nlo = int(sh.sps.x + 0.5);
                                    for (int j = 0; j < 8; j++) {
                                        if (j >= nlo) break;
                                        Et += lampE(sh.slp[j].xyz, sh.slp[j].w, sh.slw[j >> 2][j & 3], vpt, v_nrm, wr);
                                    }
                                }
                                const float share = shPar(i).x * Eii * shBeam(i, vpt) / max(Et, 1e-4);   // 21.12.2026: the spot's beam (shBeam)
                                if (!(share < 0.003)) {
                                    const float oi = min(share * oc * shPow, 1.0);   // 21.12.2026 (5): x power
                                    lost += oi;
                                    keep *= 1.0 - clamp(oi, 0.0, 1.0);
                                }
                            }
                        }
                        } else {
                        float occ4[8] = float[8](0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
                        bool anyOcc = !DC_F_OCC1 && pm != 0u;
                        if (DC_F_OCC1) {
                            for (int i = 0; i < nL; i++) {
                                if (i == mL || shPar(i).x <= 0.0) continue;   // у такой лампы доля света - ноль (Ei ниже)
                                if ((pm & (1u << uint(i))) == 0u) continue;   // 15.12.2026: тени этой лампы здесь нет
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
                        if (anyOcc) {
                            float Et = sh.spf.y;
                            float Ei[8] = float[8](0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
                            if (DC_F_EUNR) {
                                // 15.12.2026 вечер (DC_F_EUNR, см. у констант): 8 шагов с постоянными номерами - тот же счёт, что в цикле ниже
                                [[unroll]] for (int i = 0; i < 8; i++) {
                                    if (i < nL && i != mL && !(shPar(i).x <= 0.0)) {
                                        Ei[i] = lampE(shLpos(i).xyz, shLpos(i).w, shSpw(i), vpt, v_nrm, wr) * shBeam(i, vpt);   // 21.12.2026
                                        Et += Ei[i];
                                    }
                                }
                            } else {
                                for (int i = 0; i < nL; i++) {
                                    if (i == mL || shPar(i).x <= 0.0) continue;
                                    Ei[i] = lampE(shLpos(i).xyz, shLpos(i).w, shSpw(i), vpt, v_nrm, wr) * shBeam(i, vpt);   // 21.12.2026
                                    Et += Ei[i];
                                }
                            }
                            const int nlo = int(sh.sps.x + 0.5);
                            for (int j = 0; j < 8; j++) {
                                if (j >= nlo) break;
                                Et += lampE(sh.slp[j].xyz, sh.slp[j].w, sh.slw[j >> 2][j & 3], vpt, v_nrm, wr);
                            }
                            for (int i = 0; i < nL; i++) {
                                if (i == mL) continue;
                                if ((pm & (1u << uint(i))) == 0u) continue;   // 15.12.2026: тень лампы здесь ровно 0 - доля не нужна
                                const float share = shPar(i).x * Ei[i] / max(Et, 1e-4);
                                if (share < 0.003) continue;
                                const float oi = min(share * (DC_F_OCC1 ? occ4[i] : shadowOcc(i, vpt, bk)) * shPow, 1.0);   // 21.12.2026 (5): x power
                                lost += oi;
                                keep *= 1.0 - clamp(oi, 0.0, 1.0);
                            }
                        }
                        }
                        shade = shMul ? keep : clamp(1.0 - lost, 0.0, 1.0);
                        if (mL >= 0 && mL < nL) {          // луна — как была: свой слабый свет и своя гладкая тень
                            const float li = (sh.mpf.x > 0.5) ? moonLitPF(mL, vpt, v_nrm)
                                           : (DC_F_SHLEAN ? 1.0 : shadowLit(mL, vpt, v_nrm, rot, bk));   // 15.12 ночь: DC_F_SHLEAN
                            litMoon = li;
                            shade *= 1.0 - min(shPar(mL).x * (1.0 - li) * mGate * shPow, 1.0);   // 21.12.2026 (5): x power
                        }
                    } else if (DC_F_SHLEAN) {
                        // 15.12.2026 ночь: прежнего пути нет в наборе DC_F_SHLEAN. Без пирамиды при кубических картах слои ламп чистые
                        // (ни одна грань не задета) - shadowLit дал бы им ровно 1; луна - как в цикле ниже
                        if (mL >= 0 && mL < nL && sh.mpf.x > 0.5) {
                            const float li = moonLitPF(mL, vpt, v_nrm);
                            litMoon = li;
                            shade *= 1.0 - shPar(mL).x * (1.0 - li) * mGate;
                        }
                    } else
                    for (int i = 0; i < nL; i++) {
                        float li = (i == mL && sh.mpf.x > 0.5) ? moonLitPF(i, vpt, v_nrm)   // 25.09 ночь: луна без шума
                                                               : shadowLit(i, vpt, v_nrm, rot, bk);
                        if (i == mL) litMoon = li;
                        shade *= 1.0 - shPar(i).x * (1.0 - li) * (i == mL ? mGate : 1.0);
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
#ifdef DC_RT
                    if (!g_rtFull)          // 23.12.2026: Full - the shadows of the bodies are in the light already
#endif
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
    if (DC_F_SHADOW && sh.mdir.w > -0.5 && sh.cfg.x > 0.5 && v_vpt.z > 1.0 && !blend_this && (DC_F_SHLEAN || int(sh.cfg.w + 0.5) == 0)) {
        // 27.09 вечер (игрок: «грани четкие видны вблизи - из-за включенных теней наших»): нормаль из производных — плоская
        // нормаль полигона, и на персонаже луна ложилась на каждый полигон своей ровной долей — лицо и руки гранились. Теперь
        // (mcol.w ≥ 0 — DC_MOON_CHR_SMOOTH=1) персонаж берёт среднюю нормаль видимой стороны (половина луча к камере): свет луны
        // на нём ровный и плавно зависит только от того, с какой стороны мы смотрим. mcol.w < 0 — по граням, как было
        // (обтекание = −1 − mcol.w).
        const bool chrL = (DC_F_CHR && (flags & (F_ACTOR | F_CHAR)) != 0);
        const bool mSm = sh.mcol.w >= 0.0;
        float mndl = (chrL && mSm) ? 0.5 * dot(normalize(eyeV - v_vpt), sh.mdir.xyz) : dot(v_nrm, sh.mdir.xyz);
        float mwr = mSm ? sh.mcol.w : (-1.0 - sh.mcol.w);
        if (chrL) mwr = max(mwr, 0.5);   // персонажи: грани грубые, свет их обтекает
        float mlam = clamp((mndl + mwr) / (1.0 + mwr), 0.0, 1.0);
        const float mRl = (DC_F_CHRL && rlOwn) ? (sh.chp[3].y > 0.5 ? 1.0 : 1.0 - sh.chp[3].x) : ((relit || rlOwn) && sh.lmb.w == 0u) ? 1.0 - sh.lmc.w : 1.0;   // 10.11 (relight): направленный свет уже в карте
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
#ifdef DC_RTSH
            if (DC_F_RT && sh.rtc.z > 0.5) { rtTake(DC_F_CHR && (flags & (F_ACTOR | F_CHAR)) != 0); fa *= 1.0 - g_rt1.w; }   // 23.12.2026: what stands between the flash and the point
#endif
            // 28.09: персонаж (flc.w ≥ 0) — средняя нормаль видимой стороны, как у луны: без граней полигонов
            const bool fChr = (DC_F_CHR && (flags & (F_ACTOR | F_CHAR)) != 0), fSm = sh.flc.w >= 0.0;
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
        if (DC_F_MATER && (ngl > 0 || sh.lmc.x > 0.5) && v_vpt.z > 1.0 && !blend_this && !glowSelf &&
            !(sh.rtc_[0].x > 0.5 && DC_F_CHR && (flags & (F_ACTOR | F_CHAR)) != 0)) {      // 29.12.2026: Shadows Only - the characters keep the game's light
            const bool chr = (DC_F_CHR && (flags & (F_ACTOR | F_CHAR)) != 0);
            uint lmSkip = 0u;              // источники, чей свет этот пиксель уже взял из карты
            float lmKeep = 1.0;            // их доля живого света, пока новая карта входит
#ifndef DC_FX_PASS
            // 09.11.2026 (пункт 3 игрока): полигон модели комнаты - свет светильников и тени от стен из карты, посчитанной один
            // раз при запекании (gpu_vk_raster.cpp lm_bake); только лицевая сторона (запекалась она), лампы, чей свет сейчас не
            // такой, как при запекании, - поправкой по маске видимости
            if (DC_F_LMVS && sh.lmc.x > 0.5 && sh.lmb.y == 0u && !chr && v_lmid > 0u && v_lmid < 61440u) {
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
            if (!DC_F_LMVS && sh.lmc.x > 0.5 && sh.lmb.y == 0u && !chr && v_lmid > 0u && v_lmid < 61440u) {   // 10.11: lmb.y = 1 - карта relight (выше); 11.11: 65535 - карты нет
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
            if (DC_F_CHRL && rlOwn) { if (sh.chp[3].z < 0.5) { lmSkip = 0xFFFFFFFFu; lmKeep = 1.0 - sh.chp[3].x; } }   // 24.12.2026: Characters - the same for them
            else if ((relit || rlOwn) && sh.lmb.z == 0u) { lmSkip = 0xFFFFFFFFu; lmKeep = 1.0 - sh.lmc.w; }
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
#ifdef DC_RTSH
    // 23.12.2026: WHAT A SHINY SURFACE SHOWS, BY RAYS (dc_rt_refl.comp): the room, Regina and the creatures - on a surface of these materials at any height and
    // turned any way; how much and how clearly is decided there by the surface itself (its rust, dirt, polish, the angle). The lamps in the floor stay in its own
    // picture (below, laid over this)
    if (DC_F_RT && sh.rtc.w > 0.5 && DC_F_MATER && DC_F_TMAT && v_vpt.z > 1.0 && !blend_this && (!DC_F_CHR || (flags & (F_ACTOR | F_CHAR)) == 0)) {
        const int rm = texMat(flags, v_info.x);
        if (rm == 1 || rm == 2 || rm == 3 || rm == 6) {
            rtTake(false);
            if (g_rtAt.x >= 0) {
                const vec4 rr = texelFetch(rtR, g_rtAt, 0);
                // the light it shows falls through its own texture: every detail stays seen, a dark or a rusty place gives back little and in its own colour
                if (rr.a > 1.5) rgb8 = 255.0 * pow(rr.rgb, vec3(1.0 / 2.2));                      // a check (DC_RT_REFL_SHOW)
                else if (rr.a > 0.0) {
                    vec3 tx = alb8 / 255.0;
                    if (water) tx = mix(vec3(dot(tx, vec3(0.299, 0.587, 0.114))), tx, 0.5);      // 29.12.2026: what water shows is half as blue as the water
                    if (((v_info.x >> 23) & 1) != 0) tx *= clamp(g_col / 128.0, vec3(0.0), vec3(1.0));                                     // as painted: a glowing texture
                    else if (v_lmid >= 61440u && (int(sh.lmdp[1].w + 0.5) & 512) != 0) tx *= rlPaintTone(g_col);                            // a model with a white texture and its paint
                    const vec3 ow = pow(clamp(rgb8 / 255.0, vec3(0.0), vec3(1.0)), vec3(2.2)) * (((v_info.x >> 23) & 1) != 0 ? 1.0 : 1.0 - rr.a * (1.0 - g_rtOwn) * (1.0 - smoothstep(0.55, 0.95, max(rgb8.r, max(rgb8.g, rgb8.b)) / 255.0))), sw = rr.rgb * pow(tx, vec3(2.2));
                    rgb8 = 255.0 * pow(ow + sw / (1.0 + 0.5 * sw) * (1.0 - ow), vec3(1.0 / 2.2));                     // laid over: the brightest spot keeps its texels, nothing burns out to white; what glows keeps all of its light
                }
            }
        }
    }
#endif
    // ===== ОТРАЖЕНИЕ НА ПОЛУ (25.09 вечер, игрок: «на кафеле и металле отражались бы лазеры, лампы и Регина») =====
    // Пол из списка «блестит» (бит 21 страницы, выбор в приложении; rfc.w = 2 — любой пол, проверка) берёт картинку
    // прохода отражения в своей точке экрана: персонажи там со своим цветом и альфой 1 (подмешиваются), светящееся —
    // сложением (альфа 0). Только грань, смотрящая вверх, на уровне плоскости пола (± допуск rfc.z) — ступени, столы и стены
    // не зеркалят; к краю допуска и к прямому взгляду сверху отражение слабее.
    // 25.09 ночь (игрок: «сделай настройку понятнее и чтобы указывать мог что есть что») — МАТЕРИАЛ пола, биты 21..22
    // страницы (выбор в приложении): 1 кафель — неярко и чётко, 2 металл — мутно и в цвет самого металла, 3 глянец (мокрый
    // пол) — сильно и почти зеркально. Сила и размытие у каждого свои (rfm0/rfm1). rfc.w = 2 — любой пол как кафель.
    if (DC_F_MATER && DC_F_TMAT && sh.rfc.w > 0.5 && v_vpt.z > 1.0 && !blend_this && (!DC_F_CHR || (flags & (F_ACTOR | F_CHAR)) == 0)) {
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
    if (DC_F_MATER && sh.spare.y > 0.5 && v_vpt.z > 1.0 && !blend_this && (!DC_F_CHR || (flags & (F_ACTOR | F_CHAR)) == 0)) {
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
                    // 29.12.2026: water shows the room as bright as the room is there, hardly any of it looked at from above, and in its own colour
                    if (water) { env = kenv * (0.05 + 1.25 * fres) * (0.6 + 0.4 * upk) * 120.0 * clamp(dot(rgb8, vec3(0.299, 0.587, 0.114)) / max(dot(alb8, vec3(0.299, 0.587, 0.114)), 6.0), 0.0, 1.2); tint = mix(vec3(0.85, 0.92, 0.95), vec3(0.55, 0.86, 1.12), sh.vcfg.y); }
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
    if (sh.glint.x > 0.0 && v_glint > 0.5 && v_glint < 2.5) {     // 26.12.2026: 9 - a thing without the glint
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
    // 23.12.2026 (p30): glass at the camera itself melts over the last 150 units before the near plane (12) instead of being cut by it in a straight line
    if ((flags & F_RSEMI) != 0) {
        const float nearK = smoothstep(12.0, 162.0, 1.0 / gl_FragCoord.w);
        if (pass_blend == 2 && (flags & F_RSEMI0) != 0) {
            if (!blend_this) discard;                             // the solid texels - by the solid pass
            const vec3 sc = ((int(pc.params.w + 0.5) & 1) != 0) ? clamp(rgb8 / 255.0, 0.0, 1.0) : floor(clamp(rgb8, 0.0, 255.0) / 8.0) / 31.0;
            out_color = vec4(sc * (0.5 * nearK), 0.5 * nearK);
            return;
        }
        if (pass_blend == 1 && ((v_info.x >> 5) & 3) != 0) rgb8 *= nearK;
    }
#if !defined(DC_FX_PASS) && !defined(DC_SAFE)
    if (sh.rtc_[0].w > 0.0 && v_vpt.z > 1.0 && (flags & (F_FLAT2D | F_HIFONT | F_HIFONT2 | F_UIEDGE)) == 0 && (sh.rtc.x > 1.5 || (sh.rtc_[1].z > 0.5 && sh.lmc.x > 0.5))) rgb8 *= rlFar(v_vpt, eyeV);      // 29.12.2026
#endif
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

#if !defined(DC_FX_PASS) && !defined(DC_SAFE)
    if (DC_F_AOB && pass_blend == 0 && sh.vspare.y > 0.0 && v_lmst.w != 0u && v_glint < 0.5) {
        const int pwA = int(pc.params.w + 0.5);
        if ((pwA & 256) != 0) {                                      // 26.12.2026: 256 without 128 - the baked shade of the room without the live pass (Ambient Occlusion: Off), no mask in the alpha
            float aoB = 1.0;
            if (v_lmst.w == 1u) {
                const vec2 a2 = textureLod(aoTex, clamp(v_aouv, v_aorc.xy, v_aorc.zw) / vec2(textureSize(aoTex, 0)), 0.0).rg;
                aoB = mix(a2.r, a2.g, clamp(sh.vspare.w, 0.0, 1.0));
            }
            g_aoBake = clamp(sh.vspare.y, 0.0, 1.0);
            g_aoMul = mix(1.0, pow(max(aoB, 0.0), max(sh.vspare.z, 0.0)), g_aoBake * g_aoCell);
        }
    }
#ifdef DC_RT
    if (g_rtFull && rtLin()) g_aoMul = pow(mix(pow(max(g_aoMul, 0.0), 2.2 * sh.rtc2.y), 1.0, g_rtDir), 1.0 / 2.2);      // without his map: the lamps' shadows are whole at every point; what the walls throw is counted on points 100 mm apart - the fine shade of the corners is laid on it alone (UE5 Lumen, short range AO)
    else if (g_rtFull && g_aoBake > 0.0) g_aoMul = mix(pow(g_aoMul, sh.rtc2.y), pow(g_aoMul, sh.rtc2.x), g_rtDir);      // 23.12.2026: Full - the shade of the corners: whole on what the walls throw, less of it on the light of the lamps
#endif
#endif
    if ((int(pc.params.w + 0.5) & 1) != 0) {
        // true colour: full 8-bit output, no 5-bit quantization
        out_color = vec4(rgb8 / 255.0 * g_aoMul, aoMaskOut());
    } else {
        // 5-bit truncation like the CPU path, back to normalized
        vec3 c5 = floor(rgb8 / 8.0);
        out_color = vec4(c5 / 31.0 * g_aoMul, aoMaskOut());
    }
}
