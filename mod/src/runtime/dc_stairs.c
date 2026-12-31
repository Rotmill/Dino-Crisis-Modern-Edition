/* ===== ЛЕСТНИЦА ST107 -> ST206 В ИГРЕ, БЕЗ СЦЕНОК ДВЕРЕЙ (24.11.2026, игрок, слот 37) ==============================================
 * Версия 1 (24.11 днём; игрок: «Сначала Регина поднимается, потом есть небольшая площадка квадратная, по ней игрок... доходит до
 * следующей лестницы, и Регина опять поднимается на уже, собственно, этаж этот второй»). Образец - родная лестница этапа 5 (ST50B):
 * зона с ✕, мгновенный поворот (команда 0x37), задача-драйвер 0x800E8BA8: режим 4, +0x152 = 2, флаги (1,2) и (2,0x12), клип
 * подъёма 0x8018DA38 (раненая 0x8018E8B8, спуск 0x8018E178 / 0x8018F340; банк движений Регины один на всю игру), каждый такт
 * место += шаг, в конце режим 1, флаги назад, клип покоя (func_80060A20). Здесь то же самое.
 * Версия 2 (24.11 вечер; игрок о версии 1: «у этой площадки должен быть пол по той же структуре вместе с коллизией вокруг... она
 * выталкивает ее странным образом, с большим лагом, и сама Регина при ходьбе идет... как будто бы при беге... Оно должно быть как при
 * обычной в игре»; «в конце дополнительно проигрывает анимацию подъема, хотя лестница уже кончилась»; «Подгружай комнату во время
 * перехода по лестнице»; «спуск с лестницы сейчас старый, а должен быть... как и подъем»; «статическая геометрия одна и та же в двух
 * комнатах»):
 *  - коллизия комнаты (G+0x154): 17 строк по 16 байт {полов, стен, -, смещение полов, смещение стен, размер}, полы по 20 байт и
 *    стены по 16 - с секция + 0x110 + смещение (сложение 32-битное: список может лежать где угодно в RAM); стены строки 0 - для
 *    уровней [от, до] ВКЛЮЧИТЕЛЬНО (func_80080558; до 0 - все), строки L+1 - уровня L; радиус Регины 320; уровень = -y / 425.
 *    Причина «бега» в версии 1: блокер 8 пролёта (строка 0) с уровнями 0..4 по включительной границе действовал и на площадке и
 *    выталкивал её каждый такт. Теперь пол площадки и шесть её стен по сетке комнаты (запад 1050, юг -2000, восток 3300 - подножие
 *    пролёта 2, барьер у верха пролёта 1, угол, колонна) - в строке уровня 4, сами списки - в нижней RAM 0x80004000 (в сейвах HLE
 *    там нули; правим, только если там нули или наша подпись); блокер 8 - уровни 0..3. По площадке она ходит шагом игры;
 *  - пролёты кончаются там, где кончаются ступени: подъём 1 на z 0, подъём 2 на x 5700, спуск 1 на z 2368, спуск 2 на x 2970; в
 *    ST206 стена 6 (проём лестницы на уровне 10) кончается на x 5380 (было 5714 - толкала с верхней ступени), перила у верха -
 *    своя стена (стены уровня 10 ST206 с этими двумя правками - копией в нижней RAM, строка 11 смотрит туда);
 *  - смена комнаты посреди пролёта 2 (x 4350): родной обработчик двери func_8001AB50 с копией записи родной двери лестницы (ST107
 *    зона 7 / ST206 зона 2), где место прибытия - её место, курс - курс пролёта; main.cpp прогоняет переход без показа и кончает
 *    прогон, когда в новой комнате акт подхвачен и затемнение игры прошло (dc_stairs_burst_ready); акт продолжается тем же клипом
 *    с того же кадра (смешивание 0) и стоит, пока показ держат прогон и готовность комнаты (dc_door_display_held, main.cpp);
 *  - спуск 2 (ST206, ✕ у верхней ступени лицом к лестнице) - такой же акт с клипом спуска; родные двери лестницы (сценки подъёма и
 *    спуска) выключены байтом +0x13, когда скрипт комнаты их регистрирует (команда 0x28 сама включает их при следующей регистрации);
 *  - камера: пока идёт акт (и его перенос через дверь), сцена - под нашей камерой, доворота за спину после двери нет
 *    (memory.c, dc_stairs_act_now).
 * Версия 3 (25.11.2026 поздно, DC_STAIRS_PLAY, по умолчанию): весь подъём и весь спуск - один акт в режиме 1, смена комнаты одна
 * (описание - у pl_begin ниже). Версии 1-2 (четыре акта по пролётам в режиме 4) - DC_STAIRS_PLAY=0.
 * Только USA v1.1 (сверка кода) и данные ST107 / ST206 этой версии. DC_ST107_STAIRS=0 - как было до 24.11 (сценки дверей);
 * DC_ST107_DBG=1 - строки stairs dbg (проверка зон с ✕, затемнение после смены комнаты, 420 тактов после акта). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "cpu_state.h"

extern uint8_t *memory_get_ram_ptr(void);
extern uint8_t *memory_get_scratchpad_ptr(void);
extern void func_8004A840(CPUState *cpu);      /* флаг (группа, бит, вкл) */
extern void func_80061094(CPUState *cpu);      /* клип с кадра, смешивание - 5-й аргумент в стеке (0 - без смешивания) */
extern void func_80060A20(CPUState *cpu);      /* клип покоя */
extern void func_8001AB50(CPUState *cpu);      /* обработчик зоны-двери */
extern void func_80066260(CPUState *cpu);      /* 30.11: кости актёра по месту и углам */
extern void func_80080A6C(CPUState *cpu);      /* 30.11: коллизия стен актёра (func_80080558(a0, 0)) */
extern int g_dc_orig_mode;                     /* memory.c: родной режим (O) */
extern int dc_door_display_held(void);         /* main.cpp: показ держит прогон двери или ожидание готовности комнаты */

volatile int g_dc_stairs_door = 0;             /* main.cpp: следующий экран 6 - наш, прогоном без показа */

#define ST_G      0xB7850u                     /* состояние игры */
#define ST_P      0xB928Cu                     /* запись Регины */
#define ST_PV     0x800B928Cu
#define ST_ROOM   0xC12F0u                     /* комната | этап << 8 */
#define ST_SCREEN 0xB7878u
#define ST_FL1    0xB7890u                     /* слово флагов группы 1 */
#define ST_FL2    0xB788Cu                     /* слово флагов группы 2 */
#define ST_ANIM   0x800B92D8u                  /* P + 0x4C - блок анимации */
#define ST_ZONE(n) (ST_G + 0x1E8u + 4u * ((n) + 4u))   /* таблица зон: зона n скрипта - ячейка n + 4 */
#define R107      0x0107
#define R206      0x0206

/* нижняя RAM (в сейвах HLE 0x80004000..0x80006C80 - нули): подпись, пол и стены площадки ST107, стены уровня 10 ST206, запись двери */
#define LR_SIG    0x4000u
#define LR_FL107  0x4010u                      /* 20 байт */
#define LR_W107   0x4030u                      /* 6 x 16 */
#define LR_W206   0x40A0u                      /* 8 x 16 */
#define LR_DOOR   0x4130u                      /* 44 байта */
#define LR_END    0x4160u
static const uint8_t k_lr_sig[16] = { 'D', 'C', 'M', 'E', ' ', 's', 't', 'a', 'i', 'r', 's', ' ', 'v', '2', 0, 0 };

enum { ST_NONE = 0, ST_UP1, ST_UP2, ST_DOWN1, ST_DOWN2, ST_LAND };   /* ST_LAND - площадка акта версии 3 (DC_STAIRS_PLAY) */
static const char *const k_act_name[6] = { "none", "up 1 (foot -> landing)", "up 2 (landing -> top)", "down 1 (landing -> foot)",
                                           "down 2 (top -> landing)", "landing (one arc)" };

static int s_on = -1;                          /* ключ и сверка кода */
/* ⭐ 21.12.2026 (игрок: «вывести в опцию автоподъем по лестницам... в комнате ST206, ST107 есть вот эта вот двойная лестница...
 * тоже переключить на оригинальное, на старое поведение... Stairs behavior... original и modern. Original - это когда нужно
 * нажимать кнопку, чтобы Регина забиралась по лестницам. И когда вот в комнате ST107, ST206 будет переход, как в оригинале»):
 * GAME -> Stairs Behavior (main.cpp game.stairs). Original: лестница ST107 / ST206 - родные сценки дверей (наши хуки её не
 * трогают, как DC_ST107_STAIRS=0), «вперёд» у лестниц не запускает ход (только ✕, как DC_STAIRS_HOLD=0 и DC_STAIRS_HOLD_ANY=0).
 * Наш ход по лестницам игры (DC_STAIRS_GAME_WALK - как идёт сам подъём) - в обоих. Смена - только когда акта нет (st_live) */
int g_dc_stairs_modern = 1;
static int s_live = -1;
static int s_busy = 0;                         /* наш вызов кода игры */
static int s_act = ST_NONE, s_inj = 0, s_k = 0, s_t = 0;
static int s_dbg = -1, s_dbg_watch = 0, s_zc = 0;  /* DC_ST107_DBG=1: тактов наблюдения после акта, входов проверки зон */
static int32_t s_x, s_y, s_z;                  /* место акта, 1/256 */
static int s_off;                              /* высота над линией ступеней в начале акта - уходит за 8 тактов */
static int s_h0;                               /* курс в начале акта - к лестнице за 6 тактов */
static int s_door = 0;                         /* смена комнаты - в этом такте, на входе проверки зон */
static int s_door_try = 0, s_door_done = 0;    /* попыток; смена комнаты этого акта была (или от неё отказались) */
static int s_door_wait = 0;                    /* тактов на экране 3 после нашей двери (экран 6 так и не начался) */
static int s_pend = ST_NONE, s_pend_room = 0, s_pend_wait = 0;   /* акт ушёл в дверь, ждёт новую комнату */
static int s_fr = 0;                           /* кадр клипа на двери */
static int s_pre = ST_NONE;                    /* смена комнаты на нажатии ✕: этот акт начнётся в новой комнате после показа */
static uint32_t s_pre_clip = 0;                /* её клип на нажатии - поза стоит до показа (с флагами и кадром) */
static int s_pre_flags = 0, s_pre_frame = 0, s_pre_start = -1;   /* ... и кадр клипа ступеней по фазе ходьбы на нажатии */
static int s_frozen = 0, s_frz_t = 0, s_frz_fade = 0, s_ready = 0, s_fade_log = 0;   /* акт подхвачен, стоит до показа */
static uint32_t s_c107 = 0, s_c206 = 0;        /* узнанные секции коллизии (0xFFFFFFFF - не узнана) */
static uint32_t s_rec107 = 0, s_rec206 = 0;    /* записи родных дверей лестницы: ST107 зона 7, ST206 зона 2 */
static int s_lr = 0;                           /* нижняя RAM: 1 - наша, -1 - занята */
static int s_tail = 0;                         /* тактов после конца акта: защёлка сцены (флип) ещё видит режим 4 - камера наша */
static int s_end_still = 0, s_end_room = 0, s_end_x = 0, s_end_z = 0;   /* 24.11 ночь: после акта она стоит, где он кончился */
/* 24.11 ночь, второй круг (DC_STAIRS_END_REF; прогон вращения rr_r1): после акта игра сама делает ещё полшага по ходу (спуск 2:
 * x 2970 -> 2957, спуск 1: z 2368 -> 2377) и дальше стоит; место конца по нашему счёту (s_x) расходилось с её местом на 9-13 > 6,
 * и «стоит, где акт кончился» снималось на первом же такте: удержание точки слежения (memory.c DC_STAIRS_CAM_END_HOLD) отпускалось
 * через такт, и центр камеры качался за телом, как без него. Теперь опорное место - её место в игре на первых s_end_ref тактах
 * после акта (2), сдвиг считается от него. DC_STAIRS_END_REF=0 - как было (место по нашему счёту). */
static int s_end_ref = 0, s_end_ref_on = -1;
/* 24.11 ночь: быстрая смена комнаты (DC_STAIRS_FAST, st_fast_entry): идёт с нашей двери до готовности новой комнаты */
static int s_fast = 0, s_fast_on = -1, s_fast_t = 0, s_fast_room = 0, s_fast_newfade = 0;
static int s_fast_fades = 0, s_fast_scene = 0, s_fast_gate = 0;   /* что сократили - для строки журнала */

static uint32_t rd32(const uint8_t *r, uint32_t a) {
    return (uint32_t)r[a] | ((uint32_t)r[a + 1] << 8) | ((uint32_t)r[a + 2] << 16) | ((uint32_t)r[a + 3] << 24);
}
static int rd16(const uint8_t *r, uint32_t a) { return (int16_t)(r[a] | (r[a + 1] << 8)); }
static int ru16(const uint8_t *r, uint32_t a) { return r[a] | (r[a + 1] << 8); }
static void wr16(uint8_t *r, uint32_t a, int v) { r[a] = (uint8_t)v; r[a + 1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *r, uint32_t a, uint32_t v) {
    r[a] = (uint8_t)v; r[a + 1] = (uint8_t)(v >> 8); r[a + 2] = (uint8_t)(v >> 16); r[a + 3] = (uint8_t)(v >> 24);
}
static int iabs(int v) { return v < 0 ? -v : v; }
/* 30.11.2026: ход по лестницам игры в режиме 1 (DC_STAIRS_GAME_WALK; правило - у dc_stairs_entry в конце файла) */
static int s_gw = 0;                           /* идёт наш ход по лестнице игры */
static int s_gx = 0, s_gy = 0, s_gz = 0;       /* его место */
static void gw_pos_write(uint8_t *r) { wr16(r, ST_P + 0x20, s_gx); wr16(r, ST_P + 0x22, s_gy); wr16(r, ST_P + 0x24, s_gz); }

/* 12.12.2026 (игрок: «Во всех версиях, помимо английской, должно все работать так же, как и в английской»): слово кода
 * сверяется как в tools\make_version.py eqv() - у j/jal только код операции, у команд с полем-числом верхние 16 бит (адреса
 * сверки полные, карта кода переносит их на другой диск; цели вызовов и ссылки на данные там другие) */
static int st_sig_eqv(uint32_t got, uint32_t want) {
    if (got == want) return 1;
    const uint32_t op = want >> 26;
    if (op != got >> 26) return 0;
    if (op == 2u || op == 3u) return 1;
    if ((op >= 0x08u && op <= 0x0Fu) || (op >= 0x20u && op <= 0x2Eu) || (op >= 0x30u && op <= 0x3Bu)) return (got >> 16) == (want >> 16);
    return 0;
}
/* USA v1.1: вызовы проверки зон, раннера задач, функции пола, запуск двери, защёлка ✕ */
static const struct { uint32_t a, w; } k_sig[] = {
    { 0x8004D208u, 0x0C01913Du }, { 0x8001B1E8u, 0xA4431AA0u }, { 0x8001AF94u, 0x0C006BEEu }, { 0x8001A9D8u, 0x90820013u },
    { 0x8004A5BCu, 0x0C0128DEu }, { 0x8004A610u, 0x0C006A2Bu }, { 0x8004DA90u, 0x0C012A10u },
};
/* клипы: подъём, подъём раненой, спуск, спуск раненой - заголовок {кадры, число кадров - 1} */
static const struct { uint32_t clip, frames; uint8_t n; } k_clip[4] = {
    { 0x8018DA38u, 0x8018DA98u, 0x15 }, { 0x8018E8B8u, 0x8018E940u, 0x1F },
    { 0x8018E178u, 0x8018E1D8u, 0x15 }, { 0x8018F340u, 0x8018F3C8u, 0x1F },
};

static int st_ready(const uint8_t *r) {
    if (s_on < 0) {
        const char *e = getenv("DC_ST107_STAIRS");
        if (e && *e == '0') { s_on = 0; fprintf(stderr, "stairs: off (DC_ST107_STAIRS=0 - the ST107/ST206 stairs door scenes as before)\n"); }
        else {
            if (!rd32(r, k_sig[0].a & 0x1FFFFFu)) return 0;              /* exe ещё не в RAM */
            s_on = 1;
            for (unsigned k = 0; k < sizeof k_sig / sizeof k_sig[0]; k++)
                if (!st_sig_eqv(rd32(r, k_sig[k].a & 0x1FFFFFu), k_sig[k].w)) {
                    if (s_on) fprintf(stderr, "stairs: the code at %08X is not the one known (%08X, USA v1.1 %08X)\n",
                                      (unsigned)k_sig[k].a, (unsigned)rd32(r, k_sig[k].a & 0x1FFFFFu), (unsigned)k_sig[k].w);
                    s_on = 0;
                }
            fprintf(stderr, s_on ? "stairs: on - the ST107/ST206 staircase is climbed in game, the room changes on flight 2, no stairs "
                                   "door scenes (USA v1.1; DC_ST107_STAIRS=0 - as before)\n"
                                 : "stairs: off - the game's code is not the one known\n");
        }
    }
    return s_on == 1;
}
static int st_clips_ok(const uint8_t *r) {
    for (unsigned k = 0; k < 4; k++)
        if (rd32(r, k_clip[k].clip & 0x1FFFFFu) != k_clip[k].frames || r[(k_clip[k].clip & 0x1FFFFFu) + 4] != k_clip[k].n) return 0;
    return 1;
}

/* ⭐ 24.11 ночь (игрок: «есть вот эти подвисания в секунду при смене комнаты... чтобы всё одним кадром происходило»; «подвисание всё
 * ещё есть, оно на самой последней сборке»). Замер прогона смены комнаты (DC_BURST_TRACE на копии слота 37): 372 кадра игры, и все -
 * ожидания задачи двери 0x800C7B60: затемнение 30, сценка лестницы 0x8007D414 (со своим высветлением 20) и название комнаты,
 * затемнение 20, ворота подкачки «61 такт с начала двери», высветление 20 новой комнаты. Быстрый путь - только на нашей двери
 * лестницы и до готовности новой комнаты: каждое затемнение игры кончается в следующем такте её же шагом 0x80046CC0 (счётчик +10 -
 * в ноль, на этом такте гаснет +9 и ставится конечный уровень), сценка и название пропускаются (подшаг 0 состояния 1 задачи -> 1, так
 * его кончает сама сценка; +8 остаётся 0 - звука 241 в состоянии 2 нет, как у сценки лестницы), ворота подкачки открыты сразу
 * (+15 = 61). Подкачка новой комнаты и её запуск - как у игры. DC_STAIRS_FAST=0 - как было. */
static const struct { uint32_t a, w; } k_sig_fast[] = {
    { 0x80046C88u, 0x9082006Fu }, { 0x80046CE8u, 0x9242000Au }, { 0x80046CF4u, 0xA242000Au }, { 0x8007A06Cu, 0x9202000Fu },
    { 0x8007A4DCu, 0x86230002u }, { 0x8007A5B8u, 0x96220002u }, { 0x8007A6D8u, 0x86030006u }, { 0x8007A724u, 0x8202000Fu },
    { 0x8007A72Cu, 0x2842003Du },
};
#define ST_DT     0xC7B60u                     /* задача двери: +0 состояние, +2 подшаг, +6 шаг подкачки, +15 тактов с начала двери */
#define ST_DTV    0x800C7B60u
static int st_fast_ok(const uint8_t *r) {
    if (s_fast_on < 0) {
        const char *e = getenv("DC_STAIRS_FAST");
        const int off = e && *e == '0';
        s_fast_on = off ? 0 : 1;
        if (s_fast_on)
            for (unsigned k = 0; k < sizeof k_sig_fast / sizeof k_sig_fast[0]; k++)
                if (!st_sig_eqv(rd32(r, k_sig_fast[k].a & 0x1FFFFFu), k_sig_fast[k].w)) s_fast_on = 0;
        fprintf(stderr, "stairs: the room change %s\n", s_fast_on ? "is fast - the game's fades end on the next tick, the stairs door scene "
                "and the room name are skipped, the loading gate is open (DC_STAIRS_FAST=0 - as before)"
                : off ? "as before (DC_STAIRS_FAST=0)" : "as before - the door task code is not the one known");
    }
    return s_fast_on == 1;
}
/* входы шага затемнения 0x80046C74, состояния 1 задачи двери 0x8007A4B8 и её шага подкачки 0x8007A6C8 - пока идёт наша дверь */
static void st_fast_entry(CPUState *cpu, uint8_t *r, uint32_t fn) {
    if (!s_fast) return;
    if (fn == 0x80046C74u) {
        if (++s_fast_t > 1500) {                       /* сторож: новой комнаты нет 25 с игры - больше не трогаем */
            s_fast = 0;
            fprintf(stderr, "stairs: the fast room change is off - no new room after %d ticks\n", s_fast_t);
            return;
        }
        if (r[ST_G + 0x6D]) {
            if (r[ST_G + 0x6E]) { r[ST_G + 0x6E] = 0; s_fast_fades++; }
            if (ru16(r, ST_ROOM) == s_fast_room) s_fast_newfade = 1;   /* высветление новой комнаты началось */
        }
        return;
    }
    if (cpu->gpr[4] != ST_DTV) return;
    if (fn == 0x8007A4B8u) {
        if (ru16(r, ST_DT + 2) == 0) { wr16(r, ST_DT + 2, 1); s_fast_scene++; }
    } else if (fn == 0x8007A6C8u) {
        if (ru16(r, ST_DT + 6) == 0 && (int8_t)r[ST_DT + 15] < 61) { r[ST_DT + 15] = 61; s_fast_gate++; }
    }
}
static void st_fast_done(const char *why) {
    if (!s_fast) return;
    s_fast = 0;
    fprintf(stderr, "stairs: fast room change %s - %d fades cut short, the door scene skipped %s, the loading gate opened %s, %d ticks\n",
            why, s_fast_fades, s_fast_scene ? "yes" : "no", s_fast_gate ? "yes" : "no", s_fast_t);
}

/* ---- коллизия ---------------------------------------------------------------------------------------------------------- */
#define C_ROW(n)  (16u * (uint32_t)(n))
static uint32_t lr_off(uint32_t c, uint32_t a) { return (uint32_t)((0x80000000u | a) - (0x80000000u | (c + 0x110u))); }
static void put_floor(uint8_t *r, uint32_t a, int x, int z, int sx, int sz, int h) {
    memset(r + a, 0, 20);
    wr16(r, a + 4, x); wr16(r, a + 6, z); wr16(r, a + 8, sx); wr16(r, a + 10, sz);
    for (int k = 0; k < 4; k++) wr16(r, a + 12 + 2 * k, h);
}
static void put_wall(uint8_t *r, uint32_t a, int x, int z, int sx, int sz) {   /* тип 0, уровни 0/0 (все), атрибут 0 */
    memset(r + a, 0, 16);
    wr16(r, a + 4, x); wr16(r, a + 6, z); wr16(r, a + 8, sx); wr16(r, a + 10, sz);
}
/* нижняя RAM - наша: подпись есть или там нули (тогда ставим подпись) */
static int lr_take(uint8_t *r) {
    static int said = 0;
    if (!memcmp(r + LR_SIG, k_lr_sig, 16)) { s_lr = 1; said = 0; return 1; }
    for (uint32_t a = LR_SIG; a < LR_END; a++)
        if (r[a]) {
            if (!said) { said = 1; fprintf(stderr, "stairs: low RAM %X..%X is in use (byte %02X at %X) - the stairs stay as the game has "
                                                   "them\n", LR_SIG, LR_END, r[a], a); }
            s_lr = -1;
            return 0;
        }
    memcpy(r + LR_SIG, k_lr_sig, 16);
    s_lr = 1; said = 0;
    return 1;
}

/* ST107: строка 0 - 10 стен с +0x50 (стена 8 - весь пролёт 1: x 720..3168, z -2080..2048), строка 1 - земля, строка 5 (уровень 4)
 * пустая, строка 11 (уровень 10) - 3 пола с +0x14 (пол 1 - k_floor1, пол 3 - балкон) */
static const uint8_t k_floor1[20] = { 0, 0, 0, 0, 0x40, 0xF7, 0x40, 0xED, 0x60, 0x11, 0x00, 0x17,
                                      0x66, 0xEF, 0x66, 0xEF, 0x66, 0xEF, 0x66, 0xEF };    /* -2240,-4800 4448x5888 на -4250 */
static const uint8_t k_v1_landing[20] = { 0, 0, 0, 0, 0x1A, 0x04, 0x30, 0xF8, 0xCA, 0x08, 0xD0, 0x07,
                                          0x30, 0xF8, 0x30, 0xF8, 0x30, 0xF8, 0x30, 0xF8 };   /* версия 1 клала сюда пол площадки */
#define ST_F1  0x124u                          /* пол 1 */
#define ST_B8  0x1E0u                          /* стена 8: 0x110 + 0x50 + 16 * 8 */
/* 0 - не узнана; 1 - как загрузила игра; 2 - правка версии 1 (сейв того времени); 3 - наша */
static int c107_state(const uint8_t *r, uint32_t c) {
    if (r[c + 1] != 10 || rd32(r, c + 8) != 0x50u) return 0;
    if (rd16(r, c + 0x114u) != -9040 || rd16(r, c + 0x116u) != -4880) return 0;                 /* пол 0 - земля */
    if (rd16(r, c + 0x14Cu + 4) != 5280 || rd16(r, c + 0x14Cu + 6) != -2240) return 0;         /* пол 3 - балкон */
    if (rd16(r, c + ST_B8 + 4) != 720 || rd16(r, c + ST_B8 + 6) != -2080 || ru16(r, c + ST_B8 + 8) != 2448 ||
        ru16(r, c + ST_B8 + 10) != 4128 || r[c + ST_B8 + 2] != 0) return 0;
    const uint32_t r5 = c + C_ROW(5), r11 = c + C_ROW(11);
    const int f1 = !memcmp(r + c + ST_F1, k_floor1, 20), hi8 = r[c + ST_B8 + 3];
    if (f1 && hi8 == 0 && r[r5] == 0 && r[r5 + 1] == 0 && rd32(r, r5 + 4) == 0x14u && rd32(r, r5 + 8) == 0xF0u &&
        r[r11] == 3 && rd32(r, r11 + 4) == 0x14u) return 1;
    if (!memcmp(r + c + ST_F1, k_v1_landing, 20) && hi8 == 4 && r[r5] == 1 && r[r5 + 1] == 0 && rd32(r, r5 + 4) == 0x14u &&
        r[r11] == 2 && rd32(r, r11 + 4) == 0x28u) return 2;
    if (f1 && hi8 == 3 && r[r5] == 1 && r[r5 + 1] == 6 && rd32(r, r5 + 4) == lr_off(c, LR_FL107) &&
        rd32(r, r5 + 8) == lr_off(c, LR_W107) && r[r11] == 3 && rd32(r, r11 + 4) == 0x14u) return 3;
    return 0;
}
/* ⭐ 24.11 ночь (игрок: «На первой лестнице, когда последняя ступенька остаётся, Регина почему-то поднимается как будто бы на 2
 * ступеньки выше или даже на 3»). Пол площадки идёт до барьера (z 400), а z 0..400 - две верхние ступени пролёта 1. Функция пола
 * игры (func_800644F4 -> func_80064268 -> func_800637C0: точка Регины в четырёхугольнике пола, без запаса) на подъёме с z ~400
 * поднимала её на высоту площадки (замер str_o1: z 327 - y -2000 вместо -1721 по линии кромок, дальше до z 0 ровно на -2000), на
 * спуске держала на -2000 до z 400 и роняла на ступени. Теперь, пока идёт акт пролёта 1, пол площадки кончается на кромке верхней
 * ступени (z 0); без акта - снова до барьера (стоять у барьера как раньше). Ставится при заполнении площадки (каждый такт) и на
 * входе функции пола Регины. DC_STAIRS_LANDING_EDGE=0 - как было */
static int st_landing_edge_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("DC_STAIRS_LANDING_EDGE"); on = !(e && *e == '0'); }
    return on;
}
static int s_land_sz = 2400;                            /* последний поставленный размер по z (для строки журнала) */
static void c107_landing_now(uint8_t *r) {
    const int sz = (st_landing_edge_on() && (s_act == ST_UP1 || s_act == ST_DOWN1)) ? 2000 : 2400;
    wr16(r, LR_FL107 + 10, sz);
    if (sz != s_land_sz) {
        s_land_sz = sz;
        fprintf(stderr, "stairs: ST107 landing floor ends at z %d (%s)\n", -2000 + sz,
                sz == 2000 ? "flight 1 walk - the top step edge" : "up to the barrier");
    }
}
/* площадка: пол x 1050..3300, z -2000..400 на -2000 (на акте пролёта 1 - до z 0); стены по сетке комнаты (сетка ST107.obj на высоте
 * -2000) */
static void c107_fill(uint8_t *r) {
    static const int16_t w[6][4] = {
        {  550, -2500,  500, 3300 },           /* запад: грань x 1050 */
        {  550, -2500, 3250,  500 },           /* юг: грань z -2000 */
        { 3300, -2500,  500, 3300 },           /* восток: подножие пролёта 2 (первая кромка x 3300) */
        { 3000,   -50,  800,  850 },           /* угол у верха пролёта 1 */
        {  550,   330, 2450,  470 },           /* барьер у верха пролёта 1: вниз - только ✕ */
        { 1050, -1000,  508,  500 },           /* колонна у западной грани */
    };
    put_floor(r, LR_FL107, 1050, -2000, 2250, 2400, -2000);
    c107_landing_now(r);
    for (int i = 0; i < 6; i++) put_wall(r, LR_W107 + 16u * (uint32_t)i, w[i][0], w[i][1], w[i][2], w[i][3]);
}
static void c107_set(uint8_t *r, uint32_t c, int st) {
    const uint32_t r5 = c + C_ROW(5), r11 = c + C_ROW(11);
    if (st == 2) {                                     /* сейв версии 1: её правку - назад */
        memcpy(r + c + ST_F1, k_floor1, 20);
        r[r11] = 3; wr32(r, r11 + 4, 0x14u);
        r[r5] = 0; r[r5 + 1] = 0; wr32(r, r5 + 4, 0x14u); wr32(r, r5 + 8, 0xF0u);
        r[c + ST_B8 + 3] = 0;
        fprintf(stderr, "stairs: ST107 - the version 1 landing patch of this save undone\n");
    }
    c107_fill(r);
    r[r5] = 1; r[r5 + 1] = 6; wr32(r, r5 + 4, lr_off(c, LR_FL107)); wr32(r, r5 + 8, lr_off(c, LR_W107));
    r[c + ST_B8 + 3] = 3;
    fprintf(stderr, "stairs: ST107 landing floor and its 6 walls on (level 4 row -> low RAM %X/%X), flight 1 blocker 8 on levels 0-3\n",
            LR_FL107, LR_W107);
}
/* ST206: строка 0 - 7 стен с +0x50, строка 11 (уровень 10) - 3 пола с +0x14 (пол 2 - верх лестницы) и 7 стен с +0xE0;
 * стена 6 - проём лестницы x 1906..5714, z -2080..2608 */
#define ST_W206_6 (0x110u + 0xE0u + 6u * 16u)
static int c206_state(const uint8_t *r, uint32_t c) {
    if (r[c + 1] != 7 || rd32(r, c + 8) != 0x50u) return 0;
    const uint32_t r11 = c + C_ROW(11), w6 = c + ST_W206_6;
    if (r[r11] != 3 || rd32(r, r11 + 4) != 0x14u) return 0;
    if (rd16(r, c + 0x14Cu + 4) != 5280 || rd16(r, c + 0x14Cu + 6) != -2240) return 0;
    if (r[w6] != 0 || rd16(r, w6 + 4) != 1906 || rd16(r, w6 + 6) != -2080 || ru16(r, w6 + 8) != 3808 || ru16(r, w6 + 10) != 4688) return 0;
    if (r[r11 + 1] == 7 && rd32(r, r11 + 8) == 0xE0u) return 1;
    if (r[r11 + 1] == 8 && rd32(r, r11 + 8) == lr_off(c, LR_W206)) return 3;
    return 0;
}
static void c206_fill(uint8_t *r, uint32_t c) {
    memcpy(r + LR_W206, r + c + 0x110u + 0xE0u, 7u * 16u);
    wr16(r, LR_W206 + 6u * 16u + 8u, 3474);          /* стена 6: x 1906..5380 - верхняя ступень (5700) свободна на радиус */
    put_wall(r, LR_W206 + 7u * 16u, 5380, -2050, 970, 100);   /* перила у верха лестницы: x 5380..6350, z -2050..-1950 */
}
static void c206_set(uint8_t *r, uint32_t c) {
    const uint32_t r11 = c + C_ROW(11);
    c206_fill(r, c);
    r[r11 + 1] = 8; wr32(r, r11 + 8, lr_off(c, LR_W206));
    fprintf(stderr, "stairs: ST206 level 10 walls -> low RAM %X (stairwell wall 6 ends at x 5380, railing at the top)\n", LR_W206);
}

/* зона 6 ST107 (тип 3, ✕, запускает подпрограмму 9) - четырёхугольник у подножия */
static const uint8_t k_z6_quad[16] = { 0xD0, 0x01, 0xB0, 0x0A, 0x50, 0x0E, 0xB0, 0x0A, 0x40, 0x0E, 0xF0, 0x07, 0xD0, 0x01, 0x00, 0x08 };
static uint32_t st_zone6(const uint8_t *r) {
    const uint32_t v = rd32(r, ST_ZONE(6));
    if ((v & 0xFFE00000u) != 0x80000000u) return 0;
    const uint32_t z = v & 0x1FFFFFu;
    if (z < 0x10000u || z + 0x20u >= 0x200000u) return 0;
    if (memcmp(r + z, k_z6_quad, 16) || r[z + 0x10] != 3 || r[z + 0x11] != 2 || ru16(r, z + 0x1A) != 9) return 0;
    return z;
}
/* родные двери лестницы - команда 0x28 в подпрограмме скрипта комнаты (скрипт - по заголовку файла комнаты 0x80100014, его первое
 * слово - 4 * число подпрограмм, дальше смещения): ST107 подпрограмма 9 - зона 7, в ST206 (6282,-4250,-955), курс 1024, тип 14;
 * ST206 подпрограмма 6 - зона 2, в ST107 (2143,0,2518), курс 0, тип 15. Байт +0x13 записи (вкл) не сверяется */
static const uint8_t k_z7_op[0x28] = {
    0x28, 0x07, 0x00, 0x00, 0x10, 0x04, 0xF0, 0x08, 0x10, 0x0C, 0xF0, 0x08, 0x10, 0x0C, 0x30, 0x06, 0x10, 0x04, 0x40, 0x06,
    0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x06, 0x02, 0x8A, 0x18, 0x66, 0xEF, 0x45, 0xFC, 0x00, 0x04, 0x0E, 0x00 };
static const uint8_t k_z2_op[0x28] = {
    0x28, 0x02, 0x00, 0x00, 0x50, 0x13, 0x20, 0xFF, 0x90, 0x16, 0x20, 0xFF, 0x90, 0x16, 0x90, 0xF8, 0x50, 0x13, 0x90, 0xF8,
    0x00, 0x01, 0x0A, 0x01, 0x00, 0x00, 0x00, 0x00, 0x07, 0x01, 0x5F, 0x08, 0x00, 0x00, 0xD6, 0x09, 0x00, 0x00, 0x0F, 0x00 };
static uint32_t st_door_rec(const uint8_t *r, unsigned sub, const uint8_t *op) {
    const uint32_t sv = rd32(r, 0x100014u);
    if ((sv & 0xFFE00000u) != 0x80000000u) return 0;
    const uint32_t s = sv & 0x1FFFFFu;
    if (s < 0x100000u || s + 0x40u >= 0x200000u) return 0;
    const uint32_t n = rd32(r, s);
    if (n < 4u * (sub + 1u) || n > 256u || (n & 3u)) return 0;
    const uint32_t a = s + rd32(r, s + 4u * sub);
    if (a < s || a + 0x30u >= 0x200000u) return 0;
    for (unsigned i = 0; i < 0x28u; i++)
        if (i != 4 + 0x13 && r[a + i] != op[i]) return 0;
    return a + 4u;
}
static int in_quad(const uint8_t *r, uint32_t q, int x, int z) {
    int sgn = 0;
    for (int i = 0; i < 4; i++) {
        const int j = (i + 1) & 3;
        const int ax = rd16(r, q + 4u * i), az = rd16(r, q + 4u * i + 2u), bx = rd16(r, q + 4u * j), bz = rd16(r, q + 4u * j + 2u);
        const long long c = (long long)(bx - ax) * (z - az) - (long long)(bz - az) * (x - ax);
        if (!c) continue;
        if (!sgn) sgn = c > 0 ? 1 : -1;
        else if ((c > 0 ? 1 : -1) != sgn) return 0;
    }
    return 1;
}

/* узнать комнату, поставить правки коллизии, найти родную дверь лестницы; 0 - эта комната как у игры */
static int st_room(uint8_t *r, int room) {
    const uint32_t v = rd32(r, ST_G + 0x154u);
    uint32_t c = ((v & 0xFFE00000u) == 0x80000000u) ? (v & 0x1FFFFFu) : 0;
    if (c < 0x10000u || c + 0x300u >= 0x200000u) c = 0;
    uint32_t *known = room == R107 ? &s_c107 : &s_c206;
    int st = 0;
    if (c && st_clips_ok(r)) st = room == R107 ? c107_state(r, c) : c206_state(r, c);
    if (!st) {
        if (*known != 0xFFFFFFFFu) {
            fprintf(stderr, "stairs: ST%03X %s not recognised - nothing changed\n", room, c ? "collision or stairs clips" : "collision");
            *known = 0xFFFFFFFFu;
        }
        return 0;
    }
    if (!lr_take(r)) { *known = 0xFFFFFFFFu; return 0; }
    if (room == R107) {
        if (st != 3) c107_set(r, c, st); else c107_fill(r);
        s_rec107 = st_door_rec(r, 9, k_z7_op);
    } else {
        if (st != 3) c206_set(r, c); else c206_fill(r, c);
        s_rec206 = st_door_rec(r, 6, k_z2_op);
    }
    if (*known != c) {
        *known = c;
        fprintf(stderr, "stairs: ST%03X recognised (collision %06X, stairs door record %06X%s)\n", room, c,
                room == R107 ? s_rec107 : s_rec206, room == R107 ? (st_zone6(r) ? ", foot zone 6 on" : ", foot zone 6 off") : "");
    }
    return 1;
}

/* 21.12.2026 (Stairs Behavior Original; прогон st_orig на копии слота 38): сейв, сделанный под Modern (или смена опции в самой
 * комнате), держит в RAM нашу правку коллизии ST107 / ST206 и выключенную зону родной сценки-двери (её байт «вкл» в данных скрипта
 * комнаты) - с Original лестница оставалась без сценки: ✕ у верха ST206 ничего не делал. Пока идёт Original, наша правка коллизии
 * комнаты уходит назад к загруженной игрой, а зона двери, которую зарегистрировал скрипт комнаты, снова включается (байт файла
 * комнаты - 1) - только если наша правка там стоит, то есть зону выключили мы. Новая загрузка комнаты и так приходит без правок */
static void st_orig_room(uint8_t *r) {
    const int room = ru16(r, ST_ROOM);
    if ((room != R107 && room != R206) || ru16(r, ST_SCREEN) != 3) return;
    const uint32_t v = rd32(r, ST_G + 0x154u);
    const uint32_t c = ((v & 0xFFE00000u) == 0x80000000u) ? (v & 0x1FFFFFu) : 0;
    if (c < 0x10000u || c + 0x300u >= 0x200000u || !st_clips_ok(r)) return;
    const int st = room == R107 ? c107_state(r, c) : c206_state(r, c);
    if (st < 2 || (room == R206 && st != 3)) return;
    const uint32_t r5 = c + C_ROW(5), r11 = c + C_ROW(11);
    if (room == R107) {                                /* как c107_set с сейвом версии 1: всё - к состоянию 1 */
        memcpy(r + c + ST_F1, k_floor1, 20);
        r[r11] = 3; wr32(r, r11 + 4, 0x14u);
        r[r5] = 0; r[r5 + 1] = 0; wr32(r, r5 + 4, 0x14u); wr32(r, r5 + 8, 0xF0u);
        r[c + ST_B8 + 3] = 0;
        s_c107 = 0;
    } else {
        r[r11 + 1] = 7; wr32(r, r11 + 8, 0xE0u);
        s_c206 = 0;
    }
    const uint32_t rec = room == R107 ? st_door_rec(r, 9, k_z7_op) : st_door_rec(r, 6, k_z2_op);
    int zon = 0;
    if (rec && rd32(r, room == R107 ? ST_ZONE(7) : ST_ZONE(2)) == (0x80000000u | rec) && !r[rec + 0x13]) { r[rec + 0x13] = 1; zon = 1; }
    fprintf(stderr, "stairs: Stairs Behavior Original - ST%03X back as the game loaded it: our collision patch undone%s (state %d)\n",
            room, zon ? ", the stairs door scene zone on again" : "", st);
}

/* ---- вызов кода игры: оба входа - на входе функции (её кадра ещё нет), так что место под sp свободно; главный такт идёт на
 * стеке в scratchpad (sp 1F8003E0, 1 КБ на всё), поэтому кадр - на 0x30 ниже, как у самой проверки зон перед её вызовами;
 * 5-й аргумент - в sp + 0x10 этого кадра; регистры, GTE, hi/lo назад ---------------------------------------------------------- */
static void st_call(CPUState *cpu, void (*fn)(CPUState *), uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, int stk) {
    const uint32_t sp = cpu->gpr[29], pa = sp & 0x1FFFFFFFu;
    if (!((pa >= 0x10000u && pa < 0x200000u) || (pa >= 0x1F800200u && pa < 0x1F800400u))) {
        static int said = 0;
        if (said++ < 8) fprintf(stderr, "stairs: call refused - the stack %08X is neither RAM nor the top of the scratchpad\n", sp);
        return;
    }
    uint32_t keep[32], gd[32], gc[32];
    memcpy(keep, cpu->gpr, sizeof keep); memcpy(gd, cpu->gte_data, sizeof gd); memcpy(gc, cpu->gte_ctrl, sizeof gc);
    const uint32_t hi = cpu->hi, lo = cpu->lo, pc = cpu->pc;
    const uint32_t S = (sp - 0x30u) & ~7u;
    cpu->gpr[29] = S;
    if (stk >= 0) cpu->write_word(S + 0x10u, (uint32_t)stk);
    cpu->gpr[4] = a0; cpu->gpr[5] = a1; cpu->gpr[6] = a2; cpu->gpr[7] = a3;
    cpu->gpr[31] = 0x8004A5C4u;                        /* возврат - как из раннера задач в главном такте */
    s_busy = 1;
    fn(cpu);
    s_busy = 0;
    memcpy(cpu->gpr, keep, sizeof keep); memcpy(cpu->gte_data, gd, sizeof gd); memcpy(cpu->gte_ctrl, gc, sizeof gc);
    cpu->hi = hi; cpu->lo = lo; cpu->pc = pc;
}

/* ---- лестница ---------------------------------------------------------------------------------------------------------- */
/* линия кромок ступеней: пролёт 1 - 0 на z 2347 (кромка первой ступени z 2054 на -250) до -2000 на z 0; пролёт 2 - -2000 на
 * x 3000 (кромка первой ступени x 3300 на -2250) до -4250 на x 5700 */
static int ramp1(int z) { int d = 2347 - z; if (d < 0) d = 0; int y = -(d * 852) / 1000; return y < -2000 ? -2000 : y; }
static int ramp2(int x) { int d = x - 3000; if (d < 0) d = 0; int y = -2000 - (d * 833) / 1000; return y < -4250 ? -4250 : y; }
static int st_two(int act) { return act == ST_UP2 || act == ST_DOWN2; }
static int st_ramp(int act, int x, int z) { return st_two(act) ? ramp2(x) : ramp1(z); }
static int st_heading(int act) { return act == ST_UP1 ? 2048 : act == ST_UP2 ? 1024 : act == ST_DOWN2 ? 3072 : 0; }
static int st_clip_k(int act, int inj) { return ((act == ST_DOWN1 || act == ST_DOWN2) ? 2 : 0) + (inj ? 1 : 0); }
static int hd_diff(int a, int b) { int d = (a - b) & 4095; return d > 2048 ? 4096 - d : d; }
static int32_t approach(int32_t v, int32_t to, int32_t step) {
    return v < to ? (v + step > to ? to : v + step) : (v - step < to ? to : v - step);
}
static int32_t clamp32(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
/* подпись акта в RAM: режим 4, +0x152 = 2, +0x140 бит 15, +0x12C бит 4 */
static int st_sig(const uint8_t *r) {
    return r[ST_P + 0x3C] == 4 && ru16(r, ST_P + 0x152) == 2 && (ru16(r, ST_P + 0x140) & 0x8000) && (ru16(r, ST_P + 0x12C) & 0x10);
}
static int st_injured(const uint8_t *r) {                /* как родной драйвер: +0x1D7, минус один при +0x1C0 бит 3 */
    int inj = r[ST_P + 0x1D7];
    if (rd32(r, ST_P + 0x1C0) & 8u) inj--;
    return inj > 0 ? 1 : 0;
}
static void st_pos_write(uint8_t *r) {
    wr16(r, ST_P + 0x20, (s_x + 128) >> 8); wr16(r, ST_P + 0x22, (s_y + 128) >> 8); wr16(r, ST_P + 0x24, (s_z + 128) >> 8);
}
/* её состояние на акте и после него (как у родного драйвера) */
static void st_act_on(CPUState *cpu, uint8_t *r) {
    wr16(r, ST_P + 0x28, 0); wr16(r, ST_P + 0x2C, 0); /* как команда 0x37 (курс - за 6 тактов) */
    wr32(r, ST_P + 0x3C, 4u);
    wr16(r, ST_P + 0x152, 2);
    wr16(r, ST_P + 0x44, 0);
    wr16(r, ST_P + 0x140, ru16(r, ST_P + 0x140) | 0x8000);
    wr16(r, ST_P + 0x12C, ru16(r, ST_P + 0x12C) | 0x10);
    r[ST_P + 0x174] &= 0x7F;
    st_call(cpu, func_8004A840, 1, 2, 1, 0, -1);
    st_call(cpu, func_8004A840, 2, 0x12, 1, 0, -1);
}
static void st_act_off(CPUState *cpu, uint8_t *r) {
    wr32(r, ST_P + 0x3C, 1u);
    wr16(r, ST_P + 0x140, ru16(r, ST_P + 0x140) & 0x7FFF);
    wr16(r, ST_P + 0x152, 0);
    wr16(r, ST_P + 0x12C, ru16(r, ST_P + 0x12C) & 0xFFEF);
    r[ST_P + 0x174] |= 0x80;
    st_call(cpu, func_8004A840, 1, 2, 0, 0, -1);
    st_call(cpu, func_8004A840, 2, 0x12, 0, 0, -1);
}

static void st_start(CPUState *cpu, uint8_t *r, int act) {
    const int inj = st_injured(r);
    const int act0 = r[ST_P + 0x3D], nfr = r[ST_P + 0x78] + 1, fr = r[ST_P + 0x79];
    int start = 0;                                     /* фаза ходьбы -> фаза ступеней, как у родного драйвера */
    if (act0 == 1 || act0 == 5) start = fr * (inj ? 32 : 22) / (nfr ? nfr : 1);
    if (s_pre_start >= 0) { start = s_pre_start; s_pre_start = -1; }   /* смена комнаты на нажатии: фаза - с нажатия */
    const int k = st_clip_k(act, inj);
    s_h0 = ru16(r, ST_P + 0x2A) & 4095;
    st_act_on(cpu, r);
    st_call(cpu, func_80061094, ST_ANIM, k_clip[k].clip, 1, (uint32_t)(start & 0xFF), inj ? 6 : 4);
    r[ST_FL2 + 1] &= (uint8_t)~1u;                     /* защёлка ✕ (2,8) взята: родной зоне на этом нажатии не сработать */
    s_act = act; s_inj = inj; s_k = k; s_t = 0; s_door = 0; s_door_try = 0; s_door_done = 0;
    s_x = rd16(r, ST_P + 0x20) * 256; s_y = rd16(r, ST_P + 0x22) * 256; s_z = rd16(r, ST_P + 0x24) * 256;
    const int x = s_x >> 8, z = s_z >> 8;
    s_off = (s_y >> 8) - st_ramp(act, x, z);
    fprintf(stderr, "stairs: start %s in ST%03X at %d,%d,%d heading %d -> %d, injured %d, clip %08X from frame %d (her act was %d)\n",
            k_act_name[act], ru16(r, ST_ROOM), x, s_y >> 8, z, s_h0, st_heading(act), inj, k_clip[k].clip, start & 0xFF, act0);
}

static void st_finish(CPUState *cpu, uint8_t *r, int y) {
    wr16(r, ST_P + 0x2A, st_heading(s_act));
    st_act_off(cpu, r);
    wr16(r, ST_P + 0x22, y);
    const uint32_t mt = rd32(r, ST_P + 0x220);
    if ((mt & 0xFFE00000u) == 0x80000000u && (mt & 0x1FFFFFu) + 4u < 0x200000u)
        st_call(cpu, func_80060A20, ST_ANIM, rd32(r, mt & 0x1FFFFFu), 1, 10, -1);
    fprintf(stderr, "stairs: end %s in ST%03X at %d,%d,%d after %d ticks\n", k_act_name[s_act], ru16(r, ST_ROOM), s_x >> 8, y,
            s_z >> 8, s_t);
    s_act = ST_NONE;
    s_tail = 3;
    s_dbg_watch = 420;
    s_end_still = 1; s_end_room = ru16(r, ST_ROOM); s_end_x = (s_x + 128) >> 8; s_end_z = (s_z + 128) >> 8;
    if (s_end_ref_on < 0) {
        const char *e = getenv("DC_STAIRS_END_REF"); s_end_ref_on = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "stairs: after the act the place she stands at is taken from the game on the first 2 ticks (her own half step "
                "after the walk; DC_STAIRS_END_REF=0 - our count as before)\n");
    }
    s_end_ref = s_end_ref_on ? 2 : 0;
}

/* DC_ST107_DBG=1: строки о том, от чего зависит ввод (GS+64 бит 2 - пад игре нулём, слова пада, подсостояние, ранние выходы
 * проверки зон, флаги), и блок затемнения игры G+0x64 (шаг, уровень, направление, идёт, счётчик, вид) */
static int st_dbg_on(void) {
    if (s_dbg < 0) { const char *e = getenv("DC_ST107_DBG"); s_dbg = e && *e == '1'; }
    return s_dbg;
}
static void st_dbg_state(const uint8_t *r, char *out, size_t n) {
    const uint8_t *sp = memory_get_scratchpad_ptr();
    int gs64 = -1, ph = -1, pt = -1;
    if (sp) {
        const uint32_t gs = (sp[0] | (sp[1] << 8) | (sp[2] << 16) | ((uint32_t)sp[3] << 24)) & 0x1FFFFFu;
        if (gs > 0x1000u && gs + 68u < 0x200000u) gs64 = (int)rd32(r, gs + 64u);
        ph = sp[8] | (sp[9] << 8); pt = sp[10] | (sp[11] << 8);
    }
    snprintf(out, n, "gs64 %X pad %04X/%04X raw %04X/%04X mode %02X %02X %02X %02X 1C6 %d 5D %d 6D %d G40 %X 11E %d fl1 %08X fl2 %08X"
             " bios %02X %02X %02X%02X c238 %04X/%04X",
             gs64, ph & 0xFFFF, pt & 0xFFFF, ru16(r, 0xB1248u), ru16(r, 0xB124Au), r[ST_P + 0x3C], r[ST_P + 0x3D], r[ST_P + 0x3E],
             r[ST_P + 0x3F], (int8_t)r[ST_P + 0x1C6], r[ST_P + 0x5D], (int8_t)r[ST_G + 0x6D], rd32(r, ST_G + 0x40) & 0x20u,
             r[ST_P + 0x11E], rd32(r, ST_FL1), rd32(r, ST_FL2),
             r[0xB5700u], r[0xB5701u], r[0xB5702u], r[0xB5703u], ru16(r, 0xC2380u), ru16(r, 0xC2382u));
}
static void st_dbg_fade(const uint8_t *r, const char *what, int t) {
    static char last[96];
    char now[96];
    snprintf(now, sizeof now, "step %08X level %08X dir %d on %d cnt %d kind %d", rd32(r, ST_G + 0x64), rd32(r, ST_G + 0x68),
             r[ST_G + 0x6C], r[ST_G + 0x6D], r[ST_G + 0x6E], r[ST_G + 0x6F]);
    if (strcmp(now, last)) {
        fprintf(stderr, "stairs dbg: %s %3d: fade %s screen %d room %04X\n", what, t, now, ru16(r, ST_SCREEN), ru16(r, ST_ROOM));
        memcpy(last, now, sizeof last);
    }
}
static void st_dbg_watch(const uint8_t *r) {
    static char last[256];
    static int quiet = 0;
    if (!st_dbg_on()) return;
    if (s_fade_log > 0) { s_fade_log--; st_dbg_fade(r, "after the release", 90 - s_fade_log); }
    if (s_dbg_watch <= 0) return;
    s_dbg_watch--;
    char now[256];
    st_dbg_state(r, now, sizeof now);
    if (strcmp(now, last) || ++quiet >= 30) {
        fprintf(stderr, "stairs dbg: after the act %3d: %s pos %d,%d,%d hd %d lev %d zc %d\n", 420 - s_dbg_watch, now,
                rd16(r, ST_P + 0x20), rd16(r, ST_P + 0x22), rd16(r, ST_P + 0x24), ru16(r, ST_P + 0x2A) & 4095, r[ST_P + 0x48], s_zc);
        memcpy(last, now, sizeof last); quiet = 0; s_zc = 0;
    }
}

/* акт в RAM без нашего состояния (быстрая загрузка посреди акта) - принять по комнате, курсу и месту */
static int st_adopt(uint8_t *r, int room) {
    const int x = rd16(r, ST_P + 0x20), y = rd16(r, ST_P + 0x22), z = rd16(r, ST_P + 0x24), h = ru16(r, ST_P + 0x2A) & 4095;
    int act = ST_NONE;
    if (room == R107 && x >= 1050 && x <= 3050 && z >= -200 && z <= 2500 && y <= 0 && y >= -2000)
        act = hd_diff(h, 2048) < 64 ? ST_UP1 : hd_diff(h, 0) < 64 ? ST_DOWN1 : ST_NONE;
    else if (x >= 2900 && x <= 6300 && z >= -2000 && z <= 0 && y <= -1990 && y >= -4260)
        act = hd_diff(h, 1024) < 64 ? ST_UP2 : hd_diff(h, 3072) < 64 ? ST_DOWN2 : ST_NONE;
    if (act == ST_NONE) return 0;
    s_act = act; s_inj = st_injured(r); s_k = st_clip_k(act, s_inj); s_t = 100; s_off = 0; s_h0 = st_heading(act);
    s_door = 0; s_door_try = 0; s_door_done = 0;
    s_x = x * 256; s_y = y * 256; s_z = z * 256;
    fprintf(stderr, "stairs: took over %s in ST%03X at %d,%d,%d (a load in the middle of it)\n", k_act_name[act], room, x, y, z);
    return 1;
}

/* один такт акта (вход раннера задач - там, где родной драйвер) */
static void st_step(CPUState *cpu, uint8_t *r) {
    if (s_door) { st_pos_write(r); return; }          /* смена комнаты ждёт проверки зон: стоим */
    const int32_t v = s_inj ? 4736 : 6989;             /* 18.5 / 27.3 за такт */
    r[ST_P + 0x1C0] &= 0xFE;                           /* как родной драйвер: каждый такт */
    s_t++;
    const int off = s_t >= 8 ? 0 : s_off * (8 - s_t) / 8;
    {   /* поворот к лестнице за 6 тактов */
        const int h1 = st_heading(s_act);
        int d = (h1 - s_h0) & 4095;
        if (d > 2048) d -= 4096;
        wr16(r, ST_P + 0x2A, s_t >= 6 ? h1 : (s_h0 + d * s_t / 6) & 4095);
    }
    const int room = ru16(r, ST_ROOM);
    if (!st_two(s_act)) {
        s_z += s_act == ST_UP1 ? -v : v;
        s_x = approach(s_x, clamp32(s_x, 1400 * 256, 2650 * 256), 16 * 256);
        const int z = s_z >> 8;
        s_y = (ramp1(z) + off) * 256;
        if (s_act == ST_UP1 && z <= 0) { s_z = 0; s_y = -2000 * 256; st_pos_write(r); st_finish(cpu, r, -2000); return; }
        if (s_act == ST_DOWN1 && z >= 2368) { s_z = 2368 * 256; s_y = 0; st_pos_write(r); st_finish(cpu, r, 0); return; }
    } else {
        s_x += s_act == ST_UP2 ? v : -v;
        s_z = approach(s_z, clamp32(s_z, -1580 * 256, -420 * 256), 16 * 256);
        const int x = s_x >> 8;
        s_y = (ramp2(x) + off) * 256;
        if (s_act == ST_UP2 && x >= 5700) {
            if (x < 5800) s_x = 5700 * 256;
            s_y = -4250 * 256; st_pos_write(r); st_finish(cpu, r, -4250); return;
        }
        if (s_act == ST_DOWN2 && x <= 2970) { s_x = 2970 * 256; s_y = -2000 * 256; st_pos_write(r); st_finish(cpu, r, -2000); return; }
        if (!s_door_done && ((s_act == ST_UP2 && room == R107 && x >= 4350) || (s_act == ST_DOWN2 && room == R206 && x <= 4350)))
            s_door = 1;                                /* смена комнаты - на входе проверки зон этого такта, как у игры */
    }
    st_pos_write(r);
}

/* смена комнаты посреди пролёта 2: родной обработчик двери с копией записи родной двери лестницы, прибытие - её место */
static void st_door_go(CPUState *cpu, uint8_t *r) {
    const int room = ru16(r, ST_ROOM);
    const uint32_t src = room == R107 ? s_rec107 : s_rec206;
    const int to = room == R107 ? R206 : R107;
    if (!src || s_lr != 1) {
        s_door = 0; s_door_done = 1;
        fprintf(stderr, "stairs: no stairs door record in ST%03X - the walk goes on in this room\n", room);
        return;
    }
    const int x = (s_x + 128) >> 8, y = (s_y + 128) >> 8, z = (s_z + 128) >> 8, fr = r[ST_P + 0x79];
    memcpy(r + LR_DOOR, r + src, 44);
    r[LR_DOOR + 0x13] = 1;
    wr16(r, LR_DOOR + 0x1A, x); wr16(r, LR_DOOR + 0x1C, y); wr16(r, LR_DOOR + 0x1E, z);
    wr16(r, LR_DOOR + 0x20, st_heading(s_act));
    st_act_off(cpu, r);
    memcpy(r + ST_P + 0x34, r + ST_P + 0x20, 6);       /* как проверка зон перед обработчиком: прошлое место = место */
    g_dc_stairs_door = 1; s_door_wait = 0;
    st_call(cpu, func_8001AB50, 0x80000000u | LR_DOOR, 0, 0, 0, -1);
    if (ru16(r, ST_SCREEN) != 6) {                     /* не началась - акт назад, ещё раз в следующем такте */
        g_dc_stairs_door = 0;
        st_act_on(cpu, r);
        st_call(cpu, func_80061094, ST_ANIM, k_clip[s_k].clip, 1, (uint32_t)fr, 0);
        if (++s_door_try >= 30) { s_door = 0; s_door_done = 1; }
        if (s_door_try == 1 || !s_door)
            fprintf(stderr, "stairs: the door handler did not start the room change (screen %d)%s\n", ru16(r, ST_SCREEN),
                    s_door ? " - again next tick" : " - gave up, the walk goes on in this room");
        return;
    }
    s_pend = s_act; s_pend_room = to; s_pend_wait = 0; s_fr = fr;
    s_act = ST_NONE; s_door = 0; s_door_done = 1;
    s_fast = st_fast_ok(r); s_fast_t = 0; s_fast_room = to; s_fast_newfade = 0; s_fast_fades = 0; s_fast_scene = 0; s_fast_gate = 0;
    fprintf(stderr, "stairs: room change mid-flight - %s at %d,%d,%d clip frame %d, ST%03X -> ST%03X by the game's own door handler "
            "(shown as a burst%s)\n", k_act_name[s_pend], x, y, z, fr, room, to, s_fast ? ", fast" : "");
}

/* 24.11.2026 поздно, игрок: «давай все-таки перенесем смену комнаты на... на момент начала поднятия по второй лестнице. То есть
 * вот игрок жмет кнопку, да, и, соответственно, комната меняется, и Регина поднимается по второй лестнице. Сейчас она посередине
 * второй лестницы меняется, и это слишком очевидно, потому что есть подлаг». Теперь ✕ у подножия пролёта 2 (ST107) и у его верха
 * (ST206) сразу зовёт родной обработчик двери (копия записи двери лестницы): прибытие - её место и её курс. Её поза на нажатии
 * (клип, флаги, кадр) стоит, пока новую комнату не покажут, и только тогда начинается акт: смешивание в клип ступеней с фазы
 * ходьбы на нажатии, поворот к лестнице за 6 тактов - весь пролёт 2 идёт в одной комнате, подвисание приходится на нажатие, когда
 * она ещё стоит. Если обработчик смену не начал - акт здесь, смена посреди пролёта, как раньше.
 * DC_STAIRS_DOOR_AT_START=0 - смена посреди пролёта (x 4350), как было. */
static int st_door_at_start_on(void) {
    static int en = -1;
    if (en < 0) {
        const char *e = getenv("DC_STAIRS_DOOR_AT_START");
        en = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "stairs: flight 2 - the room changes %s (DC_STAIRS_DOOR_AT_START=%d)\n",
                en ? "on the Cross press, the walk starts in the new room once it is shown" : "mid-flight at x 4350, as before", en);
    }
    return en;
}
/* 1 - смена комнаты началась (акт - в новой комнате, st_resume / st_frozen_tick), 0 - нет (акт здесь, как раньше) */
static int st_door_pre(CPUState *cpu, uint8_t *r, int act) {
    const int room = ru16(r, ST_ROOM);
    const uint32_t src = room == R107 ? s_rec107 : s_rec206;
    const int to = room == R107 ? R206 : R107;
    if (!src || s_lr != 1) return 0;
    const int x = rd16(r, ST_P + 0x20), y = rd16(r, ST_P + 0x22), z = rd16(r, ST_P + 0x24), h = ru16(r, ST_P + 0x2A) & 4095;
    const int inj = st_injured(r), act0 = r[ST_P + 0x3D], nfr = r[ST_P + 0x78] + 1, fr = r[ST_P + 0x79];
    /* блок анимации P + 0x4C (func_80061094): +0x10 флаги, +0x28 клип + 8, +0x2C кадров, +0x2D кадр (при флаге 2 - кадров минус кадр) */
    const uint32_t clip = rd32(r, ST_P + 0x74) - 8u;
    const int flags = r[ST_P + 0x5C], cnt = r[ST_P + 0x78], cur = r[ST_P + 0x79];
    memcpy(r + LR_DOOR, r + src, 44);
    r[LR_DOOR + 0x13] = 1;
    wr16(r, LR_DOOR + 0x1A, x); wr16(r, LR_DOOR + 0x1C, y); wr16(r, LR_DOOR + 0x1E, z);
    wr16(r, LR_DOOR + 0x20, h);
    memcpy(r + ST_P + 0x34, r + ST_P + 0x20, 6);       /* как проверка зон перед обработчиком: прошлое место = место */
    g_dc_stairs_door = 1; s_door_wait = 0;
    st_call(cpu, func_8001AB50, 0x80000000u | LR_DOOR, 0, 0, 0, -1);
    if (ru16(r, ST_SCREEN) != 6) {
        g_dc_stairs_door = 0;
        fprintf(stderr, "stairs: the door handler did not start the room change on the press (screen %d) - the walk starts here, "
                "the room changes mid-flight\n", ru16(r, ST_SCREEN));
        return 0;
    }
    r[ST_FL2 + 1] &= (uint8_t)~1u;                     /* защёлка ✕ (2,8) взята: родной зоне на этом нажатии не сработать */
    s_x = x * 256; s_y = y * 256; s_z = z * 256; s_h0 = h;
    s_pre = act;
    s_pre_start = (act0 == 1 || act0 == 5) ? fr * (inj ? 32 : 22) / (nfr ? nfr : 1) : 0;
    s_pre_clip = (clip & 0xFFE00000u) == 0x80000000u ? clip : 0;
    s_pre_flags = flags; s_pre_frame = (flags & 2) ? cnt - cur : cur;
    s_pend = act; s_pend_room = to; s_pend_wait = 0; s_fr = 0;
    s_act = ST_NONE; s_door = 0; s_door_try = 0; s_door_done = 1;
    s_fast = st_fast_ok(r); s_fast_t = 0; s_fast_room = to; s_fast_newfade = 0; s_fast_fades = 0; s_fast_scene = 0; s_fast_gate = 0;
    fprintf(stderr, "stairs: room change on the press - %s at %d,%d,%d heading %d, ST%03X -> ST%03X by the game's own door handler "
            "(shown as a burst%s); her pose (clip %08X flags %d frame %d) stays until the new room is shown, then the walk starts "
            "from clip frame %d\n", k_act_name[act], x, y, z, h, room, to, s_fast ? ", fast" : "", s_pre_clip, flags, cur, s_pre_start);
    return 1;
}

/* новая комната: акт - с того же места, тем же клипом с того же кадра; стоит, пока показ держат */
static void st_resume(CPUState *cpu, uint8_t *r) {
    const int x = rd16(r, ST_P + 0x20), y = rd16(r, ST_P + 0x22), z = rd16(r, ST_P + 0x24);
    const int sx = (s_x + 128) >> 8, sz = (s_z + 128) >> 8;
    const int act = s_pend;
    s_pend = ST_NONE;
    if (iabs(x - sx) > 300 || iabs(z - sz) > 300) {
        fprintf(stderr, "stairs: she arrived at %d,%d,%d, not at %d,%d - the walk is dropped\n", x, y, z, sx, sz);
        s_pre = ST_NONE; s_pre_start = -1;
        st_fast_done("dropped");
        return;
    }
    if (s_pre) {                                       /* смена на нажатии: акта ещё нет - стоит, как стояла на нажатии, до показа */
        st_act_on(cpu, r);
        wr16(r, ST_P + 0x2A, s_h0);
        st_pos_write(r);
        memcpy(r + ST_P + 0x34, r + ST_P + 0x20, 6);
        if (s_pre_clip) st_call(cpu, func_80061094, ST_ANIM, s_pre_clip, (uint32_t)s_pre_flags, (uint32_t)s_pre_frame, 0);
        s_frozen = 1; s_frz_t = 0; s_frz_fade = 0; s_ready = 0;
        fprintf(stderr, "stairs: ST%03X is in - she stands at %d,%d,%d heading %d (the game put her at %d,%d,%d), her pose held until "
                "the room is shown, then %s starts\n", ru16(r, ST_ROOM), sx, (s_y + 128) >> 8, sz, s_h0, x, y, z, k_act_name[act]);
        return;
    }
    s_act = act; s_door = 0; s_door_done = 1;
    st_act_on(cpu, r);
    wr16(r, ST_P + 0x2A, st_heading(act));
    st_pos_write(r);
    memcpy(r + ST_P + 0x34, r + ST_P + 0x20, 6);
    st_call(cpu, func_80061094, ST_ANIM, k_clip[s_k].clip, 1, (uint32_t)s_fr, 0);
    s_frozen = 1; s_frz_t = 0; s_frz_fade = 0; s_ready = 0;
    fprintf(stderr, "stairs: %s goes on in ST%03X at %d,%d,%d (the game put her at %d,%d,%d), clip frame %d - held until the room "
            "is shown\n", k_act_name[act], ru16(r, ST_ROOM), sx, (s_y + 128) >> 8, sz, x, y, z, s_fr);
}
static void st_frozen_tick(CPUState *cpu, uint8_t *r) {
    s_frz_t++;
    if (!st_sig(r)) {                                  /* начало новой комнаты сбросило её состояние акта - вернуть */
        static int said = 0;
        if (said++ < 4) fprintf(stderr, "stairs: the act state was reset by the new room (tick %d, mode %d) - set again\n", s_frz_t,
                                r[ST_P + 0x3C]);
        st_act_on(cpu, r);
    }
    r[ST_P + 0x1C0] &= 0xFE;
    wr16(r, ST_P + 0x2A, s_pre ? s_h0 : st_heading(s_act));
    st_pos_write(r);
    memcpy(r + ST_P + 0x34, r + ST_P + 0x20, 6);
    if (!s_pre) st_call(cpu, func_80061094, ST_ANIM, k_clip[s_k].clip, 1, (uint32_t)s_fr, 0);   /* поза - кадр двери */
    else if (s_pre_clip)                               /* смена на нажатии: поза нажатия */
        st_call(cpu, func_80061094, ST_ANIM, s_pre_clip, (uint32_t)s_pre_flags, (uint32_t)s_pre_frame, 0);
    const int on = r[ST_G + 0x6D], lv = ru16(r, ST_G + 0x6A), kind = r[ST_G + 0x6F];
    if (on) s_frz_fade = 1;
    if (st_dbg_on()) st_dbg_fade(r, "held", s_frz_t);
    /* быстрый путь: высветление новой комнаты могло кончиться (в следующем такте) раньше, чем мы его увидели здесь */
    const int fade_seen = s_frz_fade || (s_fast && s_fast_newfade);
    if (!s_ready && ((!on && lv == 0 && kind == 0 && fade_seen) || s_frz_t >= 60)) {
        s_ready = 1;
        fprintf(stderr, "stairs: the new room is ready after %d ticks (%s)\n", s_frz_t,
                fade_seen ? "the game's fade is over" : "no fade seen - 60 ticks");
        st_fast_done("over");
    }
    if ((s_ready && !dc_door_display_held()) || s_frz_t > 600) {
        s_frozen = 0;
        s_fade_log = 90;
        fprintf(stderr, "stairs: released after %d ticks%s - the walk %s\n", s_frz_t, s_frz_t > 600 ? " (cap)" : "",
                s_pre ? "starts" : "goes on");
        if (s_pre) {                                   /* смена на нажатии: акт - сейчас, в показанной комнате */
            const int act = s_pre;
            s_pre = ST_NONE;
            st_start(cpu, r, act);
            s_door_done = 1;
        }
    }
}

/* ===== ВЕРСИЯ 3 (25.11.2026 поздно, DC_STAIRS_PLAY): ВСЯ ЛЕСТНИЦА - ОДИН АКТ В ИГРЕ, СМЕНА КОМНАТЫ ОДНА ============================
 * Игрок (слот 37): «в начале каждого куска лестницы, и в конце каждого куска лестницы есть какой-то подгруз... Ты можешь просто
 * убрать все эти нафиг подгрузы, все эти 4 подгруза, и, ну, оставить только один необходимый, когда Регина, собственно, переходит
 * в другую комнату... Пусть Регина поднимается в этой комнате по лестнице. Все». Причина «подгрузов»: каждый из 4 актов версий 1-2
 * ставил режим 4, +0x152 = 2 и флаг (1,2) (GS+64 бит 2) - для рантайма это сцена (dc_scripted_now, dc_cut_camera, dc_hands_off,
 * scene_ourcam_walk), и на входе и выходе каждого пролёта правила камеры и показа переключались.
 * Теперь весь подъём (пролёт 1, площадка, пролёт 2) и весь спуск - один акт в режиме 1:
 *  - режим 1, действие 1 (ходьба), +0x152 = 0, флага (1,2) нет. Обработчик режима 1 у Регины на акте - шаг анимации действия 0
 *    режима 4 (0x80053BC4 - ровно то, что делал акт версий 1-2; хук генкода в func_8004D034 - dc_stairs_mode_fn); пад игре - нулём,
 *    как при флаге (1,2), но без флага в RAM (хук в func_8001DAE8 - dc_stairs_pad_off). +0x140 бит 15, +0x12C бит 4, флаг (2,0x12)
 *    и +0x174 бит 7 - как у родного драйвера; корневое движение +0x40..+0x44 - ноль, место пишем сами на входе функции пола;
 *  - площадка - четверть эллипса с центром (3000, 0) от верха пролёта 1 к подножию пролёта 2 (вниз - обратно), клип ходьбы игры
 *    ([[P+0x220]+4]) с той же фазы, скорость - ходьба игры (0x80018790 по ране +0x1D7), разгон от скорости ступеней и торможение к
 *    ней за 6 тактов; курс - по касательной (стыки с пролётами без излома); колонну площадки обходит снос по x на пролёте 1 вверх;
 *  - смена комнаты одна: вверх - на верхней ступени (x 5700, ST107 -> ST206, весь подъём в ST107), вниз - на нажатии у верха
 *    ST206 (весь спуск в ST107, как было);
 *  - конец акта - стойка самой игры (режим 1, действие 0, подсостояние 0, смешивание 10);
 *  - рантайм на акте (dc_stairs_drive_now): рулёжка уступает (main.cpp dc_ots_game_yield), трим курса молчит, быстрые слоты
 *    закрыты (dc_quickslots.c). Правила по dc_stairs_act_now (лаг камеры и по высоте, прогон смены комнаты, удержание точки
 *    слежения после конца) - как были.
 *  - 26.11.2026 ночь: длина камеры на акте - по кнопке бега, и на развороте после акта бег держится (memory.c,
 *    DC_STAIRS_PLAY_RUNCAM); смена комнаты на акте - без хвоста замка пада (main.cpp, DC_STAIRS_PLAY_NOTAIL); у края лестницы
 *    акт - со второго такта удержания вперёд (st_zone_entry, DC_STAIRS_PLAY_EDGE).
 * DC_STAIRS_PLAY=0 - четыре акта по пролётам в режиме 4, как было (версии 1-2). */
enum { PL_NONE = 0, PL_UP, PL_DOWN };
static int s_play_on = -1;
static int s_pl = PL_NONE;                     /* акт версии 3: весь подъём / весь спуск; PL_NONE - акта нет */
/* 21.12.2026: Stairs Behavior - сейчас ли наша лестница ST107 / ST206 (g_dc_stairs_modern); новое значение - только без акта */
static int st_live(void) {
    const int want = g_dc_stairs_modern ? 1 : 0;
    if (want != s_live && s_act == ST_NONE && s_pend == ST_NONE && s_pre == ST_NONE && !s_frozen && s_tail <= 0 && s_pl == PL_NONE) {
        if (s_live >= 0 || !want)
            fprintf(stderr, "stairs: Stairs Behavior %s - %s\n", want ? "Modern" : "Original",
                    want ? "the ST107/ST206 staircase in play, forward held at stairs starts the walk"
                         : "the ST107/ST206 staircase plays the game's door scenes, stairs start only by the Cross");
        s_live = want;
    }
    return s_live == 1;
}
static int32_t s_pl_v = 0;                     /* скорость на площадке, 1/256 за такт */
static int s_pl_brake = 0, s_pl_tt = 0, s_pl_h = 0, s_pl_f3f = 0;   /* торможение; тактов на ступенях; курс; такт до сброса +0x3F */
static float s_pl_th = 0.f, s_pl_ax = 0.f, s_pl_az = 0.f;           /* площадка: угол и полуоси эллипса с центром (3000, 0) */
#define PL_PI2    1.5707963f
#define PL_VST(i) ((i) ? 4736 : 6989)          /* скорость на ступенях: 18.5 / 27.3 за такт (как у версий 1-2) */

static int st_play_on(void) {
    if (s_play_on < 0) {
        const char *e = getenv("DC_STAIRS_PLAY");
        s_play_on = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "stairs: %s (DC_STAIRS_PLAY=%d)\n", s_play_on
                ? "the whole climb and the whole descent is one walk in play (mode 1, the game's pad zero): flight 1, a landing arc with "
                  "the game's walk, flight 2; one room change (up - on the top step, down - on the press)"
                : "four acts by flights in mode 4, as before", s_play_on);
    }
    return s_play_on;
}
/* подпись акта версии 3 в RAM: режим 1, действие 1, +0x140 бит 15, +0x12C бит 4 */
static int pl_sig(const uint8_t *r) {
    return r[ST_P + 0x3C] == 1 && r[ST_P + 0x3D] == 1 && (ru16(r, ST_P + 0x140) & 0x8000) && (ru16(r, ST_P + 0x12C) & 0x10);
}
/* её состояние на акте: ходьба в режиме 1; биты и флаг (2,0x12) - как у родного драйвера; корневого движения нет */
static void pl_state_on(CPUState *cpu, uint8_t *r) {
    wr32(r, ST_P + 0x3C, 0x00010101u);                 /* режим 1, действие 1, подсостояние 1 */
    wr16(r, ST_P + 0x152, 0);
    wr16(r, ST_P + 0x28, 0); wr16(r, ST_P + 0x2C, 0); /* как команда 0x37 */
    wr16(r, ST_P + 0x40, 0); wr16(r, ST_P + 0x42, 0); wr16(r, ST_P + 0x44, 0);
    wr16(r, ST_P + 0x140, ru16(r, ST_P + 0x140) | 0x8000);
    wr16(r, ST_P + 0x12C, ru16(r, ST_P + 0x12C) | 0x10);
    r[ST_P + 0x174] &= 0x7F;
    if (!(rd32(r, ST_FL2) & 0x40000u)) st_call(cpu, func_8004A840, 2, 0x12, 1, 0, -1);
}
/* снять биты лестницы и флаг (2,0x12); режим и действие - как есть */
static void pl_bits_off(CPUState *cpu, uint8_t *r) {
    if (ru16(r, ST_P + 0x140) & 0x8000) {
        wr16(r, ST_P + 0x140, ru16(r, ST_P + 0x140) & 0x7FFF);
        wr16(r, ST_P + 0x12C, ru16(r, ST_P + 0x12C) & 0xFFEF);
        r[ST_P + 0x174] |= 0x80;
    }
    if (rd32(r, ST_FL2) & 0x40000u) st_call(cpu, func_8004A840, 2, 0x12, 0, 0, -1);
}
/* стойка игры: режим 1, действие 0, подсостояние 0, смешивание в покой 10 (+0x3F - 1; через такт +0x3F снова 0, как после версий 1-2) */
static void pl_state_off(CPUState *cpu, uint8_t *r) {
    wr32(r, ST_P + 0x3C, 0x0B000001u);
    wr16(r, ST_P + 0x152, 0);
    wr16(r, ST_P + 0x40, 0); wr16(r, ST_P + 0x42, 0); wr16(r, ST_P + 0x44, 0);
    pl_bits_off(cpu, r);
    s_pl_f3f = 1;
}
/* клип ходьбы игры: [[P+0x220] + 4] (таблица движений, [0] - покой) */
static uint32_t pl_walk_clip(const uint8_t *r) {
    const uint32_t mt = rd32(r, ST_P + 0x220);
    if ((mt & 0xFFE00000u) != 0x80000000u || (mt & 0x1FFFFFu) + 8u >= 0x200000u) return 0;
    const uint32_t c = rd32(r, (mt & 0x1FFFFFu) + 4u);
    if ((c & 0xFFE00000u) != 0x80000000u || (c & 0x1FFFFFu) + 8u >= 0x200000u) return 0;
    return c;
}
/* скорость ходьбы игры (0x80018790: 54 / 46 / 35 по ране +0x1D7), 1/256 за такт */
static int32_t pl_walk_speed(const uint8_t *r) {
    int k = r[ST_P + 0x1D7];
    if (k > 2) k = 2;
    int v = rd16(r, (0x80018790u & 0x1FFFFFu) + 2u * (uint32_t)k);   /* 12.12.2026: полный адрес - порт находит таблицу в exe версии */
    if (v < 20 || v > 120) v = 54;
    return (int32_t)v * 256;
}
/* клип с той же фазы: кадр нового = кадр прежнего * кадров нового / кадров прежнего */
static void pl_clip_to(CPUState *cpu, uint8_t *r, uint32_t clip, int blend) {
    if (!clip) return;
    const int nfr = r[ST_P + 0x78] + 1, fr = r[ST_P + 0x79], n = r[(clip & 0x1FFFFFu) + 4] + 1;
    int start = fr * n / (nfr > 0 ? nfr : 1);
    if (start >= n) start = n - 1;
    if (start < 0) start = 0;
    st_call(cpu, func_80061094, ST_ANIM, clip, 1, (uint32_t)start, blend);
}
/* площадка: x = 3000 - ax cos(th), z = -az sin(th); вверх th 0 -> pi/2, вниз pi/2 -> 0 */
static float pl_arc_ds(float th) {                     /* |d(x,z)/d th| */
    const float a = s_pl_ax * sinf(th), b = s_pl_az * cosf(th);
    const float d = sqrtf(a * a + b * b);
    return d < 1.f ? 1.f : d;
}
static void pl_arc_put(void) {
    s_x = (int32_t)lrintf((3000.f - s_pl_ax * cosf(s_pl_th)) * 256.f);
    s_z = (int32_t)lrintf(-s_pl_az * sinf(s_pl_th) * 256.f);
    s_y = -2000 * 256;
}
static int pl_arc_heading(void) {                      /* по касательной: вверх (ax sin, -az cos), вниз - обратно */
    float tx = s_pl_ax * sinf(s_pl_th), tz = -s_pl_az * cosf(s_pl_th);
    if (s_pl != PL_UP) { tx = -tx; tz = -tz; }
    return (int)lrintf(atan2f(tx, tz) * (4096.f / 6.2831853f)) & 4095;
}
static float pl_arc_left(void) {                       /* длина дуги до её конца */
    const float end = s_pl == PL_UP ? PL_PI2 : 0.f, span = end - s_pl_th;
    float len = 0.f;
    for (int i = 0; i < 16; i++) len += pl_arc_ds(s_pl_th + span * ((float)i + 0.5f) / 16.f);
    return len * fabsf(span) / 16.f;
}
/* пройти по дуге d ед. (8 подшагов); вернуть остаток за концом дуги (>= 0) или -1 - дуга не кончилась */
static float pl_arc_move(float d) {
    const float dir = s_pl == PL_UP ? 1.f : -1.f, end = s_pl == PL_UP ? PL_PI2 : 0.f, ds = d / 8.f;
    for (int i = 0; i < 8; i++) {
        const float sp = pl_arc_ds(s_pl_th + dir * 0.5f * ds / pl_arc_ds(s_pl_th));
        const float nt = s_pl_th + dir * ds / sp;
        if (dir * (nt - end) >= 0.f) {
            float rem = ds - fabsf(end - s_pl_th) * sp;
            if (rem < 0.f) rem = 0.f;
            s_pl_th = end;
            return rem + ds * (float)(7 - i);
        }
        s_pl_th = nt;
    }
    return -1.f;
}
/* скорость на площадке: разгон от скорости ступеней к ходьбе игры за 6 тактов; торможение к скорости ступеней - когда остаток дуги
 * не больше пути торможения */
static void pl_land_speed(const uint8_t *r) {
    const int32_t vst = PL_VST(s_inj);
    int32_t vw = pl_walk_speed(r);
    if (vw < vst) vw = vst;
    int32_t acc = (vw - vst) / 6;
    if (acc < 64) acc = 64;
    if (!s_pl_brake && s_pl_v > vst) {
        float need = 0.f;
        for (int32_t v = s_pl_v - acc;; v -= acc) {
            if (v <= vst) { need += (float)vst / 256.f; break; }
            need += (float)v / 256.f;
        }
        if (pl_arc_left() <= need) s_pl_brake = 1;
    }
    if (s_pl_brake) s_pl_v = s_pl_v - acc > vst ? s_pl_v - acc : vst;
    else s_pl_v = s_pl_v + acc < vw ? s_pl_v + acc : vw;
}
/* к [lo, hi]: d/8 за такт, не больше 16 ед. (1/256) */
static int32_t pl_drift(int32_t v, int32_t lo, int32_t hi) {
    const int32_t d = clamp32(v, lo, hi) - v;
    if (d > -256 && d < 256) return v + d;
    int32_t s = d / 8;
    if (s > 16 * 256) s = 16 * 256;
    if (s < -16 * 256) s = -16 * 256;
    if (s > -256 && s < 256) s = d > 0 ? 256 : -256;
    return v + s;
}
static int pl_turn(int h1) {                           /* к курсу пролёта от s_h0 за 6 тактов куска */
    int d = (h1 - s_h0) & 4095;
    if (d > 2048) d -= 4096;
    return s_t >= 6 ? h1 : (s_h0 + d * s_t / 6) & 4095;
}

/* начало акта (✕ или удержание вперёд в триггере; после показа новой комнаты на спуске) */
static void pl_begin(CPUState *cpu, uint8_t *r, int act) {
    const int inj = st_injured(r);
    const int act0 = r[ST_P + 0x3D], nfr = r[ST_P + 0x78] + 1, fr = r[ST_P + 0x79];
    const int k = st_clip_k(act, inj), n = k_clip[k].n + 1;
    int start = 0;                                     /* фаза ходьбы -> фаза ступеней, как у родного драйвера */
    if (act0 == 1 || act0 == 5) start = fr * n / (nfr ? nfr : 1);
    if (s_pre_start >= 0) { start = s_pre_start; s_pre_start = -1; }   /* смена комнаты на нажатии: фаза - с нажатия */
    if (start >= n) start = n - 1;
    s_h0 = ru16(r, ST_P + 0x2A) & 4095;
    s_pl = (act == ST_UP1 || act == ST_UP2) ? PL_UP : PL_DOWN;
    pl_state_on(cpu, r);
    st_call(cpu, func_80061094, ST_ANIM, k_clip[k].clip, 1, (uint32_t)start, inj ? 6 : 4);
    r[ST_FL2 + 1] &= (uint8_t)~1u;                     /* защёлка ✕ (2,8) взята: родной зоне на этом нажатии не сработать */
    s_act = act; s_inj = inj; s_k = k; s_t = 0; s_pl_tt = 0; s_door = 0; s_door_try = 0; s_door_done = 0;
    s_pl_v = PL_VST(inj); s_pl_brake = 0; s_pl_h = s_h0;
    s_x = rd16(r, ST_P + 0x20) * 256; s_y = rd16(r, ST_P + 0x22) * 256; s_z = rd16(r, ST_P + 0x24) * 256;
    s_off = (s_y >> 8) - st_ramp(act, s_x >> 8, s_z >> 8);
    s_end_still = 0; s_tail = 0;
    fprintf(stderr, "stairs: start of the walk %s with %s in ST%03X at %d,%d,%d heading %d -> %d, injured %d, clip %08X from frame %d "
            "(her act was %d) - mode 1, the game's pad zero\n", s_pl == PL_UP ? "up" : "down", k_act_name[act], ru16(r, ST_ROOM),
            s_x >> 8, s_y >> 8, s_z >> 8, s_h0, st_heading(act), inj, k_clip[k].clip, start, act0);
}
/* площадка: от конца пролёта (s_x, s_z) по эллипсу, клип ходьбы игры с той же фазы; over - путь за концом пролёта в этом такте */
static void pl_land_begin(CPUState *cpu, uint8_t *r, float over) {
    const float x = (float)s_x / 256.f, z = (float)s_z / 256.f;
    if (s_pl == PL_UP) {                               /* от верха пролёта 1 (x1, 0): ax = 3000 - x1 точно */
        s_pl_ax = 3000.f - x;
        if (s_pl_ax < 300.f) s_pl_ax = 300.f;
        s_pl_az = s_pl_ax < 420.f ? 420.f : s_pl_ax > 1580.f ? 1580.f : s_pl_ax;
        s_pl_th = 0.f;
    } else {                                           /* от подножия пролёта 2 (3000, z2): az = -z2 точно */
        s_pl_az = -z;
        if (s_pl_az < 300.f) s_pl_az = 300.f;
        s_pl_ax = s_pl_az < 350.f ? 350.f : s_pl_az > 1100.f ? 1100.f : s_pl_az;
        s_pl_th = PL_PI2;
    }
    s_act = ST_LAND; s_t = 0; s_off = 0; s_pl_brake = 0; s_pl_v = PL_VST(s_inj);
    const uint32_t wc = pl_walk_clip(r);
    pl_clip_to(cpu, r, wc, s_inj ? 6 : 4);
    fprintf(stderr, "stairs: landing arc %s from %.0f,%.0f (axes %.0f x %.0f), the game's walk clip %08X at %.1f a tick\n",
            s_pl == PL_UP ? "up" : "down", x, z, s_pl_ax, s_pl_az, wc, (double)pl_walk_speed(r) / 256.0);
    if (over > 0.f) (void)pl_arc_move(over);
    pl_arc_put();
}
/* конец дуги: пролёт 2 вверх / пролёт 1 вниз - клип ступеней с той же фазы, rem - путь за концом дуги; вернуть курс */
static int pl_flight_begin(CPUState *cpu, uint8_t *r, float rem) {
    const int act = s_pl == PL_UP ? ST_UP2 : ST_DOWN1;
    const int k = st_clip_k(act, s_inj);
    pl_clip_to(cpu, r, k_clip[k].clip, s_inj ? 6 : 4);
    s_act = act; s_k = k; s_t = 0; s_off = 0; s_h0 = st_heading(act); s_pl_v = PL_VST(s_inj);
    const int32_t d = (int32_t)lrintf(rem * 256.f);
    if (act == ST_UP2) { s_x = 3000 * 256 + d; s_y = ramp2(s_x >> 8) * 256; }
    else { s_z = d; s_y = ramp1(s_z >> 8) * 256; }
    fprintf(stderr, "stairs: %s from the landing at %d,%d,%d\n", k_act_name[act], s_x >> 8, s_y >> 8, s_z >> 8);
    return s_h0;
}
/* конец акта - стойка игры */
static void pl_finish(CPUState *cpu, uint8_t *r, int y, int h) {
    const int dir = s_pl;
    wr16(r, ST_P + 0x2A, h & 4095);
    pl_state_off(cpu, r);
    wr16(r, ST_P + 0x22, y);
    fprintf(stderr, "stairs: end of the walk %s (%s) in ST%03X at %d,%d,%d heading %d, %d ticks on the stairs - the game's stand\n",
            dir == PL_UP ? "up" : "down", k_act_name[s_act], ru16(r, ST_ROOM), (s_x + 128) >> 8, y, (s_z + 128) >> 8, h & 4095, s_pl_tt);
    s_act = ST_NONE; s_pl = PL_NONE; s_door = 0;
    s_tail = 0;
    s_dbg_watch = 420;
    s_end_still = 1; s_end_room = ru16(r, ST_ROOM); s_end_x = (s_x + 128) >> 8; s_end_z = (s_z + 128) >> 8;
    if (s_end_ref_on < 0) {
        const char *e = getenv("DC_STAIRS_END_REF"); s_end_ref_on = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "stairs: after the act the place she stands at is taken from the game on the first 2 ticks (her own half step "
                "after the walk; DC_STAIRS_END_REF=0 - our count as before)\n");
    }
    s_end_ref = s_end_ref_on ? 2 : 0;
}
/* акт снят: биты и флаг (2,0x12) назад; stand - ещё и стойка игры (если она в нашей ходьбе) */
static void pl_drop(CPUState *cpu, uint8_t *r, const char *why, int stand) {
    if (s_pl != PL_NONE) {
        fprintf(stderr, "stairs: the walk %s dropped - %s (ST%03X at %d,%d,%d, mode %d act %d, B93DE %d B93AA %d)\n",
                s_pl == PL_UP ? "up" : "down", why, ru16(r, ST_ROOM), rd16(r, ST_P + 0x20), rd16(r, ST_P + 0x22), rd16(r, ST_P + 0x24),
                r[ST_P + 0x3C], r[ST_P + 0x3D], ru16(r, ST_P + 0x152), r[ST_P + 0x11E]);
        if (stand && r[ST_P + 0x3C] == 1 && r[ST_P + 0x3D] == 1) pl_state_off(cpu, r);
        else pl_bits_off(cpu, r);
    }
    s_act = ST_NONE; s_pl = PL_NONE; s_door = 0; s_pend = ST_NONE; s_frozen = 0; s_pre = ST_NONE; s_pre_start = -1;
}
/* один такт акта (вход раннера задач) */
static void pl_step(CPUState *cpu, uint8_t *r) {
    if (s_door) { st_pos_write(r); return; }          /* смена комнаты ждёт проверки зон: стоим */
    const int32_t vst = PL_VST(s_inj);
    const int room = ru16(r, ST_ROOM);
    r[ST_P + 0x1C0] &= 0xFE;                           /* как родной драйвер: каждый такт */
    s_t++; s_pl_tt++;
    int h;
    if (s_act == ST_LAND) {
        pl_land_speed(r);
        const float rem = pl_arc_move((float)s_pl_v / 256.f);
        pl_arc_put();
        h = pl_arc_heading();
        if (rem >= 0.f) h = pl_flight_begin(cpu, r, rem);
    } else if (!st_two(s_act)) {                       /* пролёт 1 */
        const int off = s_t >= 8 ? 0 : s_off * (8 - s_t) / 8;
        s_z += s_act == ST_UP1 ? -vst : vst;
        s_x = s_act == ST_UP1 ? pl_drift(s_x, 1900 * 256, 2650 * 256) : pl_drift(s_x, 1400 * 256, 2650 * 256);
        s_y = (ramp1(s_z >> 8) + off) * 256;
        h = pl_turn(st_heading(s_act));
        if (s_act == ST_UP1 && s_z <= 0) {             /* верх пролёта 1 - площадка с того же такта */
            const float over = (float)(-s_z) / 256.f;
            s_z = 0; s_y = -2000 * 256;
            pl_land_begin(cpu, r, over);
            h = pl_arc_heading();
        } else if (s_act == ST_DOWN1 && s_z >= 2368 * 256) {
            s_z = 2368 * 256; s_y = 0;
            wr16(r, ST_P + 0x2A, h);
            st_pos_write(r);
            pl_finish(cpu, r, 0, h);
            return;
        }
    } else {                                           /* пролёт 2 */
        const int off = s_t >= 8 ? 0 : s_off * (8 - s_t) / 8;
        s_x += s_act == ST_UP2 ? vst : -vst;
        s_z = pl_drift(s_z, -1580 * 256, -420 * 256);
        s_y = (ramp2(s_x >> 8) + off) * 256;
        h = pl_turn(st_heading(s_act));
        if (s_act == ST_UP2 && s_x >= 5700 * 256) {    /* верхняя ступень: в ST107 - смена комнаты, иначе конец */
            s_x = 5700 * 256; s_y = -4250 * 256;
            if (room == R107 && !s_door_done) s_door = 1;   /* на входе проверки зон этого такта, как у игры */
            else {
                wr16(r, ST_P + 0x2A, h);
                st_pos_write(r);
                pl_finish(cpu, r, -4250, h);
                return;
            }
        } else if (s_act == ST_DOWN2 && s_x <= 3000 * 256) {   /* подножие пролёта 2 - площадка с того же такта */
            const float over = (float)(3000 * 256 - s_x) / 256.f;
            s_x = 3000 * 256; s_y = -2000 * 256;
            pl_land_begin(cpu, r, over);
            h = pl_arc_heading();
        } else if (s_act == ST_DOWN2 && room == R206 && !s_door_done && s_x <= 4350 * 256)
            s_door = 1;                                /* запас: смена на нажатии не началась - посреди пролёта, как в версии 2 */
    }
    s_pl_h = h;
    wr16(r, ST_P + 0x2A, h);
    st_pos_write(r);
}
/* смена комнаты акта: родной обработчик двери с копией записи родной двери лестницы, прибытие - её место и курс */
static void pl_door_go(CPUState *cpu, uint8_t *r) {
    const int room = ru16(r, ST_ROOM);
    const uint32_t src = room == R107 ? s_rec107 : s_rec206;
    const int to = room == R107 ? R206 : R107;
    if (!src || s_lr != 1) {
        s_door = 0; s_door_done = 1;
        fprintf(stderr, "stairs: no stairs door record in ST%03X - the walk goes on in this room\n", room);
        return;
    }
    const int x = (s_x + 128) >> 8, y = (s_y + 128) >> 8, z = (s_z + 128) >> 8, fr = r[ST_P + 0x79], h = s_pl_h & 4095;
    memcpy(r + LR_DOOR, r + src, 44);
    r[LR_DOOR + 0x13] = 1;
    wr16(r, LR_DOOR + 0x1A, x); wr16(r, LR_DOOR + 0x1C, y); wr16(r, LR_DOOR + 0x1E, z);
    wr16(r, LR_DOOR + 0x20, h);
    pl_bits_off(cpu, r);                               /* как перед дверью версии 2: без битов и флага лестницы (режим 1 и так) */
    memcpy(r + ST_P + 0x34, r + ST_P + 0x20, 6);       /* как проверка зон перед обработчиком: прошлое место = место */
    g_dc_stairs_door = 1; s_door_wait = 0;
    st_call(cpu, func_8001AB50, 0x80000000u | LR_DOOR, 0, 0, 0, -1);
    if (ru16(r, ST_SCREEN) != 6) {                     /* не началась - ещё раз в следующем такте */
        g_dc_stairs_door = 0;
        pl_state_on(cpu, r);
        if (++s_door_try >= 30) { s_door = 0; s_door_done = 1; }
        if (s_door_try == 1 || !s_door)
            fprintf(stderr, "stairs: the door handler did not start the room change (screen %d)%s\n", ru16(r, ST_SCREEN),
                    s_door ? " - again next tick" : " - gave up, the walk ends in this room");
        return;
    }
    s_pend = s_act; s_pend_room = to; s_pend_wait = 0; s_fr = fr;
    s_act = ST_NONE; s_door = 0; s_door_done = 1;
    s_fast = st_fast_ok(r); s_fast_t = 0; s_fast_room = to; s_fast_newfade = 0; s_fast_fades = 0; s_fast_scene = 0; s_fast_gate = 0;
    fprintf(stderr, "stairs: the one room change of the walk - %s at %d,%d,%d heading %d clip frame %d, ST%03X -> ST%03X by the game's "
            "own door handler (shown as a burst%s)\n", k_act_name[s_pend], x, y, z, h, fr, room, to, s_fast ? ", fast" : "");
}
/* новая комната: стоит с позой двери (вверх - кадр ступеней, вниз - поза нажатия), пока показ держат */
static void pl_resume(CPUState *cpu, uint8_t *r) {
    const int x = rd16(r, ST_P + 0x20), y = rd16(r, ST_P + 0x22), z = rd16(r, ST_P + 0x24);
    const int sx = (s_x + 128) >> 8, sz = (s_z + 128) >> 8;
    const int act = s_pend;
    s_pend = ST_NONE;
    if (iabs(x - sx) > 300 || iabs(z - sz) > 300) {
        fprintf(stderr, "stairs: she arrived at %d,%d,%d, not at %d,%d - the walk is dropped\n", x, y, z, sx, sz);
        st_fast_done("dropped");
        pl_drop(cpu, r, "she arrived elsewhere", 0);
        return;
    }
    pl_state_on(cpu, r);
    st_pos_write(r);
    memcpy(r + ST_P + 0x34, r + ST_P + 0x20, 6);
    if (s_pre) {
        wr16(r, ST_P + 0x2A, s_h0);
        if (s_pre_clip) st_call(cpu, func_80061094, ST_ANIM, s_pre_clip, (uint32_t)s_pre_flags, (uint32_t)s_pre_frame, 0);
    } else {
        s_act = act;
        wr16(r, ST_P + 0x2A, s_pl_h);
        st_call(cpu, func_80061094, ST_ANIM, k_clip[s_k].clip, 1, (uint32_t)s_fr, 0);
    }
    s_frozen = 1; s_frz_t = 0; s_frz_fade = 0; s_ready = 0;
    fprintf(stderr, "stairs: ST%03X is in - she stands at %d,%d,%d heading %d (the game put her at %d,%d,%d), her pose held until the "
            "room is shown, then %s\n", ru16(r, ST_ROOM), sx, (s_y + 128) >> 8, sz, s_pre ? s_h0 : s_pl_h, x, y, z,
            s_pre ? "the walk starts" : (act == ST_UP2 && sx >= 5700) ? "the game's stand (the climb is over)" : "the walk goes on");
}
static void pl_frozen_tick(CPUState *cpu, uint8_t *r) {
    s_frz_t++;
    if (!pl_sig(r) || ru16(r, ST_P + 0x152) != 0 || !(rd32(r, ST_FL2) & 0x40000u)) {   /* начало новой комнаты сбросило - вернуть */
        static int said = 0;
        if (said++ < 4) fprintf(stderr, "stairs: the walk state was reset by the new room (tick %d, mode %d act %d) - set again\n",
                                s_frz_t, r[ST_P + 0x3C], r[ST_P + 0x3D]);
        pl_state_on(cpu, r);
    }
    r[ST_P + 0x1C0] &= 0xFE;
    wr16(r, ST_P + 0x2A, s_pre ? s_h0 : s_pl_h);
    st_pos_write(r);
    memcpy(r + ST_P + 0x34, r + ST_P + 0x20, 6);
    if (!s_pre) st_call(cpu, func_80061094, ST_ANIM, k_clip[s_k].clip, 1, (uint32_t)s_fr, 0);   /* поза - кадр двери */
    else if (s_pre_clip)                               /* смена на нажатии: поза нажатия */
        st_call(cpu, func_80061094, ST_ANIM, s_pre_clip, (uint32_t)s_pre_flags, (uint32_t)s_pre_frame, 0);
    const int on = r[ST_G + 0x6D], lv = ru16(r, ST_G + 0x6A), kind = r[ST_G + 0x6F];
    if (on) s_frz_fade = 1;
    if (st_dbg_on()) st_dbg_fade(r, "held", s_frz_t);
    const int fade_seen = s_frz_fade || (s_fast && s_fast_newfade);
    if (!s_ready && ((!on && lv == 0 && kind == 0 && fade_seen) || s_frz_t >= 60)) {
        s_ready = 1;
        fprintf(stderr, "stairs: the new room is ready after %d ticks (%s)\n", s_frz_t,
                fade_seen ? "the game's fade is over" : "no fade seen - 60 ticks");
        st_fast_done("over");
    }
    if ((s_ready && !dc_door_display_held()) || s_frz_t > 600) {
        s_frozen = 0;
        s_fade_log = 90;
        fprintf(stderr, "stairs: released after %d ticks%s\n", s_frz_t, s_frz_t > 600 ? " (cap)" : "");
        if (s_pre) {                                   /* спуск: акт - сейчас, в показанной комнате */
            const int act = s_pre;
            s_pre = ST_NONE;
            pl_begin(cpu, r, act);
            s_door_done = 1;
        } else if (s_act == ST_UP2 && s_x >= 5700 * 256)   /* подъём кончился на верхней ступени - стойка игры сразу */
            pl_finish(cpu, r, -4250, s_pl_h);
    }
}
/* состояние акта в RAM без нашего (загрузка посреди акта, в том числе акта версий 1-2) - принять по месту и курсу */
static int pl_adopt(CPUState *cpu, uint8_t *r, int room) {
    const int x = rd16(r, ST_P + 0x20), y = rd16(r, ST_P + 0x22), z = rd16(r, ST_P + 0x24), h = ru16(r, ST_P + 0x2A) & 4095;
    const int old = st_sig(r);
    int act = ST_NONE;
    if (room == R107 && x >= 1050 && x <= 3050 && z >= -200 && z <= 2500 && y <= 0 && y >= -2000)
        act = hd_diff(h, 2048) < 64 ? ST_UP1 : hd_diff(h, 0) < 64 ? ST_DOWN1 : ST_NONE;
    else if (x >= 2900 && x <= 6300 && z >= -2000 && z <= 0 && y <= -1990 && y >= -4260)
        act = hd_diff(h, 1024) < 64 ? ST_UP2 : hd_diff(h, 3072) < 64 ? ST_DOWN2 : ST_NONE;
    if (old && (r[ST_FL1] & 4u)) st_call(cpu, func_8004A840, 1, 2, 0, 0, -1);   /* флаг (1,2) акта версий 1-2 */
    if (act == ST_NONE) {
        fprintf(stderr, "stairs: a stairs walk state in RAM off the flights (ST%03X at %d,%d,%d heading %d) - the game's stand\n",
                room, x, y, z, h);
        pl_state_off(cpu, r);
        return 0;
    }
    s_pl = (act == ST_UP1 || act == ST_UP2) ? PL_UP : PL_DOWN;
    s_act = act; s_inj = st_injured(r); s_k = st_clip_k(act, s_inj); s_t = 100; s_off = 0; s_h0 = st_heading(act);
    s_door = 0; s_door_try = 0; s_door_done = 0; s_pl_tt = 0; s_pl_v = PL_VST(s_inj); s_pl_brake = 0; s_pl_h = st_heading(act);
    s_x = x * 256; s_y = y * 256; s_z = z * 256;
    pl_state_on(cpu, r);
    fprintf(stderr, "stairs: took over %s in ST%03X at %d,%d,%d (a load in the middle of it%s)\n", k_act_name[act], room, x, y, z,
            old ? "; a walk of the four acts - now one walk in mode 1" : "");
    return 1;
}
/* раннер задач, версия 3: перенос через смену комнаты, сторожа и шаг акта */
static void pl_task(CPUState *cpu, uint8_t *r, int room) {
    if (s_pl_f3f > 0 && --s_pl_f3f == 0 && s_pl == PL_NONE && r[ST_P + 0x3C] == 1 && r[ST_P + 0x3F] == 0x0B) r[ST_P + 0x3F] = 0;
    if (s_pend) {
        if (room == s_pend_room) pl_resume(cpu, r);
        else if (++s_pend_wait > 90) pl_drop(cpu, r, "the room did not change after the door", 1);
        if (!s_frozen) { if (!s_pend) st_fast_done("dropped"); return; }
    }
    if (!s_frozen) st_fast_done("dropped - no walk to carry");
    if (s_frozen) { pl_frozen_tick(cpu, r); return; }
    if (s_pl != PL_NONE) {
        if (r[ST_P + 0x3C] != 1 || ru16(r, ST_P + 0x152) != 0 || r[ST_P + 0x11E] != 0) { pl_drop(cpu, r, "the game took her", 0); return; }
        if (!s_act) { pl_drop(cpu, r, "no piece of the walk", 1); return; }
        if (s_pl_tt > 900) { pl_drop(cpu, r, "over 30 s on the stairs", 1); return; }
        if (r[ST_P + 0x3D] != 1) { r[ST_P + 0x3D] = 1; r[ST_P + 0x3E] = 1; }
        const int dx = rd16(r, ST_P + 0x20) - (s_x >> 8), dz = rd16(r, ST_P + 0x24) - (s_z >> 8);
        if (dx > 400 || dx < -400 || dz > 400 || dz < -400) {   /* место ушло (загрузка другого сейва посреди акта) - взять из RAM */
            fprintf(stderr, "stairs: her place jumped by %d,%d - the walk is taken from RAM again\n", dx, dz);
            s_act = ST_NONE; s_pl = PL_NONE; s_door = 0;
            if (pl_sig(r) || st_sig(r)) pl_adopt(cpu, r, room);
        }
    } else if (pl_sig(r) || st_sig(r))
        pl_adopt(cpu, r, room);
    if (s_act) pl_step(cpu, r);
    else st_dbg_watch(r);
}

/* вход раннера задач func_8004A378: правки комнаты, перенос акта через дверь и шаг акта */
static void st_task_entry(CPUState *cpu, uint8_t *r) {
    const int room = ru16(r, ST_ROOM), scr = ru16(r, ST_SCREEN);
    if (s_tail > 0) s_tail--;
    if (s_end_still && s_end_ref > 0 && room == s_end_room && scr == 3) {   /* 24.11 ночь (DC_STAIRS_END_REF): её полшага после акта */
        const int nx = rd16(r, ST_P + 0x20), nz = rd16(r, ST_P + 0x24);
        static int nlog = 0;
        if ((nx != s_end_x || nz != s_end_z) && nlog++ < 20)
            fprintf(stderr, "stairs: after the act she stands at %d,%d (our count %d,%d) - the place to stay at\n", nx, nz, s_end_x, s_end_z);
        s_end_x = nx; s_end_z = nz; s_end_ref--;
    }
    if (s_end_still) {                                 /* стоит на месте конца акта - пока не пошла, не повернулась, не сменилась комната */
        const int dx = rd16(r, ST_P + 0x20) - s_end_x, dz = rd16(r, ST_P + 0x24) - s_end_z;
        if (room != s_end_room || scr != 3 || r[ST_P + 0x3C] != 1 || r[ST_P + 0x3D] != 0 || s_act || s_pend || s_frozen ||
            dx > 6 || dx < -6 || dz > 6 || dz < -6)
            s_end_still = 0;
    }
    if (room != R107 && room != R206) {
        s_tail = 0;
        if (s_act || s_pend || s_frozen || s_door || s_pl) {
            fprintf(stderr, "stairs: ST%03X is not a stairs room - the walk state dropped\n", room);
            if (s_pl && pl_sig(r)) pl_bits_off(cpu, r);   /* 25.11 поздно, версия 3: биты лестницы назад, если это та же RAM */
            s_act = ST_NONE; s_pend = ST_NONE; s_frozen = 0; s_door = 0; s_pre = ST_NONE; s_pre_start = -1; s_pl = PL_NONE;
        }
        st_fast_done("dropped - not a stairs room");
        s_c107 = 0; s_c206 = 0; s_rec107 = 0; s_rec206 = 0;
        if (scr == 3) g_dc_stairs_door = 0;
        return;
    }
    if (scr != 3) return;
    if (g_dc_stairs_door && ++s_door_wait > 4) {       /* экран 6 так и не начался - не держать флаг для чужой двери */
        g_dc_stairs_door = 0;
        fprintf(stderr, "stairs: the room change did not start - flag dropped\n");
    }
    if (!st_room(r, room)) {
        if (s_act || s_pend || s_frozen || s_pl) fprintf(stderr, "stairs: ST%03X not ours - the walk state dropped\n", room);
        if (s_pl && pl_sig(r)) pl_bits_off(cpu, r);
        s_act = ST_NONE; s_pend = ST_NONE; s_frozen = 0; s_door = 0; s_pre = ST_NONE; s_pre_start = -1; s_pl = PL_NONE;
        st_fast_done("dropped - not our room");
        return;
    }
    if (st_play_on()) { pl_task(cpu, r, room); return; }   /* 25.11 поздно: версия 3 - вся лестница один акт в режиме 1 */
    if (s_pend) {
        if (room == s_pend_room) st_resume(cpu, r);
        else if (++s_pend_wait > 90) {
            fprintf(stderr, "stairs: the room did not change after the door - the walk is dropped\n");
            s_pend = ST_NONE; s_pre = ST_NONE; s_pre_start = -1;
        }
        if (!s_frozen) { if (!s_pend) st_fast_done("dropped"); return; }
    }
    if (!s_frozen) st_fast_done("dropped - no walk to carry");
    if (s_frozen) { st_frozen_tick(cpu, r); return; }
    if (s_act && !st_sig(r)) {
        fprintf(stderr, "stairs: %s lost (mode %d, B93DE %d) - stopped\n", k_act_name[s_act], r[ST_P + 0x3C], ru16(r, ST_P + 0x152));
        s_act = ST_NONE;
    }
    if (s_act) {                                       /* место ушло (загрузка другого сейва посреди акта) - взять из RAM */
        const int dx = rd16(r, ST_P + 0x20) - (s_x >> 8), dz = rd16(r, ST_P + 0x24) - (s_z >> 8);
        if (dx > 400 || dx < -400 || dz > 400 || dz < -400) { s_act = ST_NONE; st_adopt(r, room); }
    } else if (st_sig(r))
        st_adopt(r, room);
    if (s_act) st_step(cpu, r);
    else st_dbg_watch(r);
}

/* 24.11 ночь (игрок, слот 38: «Зажимаешь бег вперед. Регина добегает быстро до лестницы и нажимаешь взаимодействие. И это не
 * работает»). Замер (копия qs38, прогон sr_c1, DC_ST107_DBG): на бегу в край верха ST206 игра каждый такт отталкивает её от края -
 * x ходит 5679..5706, а ✕ ждал x >= 5690: нажатие ловилось, только если такт выпал на x >= 5690 (стоя - 5703, ловилось всегда).
 * Край теперь с DC_STAIRS_TOP206_X (5550): при z ступеней пола над проёмом нет, стоять там она не может, только упереться в край.
 * DC_STAIRS_TOP206_X=0 - с 5690, как было */
static int st_top206_x(void) {
    static int x0 = -1;
    if (x0 < 0) {
        const char *e = getenv("DC_STAIRS_TOP206_X");
        x0 = (e && *e) ? atoi(e) : 5550;
        if (x0 <= 0) x0 = 5690;
        fprintf(stderr, "stairs: the top of ST206 takes the Cross (and the forward hold) from x %d (DC_STAIRS_TOP206_X; 0 - from 5690 "
                "as before)\n", x0);
    }
    return x0;
}
/* 24.11 ночь (игрок, слот 38: «если игрок больше секунды жмет вперед в триггере лестницы... в направлении этой лестницы, то
 * включается... переход. То есть и по взаимодействию на кнопку, и на просто то, что игрок жмет вперед в сторону этой лестницы, чтобы
 * подняться или спуститься»). Тот же триггер, что у ✕ (место, уровень, курс к лестнице, st_zone_cand); вперёд пада игры (0x1000 -
 * шагом или бегом) DC_STAIRS_HOLD_TICKS (30 тактов = 1 с) подряд у того же пролёта, она стоит, идёт или бежит (не целится) - акт,
 * как от ✕, на всех четырёх пролётах (пролёт 2 - со сменой комнаты на старте). DC_STAIRS_HOLD=0 - только ✕, как было.
 * 25.11 днём (игрок: «Давай вместо секунды полсекунды»): по умолчанию 15 тактов = 0,5 с; DC_STAIRS_HOLD_TICKS=30 - секунда, как было */
static int st_hold_ticks(void) {
    static int t = -2;
    if (t == -2) {
        const char *e = getenv("DC_STAIRS_HOLD");
        const int on = !(e && *e == '0');
        e = getenv("DC_STAIRS_HOLD_TICKS");
        t = (e && *e) ? atoi(e) : 15;
        if (t < 1) t = 1;
        if (!on) t = 0;
        if (t) fprintf(stderr, "stairs: forward held %d ticks toward the stairs in the trigger starts the walk too (DC_STAIRS_HOLD_TICKS; "
                       "DC_STAIRS_HOLD=0 - only the Cross)\n", t);
        else fprintf(stderr, "stairs: only the Cross starts the walk (DC_STAIRS_HOLD=0)\n");
    }
    return t;
}
static int s_hold_n = 0, s_hold_act = ST_NONE;          /* тактов подряд вперёд в триггере; у какого пролёта */
/* 26.11.2026 ночь: версия 3 - у края лестницы акт со второго такта удержания (st_zone_entry); DC_STAIRS_PLAY_EDGE=0 - выкл. */
static int pl_edge_on(void) {
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("DC_STAIRS_PLAY_EDGE");
        v = (e && *e == '0') ? 0 : 1;
        if (v) fprintf(stderr, "stairs: at the stairs edge (the top of ST206, the foot in ST107) forward held 2 ticks starts the walk "
                       "(DC_STAIRS_PLAY_EDGE=0 - only the hold)\n");
    }
    return v;
}

/* какой пролёт начнётся отсюда: её место, уровень и курс к лестнице (условия ✕), ST_NONE - никакой */
static int st_zone_cand(const uint8_t *r, int room, uint32_t rec) {
    const int x = rd16(r, ST_P + 0x20), y = rd16(r, ST_P + 0x22), z = rd16(r, ST_P + 0x24), h = ru16(r, ST_P + 0x2A) & 4095;
    const float a = (float)h * (6.2831853f / 4096.f);
    const int px = x + (int)lrintf(400.f * sinf(a)), pz = z + (int)lrintf(400.f * cosf(a));
    const int lev = r[ST_P + 0x48];
    if (room == R107) {
        const uint32_t z6 = st_zone6(r);
        if (z6 && r[z6 + 0x13] && r[z6 + 0x12] == lev && r[rec + 0x12] == lev && y > -100)
            /* у подножия: место в зоне 6 и точка в 400 перед ней в зоне 7 - ровно когда игра запустила бы сценку */
            return (in_quad(r, z6, x, z) && in_quad(r, rec, px, pz)) ? ST_UP1 : ST_NONE;
        if (lev == 4 && y <= -1950 && y >= -2050) {    /* площадка: у подножия пролёта 2 лицом к нему, у верха пролёта 1 лицом вниз */
            if (hd_diff(h, 1024) <= 683 && x >= 2800 && z >= -1700 && z <= -250) return ST_UP2;
            if (hd_diff(h, 0) <= 683 && z >= -200 && x >= 1100 && x <= 2950) return ST_DOWN1;
        }
        return ST_NONE;
    }
    if (lev == 10 && y <= -4200 && y >= -4300 && x >= st_top206_x() && x <= 5950 && z >= -1904 && z <= -224 &&
        hd_diff(h, 3072) <= 683)                       /* верх ST206: у верхней ступени лицом к лестнице */
        return ST_DOWN2;
    return ST_NONE;
}

/* вход проверки зон func_8001A8AC: смена комнаты; ✕ у лестницы (или вперёд к ней дольше секунды) - акт; родные двери лестницы
 * (сценки) - выключены */
static void st_zone_entry(CPUState *cpu, uint8_t *r) {
    const int room = ru16(r, ST_ROOM);
    if ((room != R107 && room != R206) || ru16(r, ST_SCREEN) != 3) { s_hold_n = 0; return; }
    const uint32_t known = room == R107 ? s_c107 : s_c206;
    if (!known || known == 0xFFFFFFFFu || s_lr != 1) { s_hold_n = 0; return; }
    const uint32_t rec = room == R107 ? s_rec107 : s_rec206;
    if (rec && rd32(r, room == R107 ? ST_ZONE(7) : ST_ZONE(2)) == (0x80000000u | rec) && r[rec + 0x13]) {
        r[rec + 0x13] = 0;                             /* скрипт комнаты зарегистрировал сценку лестницы - не сработает */
        fprintf(stderr, "stairs: the ST%03X stairs door scene zone was set by the room script - switched off\n", room);
    }
    s_zc++;
    if (st_dbg_on() && (r[ST_FL2 + 1] & 1u)) {        /* DC_ST107_DBG=1: ✕ дошёл до проверки зон */
        static int n = 0;
        if (n++ < 40) {
            char now[256];
            st_dbg_state(r, now, sizeof now);
            fprintf(stderr, "stairs dbg: zone entry with the latch in ST%03X: %s pos %d,%d,%d hd %d lev %d act %d door %d\n", room, now,
                    rd16(r, ST_P + 0x20), rd16(r, ST_P + 0x22), rd16(r, ST_P + 0x24), ru16(r, ST_P + 0x2A) & 4095, r[ST_P + 0x48],
                    s_act, s_door);
        }
    }
    /* те же условия, что у самой проверки зон: она в этом такте ничего не делает - и мы */
    if ((int8_t)r[ST_G + 0x6D] != 0 || (rd32(r, ST_G + 0x40) & 0x20u) || r[ST_P + 0x11E] != 0) { s_hold_n = 0; return; }
    if (rd32(r, ST_FL2) & 0x4000u) { s_hold_n = 0; return; }   /* (2,0xE) */
    if (s_door) { s_hold_n = 0; if (st_play_on()) pl_door_go(cpu, r); else st_door_go(cpu, r); return; }
    if (s_act || s_pend || s_frozen || s_pl || !rec) { s_hold_n = 0; return; }
    if (r[ST_P + 0x3C] != 1 || ru16(r, ST_P + 0x152) != 0 || (r[ST_FL1] & 4u)) { s_hold_n = 0; return; }
    const int cand = st_zone_cand(r, room, rec);
    if (cand == ST_NONE) { s_hold_n = 0; return; }
    int go = (r[ST_FL2 + 1] & 1u) != 0;                /* ✕ в этом такте: защёлка (2,8) */
    const int need = st_hold_ticks();
    if (!go && need > 0) {
        const uint8_t *sp = memory_get_scratchpad_ptr();
        const int sub = r[ST_P + 0x3D];
        const int fwd = sp && (((sp[8] | (sp[9] << 8)) & 0x1000) != 0) && (sub == 0 || sub == 1 || sub == 5);
        if (!fwd) s_hold_n = 0;
        else if (cand != s_hold_act) { s_hold_act = cand; s_hold_n = 1; }
        else s_hold_n++;
        if (s_hold_n >= need) {
            fprintf(stderr, "stairs: %s - forward held %d ticks toward the stairs in ST%03X at %d,%d,%d heading %d (sub %d) - the walk "
                    "starts without the Cross\n", k_act_name[cand], s_hold_n, room, rd16(r, ST_P + 0x20), rd16(r, ST_P + 0x22),
                    rd16(r, ST_P + 0x24), ru16(r, ST_P + 0x2A) & 4095, sub);
            go = 1;
        } else if (s_hold_n >= 2 && st_play_on() && pl_edge_on()) {
            /* 26.11.2026 ночь (DC_STAIRS_PLAY_EDGE, =0 - только удержание): версия 3 - дошла до края лестницы (верх ST206 - x до 5715,
             * подножие в ST107 - z до 2385; дальше не пускает пол) и держит вперёд второй такт - акт сразу, как по обычной лестнице.
             * Прогоны pr_r1/pr_r2: с бега она 13 тактов (0,4 с) бежала на месте у верхней ступени ST206 и 8 у подножия, пока не
             * набирались 15 тактов удержания. Дальше от края - удержание, как было */
            const int ex = rd16(r, ST_P + 0x20), ez = rd16(r, ST_P + 0x24);
            if ((cand == ST_DOWN2 && ex <= 5715) || (cand == ST_UP1 && ez <= 2385)) {
                fprintf(stderr, "stairs: %s - she reached the stairs edge in ST%03X at %d,%d,%d heading %d (sub %d) holding forward %d "
                        "ticks - the walk starts at once (DC_STAIRS_PLAY_EDGE)\n", k_act_name[cand], room, ex, rd16(r, ST_P + 0x22), ez,
                        ru16(r, ST_P + 0x2A) & 4095, sub, s_hold_n);
                go = 1;
            }
        }
    }
    if (!go) return;
    s_hold_n = 0;
    if (st_play_on()) {                                /* 25.11 поздно, версия 3: со стойки, шага или бега - один акт на всю лестницу */
        const int a = r[ST_P + 0x3D];
        if (a != 0 && a != 1 && a != 5) return;
        if (cand == ST_DOWN2 && st_door_pre(cpu, r, cand)) { s_pl = PL_DOWN; return; }   /* спуск: смена на нажатии, весь спуск в ST107 */
        pl_begin(cpu, r, cand);
        return;
    }
    if ((cand == ST_UP2 || cand == ST_DOWN2) && st_door_at_start_on() && st_door_pre(cpu, r, cand)) return;
    st_start(cpu, r, cand);
}

/* вход func_800644F4 (пол) для Регины: на акте - наше место (гравитации на акте нет: +0x152 = 2) */
static void st_floor_entry(uint8_t *r) {
    if (s_gw) { gw_pos_write(r); return; }           /* 30.11 (DC_STAIRS_GAME_WALK): ход по лестнице игры - наше место */
    const int room = ru16(r, ST_ROOM);
    /* 24.11 ночь: пол площадки - по акту этого такта (акт мог начаться или кончиться после заполнения площадки) */
    if (room == R107 && s_lr == 1 && s_c107 && s_c107 != 0xFFFFFFFFu) c107_landing_now(r);
    if (!s_act && !s_frozen && !(s_pl != PL_NONE && s_pend)) return;
    if (room == R107 || room == R206) st_pos_write(r);
}

/* main.cpp: прогон смены комнаты можно кончать - акт в новой комнате подхвачен и затемнение игры прошло */
int dc_stairs_burst_ready(void) { return s_on == 1 && s_frozen && s_ready; }
/* memory.c: акт лестницы идёт (или переносится через дверь) - сцена под нашей камерой, доворота после двери нет */
int dc_stairs_act_now(void) { return s_on == 1 && (s_act != ST_NONE || s_pend != ST_NONE || s_frozen || s_tail > 0 || s_gw); }
/* memory.c (DC_STAIRS_CAM_END_HOLD): 2 - идёт наш акт (она на ступенях), 1 - акт кончился, а она стоит, где он кончился, 0 - нет;
 * 30.11: и ход по лестнице игры (DC_STAIRS_GAME_WALK) */
int dc_stairs_end_still(void) {
    if (s_on != 1) return 0;
    if ((s_act != ST_NONE && !s_frozen) || s_gw) return 2;
    return s_end_still ? 1 : 0;
}
/* 24.11.2026 поздно, игрок: «Отражения почему-то пропадают, как только я вступаю на первую же лестницу». Плоскость отражения
 * пола (pt_renderer.c dc_refl_frame) идёт через её ноги, а блестящий пол берёт отражение только в допуске по высоте от плоскости:
 * на первой же ступени плоскость поднималась вместе с ней, и пол холла выпадал из допуска. Теперь на акте лестницы плоскость -
 * на полу, с которого она шагнула: на подъёме - пол подножия пролёта (0 / -2000) до самого верха; на спуске - пол верха пролёта
 * (-2000 / -4250), пока она не ниже его на 300 (2-3 ступени, он уже позади), потом пол подножия, куда она смотрит. Стоит на полу
 * (до акта, после него, смена комнаты на нажатии) - через ноги, как везде. DC_STAIRS_REFL_FLOOR=0 - через ноги и на акте, как было.
 * 1 - плоскость задана (*y - высота пола в комнате, ось Y вниз). */
int dc_stairs_refl_floor(int *y) {
    static int en = -1, last = 1;
    if (en < 0) {
        const char *e = getenv("DC_STAIRS_REFL_FLOOR");
        en = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "stairs: the floor reflection plane on a flight - %s (DC_STAIRS_REFL_FLOOR)\n",
                en ? "the floor she stepped from (going down - the floor below once she is 300 under the top)" : "her feet, as before");
    }
    if (!en || s_on != 1 || s_pre) return 0;
    const int act = s_act != ST_NONE ? s_act : s_pend;
    if (act == ST_NONE) { last = 1; return 0; }
    const int lo = st_two(act) ? -2000 : 0, hi = st_two(act) ? -4250 : -2000;
    const int v = (act == ST_UP1 || act == ST_UP2) ? lo : ((s_y >> 8) < hi + 300 ? hi : lo);
    if (v != last) {
        static int said = 0;
        if (said++ < 40) fprintf(stderr, "stairs: %s - the floor reflection plane at y %d (her y %d)\n", k_act_name[act], v, s_y >> 8);
        last = v;
    }
    *y = v;
    return 1;
}

/* ⭐ 26.11.2026 ночь (DC_PICKUP_REGINA_HOLD; игрок, слоты 38 и 46: «когда ты выходишь из экрана предмета... Регина, ты уже стоит
 * в другом положении, а кадр был заморожен в одном положении... Надо просто саму игру паузить в этот момент... чтобы Регина, в
 * принципе, ну, Регина паузилась, да, ее анимация»). Замер rp46 (копия слота 46, подбор на ходу): под окном - кадр мира на миг
 * нажатия (шаг 17 ходьбы); окно закрыто, а на экране ещё эта картинка (PV_BACK, чёрные кадры игры), и за эти невидимые такты её
 * обработчик режима 1 уже ставил её: действие 0, скорость 0, клип стойки с сглаживанием игры - первый показанный кадр мира был
 * уже стоящей Региной. Теперь, пока окно подобранного предмета открыто, закрывается и пока на экране его картинка мира
 * (dc_pv_regina_hold, main.cpp), её обработчик режима 1 не идёт (0x80020A94 - «jr ra» самой игры), а шаг движения такта
 * (rec+0x40, его прибавляет к месту func_80062F94 уже после обработчика) на эти такты - ноль; потом шаг - как был. Первый
 * показанный кадр продолжает картинку под окном, и она встаёт (или идёт дальше) уже на глазах. Потолок - 120 тактов.
 * Прогон rp46_e1: этого мало - на выходе из экрана предметов игра сама ставит её стоять (действие 0, а func_80066BEC - выход из
 * меню - зовёт func_800539DC: клип стойки с кадра 0), частью ещё до её такта, частью после. Поэтому на входе окна (main.cpp,
 * PV_VIEW) её действие, шаг и поля анимации (0xB92C9..0xB92D1, 0xB92E0..0xB930B) запоминаются, и на каждом такте паузы
 * возвращаются: после паузы её обработчик идёт с того же места, где её застало окно.
 * DC_PICKUP_REGINA_HOLD=0 - как было. */
static int s_rh_on = 0, s_rh_n = 0, s_rh_snap_ok = 0, s_rh_undone = 0;
static uint8_t s_rh_mv[6];
static uint8_t s_rh_snap[9 + 44];
/* ⭐ 28.11.2026 (DC_PICKUP_REGINA_BACK; игрок, слот 72: «Бежишь прямо к ДДК-диску... жмешь Е... чтобы подобрать диск на бегу...
 * Жмешь там ПКМ, ЛКМ... чтобы выйти из менюшки открывшейся. И видишь, что Регина, камера могут дергаться... надо, чтобы это было
 * бесшовно... Ты паузишь, это окно показывается... а игра замирает»). Прогон rt_s72_a5 (копия слота 72): под окном кадр 1372 -
 * мир конца такта перед нажатием (её место x -1327), а на самом такте нажатия её обработчик режима 1 ещё сделал шаг бега (x -1386,
 * место прибавляет func_80062F94 после обработчика; прежнее место c0/c4 игра там же приравняла к новому), и экран стал 5 - кадра с
 * этим шагом нет. После окна мир шёл с -1386: первый кадр мира был на шаг дальше картинки, а на экране это один показ вместо шести
 * (сдвиг кадра (10,2) px против (5,1) за развёртку). Теперь в начале каждого её такта режима 1 (до обработчика) её запись
 * запоминается, и на входе окна (main.cpp, PV_VIEW, до снимка dc_stairs_pv_snap) - если под окном кадр ответа (первый кадр экрана
 * предметов), копия не старше 10 развёрток, режим тот же и шаг не больше 200 ед. - её место, курс, прежнее место, действие, шаг и
 * поля анимации возвращаются к копии: она стоит там же, где на картинке под окном, и после окна идёт с этого места. Анимации игры
 * не меняются - её такт просто идёт с того же места.
 * 28.11 вечер: замер rt_s72_c3/c4 (камера уже без рывка, DC_PICKUP_DP_HOLD) - с откатом первый кадр мира после окна дальше от
 * картинки под окном (её рамка 11.2 против 8.8): по умолчанию выключено, DC_PICKUP_REGINA_BACK=1 - включить. */
static uint8_t s_rb_rec[0x1C0];
static uint64_t s_rb_vb = 0;
static int s_rb_ok = 0;
static int st_rb_on(void) {
    static int en = -1;
    if (en < 0) { const char *e = getenv("DC_PICKUP_REGINA_BACK"); en = (e && *e == '1') ? 1 : 0;
                  fprintf(stderr, "pickup view: %s (DC_PICKUP_REGINA_BACK=%d)\n", en ? "Regina back to the picture under the window at its "
                          "opening - the step of the press tick (no frame shows it) undone, she goes on from the shown place"
                          : "Regina keeps the step of the press tick under the window (as before)", en); }
    return en;
}
static void st_regina_pre(uint32_t fn) {         /* начало её такта режима 1, до обработчика: место и поза конца прошлого такта */
    extern uint64_t s_frame_count;
    uint8_t *r = memory_get_ram_ptr();
    if (!r || fn != 0x8004D728u || r[0xB92C8] != 1 || !st_rb_on()) return;
    memcpy(s_rb_rec, r + 0xB928C, sizeof s_rb_rec);
    s_rb_vb = s_frame_count; s_rb_ok = 1;
}
void dc_stairs_pv_back(int ans) {               /* main.cpp: окно подобранного предмета встаёт над миром */
    extern uint64_t s_frame_count;
    static const uint16_t rng[][2] = {          /* смещения от 0xB928C: место, курс, прежнее место; действие и шаг; анимация; тело */
        { 0x14, 0x28 }, { 0x3D, 9 }, { 0x54, 44 }, { 0x118, 4 }, { 0x13C, 4 }, { 0x150, 4 } };
    uint8_t *r = memory_get_ram_ptr();
    const int ok = s_rb_ok;
    s_rb_ok = 0;
    if (!r || !st_rb_on() || !ok) return;
    static int said = 0;
    const uint64_t age = s_frame_count - s_rb_vb;
    const int16_t x0 = (int16_t)(s_rb_rec[0x20] | (s_rb_rec[0x21] << 8)), z0 = (int16_t)(s_rb_rec[0x24] | (s_rb_rec[0x25] << 8));
    const int16_t x1 = (int16_t)(r[0xB92AC] | (r[0xB92AD] << 8)), z1 = (int16_t)(r[0xB92B0] | (r[0xB92B1] << 8));
    const int dx = x1 - x0, dz = z1 - z0;
    if (!ans || age > 10 || r[0xB92C8] != 1 || s_rb_rec[0x3C] != 1 || dx > 200 || dx < -200 || dz > 200 || dz < -200) {
        if (said < 40) { said++; fprintf(stderr, "pickup view: Regina stays as the item screen found her (%s; copy %llu vblanks old, step %d,%d)\n",
                                         !ans ? "under the window is not the answer frame" : age > 10 ? "no tick of hers right before the press"
                                         : r[0xB92C8] != 1 || s_rb_rec[0x3C] != 1 ? "not mode 1" : "the step is too long",
                                         (unsigned long long)age, dx, dz); }
        return;
    }
    int nd = 0, other = 0;
    for (int i = 0; i < (int)sizeof s_rb_rec; i++) {
        if (r[0xB928C + i] == s_rb_rec[i]) continue;
        int in = 0;
        for (int k = 0; k < (int)(sizeof rng / sizeof rng[0]); k++) in |= i >= rng[k][0] && i < rng[k][0] + rng[k][1];
        if (in) nd++; else other++;
    }
    for (int k = 0; k < (int)(sizeof rng / sizeof rng[0]); k++) memcpy(r + 0xB928C + rng[k][0], s_rb_rec + rng[k][0], rng[k][1]);
    if (said < 40) { said++; fprintf(stderr, "pickup view: Regina back to the picture under the window - the step of the press tick undone "
                                     "(%d bytes; x %d -> %d, z %d -> %d, act %d, frame %d; copy %llu vblanks old; %d other bytes of her record "
                                     "differ and stay)\n", nd, x1, x0, z1, z0, s_rb_rec[0x3D], s_rb_rec[0x60] | (s_rb_rec[0x61] << 8),
                                     (unsigned long long)age, other); }
}
/* 28.11.2026: отладка (DC_PICKUP_REGDUMP=<папка>): запись Регины и всё за ней до 0xB9600 (матрицы костей рисования) - файлом
 * на входе окна, на каждом её такте под картинкой и когда она пошла; по ним видно, чем первый кадр мира после окна отличается
 * от картинки под окном. Без переменной ничего не пишется. */
uint8_t g_st_pre_ring[4][0x400]; int g_st_pre_n = 0;
uint8_t *g_st_pre_full[4] = { NULL, NULL, NULL, NULL };
static const char *st_regdump_dir(void) {
    static const char *dir = (const char *)1;
    if (dir == (const char *)1) { dir = getenv("DC_PICKUP_REGDUMP"); if (dir && !*dir) dir = NULL;
        const char *e = getenv("DC_PICKUP_REGDUMP_FULL");
        if (dir && e && *e == '1') for (int k = 0; k < 4; k++) g_st_pre_full[k] = (uint8_t *)calloc(0x200000, 1); }
    return dir;
}
static void st_regdump(const char *tag, int n) {
    const char *dir = st_regdump_dir();
    uint8_t *r = memory_get_ram_ptr();
    if (!dir || !r) return;
    char p[600]; snprintf(p, sizeof p, "%s/reg_%s_%02d.bin", dir, tag, n);
    FILE *f = fopen(p, "wb");
    if (f) { fwrite(r + 0xB9200, 1, 0x400, f); fclose(f); }
    /* 28.11 вечер (отладка, DC_PICKUP_REGDUMP_FULL=1): вся память 2 МБ (ram_<tag>_<nn>.bin) - где ещё лежит поза, которую рисует
     * первый кадр мира после окна (её запись и матрицы за ней уже совпадают с картинкой, а поза на экране - стойка) */
    if (g_st_pre_full[0]) {
        snprintf(p, sizeof p, "%s/ram_%s_%02d.bin", dir, tag, n);
        f = fopen(p, "wb");
        if (f) { fwrite(r, 1, 0x200000, f); fclose(f); }
    }
    if (!strcmp(tag, "enter"))                    /* её такты до окна: pre_00 - самый старый */
        for (int k = 0; k < 4 && k < g_st_pre_n; k++) {
            snprintf(p, sizeof p, "%s/reg_pre_%02d.bin", dir, k);
            f = fopen(p, "wb");
            if (f) { fwrite(g_st_pre_ring[(g_st_pre_n - 4 + k + 400) & 3], 1, 0x400, f); fclose(f); }
            if (g_st_pre_full[0]) {
                snprintf(p, sizeof p, "%s/ram_pre_%02d.bin", dir, k);
                f = fopen(p, "wb");
                if (f) { fwrite(g_st_pre_full[(g_st_pre_n - 4 + k + 400) & 3], 1, 0x200000, f); fclose(f); }
            }
        }
    extern uint64_t s_frame_count;
    fprintf(stderr, "regdump: %s %d vb=%llu x=%d z=%d act=%d frame=%d\n", tag, n, (unsigned long long)s_frame_count,
            (int16_t)(r[0xB92AC] | (r[0xB92AD] << 8)), (int16_t)(r[0xB92B0] | (r[0xB92B1] << 8)), r[0xB92C9], r[0xB92EC] | (r[0xB92ED] << 8));
}
void dc_stairs_pv_hold_reset(void) { s_rh_on = 0; s_rh_n = 0; s_rh_snap_ok = 0; s_rb_ok = 0; }   /* main.cpp: загрузка снимка - запомненное уже чужое */
/* ⭐ 28.11.2026 (DC_PICKUP_REGINA_POSE; игрок, слот 72: «И видишь, что Регина, камера могут дергаться. Они дергаются. А надо,
 * чтобы это было бесшовно... Во время паузы все замирает»). Прогон rt_s72_c5 (DC_PICKUP_REGDUMP - её запись и всё за ней до
 * 0xB9600 на входе окна, на её тактах под картинкой и когда она пошла): на выходе из экрана предметов игра ставит ей клип стойки
 * (func_800539DC -> func_80060A20 -> func_800607FC) и тут же пересчитывает позу тела - матрицы и места за её записью
 * (0xB94EC.., 0xB9598..) и поля тела (0xB93C8.., 0xB93CE, 0xB93EE). Возврат 26.11 ставил назад только действие, шаг и поля
 * анимации, а пересчитывает позу её обработчик режима 1, который под картинкой стоит, - и первый кадр мира после окна рисовал её
 * с телом стойки (матрица 4046 630 -18 / -561 3646 1778 -> 4012 341 -745 / -160 3978 965: торс выпрямлялся, руки опускались), а со
 * следующего такта снова бег. Теперь на входе окна запоминаются и эти куски (0xB93C8..0xB93FF, 0xB94EC..0xB95FF), и на её тактах
 * под картинкой возвращаются вместе с анимацией: первый кадр мира после окна - её поза такта нажатия (снимок на входе окна), а не
 * стойка. 29.11: картинка под окном - такт ДО нажатия (плюс доля), стык с ней на кадрах между тактами ведёт DC_PICKUP_POSE_BLEND
 * (memory.c, gpu_vk_raster.cpp). Анимации игры не меняются. DC_PICKUP_REGINA_POSE=0 - как было.
 * 28.11 вечер: прогоны rt_s72_c8/c9 (бег держится и через закрытие окна, как играет игрок; DC_WARP_HERVTX_DBG, вся память
 * DC_PICKUP_REGDUMP_FULL): первый кадр мира всё ещё рисовал стойку - руки опущены, ноги вместе. Её кости - 15 записей по 0xAC
 * с 0xB94EC (матрица мира, место, а в +0x28 повороты самой кости), а не две: стойка игры на выходе из меню ставит повороты
 * всех костей (у кости 2: 1072 -> 1019), её обработчик под картинкой стоит и их не возвращает, а матрицы мира игра каждый такт
 * пересчитывает из этих поворотов. Теперь возвращаются все 15 костей (0xB94EC..0xB9EFF). */
static uint8_t s_rh_pose1[0xB9400 - 0xB93C8], s_rh_pose2[0xB9F00 - 0xB94EC];
static int s_rh_pose_ok = 0;
static int st_rh_pose_on(void) {
    static int en = -1;
    if (en < 0) { const char *e = getenv("DC_PICKUP_REGINA_POSE"); en = (e && *e == '0') ? 0 : 1;
                  fprintf(stderr, "pickup view: %s (DC_PICKUP_REGINA_POSE=%d)\n", en ? "under the world picture after the window her body's pose "
                          "(the matrices the game recomputes with its stand at the menu exit) goes back with her animation - the first world "
                          "frame draws her as the picture shows her" : "only her action, step and animation fields go back under the picture "
                          "(as before)", en); }
    return en;
}
void dc_stairs_pv_snap(void) {                /* main.cpp: окно подобранного предмета встало над миром (экран 5, мир стоит) */
    uint8_t *r = memory_get_ram_ptr();
    s_rh_snap_ok = 0; s_rh_undone = 0; s_rh_pose_ok = 0;
    st_regdump("enter", 0);
    if (!r || r[0xB92C8] != 1) return;
    memcpy(s_rh_snap, r + 0xB92C9, 9);
    memcpy(s_rh_snap + 9, r + 0xB92E0, 44);
    s_rh_snap_ok = 1;
    if (st_rh_pose_on()) {
        memcpy(s_rh_pose1, r + 0xB93C8, sizeof s_rh_pose1);
        memcpy(s_rh_pose2, r + 0xB94EC, sizeof s_rh_pose2);
        s_rh_pose_ok = 1;
    }
}
static void st_regina_hold(uint32_t fn, uint32_t *out) {
    extern int dc_pv_regina_hold(void);
    uint8_t *r = memory_get_ram_ptr();
    const int hold = r && dc_pv_regina_hold();
    if (hold && fn == 0x8004D728u && s_rh_n < 120) {
        st_regdump("hold", s_rh_n);
        if (s_rh_snap_ok && r[0xB92C8] == 1) {   /* стойку, которую игра поставила на выходе из меню, - назад */
            int d = 0, dp = 0;
            for (int i = 0; i < 9; i++) d += r[0xB92C9 + i] != s_rh_snap[i];
            for (int i = 0; i < 44; i++) d += r[0xB92E0 + i] != s_rh_snap[9 + i];
            if (s_rh_pose_ok) {                  /* 28.11 (DC_PICKUP_REGINA_POSE): и поза тела, пересчитанная стойкой игры */
                for (int i = 0; i < (int)sizeof s_rh_pose1; i++) dp += r[0xB93C8 + i] != s_rh_pose1[i];
                for (int i = 0; i < (int)sizeof s_rh_pose2; i++) dp += r[0xB94EC + i] != s_rh_pose2[i];
            }
            if (d || dp) {
                static int said = 0;
                if (said++ < 40) fprintf(stderr, "pickup view: the game's stand at the menu exit undone (%d bytes: act %d -> %d, frame %d -> %d; "
                                         "%d bytes of her body's pose) - Regina as the window found her\n", d, r[0xB92C9], s_rh_snap[0],
                                         r[0xB92EC] | (r[0xB92ED] << 8), s_rh_snap[9 + 12] | (s_rh_snap[9 + 13] << 8), dp);
                s_rh_undone++;
            }
            memcpy(r + 0xB92C9, s_rh_snap, 9);
            memcpy(r + 0xB92E0, s_rh_snap + 9, 44);
            if (s_rh_pose_ok) {
                memcpy(r + 0xB93C8, s_rh_pose1, sizeof s_rh_pose1);
                memcpy(r + 0xB94EC, s_rh_pose2, sizeof s_rh_pose2);
            }
        }
        if (!s_rh_on) {
            memcpy(s_rh_mv, r + 0xB92CC, 6);
            s_rh_on = 1;
            static int said = 0;
            if (said++ < 40) fprintf(stderr, "pickup view: Regina stands still under the world picture (act %d frame %d, her step %d) - "
                                     "her mode handler waits\n", r[0xB92C9], r[0xB92EC] | (r[0xB92ED] << 8),
                                     (int16_t)(r[0xB92D0] | (r[0xB92D1] << 8)));
        }
        s_rh_n++;
        memset(r + 0xB92CC, 0, 6);
        *out = 0x80020A94u;
        return;
    }
    static int post = 0;                          /* 28.11 отладка: ещё три её такта после окна */
    if (s_rh_on) {
        st_regdump("go", s_rh_n);
        post = 3;
        if (r) memcpy(r + 0xB92CC, s_rh_mv, 6);
        s_rh_on = 0;
        static int said = 0;
        if (said++ < 40) fprintf(stderr, "pickup view: Regina goes on after %d ticks (her step back; the game's stand undone on %d of them)%s\n",
                                 s_rh_n, s_rh_undone, s_rh_n >= 120 ? " - the ceiling" : "");
    } else if (post > 0 && fn == 0x8004D728u) { st_regdump("post", 3 - post); post--; }
    else if (fn == 0x8004D728u && r && st_regdump_dir()) {   /* 28.11 отладка: её такты до окна - кольцо из 4 */
        memcpy(g_st_pre_ring[g_st_pre_n & 3], r + 0xB9200, 0x400);
        if (g_st_pre_full[0]) memcpy(g_st_pre_full[g_st_pre_n & 3], r, 0x200000);
        g_st_pre_n++;
    }
    if (!hold) { s_rh_n = 0; s_rh_snap_ok = 0; }
}

/* 25.11.2026 поздно (DC_STAIRS_PLAY, версия 3). Генкод func_8004D034 (обработчик режима Регины): на акте обработчик режима 1
 * (0x8004D728) - шаг анимации действия 0 режима 4 (0x80053BC4), ровно то, что шло на актах версий 1-2, но в режиме 1 */
uint32_t dc_stairs_mode_fn(uint32_t actor, uint32_t fn) {
    if (actor == ST_PV) {                     /* 26.11 ночь (DC_PICKUP_REGINA_HOLD): под картинкой окна предмета она стоит */
        uint32_t out = fn;
        st_regina_hold(fn, &out);
        if (out != fn) return out;
        st_regina_pre(fn);                    /* 28.11 (DC_PICKUP_REGINA_BACK): не под окном - копия начала её такта */
    }
    return (s_on == 1 && (s_pl != PL_NONE || s_gw) && actor == ST_PV && fn == 0x8004D728u) ? 0x80053BC4u : fn;
}
/* генкод func_8001DAE8: на акте пад игре - нулём (как при флаге (1,2), но без флага в RAM - рантайм не видит сцену);
 * 30.11: и на ходу по лестнице игры (DC_STAIRS_GAME_WALK) */
int dc_stairs_pad_off(void) { return s_on == 1 && (s_pl != PL_NONE || s_gw); }
/* main.cpp (рулёжка уступает), memory.c (трим курса и бег для камеры), dc_quickslots.c (быстрые слоты): акт ведём мы */
int dc_stairs_drive_now(void) { return s_on == 1 && (s_pl != PL_NONE || s_gw); }

/* ⭐ 30.11.2026 - ЛЕСТНИЦЫ ИГРЫ: «ВПЕРЁД» У ЛЕСТНИЦЫ ЗАПУСКАЕТ ХОД, КАК ✕, ВО ВСЕХ КОМНАТАХ (DC_STAIRS_HOLD_ANY; игрок, слот 84,
 * ST50B: «Сделай так же, что типа, когда просто вперед жмешь у этой лестницы, автоматически включается по ней перемещение. Да, то есть
 * вперед жмешь у лестницы, автоматически включается. Как в той комнате мы делали»; слот 95, ST50A: «когда игрок просто жмет вперед,
 * да, через полсекунды Регина автоматически поднимается по лестнице, автоматически триггерится на поднятие»).
 * Лестница игры (ST50A, ST50B; у ST107/ST206 - наш акт выше) устроена так (скрипты слотов 84 и 95, проверка зон func_8001A8AC): зона
 * у подножия или у верха - тип 3, +0x11 = 2 (нужен ✕, проверяется её место); её подпрограмма первой командой 0x28 ставит на один такт
 * зону «точка впереди» (тип 3, +0x11 = 1: точка в 400 перед ней, ✕ не нужен), а подпрограмма той зоны - ход по ступеням (команда
 * 0x58 вида 0x10, вверх или вниз). Правило узнаёт такую пару по самому скрипту, не по комнате: она в зоне ✕ своего уровня, и это
 * первая зона ✕ по таблице, которая её берёт (её и получит ✕); точка в 400 перед ней - в четырёхугольнике зоны хода (✕ сейчас
 * запустил бы ход); вперёд пада игры (0x1000, шагом или бегом) держится DC_STAIRS_HOLD_TICKS тактов подряд (15 = 0,5 с, как у ST107);
 * она стоит, идёт или бежит и не целится. Тогда на входе проверки зон ставится защёлка ✕ (2,8) - дальше всё делает сама игра, как от
 * ✕ (подпрограмма, зона, ход); защёлку проверка зон снимает сама в конце такта. DC_STAIRS_HOLD_ANY=0 - только ✕, как было. */
static const uint8_t k_sw_opsz[128] = {    /* длины команд скрипта (как s_op_size в pt_renderer.c) */
    1, 4, 4, 4, 0, 4, 4, 4,   4, 8, 4, 4, 0, 4, 0, 0,     0, 0, 4, 4, 4, 8, 4, 4,   4, 1, 1, 1, 1, 1, 1, 1,
    24, 8, 4, 32, 8, 4, 4, 4, 32, 8, 8, 8, 4, 4, 20, 4,   4, 4, 4, 4, 4, 8, 8, 8,   4, 4, 12, 4, 8, 12, 4, 8,
    12, 4, 20, 8, 8, 8, 8, 4, 4, 4, 4, 12, 32, 8, 8, 8,   8, 8, 4, 12, 4, 12, 28, 8, 8, 20, 4, 44, 4, 4, 20, 12,
    4, 4, 8, 8, 4, 4, 4, 8,   8, 4, 8, 4, 4, 4, 4, 4,     1, 1, 4, 4, 4, 4, 4, 4,   4, 4, 4, 4, 4, 4, 4, 4 };
static uint32_t sw_op_len(const uint8_t *r, uint32_t pc) {       /* 0 - неизвестная */
    const uint8_t op = r[pc];
    if (op == 0x23) return 32u;
    if (op == 0x01 || op == 0x04 || op == 0x05 || op == 0x0C || op == 0x0E || op == 0x0F || op == 0x10 || op == 0x26 || op == 0x2F ||
        op == 0x48) return 4u;
    if (op == 0x5A) return 4u + 8u * r[pc + 3];
    if (op == 0x28) {
        const uint8_t b2 = r[pc + 2];
        if (b2 >= 12u) return 0u;
        const uint32_t t = rd32(r, (0x80019310u & 0x1FFFFFu) + 4u * b2);   /* 12.12: полный адрес - карта кода другого диска */
        return t == 0x80057464u ? 48u : t == 0x80057470u ? 40u : t == 0x8005747Cu ? 36u : t == 0x80057488u ? 44u :
               t == 0x800574B0u ? 52u : 32u;
    }
    return k_sw_opsz[op & 127];
}
static uint32_t sw_sub(const uint8_t *r, unsigned sub) {         /* адрес подпрограммы скрипта комнаты, 0 - нет */
    const uint32_t sv = rd32(r, 0x100014u);
    if ((sv & 0xFFE00000u) != 0x80000000u) return 0;
    const uint32_t s = sv & 0x1FFFFFu;
    if (s < 0x100000u || s + 0x40u >= 0x200000u) return 0;
    const uint32_t n = rd32(r, s);
    if (n < 4u * (sub + 1u) || n > 1024u || (n & 3u)) return 0;
    const uint32_t a = s + rd32(r, s + 4u * sub);
    if (a <= s || a + 0x40u >= 0x200000u) return 0;
    return a;
}
static int sw_is_walk(const uint8_t *r, uint32_t a) {           /* первые команды подпрограммы: 0x58 вида 0x10 - ход по ступеням */
    for (int k = 0; k < 8; k++) {
        const uint8_t op = r[a];
        if (op == 0x58) return r[a + 2] == 0x10;
        if (op == 0x04 || op == 0x10) return 0;
        const uint32_t n = sw_op_len(r, a);
        if (!n || a + n + 0x10u >= 0x200000u) return 0;
        a += n;
    }
    return 0;
}
/* зона ✕ z у лестницы игры: её подпрограмма ставит зону «точка впереди», чья подпрограмма - ход; запись той зоны или 0 */
static uint32_t sw_walk_zone(const uint8_t *r, uint32_t z) {
    uint32_t a = sw_sub(r, ru16(r, z + 0x1A));
    if (!a) return 0;
    for (int k = 0; k < 4; k++) {
        const uint8_t op = r[a];
        if (op == 0x28 && r[a + 4u + 0x10u] == 3 && (r[a + 4u + 0x11u] & 3u) == 1u) {
            const uint32_t w = sw_sub(r, ru16(r, a + 4u + 0x1Au));
            if (w && sw_is_walk(r, w)) return a + 4u;
        }
        if (op == 0x04 || op == 0x10) return 0;
        const uint32_t n = sw_op_len(r, a);
        if (!n || a + n + 0x40u >= 0x200000u) return 0;
        a += n;
    }
    return 0;
}
static int sw_on(const uint8_t *r) {
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("DC_STAIRS_HOLD_ANY");
        if (e && *e == '0') { on = 0; fprintf(stderr, "stairs: the game's stairs start only by the Cross (DC_STAIRS_HOLD_ANY=0)\n"); }
        else {
            if (!rd32(r, k_sig[0].a & 0x1FFFFFu)) return 0;      /* exe ещё не в RAM */
            on = 1;
            for (unsigned k = 0; k < sizeof k_sig / sizeof k_sig[0]; k++)
                if (!st_sig_eqv(rd32(r, k_sig[k].a & 0x1FFFFFu), k_sig[k].w)) on = 0;
            fprintf(stderr, on ? "stairs: the game's stairs in every room (a Cross zone whose script sets the stairs walk zone) start by "
                                 "forward held toward them too, as by the Cross (DC_STAIRS_HOLD_ANY=0 - only the Cross)\n"
                               : "stairs: forward toward the game's stairs off - the game's code is not the one known\n");
        }
    }
    return on == 1;
}
/* 02.12.2026 (слот 103, ST610; DC_STAIRS_HOLD_ANY_EDGE, =0 - как было): игрок: «Как будто слишком долго нужно ждать, прежде чем у
 * Регины включится автоматический там спуск или подъем на лестницу. Как будто секунду нужно ждать вместо полсекунды.» Его запись
 * (moverec 1202-111544): во всех трёх подходах (подъём - счёт f446-474, спуск - f1034-1062, спуск - f1366-1394) она 13-15 тактов из 15
 * бежала на месте у края: игра не пускает её на лестницу (за такт вперёд по её курсу 0-30 при скорости 130), она скользит вдоль края,
 * а счёт ждёт все 15 тактов. У ST107/ST206 на это есть край версии 3 (DC_STAIRS_PLAY_EDGE: ход со второго такта), у лестниц игры края
 * не было, а он просил их «как в той комнате мы делали». Теперь общее правило для лестниц игры: со второго такта счёта, если за такт
 * она прошла вперёд по своему курсу меньше трети своей скорости (бег 130, шаг 54; упёрлась - игра не пускает дальше), ✕ отдаётся
 * сразу; пока бежит или идёт свободно - счёт, как был. Место, где ✕ отдан, - то, где ✕ игрока запустил бы ход сам. */
static int sw_edge_on(void) {
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("DC_STAIRS_HOLD_ANY_EDGE");
        v = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, v ? "stairs: at the edge of the game's stairs (forward along her heading less than a third of her speed in a tick - "
                            "the game does not let her on) forward held 2 ticks gives the Cross at once (DC_STAIRS_HOLD_ANY_EDGE=0 - only the "
                            "hold)\n"
                          : "stairs: the game's stairs start only after the hold, at the edge too (DC_STAIRS_HOLD_ANY_EDGE=0)\n");
    }
    return v;
}
static int s_sw_n = 0;
static uint32_t s_sw_z = 0;
static int s_sw_px = 0, s_sw_pz = 0;                      /* 02.12: её место на прошлом такте счёта (край) */
static void sw_zone_entry(uint8_t *r) {
    if (!sw_on(r) || !g_dc_stairs_modern) return;      /* 21.12.2026: Stairs Behavior Original - только ✕ */
    (void)sw_edge_on();                                  /* 02.12: строка ключа - в начале журнала */
    if (s_gw) { s_sw_n = 0; return; }                  /* 30.11: ход по лестнице уже идёт (DC_STAIRS_GAME_WALK) */
    const int need = st_hold_ticks();
    const int room = ru16(r, ST_ROOM);
    if (!need || ru16(r, ST_SCREEN) != 3 || (s_on == 1 && (room == R107 || room == R206))) { s_sw_n = 0; return; }
    /* те же условия, что у самой проверки зон и у ✕ лестницы ST107 */
    if ((int8_t)r[ST_G + 0x6D] != 0 || (rd32(r, ST_G + 0x40) & 0x20u) || r[ST_P + 0x11E] != 0 || (rd32(r, ST_FL2) & 0x4000u) ||
        r[ST_P + 0x3C] != 1 || ru16(r, ST_P + 0x152) != 0 || (r[ST_FL1] & 4u) || (r[ST_FL2 + 1] & 1u)) { s_sw_n = 0; return; }
    const uint8_t *sp = memory_get_scratchpad_ptr();
    const int sub = r[ST_P + 0x3D];
    if (!sp || !((sp[8] | (sp[9] << 8)) & 0x1000) || (sub != 0 && sub != 1 && sub != 5)) { s_sw_n = 0; return; }
    const int x = rd16(r, ST_P + 0x20), z = rd16(r, ST_P + 0x24), h = ru16(r, ST_P + 0x2A) & 4095, lev = r[ST_P + 0x48];
    const float a = (float)h * (6.2831853f / 4096.f);
    const int px = x + (int)lrintf(400.f * sinf(a)), pz = z + (int)lrintf(400.f * cosf(a));   /* как сама проверка зон */
    uint32_t cz = 0, wz = 0;
    for (unsigned i = 0; i < 32u; i++) {                 /* первая зона ✕ её уровня, которая её берёт, - её и получит ✕ */
        const uint32_t v = rd32(r, ST_G + 0x1E8u + 4u * i);
        if ((v & 0xFFE00000u) != 0x80000000u) continue;
        const uint32_t q = v & 0x1FFFFFu;
        if (q < 0x10000u || q + 0x20u >= 0x200000u) continue;
        if (!r[q + 0x13] || r[q + 0x12] != lev || !(r[q + 0x11] & 2u)) continue;
        if (!((r[q + 0x11] & 1u) ? in_quad(r, q, px, pz) : in_quad(r, q, x, z))) continue;
        cz = q;
        if (r[q + 0x10] == 3) wz = sw_walk_zone(r, q);
        break;
    }
    if (!wz || r[wz + 0x12] != lev || !in_quad(r, wz, px, pz)) { s_sw_n = 0; return; }
    if (wz != s_sw_z) { s_sw_z = wz; s_sw_n = 0; }
    ++s_sw_n;
    int edge = 0, adv = 0;                               /* 02.12: край (DC_STAIRS_HOLD_ANY_EDGE) */
    const int spd = rd16(r, ST_P + 0x44);
    if (s_sw_n >= 2 && s_sw_n < need && spd >= 20 && sw_edge_on()) {
        adv = (int)lrintf((float)(x - s_sw_px) * sinf(a) + (float)(z - s_sw_pz) * cosf(a));
        edge = 3 * adv < spd;
    }
    s_sw_px = x; s_sw_pz = z;
    if (s_sw_n < need && !edge) return;
    static int said = 0;
    if (said++ < 60) {
        if (edge)
            fprintf(stderr, "stairs: she reached the edge of the game's stairs in ST%03X at %d,%d,%d heading %d (sub %d): %d forward in a tick "
                    "at speed %d, forward held %d ticks - the Cross is given to the zone check at once (zone %06X, its stairs walk zone "
                    "%06X; DC_STAIRS_HOLD_ANY_EDGE)\n", room, x, rd16(r, ST_P + 0x22), z, h, sub, adv, spd, s_sw_n, cz, wz);
        else
            fprintf(stderr, "stairs: forward held %d ticks toward the game's stairs in ST%03X at %d,%d,%d heading %d (sub %d) - the Cross is "
                    "given to the zone check (zone %06X, its stairs walk zone %06X; DC_STAIRS_HOLD_ANY)\n", s_sw_n, room, x,
                    rd16(r, ST_P + 0x22), z, h, sub, cz, wz);
    }
    s_sw_n = 0;
    r[ST_FL2 + 1] |= 1u;                                 /* защёлка ✕ (2,8) - как нажатие */
}

/* ===== 30.11.2026: ХОД ПО ЛЕСТНИЦАМ ИГРЫ В РЕЖИМЕ 1 (DC_STAIRS_GAME_WALK) =========================================================
 * Игрок, слот 84 (ST50B): «здесь дергание осталось камеры в конце, в начале бега, поднятия или спуска. Если камеру просто крутить во
 * время всего скрипта, да, поднятия или спуска, то можно увидеть, как она лагает, подлагивает, изображение подлагивает»; слот 95 (ST50A):
 * «Регина рывком в один кадр смещается почти в конце бега, подбегая ко второй лестнице, к спуску. Вот и в целом тут есть рывки при
 * начале ходьбы и при конце ходьбы тоже... Даже после спуска, если ты немножечко пробегаешь дальше, есть вот этот вот скачок со
 * смещением Регины почему-то и камеры».
 * Разбор (его записи слотов 84 и 95, копии сейвов): ход по ступеням ведёт задача игры - команда скрипта 0x58 вида 0x10, обработчик в
 * оверлее комнаты (у ST50B, ST50A, ST506, ST609 код один, подпись ниже; у ST309 код другой - его не трогаем):
 *  - такт T+1: команда 0x37 ставит курс к лестнице разом (964 -> 1024 у слота 84) и создаёт задачу; T+2 и T+3 она стоит (состояния 0
 *    и 1), режим 4, +0x152 = 2, флаг (1,2) - для рантайма это сцена: правила камеры сцены включаются на входе и выключаются на выходе;
 *  - с T+4 N шагов по 28 (раненая 19) по курсу и по 19 (13) по высоте, N = 425 L / 19 + 1: последний шаг перелетает цель по высоте на
 *    17, затем состояние 3 ставит высоту цели, режим 1 и снимает бит 15 +0x140, и в том же такте коллизия стен выталкивает её на
 *    52-109 вперёд одним кадром (то же, что «97 вперёд и 17 ниже» у комнаты 119 в разборе 05.11).
 * Теперь, как акт версии 3 у ST107/ST206: задачу хода узнаём по коду её обработчика (388 слов, переходы внутри - от его начала, адрес
 * таблицы состояний - маской; в таблице те же 7 состояний), на входе раннера, пока она не начата, снимаем её и ведём ход сами в режиме
 * 1 (действие 1, пад игре нулём, обработчик режима - шаг анимации, как у версии 3):
 *  - клип ступеней игры с фазы ходьбы и со смешиванием игры (4, раненая 6) с того же такта, без двух тактов стояния; курс - от курса
 *    до команды 0x37 к курсу лестницы за 6 тактов;
 *  - те же N шагов по курсу лестницы (вектор - по таблице синусов игры, как ApplyMatrixSV), высота - к цели без перелёта;
 *  - в конце проба: коллизия стен игры на копии её записи в месте конца; если она вытолкнула бы её вперёд - доходим туда тем же
 *    шагом, и коллизия после конца уже не двигает;
 *  - 30.11 поздно: боковую часть того толчка (слот 95, подъём у края ступеней: 22-28 вбок за один такт после последнего шага)
 *    разносим на последние 8 шагов - проба в месте конца на каждом из них, сдвиг вбок растёт от 1/8 до целого
 *    (DC_STAIRS_GAME_WALK_SIDE=0 - одним шагом в конце, как было днём);
 *  - конец - как состояние 3 игры (режим 1, клип покоя со смешиванием 10, флаг (2,0x12) назад); камера после конца держит точку, как
 *    после акта версии 3 (dc_stairs_end_still).
 * Родной режим (O) и задача, начатая до нас (загрузка посреди хода), - как было. DC_STAIRS_GAME_WALK=0 - ход ведёт игра, как было. */
#define GW_WORDS  388u
#define GW_SIG    0x701994B2u
#define GW_SINTAB 0xAC618u                     /* таблица игры rcossin: пары sin, cos на 4096 углов */
static int s_gw_on = -1;
static int s_gw_tick = 0, s_gw_h_mem = 0, s_gw_h_tick = -100;   /* такт раннера; её курс на входе проверки зон (до команды 0x37) */
static int s_gw_room = 0, s_gw_tt = 0, s_gw_n = 0, s_gw_i = 0, s_gw_out = 0, s_gw_ot = 0;
static int s_gw_h0 = 0, s_gw_h1 = 0, s_gw_inj = 0, s_gw_dir = 0, s_gw_d = 0, s_gw_L = 0;
static int s_gw_x0 = 0, s_gw_y0 = 0, s_gw_z0 = 0, s_gw_ty = 0, s_gw_sx = 0, s_gw_sz = 0, s_gw_dy = 0, s_gw_px = 0, s_gw_pz = 0;
static uint8_t s_gw_keep[0xB9F00u - ST_P];     /* проба коллизии: её запись и скелет */
static uint8_t s_gw_spad[1024];                /* ... и scratchpad */
#define GW_SIDE_K 8                            /* 30.11 поздно: боковая часть толчка в месте конца - на последние 8 шагов */
static int s_gw_side = 1, s_gw_lx = 0, s_gw_lz = 0;   /* DC_STAIRS_GAME_WALK_SIDE; оценка боковой части (проба с позой этого такта) */

static int gw_on(void) {
    if (s_gw_on < 0) {
        const char *e = getenv("DC_STAIRS_GAME_WALK");
        s_gw_on = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "stairs: %s (DC_STAIRS_GAME_WALK=%d)\n", s_gw_on
                ? "the game's stairs walk (script command 0x58 kind 0x10) goes in play: mode 1, the game's clip and steps from the same "
                  "tick, the turn over 6 ticks, no height overshoot, the wall push at the end walked out"
                : "the game's stairs walk as before (mode 4)", s_gw_on);
        const char *e2 = getenv("DC_STAIRS_GAME_WALK_SIDE");
        s_gw_side = (e2 && *e2 == '0') ? 0 : 1;
        if (s_gw_on)
            fprintf(stderr, "stairs: the side part of the game's wall push at the end place of its stairs walk %s (DC_STAIRS_GAME_WALK_SIDE=%d)\n",
                    s_gw_side ? "goes over the last 8 steps of the walk" : "is walked out in one step at the end", s_gw_side);
    }
    return s_gw_on;
}
static uint32_t gw_code_hash(const uint8_t *r, uint32_t h) {    /* h - адрес обработчика (0x80...) */
    uint32_t f = 0x811C9DC5u;
    for (uint32_t k = 0; k < GW_WORDS; k++) {
        uint32_t w = rd32(r, (h & 0x1FFFFFu) + 4u * k);
        const uint32_t op = w >> 26;
        if (op == 2u || op == 3u) {                     /* j / jal внутрь обработчика - от его начала */
            const uint32_t t = ((w & 0x03FFFFFFu) << 2) | 0x80000000u;
            if (t >= h && t < h + 4u * GW_WORDS) w = (op << 26) | (t - h);
        }
        if (k == 7u || k == 10u) w &= 0xFFFF0000u;      /* lui / addiu адреса таблицы состояний */
        for (int b = 0; b < 4; b++) { f ^= (w >> (8 * b)) & 0xFFu; f *= 0x01000193u; }
    }
    return f;
}
static int gw_code_ok(const uint8_t *r, uint32_t h) {
    if ((h & 0xFFE00000u) != 0x80000000u || (h & 3u)) return 0;
    const uint32_t p = h & 0x1FFFFFu;
    if (p < 0x10000u || p + 4u * GW_WORDS >= 0x200000u) return 0;
    if (gw_code_hash(r, h) != GW_SIG) return 0;
    const uint32_t w7 = rd32(r, p + 28u), w10 = rd32(r, p + 40u);
    const uint32_t st = ((w7 & 0xFFFFu) << 16) + (uint32_t)(int32_t)(int16_t)(w10 & 0xFFFFu);
    if ((st & 0xFFE00000u) != 0x80000000u || (st & 0x1FFFFFu) + 28u >= 0x200000u) return 0;
    static const uint32_t off[7] = { 0x54u, 0x2F0u, 0x480u, 0x238u, 0u, 0x404u, 0x594u };
    for (uint32_t i = 0; i < 7u; i++) {
        const uint32_t v = rd32(r, (st & 0x1FFFFFu) + 4u * i);
        if (i == 4u ? v != 0x8005FFF0u : v != h + off[i]) return 0;
    }
    return 1;
}
/* задача хода игры, ещё не начатая (состояние 0): адрес записи задачи в RAM или 0 */
static uint32_t gw_find(const uint8_t *r) {
    const uint32_t tb = rd32(r, 0xC1B28u);
    if ((tb & 0xFFE00000u) != 0x80000000u || (tb & 0x1FFFFFu) + 0x400u >= 0x200000u) return 0;
    for (uint32_t i = 0; i < 10u; i++) {
        const uint32_t e = ST_G + 0x8FFCu + 0x24u * i;
        if (!(r[e] & 1u) || r[e + 1] != 0x10u || r[e + 3] != 0) continue;
        if (gw_code_ok(r, rd32(r, (tb & 0x1FFFFFu) + 4u * r[e + 1]))) return e;
    }
    return 0;
}
static void gw_sincos(const uint8_t *r, int h, int *s, int *c) {   /* как RotMatrix по одному курсу: значения таблицы игры */
    h &= 4095;
    if (rd16(r, GW_SINTAB) == 0 && rd16(r, GW_SINTAB + 2u) == 4096 && rd16(r, GW_SINTAB + 4u * 1024u) == 4096) {
        *s = rd16(r, GW_SINTAB + 4u * (uint32_t)h); *c = rd16(r, GW_SINTAB + 2u + 4u * (uint32_t)h);
        return;
    }
    const double a = (double)h * (6.283185307179586 / 4096.0);   /* та же таблица: floor(4096 sin + 0,5) на всех 4096 углах */
    *s = (int)floor(4096.0 * sin(a) + 0.5); *c = (int)floor(4096.0 * cos(a) + 0.5);
}
static void gw_zone_entry(const uint8_t *r) { s_gw_h_mem = ru16(r, ST_P + 0x2A) & 4095; s_gw_h_tick = s_gw_tick; }
/* проба: коллизия стен игры (func_80080A6C) на копии её записи в точке (px, py, pz), бит 15 +0x140 снят - как в такте после
 * состояния 3; уровень стен - по высоте точки, как его считает функция пола игры (func_800644F4: -(y / 425) с отбросом дробной
 * части): на последнем шаге уровень в RAM ещё прошлый (на ступень ниже). Запись, скелет и scratchpad - назад. Вернуть 1 и место,
 * куда коллизия её поставила бы */
static int gw_probe(CPUState *cpu, uint8_t *r, int px, int py, int pz, int *tx, int *tz) {
    uint8_t *sp = memory_get_scratchpad_ptr();
    if (!sp) return 0;
    memcpy(s_gw_keep, r + ST_P, sizeof s_gw_keep);
    memcpy(s_gw_spad, sp, sizeof s_gw_spad);
    int lev = -(py / 425);
    if (lev < 0) lev = 0;
    if (lev > 255) lev = 255;
    wr16(r, ST_P + 0x20, px); wr16(r, ST_P + 0x22, py); wr16(r, ST_P + 0x24, pz);
    r[ST_P + 0x48] = (uint8_t)lev;
    wr16(r, ST_P + 0x140, ru16(r, ST_P + 0x140) & 0x7FFF);
    wr16(r, ST_P + 0x152, 0);
    wr16(r, ST_P + 0x13C, px); wr16(r, ST_P + 0x13E, pz);
    st_call(cpu, func_80066260, ST_PV, 0, 0, 0, -1);     /* кости по нашему месту */
    st_call(cpu, func_80080A6C, ST_PV, 0, 0, 0, -1);
    *tx = rd16(r, ST_P + 0x20); *tz = rd16(r, ST_P + 0x24);
    memcpy(r + ST_P, s_gw_keep, sizeof s_gw_keep);
    memcpy(sp, s_gw_spad, sizeof s_gw_spad);
    return 1;
}
static void gw_end_state(CPUState *cpu, uint8_t *r) {           /* как состояние 3 хода игры */
    wr32(r, ST_P + 0x3C, 1u);
    wr16(r, ST_P + 0x140, ru16(r, ST_P + 0x140) & 0x7FFF);
    wr16(r, ST_P + 0x152, 0);
    wr16(r, ST_P + 0x12C, ru16(r, ST_P + 0x12C) & 0xFFEF);
    r[ST_P + 0x174] |= 0x80;
    if (rd32(r, ST_FL2) & 0x40000u) st_call(cpu, func_8004A840, 2, 0x12, 0, 0, -1);
    const uint32_t mt = rd32(r, ST_P + 0x220);
    if ((mt & 0xFFE00000u) == 0x80000000u && (mt & 0x1FFFFFu) + 4u < 0x200000u)
        st_call(cpu, func_80060A20, ST_ANIM, rd32(r, mt & 0x1FFFFFu), 1, 10, -1);
}
static void gw_finish(CPUState *cpu, uint8_t *r, const char *how) {
    s_gy = s_gw_ty;
    wr16(r, ST_P + 0x2A, s_gw_h1);
    gw_pos_write(r);
    gw_end_state(cpu, r);
    fprintf(stderr, "stairs: end of the game's stairs walk %s in ST%03X at %d,%d,%d heading %d after %d ticks (%d steps of %d, %d ticks "
            "out, the push was %d,%d; level %d) - %s\n", s_gw_dir ? "down" : "up", ru16(r, ST_ROOM), s_gx, s_gy, s_gz, s_gw_h1, s_gw_tt,
            s_gw_i, s_gw_n, s_gw_ot, s_gw_px, s_gw_pz, r[ST_P + 0x48], how);
    s_gw = 0;
    s_end_still = 1; s_end_room = ru16(r, ST_ROOM); s_end_x = s_gx; s_end_z = s_gz;
    if (s_end_ref_on < 0) {
        const char *e = getenv("DC_STAIRS_END_REF"); s_end_ref_on = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "stairs: after the act the place she stands at is taken from the game on the first 2 ticks (her own half step "
                "after the walk; DC_STAIRS_END_REF=0 - our count as before)\n");
    }
    s_end_ref = s_end_ref_on ? 2 : 0;
}
/* ход снят: ram 0 - RAM не трогать (загрузка), 1 - биты и флаг (2,0x12) назад, 2 - ещё и стойка игры */
static void gw_drop(CPUState *cpu, uint8_t *r, const char *why, int ram) {
    fprintf(stderr, "stairs: the game's stairs walk dropped - %s (ST%03X at %d,%d,%d, mode %d act %d, B93DE %d B93AA %d, %d ticks)\n",
            why, ru16(r, ST_ROOM), rd16(r, ST_P + 0x20), rd16(r, ST_P + 0x22), rd16(r, ST_P + 0x24), r[ST_P + 0x3C], r[ST_P + 0x3D],
            ru16(r, ST_P + 0x152), r[ST_P + 0x11E], s_gw_tt);
    if (ram == 2 && r[ST_P + 0x3C] == 1) gw_end_state(cpu, r);
    else if (ram) pl_bits_off(cpu, r);
    s_gw = 0;
}
/* один такт хода: курс, шаг, в конце - проба коллизии и выход из её толчка */
static void gw_step(CPUState *cpu, uint8_t *r) {
    r[ST_P + 0x1C0] &= 0xFE;                           /* как обработчик хода игры: каждый такт */
    s_gw_tt++;
    if (r[ST_P + 0x3D] != 1) { r[ST_P + 0x3D] = 1; r[ST_P + 0x3E] = 1; }
    int d = (s_gw_h1 - s_gw_h0) & 4095;
    if (d > 2048) d -= 4096;
    wr16(r, ST_P + 0x2A, s_gw_tt >= 6 ? s_gw_h1 : (s_gw_h0 + d * s_gw_tt / 6) & 4095);
    int tx = 0, tz = 0;
    if (!s_gw_out) {
        s_gw_i++;
        s_gx = s_gw_x0 + s_gw_i * s_gw_sx; s_gz = s_gw_z0 + s_gw_i * s_gw_sz;
        s_gy = s_gw_y0 + s_gw_i * s_gw_dy;
        if (s_gw_dy < 0 ? s_gy < s_gw_ty : s_gy > s_gw_ty) s_gy = s_gw_ty;
        /* 30.11 поздно: последние шаги - проба в месте конца (высота цели), её боковая часть (поперёк хода) входит понемногу:
         * на шаге j из kk сдвиг вбок j/kk оценки этого такта; толчок вдоль хода - выходом после конца, как прежде */
        const int kk = s_gw_n < GW_SIDE_K ? s_gw_n : GW_SIDE_K, j = s_gw_i - (s_gw_n - kk);
        if (s_gw_side && j >= 1) {
            const int ex = s_gw_x0 + s_gw_n * s_gw_sx, ez = s_gw_z0 + s_gw_n * s_gw_sz;
            const double sl = sqrt((double)s_gw_sx * s_gw_sx + (double)s_gw_sz * s_gw_sz);
            if (sl > 0.5 && gw_probe(cpu, r, ex, s_gw_ty, ez, &tx, &tz)) {
                const double px = tx - ex, pz = tz - ez, ux = s_gw_sx / sl, uz = s_gw_sz / sl, f = px * ux + pz * uz;
                if (px * px + pz * pz <= 400.0 * 400.0) { s_gw_lx = (int)lrint(px - f * ux); s_gw_lz = (int)lrint(pz - f * uz); }
                else { s_gw_lx = 0; s_gw_lz = 0; }
            }
            s_gx += s_gw_lx * j / kk; s_gz += s_gw_lz * j / kk;
            if (j == kk && (s_gw_lx || s_gw_lz))
                fprintf(stderr, "stairs: the side part %d,%d of the game's wall push at the end place went in over the last %d steps of the "
                        "walk (DC_STAIRS_GAME_WALK_SIDE=0 - in one step at the end)\n", s_gw_lx, s_gw_lz, kk);
        }
        gw_pos_write(r);
        if (s_gw_i < s_gw_n) return;
        s_gy = s_gw_ty;
        gw_pos_write(r);
        if (!gw_probe(cpu, r, s_gx, s_gy, s_gz, &tx, &tz)) { gw_finish(cpu, r, "no probe"); return; }
        s_gw_px = tx - s_gx; s_gw_pz = tz - s_gz;
        const double len = sqrt((double)s_gw_px * s_gw_px + (double)s_gw_pz * s_gw_pz);
        if (len < 1.0) { gw_finish(cpu, r, "no wall push here"); return; }
        if (len > 400.0 || s_gw_px * s_gw_sx + s_gw_pz * s_gw_sz < 0) { gw_finish(cpu, r, "the wall push stays the game's (back or far)"); return; }
        s_gw_out = 1;
        fprintf(stderr, "stairs: the game's wall push after the stairs walk would move her by %d,%d (%.0f) - walked out at the same step\n",
                s_gw_px, s_gw_pz, len);
        return;
    }
    s_gw_ot++;
    if (!gw_probe(cpu, r, s_gx, s_gy, s_gz, &tx, &tz)) { gw_finish(cpu, r, "no probe"); return; }
    const int ex = tx - s_gx, ez = tz - s_gz;
    const double len = sqrt((double)ex * ex + (double)ez * ez);
    if (len < 1.0) { gw_finish(cpu, r, "walked out of the wall push"); return; }
    if (len > 400.0 || s_gw_ot > 30) { gw_finish(cpu, r, "the walk out stopped (far or long)"); return; }
    if (len <= (double)s_gw_d) { s_gx = tx; s_gz = tz; gw_finish(cpu, r, "walked out of the wall push"); return; }
    s_gx += (int)lrint((double)ex * s_gw_d / len); s_gz += (int)lrint((double)ez * s_gw_d / len);
    gw_pos_write(r);
}
static void gw_start(CPUState *cpu, uint8_t *r, uint32_t e) {
    const int dir = r[e + 2] ? 1 : 0, L = r[e + 7];
    if (L < 1 || L > 20 || !st_clips_ok(r)) {
        static int said = 0;
        if (said++ < 8) fprintf(stderr, "stairs: the game's stairs walk left to the game (levels %d, clips %s)\n", L, st_clips_ok(r) ? "ok" : "not the game's");
        return;
    }
    const int inj = st_injured(r);
    const int k = (dir ? 2 : 0) + (inj ? 1 : 0), n = k_clip[k].n + 1;
    const int act0 = r[ST_P + 0x3D], nfr = r[ST_P + 0x78] + 1, fr = r[ST_P + 0x79];
    int start = (act0 == 1 || act0 == 5) ? fr * n / (nfr ? nfr : 1) : 0;   /* фаза ходьбы -> фаза ступеней, как состояние 0 игры */
    if (start >= n) start = n - 1;
    const int h1 = ru16(r, ST_P + 0x2A) & 4095;      /* курс лестницы - его уже поставила команда 0x37 */
    const int h0 = (s_gw_h_tick == s_gw_tick - 1) ? s_gw_h_mem : h1;
    int sn = 0, cs = 4096;
    gw_sincos(r, h1, &sn, &cs);
    const int vy = inj ? 13 : 19;
    s_gw_d = inj ? 19 : 28;
    s_gw_sx = (sn * s_gw_d) >> 12; s_gw_sz = (cs * s_gw_d) >> 12;   /* как ApplyMatrixSV (0, 0, d): сдвиг с округлением вниз */
    s_gw_dy = dir ? vy : -vy;
    s_gw_x0 = rd16(r, ST_P + 0x20); s_gw_y0 = rd16(r, ST_P + 0x22); s_gw_z0 = rd16(r, ST_P + 0x24);
    s_gw_ty = s_gw_y0 + (dir ? 425 * L : -425 * L);
    s_gw_n = 425 * L / vy + 1;
    s_gw_L = L; s_gw_h0 = h0; s_gw_h1 = h1; s_gw_inj = inj; s_gw_dir = dir;
    s_gw_i = 0; s_gw_tt = 0; s_gw_out = 0; s_gw_ot = 0; s_gw_px = 0; s_gw_pz = 0; s_gw_lx = 0; s_gw_lz = 0;
    s_gx = s_gw_x0; s_gy = s_gw_y0; s_gz = s_gw_z0;
    const int ax = rd16(r, ST_P + 0x28), az = rd16(r, ST_P + 0x2C);
    r[e] &= (uint8_t)~1u;                              /* задачу игры не запускать: ход ведём мы */
    pl_state_on(cpu, r);
    st_call(cpu, func_80061094, ST_ANIM, k_clip[k].clip, 1, (uint32_t)start, inj ? 6 : 4);
    s_end_still = 0; s_end_ref = 0;
    s_gw = 1; s_gw_room = ru16(r, ST_ROOM);
    fprintf(stderr, "stairs: the game's stairs walk %s in ST%03X taken into play at %d,%d,%d: %d levels to y %d, %d steps of %d,%d,%d, "
            "heading %d -> %d (angles x %d z %d), injured %d, clip %08X from frame %d (her act was %d)\n", dir ? "down" : "up",
            s_gw_room, s_gw_x0, s_gw_y0, s_gw_z0, L, s_gw_ty, s_gw_n, s_gw_sx, s_gw_dy, s_gw_sz, h0, h1, ax, az, inj, k_clip[k].clip,
            start, act0);
    gw_step(cpu, r);
}
/* вход раннера задач (после st_task_entry) */
static void gw_task_entry(CPUState *cpu, uint8_t *r) {
    s_gw_tick++;
    if (!s_gw && !gw_on()) return;
    const int room = ru16(r, ST_ROOM);
    if (s_gw) {
        if (room != s_gw_room) { gw_drop(cpu, r, "the room changed", pl_sig(r) ? 1 : 0); return; }
        if (ru16(r, ST_SCREEN) != 3) return;
        const int dx = rd16(r, ST_P + 0x20) - s_gx, dz = rd16(r, ST_P + 0x24) - s_gz;
        if (dx > 400 || dx < -400 || dz > 400 || dz < -400) { gw_drop(cpu, r, "her place jumped (a load)", 0); return; }
        if (r[ST_P + 0x3C] != 1 || ru16(r, ST_P + 0x152) != 0 || r[ST_P + 0x11E] != 0) { gw_drop(cpu, r, "the game took her", 1); return; }
        if (s_gw_tt > 900) { gw_drop(cpu, r, "over 30 s on the stairs", 2); return; }
        const uint32_t e = gw_find(r);
        if (e) {
            r[e] &= (uint8_t)~1u;
            fprintf(stderr, "stairs: one more game's stairs walk task on our walk - not started\n");
        }
        gw_step(cpu, r);
        return;
    }
    if (g_dc_orig_mode || ru16(r, ST_SCREEN) != 3 || r[ST_P + 0x3C] != 1 || ru16(r, ST_P + 0x152) != 0 || r[ST_P + 0x11E] != 0 ||
        room == R107 || room == R206 || s_pl != PL_NONE || s_act || s_pend || s_frozen) return;
    const uint32_t e = gw_find(r);
    if (e) gw_start(cpu, r, e);
}

void dc_stairs_entry(CPUState *cpu, uint32_t fn) {
    if (s_busy) return;
    uint8_t *r = memory_get_ram_ptr();
    if (!r) return;
    if (fn == 0x8001A8ACu) sw_zone_entry(r);           /* 30.11: лестницы игры по «вперёд» (DC_STAIRS_HOLD_ANY) */
    if (!st_ready(r)) return;
    const int live = st_live();                        /* 21.12.2026: Stairs Behavior Original - лестница ST107 / ST206 игры */
    if (fn == 0x800644F4u) { if (live && cpu->gpr[4] == ST_PV) st_floor_entry(r); }
    else if (fn == 0x80046C74u || fn == 0x8007A4B8u || fn == 0x8007A6C8u) { if (live) st_fast_entry(cpu, r, fn); }
    else if (fn == 0x8004A378u) { if (live) st_task_entry(cpu, r); else st_orig_room(r); gw_task_entry(cpu, r); }   /* 30.11: и ход по лестницам игры */
    else if (fn == 0x8001A8ACu) { gw_zone_entry(r); if (live) st_zone_entry(cpu, r); }
}
