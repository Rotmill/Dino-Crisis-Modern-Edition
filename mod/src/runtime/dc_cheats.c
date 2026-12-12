/* ===== ЧИТЫ: СТОРОНА ИГРЫ (01.11.2026) =====================================================================================
 * Игрок (студия): «чтобы в студии можно было настроить эти читы... задать и, соответственно, в игре это применится»; потом:
 * «в саму игру добавь в наши опции раздел «Читы»... настраивать тот файл и взаимодействовать с ним... одним кликом менять».
 * Договор - WORK_2026-10-31_STUDIO\cheats\CHEATS_SPEC.md:
 *  - dc_cheats.cfg рядом с dc_user.cfg: "version=1", дальше cheat.<id>=<float>; нет ключа - по умолчанию; незнакомые строки
 *    при записи из игры остаются как были;
 *  - файл перечитывается при запуске и раз в ~1 с (сравнение содержимого: дата файла меняется не чаще раза в секунду);
 *  - при запуске - dc_cheats_caps.cfg: "version=1" и cheat.<id>=1 на каждый ключ, который игра умеет (остальное студия
 *    показывает серым).
 * Значения - как пишет студия (её src/cheats_def.h): переключатель 0/1, список - номер варианта, проценты - числом процентов
 * (100 = 100 %), восстановление - % полного здоровья в секунду. Пределы ключей - те же, что у студии.
 * Где действуют: записи игры в поля читов - фильтр dc_cheat_filter (memory.c, psx_write_*: после отметки выстрела и до самой
 * записи, поэтому вспышка, следы и прицел видят выстрел как есть); постоянное - dc_cheats_tick (раз в кадр игры).
 * Адреса - v1.1 USA, пятизначные константы: make_version.py переносит их на другие диски. Откат - DC_CHEATS=0. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <SDL.h>
#include "cpu_state.h"
#include "dc_cheats.h"

extern uint8_t *memory_get_ram_ptr(void);
extern uint8_t *memory_get_scratchpad_ptr(void);
extern int g_savestate_loads;
extern int dc_file_finish(FILE *f);
extern int dc_replace_file(const char *tmp, const char *dst);
extern int dc_menu_is_open(void);
extern int dc_qslot_pool_sync(uint8_t *r);      /* dc_quickslots.c, 04.11: счёт патронов игры (CH_POOL) - заново из сумки */

#define CH_FILE "dc_cheats.cfg"
#define CH_CAPS "dc_cheats_caps.cfg"

/* поля игры (v1.1) */
#define CH_SCREEN   0xB7878u                    /* экран: 3 мир, 5 инвентарь (вкладки и ящик) */
#define CH_MODE     0xB92C8u                    /* режим Регины: 1 управление, 4 дверь или сцена, 5 держит динозавр / сбита */
#define CH_SCENE    0xB8F30u                    /* бит 0x04 - сцена */
#define CH_HOLD     0xB7890u                    /* GS+64: бит 0x04 - скрипт держит Регину */
#define CH_ACT      0xB7ACCu                    /* существа: слоты 0..9 по 608 байт, Регина - слот 10 */
#define CH_ACT_HP   (CH_ACT + 280u)             /* здоровье s16 на +280; живой - +48 бит 0; не цель - +373 бит 0x80; вид - +80 */
#define CH_HP       (CH_ACT + 10u * 608u + 280u) /* здоровье Регины (0xB93A4), максимум - следом */
#define CH_HP_MAX   (CH_HP + 2u)
#define CH_RFLAGS   (CH_ACT + 10u * 608u + 448u) /* слово флагов Регины (G+0x1BFC, 0xB944C): бит 0x04 - кровотечение */
#define CH_BLEED_T  (CH_RFLAGS + 0x28u)          /* s16: кадров кровотечения осталось (func_8004D480) */
#define CH_AMMO     0xB94D0u                    /* заряженное: пары {счёт, вид} дробовика, пистолета (+2), гранатомёта (+4);
                                                 * вид FF - пусто */
#define CH_INV      0xC16FCu                    /* сумка: 10 ячеек {предмет, число, флаги, 0}; патроны - предмет 0x10 + вид,
                                                 * в числе - все патроны вида, заряженные тоже */
#define CH_POOL     0xC60C8u                    /* 04.11: u16 на вид (предмет 0x10..0x1A) - счёт патронов игры: по нему она заряжает
                                                 * (func_80050B4C), строит из сумки func_8006AC78, выстрел убавляет */
#define CH_WEAPONS  0xC13D8u                    /* u16: биты оружия (1-4 дробовик, 5-8 пистолет, 9-10 гранатомёт) */
#define CH_MAPS     0xC1400u                    /* 12 байт карт */
#define CH_CLOCK    0xC12F4u                    /* u32: время игры, +60 в секунду */
#define CH_TIMER    0xC1B34u                    /* три u16 через 4 байта: отсчёты Operation Wipe Out в кадрах */
#define CH_WEAPON   0xB94CCu                    /* оружие в руках: 0x1x дробовик, 0x2x пистолет, 0x3x гранатомёт; дротики -
                                                 * дробовик с видом заряда (CH_AMMO + 1) 2..5 */

int g_dc_cheat_wf = 0;

typedef struct { const char *key; float def, lo, hi; int sup; } ChKey;
/* sup - игра умеет (строка в dc_cheats_caps.cfg) */
static const ChKey s_keys[CH_COUNT] = {
    { "cheat.on",            1.f, 0.f,   1.f, 1 },
    { "cheat.health",        0.f, 0.f,   2.f, 1 },   /* 0 как в игре, 1 всегда полное, 2 без урона */
    { "cheat.dmg_taken",   100.f, 10.f, 300.f, 1 },
    { "cheat.regen",         0.f, 0.f,  10.f, 1 },   /* 02.11 (студия): % полного здоровья в секунду (было - очки) */
    { "cheat.no_bleed",      0.f, 0.f,   1.f, 1 },   /* 02.11: бит кровотечения снимается каждый кадр */
    { "cheat.speed",       100.f, 50.f, 200.f, 1 },   /* 02.11: ходьба и бег Регины, шаг ног - вместе с ними */
    { "cheat.costume",       0.f, 0.f,   4.f, 1 },   /* 02.11: 0 как выбран, 1 Normal, 2 Army, 3 Battle, 4 Ancient (со следующей комнаты) */
    { "cheat.play_as",       0.f, 0.f,   4.f, 0 },
    { "cheat.unseen",        0.f, 0.f,   1.f, 1 },   /* 02.11: на время хода динозавра Регина за краем его зон (кроме тиранозавра) */
    { "cheat.inf_ammo",      0.f, 0.f,   1.f, 1 },
    { "cheat.no_reload",     0.f, 0.f,   1.f, 1 },
    { "cheat.dmg_dealt",   100.f, 10.f, 500.f, 1 },
    { "cheat.one_hit",       0.f, 0.f,   1.f, 1 },
    { "cheat.rapid_fire",    0.f, 0.f,  10.f, 1 },   /* 02.11: шаг анимации Регины кончается сразу (GS «Shooting Turbo» японской);
                                                     * 06.12 ночь: 2..10 - Fire Speed, шаги оружия в N раз быстрее (rf_val_k) */
    { "cheat.all_weapons",   0.f, 0.f,   2.f, 1 },   /* 02.11 (студия): 1 всё оружие, 2 только лучшее */
    { "cheat.inf_gl",        0.f, 0.f,   1.f, 1 },   /* 02.11: Inf. Grenades (0x1A) в сумку, пока их нет ни в сумке, ни в ящиках */
    { "cheat.pickup",      100.f, 25.f, 500.f, 1 },   /* 02.11: находка и первое содержимое аварийных ящиков; виды умножают */
    { "cheat.pickup_hg",   100.f, 0.f, 300.f, 1 },
    { "cheat.pickup_sg",   100.f, 0.f, 300.f, 1 },
    { "cheat.pickup_gl",   100.f, 0.f, 300.f, 1 },
    { "cheat.pickup_dart", 100.f, 0.f, 300.f, 1 },
    { "cheat.heal",        100.f, 25.f, 300.f, 1 },
    { "cheat.inf_items",     0.f, 0.f,   1.f, 1 },   /* 02.11: аптечки, гемостатики, реанимации; смешивание тратит */
    { "cheat.free_boxes",    0.f, 0.f,   1.f, 1 },   /* 02.11: аварийные ящики без штекера; флаг открытия не ставится */
    { "cheat.all_maps",      0.f, 0.f,   1.f, 1 },
    { "cheat.spawn",       100.f, 0.f, 100.f, 1 },   /* 02.11: доля динозавров, которые появляются */
    { "cheat.enemy_speed", 100.f, 10.f, 200.f, 1 },   /* 02.11: путь и шаг анимации живых динозавров, кроме тиранозавра; ночью - от 10 % */
    { "cheat.follow",        0.f, 0.f,   2.f, 1 },   /* 02.11: 0 как в игре, 1 Never, 2 Always */
    { "cheat.freeze",        0.f, 0.f,   1.f, 1 },
    { "cheat.dino_kind",     0.f, 0.f,   3.f, 0 },
    { "cheat.freeze_timers", 0.f, 0.f,   1.f, 1 },
    { "cheat.stop_clock",    0.f, 0.f,   1.f, 1 },
    { "cheat.save_any",      0.f, 0.f,   1.f, 0 },
    { "cheat.unlock",        0.f, 0.f,   1.f, 1 },   /* 02.11: NEW GAME - выбор костюма, всё открыто; свои открытия не меняются */
    /* 01.11 вечер: 0 как в игре, 1 вдвое, 2 втрое больше динозавров в каждой комнате (те же виды); 02.11 ночь - до 9 (x10) */
    { "cheat.enemy_count",   0.f, 0.f,   9.f, 1 },
    { "cheat.rand_items",    0.f, 0.f,   1.f, 1 },   /* 02.11: патроны и лечебные в общем ящике - другие (со следующей комнаты) */
    { "cheat.enemy_hp",    100.f, 10.f, 1000.f, 1 },   /* общий; ниже - множители по видам поверх него */
    { "cheat.enemy_hp_raptor", 100.f, 0.f, 1000.f, 1 },
    { "cheat.enemy_hp_ptera",  100.f, 0.f, 1000.f, 1 },
    { "cheat.enemy_hp_trex",   100.f, 10.f, 1000.f, 1 },
    { "cheat.dmg_taken_raptor", 100.f, 0.f, 300.f, 1 }, /* поверх dmg_taken */
    { "cheat.dmg_taken_ptera",  100.f, 0.f, 300.f, 1 },
    { "cheat.dmg_taken_trex",   100.f, 0.f, 300.f, 1 },
    { "cheat.dmg_hg",      100.f, 10.f, 1000.f, 1 },   /* поверх dmg_dealt: пистолет, дробовик (без дротиков), гранатомёт, дротики */
    { "cheat.dmg_sg",      100.f, 10.f, 1000.f, 1 },
    { "cheat.dmg_gl",      100.f, 10.f, 1000.f, 1 },
    { "cheat.dmg_dart",    100.f, 10.f, 1000.f, 0 },   /* дротики урон не наносят: снотворный здоровье не трогает,
                                                         * ядовитый убивает (здоровье -1) - как в игре (01.11 вечер) */
    /* 02.11.2026 (разбор студии, пункт 21): скорость игры, бесконечные продолжения, вырваться сразу */
    { "cheat.game_speed",  100.f, 50.f, 300.f, 1 },  /* 02.11: период такта сетки main.cpp × 100 / k, звук - пересэмплированием */
    { "cheat.inf_continues", 0.f, 0.f,   1.f, 1 },   /* 02.11: CONTINUE не тратит продолжение; счёт 0 -> 1 */
    { "cheat.danger_escape", 0.f, 0.f,   1.f, 1 },   /* 02.11: счёт нажатий DANGER - 999, пока на экране плашка */
    /* 02.11 вечер (игрок): теризинозавр и компсогнаты - свои множители поверх общих (прежде - как рапторы);
     * DC_CHEAT_KINDS5=0 - откат (key_sup): ключей нет, они снова в «рапторах» */
    { "cheat.enemy_hp_theri",  100.f, 0.f, 1000.f, 1 },
    { "cheat.enemy_hp_compy",  100.f, 0.f, 1000.f, 1 },
    { "cheat.dmg_taken_theri", 100.f, 0.f, 300.f, 1 },
    { "cheat.dmg_taken_compy", 100.f, 0.f, 300.f, 1 },
    /* 06.12.2026 (игрок): шкалы здоровья - Регины и над динозаврами; DC_CHEAT_HPBARS=0 - откат (ключей нет) */
    /* 06.12.2026 вечер (игрок: «пусть оно показывается... когда они получают урон... Скрывать... или показывать постоянно, или
     * скрывать, когда... урон не получаешь через некоторое время»): 0 Off, 1 After Damage (Регина 5 с, динозавр 3 с после
     * удара), 2 Always - прежнее «вкл» */
    { "cheat.hpbar_regina",    0.f, 0.f, 2.f, 1 },
    { "cheat.hpbar_enemy",     0.f, 0.f, 2.f, 1 },
};

static float s_val[CH_COUNT];
static char  s_last[4096];                      /* содержимое файла при прошлом чтении (или записи) */
static int   s_last_n = -1;                     /* -1 - ещё не читали, -2 - файла нет */
static char  s_extra[2048];                     /* незнакомые строки файла - при записи из игры остаются */
static unsigned s_poll_ms = 0;

/* ⭐ 02.11.2026: адреса читов - USA v1.1 (шестизначные make_version.py не переносит). Пока читы не перенесены на другие версии,
 * на чужом образе их нет: на первом такте с exe в RAM - сверка кода и данных игры по адресам USA v1.1 (начала функций, которые
 * ловят читы, вызов хода существ, таблица синусов). Проверено по exe всех 18 установленных версий (AllSetupedDC_Versions):
 * совпадает только USA v1.1, у остальных - ни одно место. Не совпало - вкладки CHEATS нет (main.cpp), dc_cheats_caps.cfg пуст,
 * ключи файла не действуют. DC_CHEATS_ANY_EXE=1 - без сверки (проверка порта)
 * ⭐ 12.12.2026 (игрок: «Во всех версиях, помимо английской, должно все работать так же, как и в английской»): адреса кода
 * сверки - полные (0x80...), их переносит на другие диски tools\make_version.py картой кода (7 из 9 команд вокруг - те же);
 * пятизначные он видел только картой данных - поэтому раньше «ни одно место» и не совпадало. Слова кода сверяются как в
 * make_version.py eqv() (у j/jal - код операции, у команд с полем-числом - верхние 16 бит: ссылки на данные переведённого exe
 * другие), таблица синусов (данные, пятизначный адрес - карта данных) - байт в байт. */
static const struct { uint32_t a; uint8_t n; uint8_t b[16]; } s_exe_sig[] = {
    { 0x80062F94u, 16, { 0xE0,0xFF,0xBD,0x27,0x18,0x00,0xB0,0xAF,0x21,0x80,0x80,0x00,0x1C,0x00,0xBF,0xAF } },   /* ход Регины func_80062F94 */
    { 0x8004A47Cu, 16, { 0x00,0x00,0x00,0x00,0x09,0xF8,0x40,0x00,0x21,0x20,0x20,0x02,0x60,0x02,0x10,0x26 } },   /* вызов хода существ из func_8004A41C (возврат 0x8004A488) */
    { 0x80077D64u, 16, { 0xE8,0xFF,0xBD,0x27,0x0B,0x80,0x03,0x3C,0x10,0x00,0xBF,0xAF,0x03,0x00,0x82,0x90 } },   /* раздатчик фаз титула func_80077D64 */
    { 0x8002FAACu, 16, { 0xE0,0xFF,0xBD,0x27,0x14,0x00,0xB1,0xAF,0x21,0x88,0x80,0x00,0x28,0x00,0x24,0x26 } },   /* ход раптора func_8002FAAC */
    { 0x8007825Cu, 16, { 0xB8,0xFF,0xBD,0x27,0x30,0x00,0xB2,0xAF,0x21,0x90,0x80,0x00,0x02,0x80,0x02,0x3C } },   /* выбор костюма func_8007825C */
    { 0x80066F58u, 16, { 0xD8,0xFF,0xBD,0x27,0x20,0x00,0xB4,0xAF,0x21,0xA0,0x80,0x00,0x24,0x00,0xBF,0xAF } },   /* сумка новой игры func_80066F58 */
    { 0x8004D294u, 16, { 0xE0,0xFF,0xBD,0x27,0x10,0x00,0xB0,0xAF,0x21,0x80,0x80,0x00,0x18,0x80,0x05,0x3C } },   /* инициализация Регины func_8004D294 */
    { 0xAC9A0u, 12, { 0x70,0x05,0x0C,0x0F,0x76,0x05,0x0A,0x0F,0x7C,0x05,0x08,0x0F } },   /* таблица синусов */
};
static int s_exe_ok = -1;                      /* 1 - код игры тот, 0 - другой, -1 - exe ещё не в RAM */
static int sig_eqv(uint32_t got, uint32_t want) {   /* как eqv() в make_version.py */
    if (got == want) return 1;
    const uint32_t op = want >> 26;
    if (op != got >> 26) return 0;
    if (op == 2u || op == 3u) return 1;
    if ((op >= 0x08u && op <= 0x0Fu) || (op >= 0x20u && op <= 0x2Eu) || (op >= 0x30u && op <= 0x3Bu)) return (got >> 16) == (want >> 16);
    return 0;
}
static int exe_check(const uint8_t *r) {
    const char *e = getenv("DC_CHEATS_ANY_EXE");
    if (e && *e == '1') return 1;
    int zero = 1;
    for (unsigned i = 0; i < 4u; i++) if (r[(s_exe_sig[0].a & 0x1FFFFFu) + i]) zero = 0;
    if (zero) return -1;
    for (unsigned k = 0; k < sizeof s_exe_sig / sizeof s_exe_sig[0]; k++) {
        const uint32_t a = s_exe_sig[k].a & 0x1FFFFFu;
        if (!(s_exe_sig[k].a & 0x80000000u)) {               /* данные - байт в байт */
            if (memcmp(r + a, s_exe_sig[k].b, s_exe_sig[k].n) != 0) return 0;
            continue;
        }
        for (unsigned i = 0; i + 4u <= s_exe_sig[k].n; i += 4u) {
            const uint8_t *g = r + a + i, *w = s_exe_sig[k].b + i;
            const uint32_t got = (uint32_t)g[0] | ((uint32_t)g[1] << 8) | ((uint32_t)g[2] << 16) | ((uint32_t)g[3] << 24);
            const uint32_t want = (uint32_t)w[0] | ((uint32_t)w[1] << 8) | ((uint32_t)w[2] << 16) | ((uint32_t)w[3] << 24);
            if (!sig_eqv(got, want)) {
                fprintf(stderr, "cheats: the code at %08X is not the one known (%08X, USA v1.1 %08X)%c",
                        (unsigned)(s_exe_sig[k].a + i), (unsigned)got, (unsigned)want, 10);
                return 0;
            }
        }
    }
    return 1;
}

int dc_cheats_enabled(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEATS"); v = (e && *e == '0') ? 0 : 1; }
    return v && s_exe_ok != 0;
}

static int kinds5_on(void) {                    /* DC_CHEAT_KINDS5=0 - откат отдельных теризинозавра и компсогнатов (02.11 вечер) */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_KINDS5"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int hpbars_on(void) {                    /* 06.12.2026: DC_CHEAT_HPBARS=0 - откат шкал здоровья (ключей нет) */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_HPBARS"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
/* игра умеет ключ: sup таблицы и откат ключа */
static int key_sup(int k) {
    if (!s_keys[k].sup) return 0;
    if (k == CH_ENEMY_HP_THERI || k == CH_ENEMY_HP_COMPY || k == CH_DMG_TAKEN_THERI || k == CH_DMG_TAKEN_COMPY) return kinds5_on();
    if (k == CH_HPBAR_REGINA || k == CH_HPBAR_ENEMY) return hpbars_on();                /* 06.12: DC_CHEAT_HPBARS=0 - ключей нет */
    return 1;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int   on(void) { return s_exe_ok == 1 && s_val[CH_ON] > .5f; }
/* действующее значение: выключатель снят или игра ключ не умеет - как без читов */
static float ev(int k) { return (on() && key_sup(k)) ? s_val[k] : s_keys[k].def; }
static int   ev_on(int k) { return ev(k) > .5f; }
static int   ev_k(int k) { float v = ev(k); return v < 99.99f || v > 100.01f; }   /* проценты не 100 */
/* 06.12.2026: шкалы здоровья (gpu_vk_raster.cpp dcvk_hpbars_dma) - бит 0 Регина, бит 1 динозавры; бит 2 / бит 3 - всегда на виду
 * (значение 2 Always). Значение 1 After Damage - шкала видна после удара: Регина 5 с, динозавр 3 с (06.12 вечер, игрок).
 * DC_HPBARS_AFTER_DAMAGE=0 - любое «вкл» всегда на виду, как было */
int dc_cheats_hpbars(void) {
    static int ad = -1;
    if (!dc_cheats_enabled()) return 0;
    if (ad < 0) { const char *e = getenv("DC_HPBARS_AFTER_DAMAGE"); ad = (e && *e == '0') ? 0 : 1; }
    {
        const float rg = ev(CH_HPBAR_REGINA), en = ev(CH_HPBAR_ENEMY);
        return (rg > .5f ? 1 : 0) | (en > .5f ? 2 : 0) |
               ((rg > 1.5f || (!ad && rg > .5f)) ? 4 : 0) | ((en > 1.5f || (!ad && en > .5f)) ? 8 : 0);
    }
}

static int16_t rd16(const uint8_t *r, uint32_t a) { return (int16_t)(r[a] | (r[a + 1] << 8)); }
/* сцена, дверь или скрипт держит Регину - мир ведёт сценарий: урон по существам и заморозка не трогают его */
static int scripted(const uint8_t *r) { return (r[CH_HOLD] & 4) || dc_scene_bit(r) || r[CH_MODE] == 4; }   /* 02.11 ночь: бит сцены - dc_scene_bit */
static void    wr16(uint8_t *r, uint32_t a, int v) { r[a] = (uint8_t)v; r[a + 1] = (uint8_t)((unsigned)v >> 8); }

/* урон по существам и по Регине: общий ползунок или любой «по видам» / «по оружию» не 100 % */
static int dmg_dealt_on(void) {
    return ev_k(CH_DMG_DEALT) || ev_k(CH_DMG_HG) || ev_k(CH_DMG_SG) || ev_k(CH_DMG_GL) || ev_k(CH_DMG_DART) ||
           ev_k(CH_ENEMY_HP) || ev_k(CH_ENEMY_HP_RAPTOR) || ev_k(CH_ENEMY_HP_PTERA) || ev_k(CH_ENEMY_HP_TREX) ||
           ev_k(CH_ENEMY_HP_THERI) || ev_k(CH_ENEMY_HP_COMPY);
}
static int dmg_taken_on(void) {
    return ev_k(CH_DMG_TAKEN) || ev_k(CH_DMG_TAKEN_RAPTOR) || ev_k(CH_DMG_TAKEN_PTERA) || ev_k(CH_DMG_TAKEN_TREX) ||
           ev_k(CH_DMG_TAKEN_THERI) || ev_k(CH_DMG_TAKEN_COMPY);
}
/* 02.11 ночь (игрок: «в этом нуле... ты два параметра объединяешь в один... количество патронов... если в ноль, то это значит
 * бесконечность»): у ключей «по видам» 0 - свой край: здоровье вида 0 - с одного попадания (кроме тиранозавра), патроны вида 0 -
 * бесконечные. Общие ползунки пишут прежние выключатели (меню, main.cpp). DC_CHEAT_ZERO=0 - как было (здоровье вида не ниже
 * 10 %, патроны вида 0 - один с находки) */
static int zero_env_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_ZERO"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int ammo_key(int id) {                   /* вид патронов предмета id - ключ «по видам» находки; -1 - не патроны */
    if (id == 0x16 || id == 0x17) return CH_PICKUP_HG;
    if (id == 0x10 || id == 0x11) return CH_PICKUP_SG;
    if (id == 0x18 || id == 0x19) return CH_PICKUP_GL;
    if (id >= 0x12 && id <= 0x15) return CH_PICKUP_DART;
    return -1;
}
static int inf_ammo_of(int id) {                /* бесконечные патроны предмета id: общий выключатель или 0 у вида */
    if (ev_on(CH_INF_AMMO)) return 1;
    const int k = ammo_key(id);
    return k >= 0 && zero_env_on() && ev(k) < 12.5f;
}
static int inf_ammo_any(void) {
    return ev_on(CH_INF_AMMO) || (zero_env_on() && (ev(CH_PICKUP_HG) < 12.5f || ev(CH_PICKUP_SG) < 12.5f ||
                                                    ev(CH_PICKUP_GL) < 12.5f || ev(CH_PICKUP_DART) < 12.5f));
}

/* больше динозавров и шанс появления (ниже, перед «раз в кадр игры»): включение посреди комнаты действует со следующей */
static void cl_arm(void);
static void sp_arm(void);
volatile int g_dc_cheat_hooks = 0;              /* не 0 - debug_server.c зовёт dc_cheats_entry на входе в комнату, в кадр и в команды
                                                 * динозавров скрипта; 2 - на каждом входе в функцию (стоит временная правка) */
static int s_cl_busy = 0;                       /* копию ставит код игры: урон по существам не трогать */
static int s_cl_want = 0, s_sp_want = 0, s_fo_want = 0, s_ri_want = 0, s_ii_want = 0, s_pk_want = 0, s_fb_want = 0, s_hooks_want = 0;
static int s_gh_want = 0;                       /* «Идут за дверь: всегда» - вожаки входят и туда, куда игра их не ведёт */
static int s_co_want = 0;                       /* «Костюм» выбран (не «как выбран») */
static int s_co_mis = 0;                        /* в RAM не свой костюм игрока (чит или быстрое сохранение с ним): хуки нужны, пока
                                                 * в следующей комнате не вернём свой */
static int s_ul_want = 0, s_ic_want = 0;        /* «Открыть бонусы», «Бесконечные продолжения» */
static int s_rf_want = 0;                       /* «Стрельба без пауз» */
static int s_de_want = 0;                       /* «Вырываться сразу» - захваты */
static int s_mv_want = 0;                       /* «Скорость движения» не 100 % */
static float s_mv_acc = 0.f;                    /* её доля кадра анимации: копится за такты, целый кадр - держится или пропущен */
static int s_es_want = 0;                       /* «Скорость динозавров» не 100 % и «Динозавры стоят» выключено */
static float s_es_acc[10];                      /* то же по слотам существ */
static int s_un_want = 0;                       /* «Невидимость для динозавров» */
static volatile float s_gs_k = 1.f;             /* «Скорость игры»: k / 100 (1 - как в игре); main.cpp - dc_cheats_game_speed */
volatile uint32_t g_dc_call_wrap_ra = 0;        /* hle_dispatch.c: вызов с этим адресом возврата (ход существа из цикла
                                                 * func_8004A41C) - между dc_cheats_call_pre и _post; 0 - не нужно */
static int s_rs_n = 0;                          /* временные правки шанса появления и «Идут за дверь»: их возврат ждёт выхода из команды */
static int s_pk_n = 0;                          /* зоны этого визита со своим числом «Патронов с находки» (ползунок назад - вернуть) */
static int sp_env_on(void) {                    /* DC_CHEAT_SPAWN=0 - откат шанса появления */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_SPAWN"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int fo_env_on(void) {                    /* DC_CHEAT_FOLLOW=0 - откат «Идут за дверь» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_FOLLOW"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int cl_follow_on(void) {                 /* DC_CHEAT_CL_FOLLOW=0 - откат «стаей за дверь» (02.11 ночь, у копий ниже) */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_CL_FOLLOW"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int ri_env_on(void) {                    /* DC_CHEAT_RAND_ITEMS=0 - откат «Случайных предметов» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_RAND_ITEMS"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static void ri_arm(void);
static int ii_env_on(void) {                    /* DC_CHEAT_INF_ITEMS=0 - откат «Предметы не тратятся» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_INF_ITEMS"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int pk_env_on(void) {                    /* DC_CHEAT_PICKUP=0 - откат «Патронов с находки» и видов */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_PICKUP"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int nb_env_on(void) {                    /* DC_CHEAT_NO_BLEED=0 - откат «Без кровотечения» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_NO_BLEED"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int fb_env_on(void) {                    /* DC_CHEAT_FREE_BOXES=0 - откат «Ящиков без штекеров» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_FREE_BOXES"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int co_env_on(void) {                    /* DC_CHEAT_COSTUME=0 - откат «Костюма» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_COSTUME"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int ul_env_on(void) {                    /* DC_CHEAT_UNLOCK=0 - откат «Открыть бонусы» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_UNLOCK"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int ig_env_on(void) {                    /* DC_CHEAT_INF_GL=0 - откат «Бесконечного гранатомёта» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_INF_GL"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int ic_env_on(void) {                    /* DC_CHEAT_INF_CONTINUES=0 - откат «Бесконечных продолжений» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_INF_CONTINUES"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int rf_env_on(void) {                    /* DC_CHEAT_RAPID_FIRE=0 - откат «Стрельбы без пауз» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_RAPID_FIRE"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int de_env_on(void) {                    /* DC_CHEAT_DANGER_ESCAPE=0 - откат «Вырываться сразу» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_DANGER_ESCAPE"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int gf_env_on(void) {                    /* DC_CHEAT_GRAB_FREE=0 - захваты динозавров без чита (DANGER - с ним) */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_GRAB_FREE"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int mv_env_on(void) {                    /* DC_CHEAT_SPEED=0 - откат «Скорости движения» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_SPEED"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int mvl_env_on(void) {                   /* DC_CHEAT_SPEED_LEGS=0 - шаг ног как в игре (меняется только путь; и у динозавров) */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_SPEED_LEGS"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int es_env_on(void) {                    /* DC_CHEAT_ENEMY_SPEED=0 - откат «Скорости динозавров» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_ENEMY_SPEED"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int un_env_on(void) {                    /* DC_CHEAT_UNSEEN=0 - откат «Невидимости для динозавров» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_UNSEEN"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int gs_env_on(void) {                    /* DC_CHEAT_GAME_SPEED=0 - откат «Скорости игры» */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_GAME_SPEED"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}

static void recalc(void) {
    g_dc_cheat_wf = (dc_cheats_enabled() && on() &&
                     (ev(CH_HEALTH) > .5f || dmg_taken_on() || ev_k(CH_HEAL) || dmg_dealt_on() || ev_on(CH_ONE_HIT) ||
                      inf_ammo_any() || ev_on(CH_NO_RELOAD) || ev_on(CH_STOP_CLOCK) || ev_on(CH_FREEZE_TIMERS))) ? 1 : 0;
    const int base = dc_cheats_enabled() && on();
    const int cl = (base && ev(CH_ENEMY_COUNT) > .5f) ? 1 : 0;
    const int sp = (base && sp_env_on() && ev(CH_SPAWN) < 99.5f) ? 1 : 0;
    const int fo = (base && fo_env_on() && ev(CH_FOLLOW) > .5f) ? 1 : 0;
    const int gh = (fo && cl_follow_on() && ev(CH_FOLLOW) > 1.5f) ? 1 : 0;
    const int ri = (base && ri_env_on() && ev(CH_RAND_ITEMS) > .5f) ? 1 : 0;
    const int ii = (base && ii_env_on() && ev(CH_INF_ITEMS) > .5f) ? 1 : 0;
    const int pk = (base && pk_env_on() && !ev_on(CH_INF_AMMO) && (ev_k(CH_PICKUP) || ev_k(CH_PICKUP_HG) || ev_k(CH_PICKUP_SG) ||
                    ev_k(CH_PICKUP_GL) || ev_k(CH_PICKUP_DART))) ? 1 : 0;
    const int fb = (base && fb_env_on() && ev(CH_FREE_BOXES) > .5f) ? 1 : 0;
    const int co = (base && co_env_on() && ev(CH_COSTUME) > .5f) ? 1 : 0;
    const int ul = (base && ul_env_on() && ev(CH_UNLOCK) > .5f) ? 1 : 0;
    const int ic = (base && ic_env_on() && ev(CH_INF_CONTINUES) > .5f) ? 1 : 0;
    const int rf = (base && rf_env_on() && ev(CH_RAPID_FIRE) > .5f) ? 1 : 0;
    const int de = (base && de_env_on() && gf_env_on() && ev(CH_DANGER_ESCAPE) > .5f) ? 1 : 0;
    const int mv = (base && mv_env_on() && ev_k(CH_SPEED)) ? 1 : 0;
    const int es = (base && es_env_on() && ev_k(CH_ENEMY_SPEED) && !ev_on(CH_FREEZE)) ? 1 : 0;
    const int un = (base && un_env_on() && ev_on(CH_UNSEEN)) ? 1 : 0;
    if ((cl || gh) && !s_cl_want && !s_gh_want) cl_arm();
    if (sp && !s_sp_want) sp_arm();
    if (ri && !s_ri_want) ri_arm();
    s_cl_want = cl;
    s_gh_want = gh;
    s_sp_want = sp;
    s_fo_want = fo;
    s_ri_want = ri;
    s_ii_want = ii;
    s_pk_want = pk;
    s_fb_want = fb;
    s_co_want = co;
    s_ul_want = ul;
    s_ic_want = ic;
    s_rf_want = rf;
    s_de_want = de;
    s_mv_want = mv;
    if (!mv) s_mv_acc = 0.f;
    s_es_want = es;
    if (!es) memset(s_es_acc, 0, sizeof s_es_acc);
    s_un_want = un;
    g_dc_call_wrap_ra = un ? 0x8004A488u : 0u;
    s_gs_k = (base && gs_env_on() && ev_k(CH_GAME_SPEED)) ? clampf(ev(CH_GAME_SPEED), 50.f, 300.f) / 100.f : 1.f;
    s_hooks_want = (cl || sp || fo || ri || ii || pk || s_pk_n || fb || co || s_co_mis || ul || ic || rf || de || mv || es) ? 1 : 0;
    g_dc_cheat_hooks = s_rs_n ? 2 : s_hooks_want;
}

static int active_count(void) {
    int n = 0;
    for (int k = 1; k < CH_COUNT; k++)
        if (key_sup(k) && (s_val[k] < s_keys[k].def - 1e-4f || s_val[k] > s_keys[k].def + 1e-4f)) n++;
    return n;
}

/* ----- файл ------------------------------------------------------------------------------------------------------------- */
static void parse(const char *buf, int n) {
    for (int k = 0; k < CH_COUNT; k++) s_val[k] = s_keys[k].def;
    s_extra[0] = 0;
    int i = 0;
    while (i < n) {
        char line[256]; int m = 0;
        while (i < n && buf[i] != '\n') { if (m < (int)sizeof line - 1 && buf[i] != '\r') line[m++] = buf[i]; i++; }
        i++;
        line[m] = 0;
        if (!m) continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        if (strcmp(line, "version") == 0) continue;
        int found = 0;
        for (int k = 0; k < CH_COUNT; k++)
            if (strcmp(line, s_keys[k].key) == 0) {
                s_val[k] = clampf((float)atof(eq + 1), s_keys[k].lo, s_keys[k].hi);
                found = 1; break;
            }
        if (!found) {                                    /* чужая строка: при записи из игры вернётся как была */
            *eq = '=';
            size_t have = strlen(s_extra), add = strlen(line);
            if (have + add + 2 < sizeof s_extra) { memcpy(s_extra + have, line, add); s_extra[have + add] = '\n'; s_extra[have + add + 1] = 0; }
        }
    }
    recalc();
}

static void poll(int force) {
    char buf[sizeof s_last];
    int n = -2;
    FILE *f = fopen(CH_FILE, "rb");
    if (f) { n = (int)fread(buf, 1, sizeof buf, f); fclose(f); }
    if (!force && n == s_last_n && (n < 0 || memcmp(buf, s_last, (size_t)n) == 0)) return;
    s_last_n = n;
    if (n > 0) memcpy(s_last, buf, (size_t)n);
    parse(buf, n > 0 ? n : 0);
    fprintf(stderr, "cheats: %s %s - on=%d, %d changed from the defaults%c", CH_FILE, n == -2 ? "not found" : "read",
            s_val[CH_ON] > .5f, active_count(), 10);   /* 02.11: выключатель файла (on() ждёт сверки exe) */
}

static void write_file(void) {
    char buf[sizeof s_last];
    int n = snprintf(buf, sizeof buf, "version=1\n");
    for (int k = 0; k < CH_COUNT && n < (int)sizeof buf; k++)
        n += snprintf(buf + n, sizeof buf - (size_t)n, "%s=%.4f\n", s_keys[k].key, s_val[k]);
    if (n < (int)sizeof buf) n += snprintf(buf + n, sizeof buf - (size_t)n, "%s", s_extra);
    if (n >= (int)sizeof buf) n = (int)sizeof buf - 1;
    FILE *f = fopen(CH_FILE ".tmp", "wb");
    if (!f) { fprintf(stderr, "cheats: could not write %s%c", CH_FILE, 10); return; }
    fwrite(buf, 1, (size_t)n, f);
    if (!dc_file_finish(f) || !dc_replace_file(CH_FILE ".tmp", CH_FILE)) {
        remove(CH_FILE ".tmp");
        fprintf(stderr, "cheats: could not replace %s%c", CH_FILE, 10);
        return;
    }
    memcpy(s_last, buf, (size_t)n); s_last_n = n;       /* своё же чтение через секунду - не новость */
}

/* ⭐ 06.12.2026 ночь (игрок: «Да, ставь Rapid Fire»; открытый вопрос студии S107) - FIRE SPEED В ФАЙЛЕ ВОЗМОЖНОСТЕЙ. Строка
 * cheat.rapid_fire в dc_cheats_caps.cfg несёт наибольший множитель, который умеет эта игра: 10 (Fire Speed x2..x10), пока
 * Fire Speed включён (dc_cheat_fire_speed_on). Игра с прежним переключателем Rapid Fire (1.07, установщик 1.08 от 02.12, откат
 * DC_CHEAT_FIRE_SPEED=0) пишет 1 - по этой строке студия может отличить одну от другой. Файл ничего не включает, он только
 * перечисляет, что игра умеет; студия S107 читает значение как «есть» (>= 0.5), для неё 10 и 1 одинаковы. Остальные строки - 1,
 * как было. DC_CHEAT_CAPS_FIRE_SPEED=0 - как было: 1 у всех строк */
static int caps_fire_speed(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_CAPS_FIRE_SPEED"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static void write_caps(void) {
    FILE *f = fopen(CH_CAPS ".tmp", "w");
    if (!f) return;
    int n = 0;
    const int rf_cap = (caps_fire_speed() && dc_cheat_fire_speed_on()) ? (int)s_keys[CH_RAPID_FIRE].hi : 1;
    fprintf(f, "version=1\n");
    for (int k = 0; k < CH_COUNT; k++) if (key_sup(k) && s_exe_ok != 0) {
        fprintf(f, "%s=%d\n", s_keys[k].key, k == CH_RAPID_FIRE ? rf_cap : 1); n++;
    }
    if (!dc_file_finish(f) || !dc_replace_file(CH_CAPS ".tmp", CH_CAPS)) { remove(CH_CAPS ".tmp"); return; }
    fprintf(stderr, "cheats: %s - %d keys this build can do; cheat.rapid_fire=%d - %s (DC_CHEAT_CAPS_FIRE_SPEED=0 - 1 as "
            "before)%c", CH_CAPS, n, rf_cap, rf_cap > 1 ? "the top Fire Speed factor" : "the Rapid Fire switch", 10);
}

/* ⭐ 15.11.2026 (проверка кода, находка P3; игрок: «Зачем? Пусть файл читов применяется только, когда что-то поменяли.
 * Зашли в меню, в опции, поменяли что-то в разделе читы, вышли, и это применилось. Больше читать его не надо, проверять») -
 * ФАЙЛ ЧИТОВ НЕ ЧИТАЕТСЯ, ПОКА ИГРОК ИГРАЕТ. Было: dc_cheats.cfg открывался и читался раз в секунду всю игру (так игра
 * подхватывала правку из студии). Теперь, пока окно игры активно, файл не трогается совсем. Читается он: при запуске; когда
 * закрыли наше меню настроек (правка в меню применяется сразу и там же пишется в файл); когда в окно игры вернулись из
 * другой программы; и раз в секунду, только пока окно игры НЕ активно - в это время файл правит студия, и игра рядом
 * по-прежнему подхватывает её правку за секунду. DC_CHEATS_ON_CHANGE=0 - раз в секунду всегда, как было. */
static int ch_on_change(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEATS_ON_CHANGE"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int s_menu_closed = 0;
void dc_cheats_menu_closed(void) { s_menu_closed = 1; }   /* dc_settings.c dc_menu_close */
static int ch_window_active(void) {
#ifndef PSX_NO_DEBUG_TOOLS
    static int t = -1;                       /* дев, проба: DC_TEST_CHEATS_FOCUS=1 - окно считается активным, 0 - не активным */
    if (t < 0) { const char *e = getenv("DC_TEST_CHEATS_FOCUS"); t = (e && *e) ? (*e == '1' ? 1 : 2) : 0; }
    if (t) return t == 1;
#endif
    return SDL_GetKeyboardFocus() != NULL;
}
static void ch_file_tick(unsigned now) {
    static int was_active = 1;
    const int active = ch_window_active();
    int why = 0;
    if (!ch_on_change()) { if (now - s_poll_ms >= 1000u) why = 1; }
    else if (s_menu_closed) why = 2;                              /* закрыли наше меню */
    else if (active && !was_active) why = 3;                      /* вернулись в окно игры */
    else if (!active && now - s_poll_ms >= 1000u) why = 4;        /* окно не активно: файл может править студия */
    s_menu_closed = 0;
    was_active = active;
    if (why) { s_poll_ms = now; poll(0); }
}

void dc_cheats_init(void) {
    for (int k = 0; k < CH_COUNT; k++) s_val[k] = s_keys[k].def;
    if (!dc_cheats_enabled()) { fprintf(stderr, "cheats: off (DC_CHEATS=0)%c", 10); recalc(); return; }
    write_caps();
    poll(1);
    s_poll_ms = SDL_GetTicks();
    fprintf(stderr, "cheats: %s is read again %s%c", CH_FILE,
            ch_on_change() ? "after our menu closes and while the game window is not the active one (DC_CHEATS_ON_CHANGE=0 - every second, as before)"
                           : "every second (DC_CHEATS_ON_CHANGE=0)", 10);
}

float dc_cheat_get(int k) { return (k >= 0 && k < CH_COUNT) ? s_val[k] : 0.f; }
float dc_cheats_game_speed(void) { return s_gs_k; }
int   dc_cheat_supported(int k) { return k >= 0 && k < CH_COUNT && key_sup(k) && s_exe_ok != 0; }

void dc_cheat_set(int k, float v) {
    if (k < 0 || k >= CH_COUNT || !dc_cheats_enabled()) return;
    v = clampf(v, s_keys[k].lo, s_keys[k].hi);
    if (v == s_val[k]) return;
    s_val[k] = v;
    recalc();
    write_file();
    fprintf(stderr, "cheats: %s=%.4f (menu)%c", s_keys[k].key, (double)v, 10);
}

void dc_cheats_reset(void) {
    if (!dc_cheats_enabled()) return;
    for (int k = 0; k < CH_COUNT; k++) s_val[k] = s_keys[k].def;
    recalc();
    write_file();
    fprintf(stderr, "cheats: all back to the defaults (menu)%c", 10);
}

/* ⭐ 16.11.2026 (игрок: «добавь пресеты для панели читы. Чтобы можно было сохранить параметры как отдельный пресет и
 * выбирать между ними»): пресеты 1..10 (08.12.2026, было 1..5) - файлы dc_cheats_preset<N>.cfg рядом с dc_cheats.cfg, того же вида (version=1 и
 * cheat.<id>=<float>: студия откроет его как файл читов). Save пишет туда все ключи с текущими значениями. Load делает
 * значения пресета текущими и сразу пишет их в dc_cheats.cfg; ключ, которого в пресете нет, - по умолчанию; чужие строки
 * dc_cheats.cfg остаются. Строки меню - main.cpp (Preset, Load Preset, Save Preset). */
#define CH_PRESET_N 10                       /* 08.12.2026: 10 (was 5) */
static void preset_name(int slot, char *out, size_t cap) { snprintf(out, cap, "dc_cheats_preset%d.cfg", slot); }
int dc_cheats_preset_save(int slot) {
    if (!dc_cheats_enabled() || slot < 1 || slot > CH_PRESET_N) return -1;
    char name[48], tmp[56];
    preset_name(slot, name, sizeof name);
    snprintf(tmp, sizeof tmp, "%s.tmp", name);
    FILE *f = fopen(tmp, "wb");
    if (!f) { fprintf(stderr, "cheats: could not write %s%c", name, 10); return -1; }
    fprintf(f, "version=1\n");
    for (int k = 0; k < CH_COUNT; k++) fprintf(f, "%s=%.4f\n", s_keys[k].key, s_val[k]);
    if (!dc_file_finish(f) || !dc_replace_file(tmp, name)) {
        remove(tmp);
        fprintf(stderr, "cheats: could not replace %s%c", name, 10);
        return -1;
    }
    fprintf(stderr, "cheats: preset %d saved to %s - on=%d, %d changed from the defaults%c", slot, name,
            s_val[CH_ON] > .5f, active_count(), 10);
    return 1;
}
int dc_cheats_preset_load(int slot) {
    if (!dc_cheats_enabled() || slot < 1 || slot > CH_PRESET_N) return -1;
    char name[48], buf[sizeof s_last];
    preset_name(slot, name, sizeof name);
    FILE *f = fopen(name, "rb");
    if (!f) { fprintf(stderr, "cheats: preset %d is empty, no %s%c", slot, name, 10); return 0; }
    const int n = (int)fread(buf, 1, sizeof buf, f);
    fclose(f);
    char extra[sizeof s_extra];
    memcpy(extra, s_extra, sizeof extra);            /* чужие строки - из dc_cheats.cfg, не из пресета */
    parse(buf, n > 0 ? n : 0);
    memcpy(s_extra, extra, sizeof s_extra);
    write_file();
    fprintf(stderr, "cheats: preset %d loaded from %s - on=%d, %d changed from the defaults%c", slot, name,
            s_val[CH_ON] > .5f, active_count(), 10);
    return 1;
}

/* ----- быстрый путь записи: поля под фильтром ---------------------------------------------------------------------------
 * Здоровье существ слотов 0..9 и пары патронов memory.c ведёт полным путём всегда; читам нужны ещё здоровье Регины, сумка,
 * время игры и отсчёты. */
static int pool_keep_on(void);
void dc_cheats_wslow(void (*mark)(uint32_t lo, uint32_t hi)) {
    if (!dc_cheats_enabled() || !mark) return;
    mark(CH_HP, CH_HP + 1u);
    mark(CH_INV, CH_INV + 39u);
    if (pool_keep_on()) mark(CH_POOL, CH_POOL + 21u);   /* 04.11: счёт патронов игры (бесконечные патроны, ниже) */
    mark(CH_CLOCK, CH_CLOCK + 3u);
    mark(CH_TIMER, CH_TIMER + 9u);
}

/* поле [a, a+n) против записи [phys, phys+w): старое - из RAM, новое - RAM с байтами записи поверх */
static int fld(const uint8_t *r, uint32_t phys, int w, const uint8_t *nb, uint32_t a, int n, uint32_t *ov, uint32_t *nv) {
    if (a >= phys + (uint32_t)w || phys >= a + (uint32_t)n) return 0;
    uint32_t o = 0, v = 0;
    for (int i = 0; i < n; i++) {
        uint8_t ob = r[a + i], b = ob;
        if (a + i >= phys && a + i < phys + (uint32_t)w) b = nb[a + i - phys];
        o |= (uint32_t)ob << (8 * i); v |= (uint32_t)b << (8 * i);
    }
    *ov = o; *nv = v;
    return 1;
}
static void fld_put(uint32_t phys, int w, uint8_t *nb, uint32_t a, int n, uint32_t v) {
    for (int i = 0; i < n; i++)
        if (a + i >= phys && a + i < phys + (uint32_t)w) nb[a + i - phys] = (uint8_t)(v >> (8 * i));
}

static int bag_total(const uint8_t *r, int item) {     /* все патроны вида в сумке */
    int n = 0;
    for (uint32_t i = 0; i < 10u; i++) if (r[CH_INV + 4u * i] == (uint8_t)item) n += r[CH_INV + 4u * i + 1u];
    return n;
}

static int sc(int d, float pct) {                        /* величина × проценты / 100 с округлением */
    return (int)((float)d * pct / 100.f + .5f);
}

/* 01.11 вечер (игрок: «одним слайдером менять значение общее... урон от Регины от любых пуль, снарядов... можно и по
 * отдельности»): существо по адресу a -> 0 раптор (все прочие враги), 1 птеранодон, 2 тиранозавр; 02.11 вечер (игрок: «Есть
 * же еще терезинозавры, и есть эти мелкие динозаврики») - 3 теризинозавр, 4 компсогнат (прежде - рапторы; DC_CHEAT_KINDS5=0 -
 * как было). По модели (число костей, memory.c), а не по номеру вида: номер у каждого этапа свой (тиранозавр 0x0A во втором,
 * 0x14 в шестом) */
extern int dc_actor_model_bones(const uint8_t *r, uint32_t a);
static int kind_class(const uint8_t *r, uint32_t a) {
    const int nb = dc_actor_model_bones(r, a);
    if (nb == 20 || nb == 10) return 2;                            /* 20 тиранозавр, 10 его голова в окне */
    if (nb == 18) return 1;                                        /* птеранодон */
    if (kinds5_on() && nb == 22) return 3;                         /* теризинозавр */
    if (kinds5_on() && nb == 7) return 4;                          /* компсогнат */
    return 0;
}
static int trex_at(const uint8_t *r, uint32_t a) { return kind_class(r, a) == 2; }
static const int s_hp_key[5] = { CH_ENEMY_HP_RAPTOR, CH_ENEMY_HP_PTERA, CH_ENEMY_HP_TREX, CH_ENEMY_HP_THERI, CH_ENEMY_HP_COMPY };
static const int s_taken_key[5] = { CH_DMG_TAKEN_RAPTOR, CH_DMG_TAKEN_PTERA, CH_DMG_TAKEN_TREX, CH_DMG_TAKEN_THERI, CH_DMG_TAKEN_COMPY };
/* 02.11 ночь: здоровье вида 0 - с одного попадания (кроме тиранозавра, класс 2); делитель множителя - не меньше 10 % */
static float hp_kind_k(int c) { const float h = ev(s_hp_key[c]); return h < 10.f ? 10.f : h; }
static int one_hit_kind(int c) { return zero_env_on() && c != 2 && ev(s_hp_key[c]) < 5.f; }
static const char *const s_class_name[5] = { "raptor", "pteranodon", "tyrannosaurus", "therizinosaurus", "compsognathus" };
/* вид заряда последнего выстрела дробовика: последний дротик в стволе оставляет пару пустой раньше, чем существо примет удар
 * на следующем кадре */
static int s_sg_kind = -1, s_sg_loads = -1;
static int sg_kind(const uint8_t *r) {
    if (s_sg_loads != g_savestate_loads) { s_sg_loads = g_savestate_loads; s_sg_kind = -1; }
    return s_sg_kind >= 0 ? s_sg_kind : r[CH_AMMO + 1u];
}
/* ключ «по оружию» для оружия в руках; -1 - без оружия, -2 - дротик (виды 2..5): ползунки его не трогают - снотворный
 * здоровье не меняет, ядовитый убивает, как в игре (замер 01.11 вечер) */
static int weapon_key(const uint8_t *r) {
    switch (r[CH_WEAPON] >> 4) {
    case 1: { const int k = sg_kind(r); return (k >= 2 && k <= 5) ? -2 : CH_DMG_SG; }
    case 2: return CH_DMG_HG;
    case 3: return CH_DMG_GL;
    }
    return -1;
}
/* кто ударил Регину: ближайшее живое существо-цель (по месту +0x20 / +0x24); -1 - рядом никого (падение, газ, лазер) */
static int attacker_class(const uint8_t *r) {
    const uint8_t *g = r + CH_ACT + 10u * 608u;
    const int gx = rd16(g, 0x20), gz = rd16(g, 0x24);
    int best = -1; long long bd = 0;
    for (uint32_t s = 0; s < 10u; s++) {
        const uint8_t *a = r + CH_ACT + 608u * s;
        if (!(a[48] & 1) || (a[373] & 0x80) || rd16(a, 280) <= 0) continue;
        const long long dx = rd16(a, 0x20) - gx, dz = rd16(a, 0x24) - gz, d = dx * dx + dz * dz;
        if (best < 0 || d < bd) { best = (int)s; bd = d; }
    }
    return best < 0 ? -1 : kind_class(r, CH_ACT + 608u * (uint32_t)best);
}
static float s_dmg_acc[11];                              /* дробная часть урона по слоту: мелкий урон не теряется */
static int s_acc_loads = -1;
static int dmg_scaled(int slot, int d, float k) {
    if (s_acc_loads != g_savestate_loads) { s_acc_loads = g_savestate_loads; memset(s_dmg_acc, 0, sizeof s_dmg_acc); }
    s_dmg_acc[slot] += (float)d * k;
    const int out = (int)s_dmg_acc[slot];
    s_dmg_acc[slot] -= (float)out;
    return out;
}

/* 02.11 ночь: убавка здоровья Регины - удар только в мире (экран 3). На входе в комнату (экран 2) игра пишет 0 и следом прежнее
 * (журнал игрока: «Regina hp 1200 -> 0 made 840» на каждом входе). DC_CHEAT_HP_WORLD=0 - как было */
static int hp_world(const uint8_t *r) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_HP_WORLD"); v = (e && *e == '0') ? 0 : 1; }
    return !v || r[CH_SCREEN] == 3;
}

static int pool_keep_on(void) {                  /* 04.11: бесконечные патроны держат и счёт игры (ниже); DC_CHEAT_POOL=0 - нет */
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_POOL"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
uint32_t dc_cheat_filter(uint32_t phys, uint32_t val, int w) {
    if ((phys + (uint32_t)w <= CH_ACT_HP || phys > CH_TIMER + 9u) && (phys + (uint32_t)w <= CH_POOL || phys >= CH_POOL + 22u))
        return val;
    uint8_t *r = memory_get_ram_ptr();
    if (!r) return val;
    uint8_t nb[4];
    for (int i = 0; i < w; i++) nb[i] = (uint8_t)(val >> (8 * i));
    uint32_t o, v;
    int touched = 0;

    /* Регина: удар - без урона / снова полное / × урон; лечение в инвентаре - × сила лечения */
    if (fld(r, phys, w, nb, CH_HP, 2, &o, &v)) {
        const int oh = (int16_t)o, nh = (int16_t)v, mx = rd16(r, CH_HP_MAX);
        int out = nh, who = -2;                          /* вид ударившего - для журнала; -1 - рядом никого */
        if (oh > 0 && mx > 0) {
            const int mode = (int)(ev(CH_HEALTH) + .5f);
            if (nh < oh && hp_world(r)) {
                if (mode == 2) out = oh;
                else if (mode == 1) out = mx > oh ? mx : oh;
                else if (dmg_taken_on()) {
                    const int c = attacker_class(r);
                    float k = ev(CH_DMG_TAKEN) / 100.f;
                    if (c >= 0) k *= ev(s_taken_key[c]) / 100.f;
                    out = oh - dmg_scaled(10, oh - nh, k);
                    who = c;
                }
            } else if (nh > oh && ev_k(CH_HEAL) && r[CH_SCREEN] == 5) {
                out = oh + sc(nh - oh, ev(CH_HEAL));
                if (out > mx) out = mx;
                if (out < oh) out = oh;
            }
        }
        if (out < -30000) out = -30000;
        if (out != nh) {
            fld_put(phys, w, nb, CH_HP, 2, (uint32_t)(uint16_t)out); touched = 1;
            static int n = 0;
            if (++n <= 60) fprintf(stderr, "cheats: Regina hp %d -> %d made %d%s%s%c", oh, nh, out,
                                   who >= 0 ? " - hit by a " : who == -1 ? " - no creature near" : "", who >= 0 ? s_class_name[who] : "", 10);
        }
    }

    /* существа: × наносимый урон × оружие в руках / (здоровье динозавров × здоровье вида) - как здоровье × k, но и для уже
     * стоящих в комнате; с одного попадания (кроме тиранозавра) - здоровье −1, как у яда */
    if (phys < CH_ACT_HP + 9u * 608u + 2u && !s_cl_busy && (dmg_dealt_on() || ev_on(CH_ONE_HIT))) {
        const uint32_t s = (phys + (uint32_t)w - 1u - CH_ACT_HP) / 608u;
        const uint32_t a = CH_ACT_HP + s * 608u, ab = a - 280u;
        if (s < 10u && fld(r, phys, w, nb, a, 2, &o, &v)) {
            const int oh = (int16_t)o, nh = (int16_t)v;
            if (nh < oh && oh > 0 && !scripted(r) && (r[ab + 48] & 1) && !(r[ab + 373] & 0x80)) {
                int out = nh;
                const int wk = weapon_key(r);
                const int c = kind_class(r, ab);
                if (dmg_dealt_on() && wk != -2) {
                    float k = ev(CH_DMG_DEALT) / 100.f;
                    if (wk >= 0) k *= ev(wk) / 100.f;
                    k = k * 100.f / ev(CH_ENEMY_HP) * 100.f / hp_kind_k(c);
                    out = oh - dmg_scaled((int)s, oh - nh, k);
                }
                if ((ev_on(CH_ONE_HIT) || one_hit_kind(c)) && !trex_at(r, ab) && out > -1) out = -1;
                if (out < -30000) out = -30000;
                if (out != nh) {
                    fld_put(phys, w, nb, a, 2, (uint32_t)(uint16_t)out); touched = 1;
                    static int n = 0;
                    if (++n <= 60) fprintf(stderr, "cheats: slot %u (kind %02X, %s) hp %d -> %d made %d (weapon %02X ammo %d)%c", s,
                                         r[ab + 80], s_class_name[kind_class(r, ab)], oh, nh, out, r[CH_WEAPON], r[CH_AMMO + 1u], 10);
                }
            }
        }
    }

    /* выстрел дробовика (заряженное -1): его вид - для «по оружию» */
    if (phys <= CH_AMMO + 1u && phys + (uint32_t)w > CH_AMMO && fld(r, phys, w, nb, CH_AMMO, 2, &o, &v) &&
        (v & 0xFFu) + 1u == (o & 0xFFu) && ((o >> 8) & 0xFFu) != 0xFFu)
        s_sg_kind = (int)((o >> 8) & 0xFFu);

    /* патроны (замер 01.11 на v1.1): выстрел - заряженное −1 при том же виде, затем той же функцией игры число этих патронов
     * в сумке −1; открытие инвентаря и перезарядка ставят заряженное = min(обойма, сумка). Бесконечные - стоят оба счёта;
     * без перезарядки - стоит заряженное, пока в сумке патронов больше, чем в оружии (сумка тратится как в игре) */
    /* 02.11 ночь: бесконечные - и у вида с нулём «по видам» (inf_ammo_of) */
    if (phys <= CH_AMMO + 5u && phys + (uint32_t)w > CH_AMMO && (inf_ammo_any() || ev_on(CH_NO_RELOAD))) {
        for (uint32_t c = CH_AMMO; c <= CH_AMMO + 4u; c += 2u) {
            if (!fld(r, phys, w, nb, c, 2, &o, &v)) continue;
            const int oc = (int)(o & 0xFF), nc = (int)(v & 0xFF), ok = (int)((o >> 8) & 0xFF), nk = (int)((v >> 8) & 0xFF);
            if (nc != oc - 1 || ok != nk || ok == 0xFF) continue;
            const int inf = inf_ammo_of(0x10 + ok);
            if (!inf && (!ev_on(CH_NO_RELOAD) || bag_total(r, 0x10 + ok) <= oc)) continue;
            fld_put(phys, w, nb, c, 1, (uint32_t)oc); touched = 1;
            static int n = 0;
            if (++n <= 40) fprintf(stderr, "cheats: shot from cell %05X kind %d - kept at %d (%s, bag %d)%c", c, ok, oc,
                                   inf ? "infinite ammo" : "no reload", bag_total(r, 0x10 + ok), 10);
        }
    }
    if (inf_ammo_any() && r[CH_SCREEN] == 3 && phys < CH_INV + 40u && phys + (uint32_t)w > CH_INV) {
        for (uint32_t i = 0; i < 10u; i++) {                 /* в мире число патронов в сумке падает на 1 только от выстрела */
            const uint32_t a = CH_INV + 4u * i + 1u;
            if (!fld(r, phys, w, nb, a, 1, &o, &v)) continue;
            if (r[a - 1u] < 0x10 || r[a - 1u] > 0x19 || v + 1u != o) continue;
            if (!inf_ammo_of(r[a - 1u])) continue;
            fld_put(phys, w, nb, a, 1, o); touched = 1;
        }
    }
    /* 04.11.2026: и счёт патронов игры (CH_POOL): выстрел убавляет и его (на 1), а заряжает игра по нему - без этого с бесконечными
     * патронами он уходил вниз при полной сумке (в слоте 0 игрока - 1 при 7), и после выключения чита пустое оружие заряжалось по
     * нему. DC_CHEAT_POOL=0 - как было */
    if (inf_ammo_any() && pool_keep_on() && r[CH_SCREEN] == 3 && phys < CH_POOL + 22u && phys + (uint32_t)w > CH_POOL) {
        for (uint32_t k = 0; k < 11u; k++) {
            const uint32_t a = CH_POOL + 2u * k;
            if (!fld(r, phys, w, nb, a, 2, &o, &v)) continue;
            if (v + 1u != o || !inf_ammo_of(0x10 + (int)k)) continue;
            fld_put(phys, w, nb, a, 2, o); touched = 1;
        }
    }

    /* время игры стоит: прибавка одного кадра не проходит, загрузка сейва (скачок) - проходит */
    if (ev_on(CH_STOP_CLOCK) && fld(r, phys, w, nb, CH_CLOCK, 4, &o, &v) && v > o && v - o <= 8u) {
        fld_put(phys, w, nb, CH_CLOCK, 4, o); touched = 1;
    }
    /* отсчёты стоят: убавка одного кадра не проходит, новый отсчёт - проходит */
    if (ev_on(CH_FREEZE_TIMERS))
        for (uint32_t t = CH_TIMER; t <= CH_TIMER + 8u; t += 4u)
            if (fld(r, phys, w, nb, t, 2, &o, &v) && o > v && o - v <= 8u) { fld_put(phys, w, nb, t, 2, o); touched = 1; }

    if (!touched) return val;
    uint32_t out = 0;
    for (int i = 0; i < w; i++) out |= (uint32_t)nb[i] << (8 * i);
    return out;
}

/* ----- больше динозавров: x2 / x3 в каждой комнате (01.11.2026 ночь) ----------------------------------------------------------
 * Игрок: «не спавнить по 2, а спавнить в 2 раза больше или в 3 раза больше в комнате. Каждой комнате». Копию ставит родная команда
 * 0x20 скрипта комнаты (func_80056F0C: слот, вид, вариант, флаг смерти, ИИ, место, поворот, модель, движения, затем начальная
 * функция вида) - так студия добавляет врагов в моды, здесь - на ходу в любой комнате. Слот копии перед этим чистится, как у 0x59
 * (608 байт нулей). Вызов - в безопасной точке, на входе ожидания кадра (func_8008786C: кадр отдан целиком, там же быстрое
 * сохранение); регистры, GTE и зерно ГСЧ игры потом возвращаются.
 *  - Оригинал: живой и видимый слот 0..9 с моделью раптора (21 кость), теризинозавра (22), птеранодона (18) или компсогната (7),
 *    в обычной стадии (+60 = 1) два такта подряд; тиранозавр, люди и существа сцен (+398 бит 0x80) - как в игре.
 *  - Слот копии - не живой и не упомянутый в скрипте комнаты (0x20 / 0x59 / 0x5B, SELECT / DESTROY / SHOW существ), с 9 вниз:
 *    слоты сценария и тех, кто войдёт за Региной, остаются игре. Слотов нет - сколько влезло.
 *  - Место - рядом с оригиналом, по другую сторону от Регины: пол его уровня, вне стен (коллизия комнаты *(G+0x154)), прямая от
 *    оригинала свободна, до Регины не ближе 2.5 м (не нашлось - 1.2 м), до других существ не ближе 0.8 м.
 *  - Флаг смерти копии - 150 + слот (банки 4 и 5; игра берёт биты 0..75 и 246..255, студия раздаёт с 245 вниз), перед созданием
 *    снимается; +0x198 = -(2 + слот оригинала): копия вне состава этапа (уход из комнаты её не сохраняет, 0x5B её не считает; за
 *    дверь она идёт стаей за своим вожаком - ниже), а после загрузки сейва видно, чья она.
 * Число берётся на входе в комнату (func_80047BDC) и на загрузке сейва: включение посреди комнаты действует со следующей. */
#define CL_FLAG0    150                         /* флаги смерти копий: 150 + слот */
#define CH_G        0xB7850u                    /* G = *(0x1F800000) */
#define CH_SCRIPT   0x100014u                   /* u32: скрипт комнаты */
#define CH_FLAGS    0x9CB48u                    /* банки флагов: u32 - адрес битов банка, через 8 байт */
#define CH_ROOM     0xC12F0u                    /* номер комнаты, следом этап */
#define CH_ROSTER   0xC173Cu                    /* состав этапа: 10 записей по 24 байта (G+0x9EEC) */
#define CH_TASKS    0xC5010u                    /* задачи скрипта: 10 по 176 байт, +5 занята, +88 - адрес команды */
#define CH_KINDS    0xB56F0u                    /* u32: таблица начальных функций видов (0 - код вида не загружен) */
#define CH_DOOR_TO  0xB789Cu                    /* дверь: x, y, z и поворот Регины в новой комнате (4 x s16) */
#define CL_GHOST0   12                          /* вошедший сам (ниже): +0x198 = -(12 + запись состава) */

extern uint32_t dc_rng_seed_get(void);
extern void dc_rng_seed_set(uint32_t s);
extern void func_80056F0C(CPUState *cpu);

static int s_cl_mult = 1;                       /* существ на оригинал в этой комнате (1 - как в игре) */
static int s_cl_pending = 0, s_cl_loads = -1;   /* вход в комнату / загрузка сейва - число берётся заново */
static int s_cl_ready = 0;                      /* комната пошла: слоты скрипта и копии из сейва посчитаны */
static unsigned s_cl_mask = 0;                  /* слоты существ, которые упоминает скрипт комнаты */
static uint8_t s_cl_made[10], s_cl_ok[10], s_cl_wait[10];

static uint32_t u32p(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static int s16p(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }
static int u16p(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t ram_at(uint32_t p, uint32_t len) {      /* указатель игры -> адрес в RAM; 0 - не RAM */
    p &= 0x1FFFFFFFu;
    return (p && p + len <= 0x200000u) ? p : 0u;
}
/* бит флага: банк -> u32 по CH_FLAGS + 8 * банк, бит b - байт b >> 3, бит b & 7 (func_8004A8D4) */
static uint8_t *flag_byte(uint8_t *r, int bank, int bit) {
    const uint32_t a = ram_at(u32p(r + CH_FLAGS + 8u * (uint32_t)bank), 32u);
    return a ? r + a + ((uint32_t)bit >> 3) : NULL;
}
static int flag_get(uint8_t *r, int bank, int bit) { const uint8_t *b = flag_byte(r, bank, bit); return b && ((*b >> (bit & 7)) & 1); }
static void flag_clear(uint8_t *r, int bank, int bit) { uint8_t *b = flag_byte(r, bank, bit); if (b) *b &= (uint8_t)~(1u << (bit & 7)); }

/* длины команд скрипта комнаты (scrdis.py; 0 - особая длина или конец) */
static const uint8_t s_op_size[128] = {
    1,4,4,4,0,4,4,4, 4,8,4,4,0,4,0,0, 0,0,4,4,4,8,4,4, 4,1,1,1,1,1,1,1,
    24,8,4,32,8,4,4,4, 32,8,8,8,4,4,20,4, 4,4,4,4,4,8,8,8, 4,4,12,4,8,12,4,8,
    12,4,20,8,8,8,8,4, 4,4,4,12,32,8,8,8, 8,8,4,12,4,12,28,8, 8,20,4,44,4,4,20,12,
    4,4,8,8,4,4,4,8, 8,4,8,4,4,4,4,4, 1,1,4,4,4,4,4,4, 4,4,4,4,4,4,4,4 };
/* обход скрипта комнаты: cb на каждую команду каждой подпрограммы (номер, адрес её начала, адрес команды); 0 - скрипт не
 * читается. Подпрограммы - по таблице смещений в начале скрипта, каждая до начала следующей; зона 0x28 - длина по типу (+2) */
typedef void (*ScriptCb)(const uint8_t *r, uint32_t sub, uint32_t start, uint32_t p, void *u);
static int script_walk(const uint8_t *r, ScriptCb cb, void *u) {
    const uint32_t scr = ram_at(u32p(r + CH_SCRIPT), 1024u);
    if (!scr) return 0;
    const uint32_t first = u32p(r + scr), n = first / 4u;
    if (first < 4u || (first & 3u) || n > 512u) return 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t off = u32p(r + scr + 4u * i);
        if (off < first || scr + off >= 0x200000u - 64u) continue;
        uint32_t end = scr + off + 0x10000u;
        for (uint32_t j = 0; j < n; j++) {
            const uint32_t o2 = u32p(r + scr + 4u * j);
            if (o2 > off && scr + o2 < end) end = scr + o2;
        }
        if (end > 0x200000u - 64u) end = 0x200000u - 64u;
        for (uint32_t p = scr + off; p < end;) {
            const uint8_t *b = r + p;
            const int op = b[0];
            int sz;
            if (op > 0x78) break;
            if (op == 0x01 || op == 0x04 || op == 0x05 || op == 0x0C || op == 0x0E || op == 0x0F || op == 0x10 || op == 0x26 ||
                op == 0x2F || op == 0x48) sz = 4;
            else if (op == 0x5A) sz = 4 + 8 * b[3];
            else if (op == 0x28) {
                static const uint8_t zs[12] = { 48, 40, 32, 36, 44, 32, 32, 52, 32, 32, 32, 32 };
                if (b[2] >= 12) break;
                sz = zs[b[2]];
            } else sz = s_op_size[op];
            if (!sz) break;
            cb(r, i, scr + off, p, u);
            p += (uint32_t)sz;
        }
    }
    return 1;
}
/* слоты существ, которые упоминает скрипт комнаты (0x20 / 0x59 / 0x5B; SELECT, DESTROY, SHOW категории 2); 0x3FF - скрипт не
 * читается */
static void cl_slots_cb(const uint8_t *r, uint32_t sub, uint32_t start, uint32_t p, void *u) {
    const uint8_t *b = r + p;
    unsigned *mask = (unsigned *)u;
    (void)sub; (void)start;
    if ((b[0] == 0x20 || b[0] == 0x59 || b[0] == 0x5B) && b[1] < 10) *mask |= 1u << b[1];
    if ((b[0] == 0x22 || b[0] == 0x2F || b[0] == 0x48) && b[1] == 2 && b[2] < 10) *mask |= 1u << b[2];
}
static unsigned cl_script_slots(const uint8_t *r) {
    unsigned mask = 0;
    return script_walk(r, cl_slots_cb, &mask) ? mask : 0x3FFu;
}

/* коллизия комнаты P = *(G+0x154): 17 строк по 16 байт {полов, стен, -, смещение полов u32, смещение стен u32, -} (смещения - от
 * P + 272); строка 0 - стены всех уровней (уровни «от» / «до» в байтах 2 / 3, «до» = 0 - все), строка L+1 - полы и стены уровня
 * L = -y / 425. Пол - 20 байт (тип, флаги, -, x, z, ширина, глубина, высоты), стена - 16 (тип, флаг, уровни, x, z, ширина,
 * глубина, attr: 0x8000 - выключена); стена типа 1 - круг радиуса «ширина», прочие - прямоугольник (треугольники - их рамка) */
static int cl_on_floor(const uint8_t *r, uint32_t P, int L, int x, int z, int m) {
    const uint8_t *h = r + P + 16u * (uint32_t)(L + 1);
    const uint32_t f0 = P + 272u + u32p(h + 4);
    if (f0 + 20u * h[0] > 0x200000u) return 0;
    for (int i = 0; i < h[0]; i++) {
        const uint8_t *f = r + f0 + 20u * (uint32_t)i;
        const int fx = s16p(f + 4), fz = s16p(f + 6), sx = u16p(f + 8), sz = u16p(f + 10);
        if (x >= fx + m && x <= fx + sx - m && z >= fz + m && z <= fz + sz - m) return 1;
    }
    return 0;
}
static int cl_wall_hit(const uint8_t *r, uint32_t P, int L, int x, int z, int m) {
    for (int row = 0; row < 2; row++) {
        const uint8_t *h = r + P + 16u * (uint32_t)(row ? L + 1 : 0);
        const uint32_t w0 = P + 272u + u32p(h + 8);
        if (w0 + 16u * h[1] > 0x200000u) continue;
        for (int i = 0; i < h[1]; i++) {
            const uint8_t *w = r + w0 + 16u * (uint32_t)i;
            if (u16p(w + 12) & 0x8000) continue;
            if (!row && w[3] && !(w[2] <= L && L < w[3])) continue;
            const int wx = s16p(w + 4), wz = s16p(w + 6), sx = u16p(w + 8), sz = u16p(w + 10);
            if (w[0] == 1) {
                const long long dx = x - wx, dz = z - wz, rr = sx + m;
                if (dx * dx + dz * dz <= rr * rr) return 1;
            } else if (x >= wx - m && x <= wx + sx + m && z >= wz - m && z <= wz + sz + m) return 1;
        }
    }
    return 0;
}
/* место копии вокруг точки (x0, y0, z0) (у существа - его место): кольца 0.9 / 1.3 / 1.7 / 2.2 м, 12 направлений от «Регина ->
 * точка» через ±30°; 0 - не нашлось (попробуем на следующих тактах). Летающим (птеранодон) пол не нужен. */
static int cl_place_at(const uint8_t *r, int x0, int y0, int z0, int fly, int *px, int *pz) {
    const uint32_t P = ram_at(u32p(r + CH_G + 0x154u), 272u);
    if (!P) return 0;
    const uint32_t g = CH_ACT + 10u * 608u;
    const int gx = rd16(r, g + 32), gz = rd16(r, g + 36);
    int L = (212 - y0) / 425;
    if (L < 0) L = 0;
    if (L > 15) L = 15;
    const float base = atan2f((float)(z0 - gz), (float)(x0 - gx));
    static const int rad[4] = { 900, 1300, 1700, 2200 };
    for (int pass = 0; pass < 2; pass++)
        for (int ri = 0; ri < 4; ri++)
            for (int d = 0; d < 12; d++) {
                const int step = (d + 1) / 2 * ((d & 1) ? 1 : -1);   /* 0, +30°, -30°, +60°, ... 180° */
                const float an = base + (float)step * 0.5235988f, ca = cosf(an), sa = sinf(an);
                const int x = x0 + (int)(ca * (float)rad[ri]), z = z0 + (int)(sa * (float)rad[ri]);
                if (x < -32000 || x > 32000 || z < -32000 || z > 32000) continue;
                const long long rx = x - gx, rz = z - gz, keep = pass ? 1200 : 2500;
                if (rx * rx + rz * rz < keep * keep) continue;
                if (!fly && !cl_on_floor(r, P, L, x, z, 300)) continue;
                if (cl_wall_hit(r, P, L, x, z, 450)) continue;
                int clear = 1;
                for (int t = 300; t < rad[ri] && clear; t += 150) {     /* прямая от оригинала: без стен и провалов */
                    const int sx = x0 + (int)(ca * (float)t), sz = z0 + (int)(sa * (float)t);
                    if (cl_wall_hit(r, P, L, sx, sz, 100) || (!fly && !cl_on_floor(r, P, L, sx, sz, 0))) clear = 0;
                }
                for (uint32_t s = 0; s < 10u && clear; s++) {
                    const uint32_t o = CH_ACT + 608u * s;
                    if (!(r[o + 48] & 1)) continue;
                    const long long dx = x - rd16(r, o + 32), dz = z - rd16(r, o + 36);
                    if (dx * dx + dz * dz < 800ll * 800ll) clear = 0;
                }
                if (!clear) continue;
                *px = x; *pz = z;
                return 1;
            }
    return 0;
}

static int cl_place(const uint8_t *r, uint32_t a, int fly, int *px, int *pz) {
    return cl_place_at(r, rd16(r, a + 32), rd16(r, a + 34), rd16(r, a + 36), fly, px, pz);
}

/* что ставить: вид, вариант, ИИ, модель и движения (указатели игры) */
typedef struct { uint8_t kind, var, ai; uint32_t model, motions; } ClTpl;
static void cl_tpl_of(const uint8_t *r, uint32_t a, ClTpl *t) {
    t->kind = r[a + 39]; t->var = r[a + 47]; t->ai = r[a + 398];
    t->model = u32p(r + a + 156); t->motions = u32p(r + a + 152);
}
/* существо по шаблону t в слот cs на (x, y, z) с поворотом rot: команда 0x20 и задача (обработчику нужна только задача +88 =
 * адрес команды) - в стеке игры на 1 КБ ниже его вершины, вызов - со стеком ещё ниже. death - флаг смерти (у копий 150 + слот,
 * перед созданием снимается), hp - здоровье (0 - по умолчанию вида), ro - +0x198. Код вида не загружен (0 в таблице 0xB56F0 -
 * игра прыгнула бы в 0) - не ставится */
static int cl_make_at(CPUState *cpu, uint8_t *r, const ClTpl *t, int cs, int x, int y, int z, const uint8_t *rot, int death,
                      int hp, int ro) {
    const uint32_t c = CH_ACT + 608u * (uint32_t)cs;
    const uint32_t kt = ram_at(u32p(r + CH_KINDS), 128u);
    if (!kt || t->kind >= 32u || !ram_at(u32p(r + kt + 4u * t->kind), 4u)) return 0;
    const uint32_t sp = cpu->gpr[29] & 0x1FFFFFFFu;
    if (sp < 0x10000u || sp >= 0x200000u) return 0;
    const uint32_t S = 0x80000000u | ((sp - 0x400u) & ~7u), T = S + 0x20u;
    uint8_t cmd[24];
    memset(cmd, 0, sizeof cmd);
    cmd[0] = 0x20; cmd[1] = (uint8_t)cs; cmd[2] = t->kind; cmd[3] = t->var; cmd[4] = (uint8_t)death;
    cmd[5] = t->ai;                                          /* ИИ (+0x18E) */
    wr16(cmd, 6, hp > 0 ? hp : 0);                           /* здоровье (+282): 0 - по умолчанию вида */
    wr16(cmd, 8, x); wr16(cmd, 10, y); wr16(cmd, 12, z);
    memcpy(cmd + 14, rot, 2);                                /* поворот */
    for (int i = 0; i < 4; i++) {
        cmd[16 + i] = (uint8_t)(t->model >> (8 * i));        /* модель */
        cmd[20 + i] = (uint8_t)(t->motions >> (8 * i));      /* движения */
    }
    uint32_t keep[32], gd[32], gc[32];
    memcpy(keep, cpu->gpr, sizeof keep); memcpy(gd, cpu->gte_data, sizeof gd); memcpy(gc, cpu->gte_ctrl, sizeof gc);
    const uint32_t hi = cpu->hi, lo = cpu->lo, pc = cpu->pc, seed = dc_rng_seed_get();
    s_cl_busy = 1;
    for (uint32_t i = 0; i < 24u; i += 4u) cpu->write_word(S + i, u32p(cmd + i));
    cpu->write_word(T + 88u, S);
    for (uint32_t i = 0; i < 608u; i += 4u) cpu->write_word(0x80000000u | (c + i), 0u);   /* слот - начисто, как у 0x59 */
    if (death >= CL_FLAG0 && death < CL_FLAG0 + 10) {
        flag_clear(r, 4, death);                              /* смерть и сон копии прошлого визита */
        flag_clear(r, 5, death);
    }
    cpu->gpr[4] = T;
    cpu->gpr[29] = S - 0x40u;
    cpu->gpr[31] = 0x8008786Cu;
    func_80056F0C(cpu);
    s_cl_busy = 0;
    dc_rng_seed_set(seed);
    memcpy(cpu->gpr, keep, sizeof keep); memcpy(cpu->gte_data, gd, sizeof gd); memcpy(cpu->gte_ctrl, gc, sizeof gc);
    cpu->hi = hi; cpu->lo = lo; cpu->pc = pc;
    if (!(r[c + 48] & 1) || r[c + 39] != t->kind) return 0;
    r[c + 0x198] = (uint8_t)ro;
    return 1;
}
/* копия существа слота o в слот cs на (x, z), высота и поворот - оригинала */
static int cl_make(CPUState *cpu, uint8_t *r, int o, int cs, int x, int z) {
    const uint32_t a = CH_ACT + 608u * (uint32_t)o;
    ClTpl t;
    cl_tpl_of(r, a, &t);
    return cl_make_at(cpu, r, &t, cs, x, rd16(r, a + 34), z, r + a + 42, CL_FLAG0 + cs, 0, -(2 + o));
}

static int cl_clone_of(const uint8_t *a) {                   /* копия: слот её оригинала, иначе -1 */
    const int ro = (int8_t)a[0x198];
    if (ro <= -2 && ro >= -11) return -2 - ro;
    if (ro <= -CL_GHOST0 && ro > -CL_GHOST0 - 10) return 10;  /* вошедший сам за Региной: копии ему ставит его стая */
    return (a[355] >= CL_FLAG0 && a[355] < CL_FLAG0 + 10) ? 10 : -1;
}
/* оригинал для копий: живой и видимый, не копия, обычная стадия, не существо сцены и не «не цель», модель - динозавр кроме
 * тиранозавра */
static int cl_orig_ok(const uint8_t *r, uint32_t s) {
    const uint32_t a = CH_ACT + 608u * s;
    if ((r[a + 48] & 3) != 3 || cl_clone_of(r + a) >= 0) return 0;
    if ((r[a + 398] & 0x80) || r[a + 60] != 1 || rd16(r, a + 280) <= 0 || (r[a + 373] & 0x80)) return 0;
    const int nb = dc_actor_model_bones(r, a);
    return nb == 21 || nb == 22 || nb == 18 || nb == 7;
}
/* ----- стаей за дверь (02.11.2026 ночь) ------------------------------------------------------------------------------------
 * Игрок: «я сделал x3 врагов и попробовал пойти в другую комнату, когда их сагрил. И заспавнился только один, ну то есть перешел в
 * дверь только один, потом каким-то образом заспавнился второй прямо в этой комнате, а третьего вообще не стало... чтобы они во все
 * комнаты могли переходить. Кроме тех, в которые мы типа по лифту попадаем». Копии вне состава этапа: за дверь шёл один оригинал
 * (0x5B игры), рядом с ним в новой комнате ставились свежие копии, остальные пропадали; часть комнат 0x5B не зовёт вовсе.
 *  - Вожак - живой видимый раптор или компсогнат не из сцены (ИИ без 0x80), не спит: оригинал состава в своей комнате или вошедший
 *    сам (ниже); копия без живого вожака ведёт свою стаю сама. Каждый обычный такт - снимок вожаков: их копии со здоровьем, сколько
 *    копий уже поставлено, до Регины.
 *  - Дверь (экран 6) в другую комнату того же этапа, не загрузка сейва (лифты между этапами - как было): снимок уходит с Региной.
 *  - Игра завела вожака за дверь (0x5B: вход +60 = 1, +61 = 0x25 или сцена входа +60 = 4): его копии (со своим здоровьем) и те, что
 *    в прошлой комнате не успели появиться, входят разом с ним, в той же сцене входа (игрок: «Если 10 динозавров будут по очереди
 *    входить... это превратится в какое-то мучение... одну сцену... и после нее сразу всех запускать»): по одной за такт, на точке
 *    входа, если она свободна (Регина дальше 1.2 м, существа - 0.8 м), иначе рядом с ней. В первые 2.5 с - со входом вожака
 *    (+61 = 0x25), позже (не было слота или места) - сразу в бой; 10 с без места - остаток не идёт. Свежих копий рядом с ним не
 *    ставится, убитые копии не возвращаются.
 *  - «Идут за дверь: всегда»: вожаки, что гнались (до Регины не дальше 10 м), входят и туда, куда игра их не ведёт, - через дверь
 *    Регины (0xB789C), все разом, каждый со своей стаей: с вожаком, которого завела игра, а без него через 1.5 с (если в скрипте
 *    комнаты есть 0x5B из той комнаты - ждём игру 5 с, по сценарию - пока он идёт). Модель и движения - того же вида и той же раскладки движений из этой комнаты (живые существа, 0x5B, 0x59, 0x20),
 *    иначе вожак остаётся там. Вошедший сам: +0x198 = -(12 + запись), флаг смерти записи (убит здесь - убит и в своей комнате);
 *    0x5B игры в этот визит держатся. «Динозавры стоят» и «Невидимость» - никто не гнался.
 * Откат - DC_CHEAT_CL_FOLLOW=0. */
#define CF_NEAR     10000                       /* «гнались»: до Регины не дальше 10 м, когда она ушла */
typedef struct { uint8_t on, kind, bones, ai, n, made, stale; int8_t k, own; int16_t hp, chp[9]; int dist; uint32_t msig; } ClLead;
typedef struct { ClTpl t; int8_t lead, fail; int16_t hp, x, y, z; uint8_t rot[2]; int t0; } CfCopy;   /* t0 - такт входа вожака */
static int s_cl_rearm = 0;                      /* включили: сброс - на такте игры (recalc идёт и из потока чтения файла) */
static ClLead s_cf_now[10], s_cf_go[10];        /* вожаки по слотам: этой комнаты / ушедшей - за Региной */
static int s_cf_room = -1, s_cf_from = -1, s_cf_door = 0, s_cf_look = 0, s_cf_nlog = 0;
static uint32_t s_cf_sig[10];                   /* кто в слоте: новая подпись во входе - вожак, которого завела игра */
static CfCopy s_cf_q[9];                        /* стаи у двери: входят по одной за такт */
static int s_cf_qn = 0, s_cf_block = 0;
static int s_cf_clock = 0, s_cf_scene = 0;      /* такты; такт, когда игра завела вожака (его сцена входа) */
static int s_gh_on = 0, s_gh_t = 0, s_gh_n = 0, s_gh_block = 0, s_gh_from = -1;   /* вход сам: 1 - ждём, 2 - решено */
static int s_gh_now = 0;                        /* гнавшиеся входят сейчас, все разом */
static unsigned s_gh_done = 0;                  /* вожаки ушедшей комнаты, с которыми решено */
static int s_gh_x = 0, s_gh_y = 0, s_gh_z = 0;
static uint8_t s_gh_rot[2];
static uint32_t s_gh_5b[8][2];                  /* 0x5B из той комнаты: начало подпрограммы, команда */
static uint8_t s_gh_5bs[8];                     /* ... по сценарию (+25) */
static int s_gh_n5b = 0;
static int sp_room_id(const uint8_t *r);

/* запись состава существа слота s: оригинал состава в своей комнате или вошедший сам; -1 - нет */
static int cf_ident(const uint8_t *r, uint32_t s) {
    const uint32_t a = CH_ACT + 608u * s;
    const int ro = (int8_t)r[a + 0x198];
    if (ro >= 0 && ro < 10) {
        const uint32_t e = CH_ROSTER + 24u * (uint32_t)ro;
        return (r[e] == ro && r[e + 1] == r[CH_ROOM] && r[e + 2] == r[a + 355]) ? ro : -1;
    }
    if (ro <= -CL_GHOST0 && ro > -CL_GHOST0 - 10)
        return r[CH_ROSTER + 24u * (uint32_t)(-CL_GHOST0 - ro) + 2] == r[a + 355] ? -CL_GHOST0 - ro : -1;
    return -1;
}
static void cf_reset(void) {                                 /* новая комната, загрузка сейва, включение - с нуля */
    memset(s_cf_now, 0, sizeof s_cf_now); memset(s_cf_go, 0, sizeof s_cf_go); memset(s_cf_sig, 0, sizeof s_cf_sig);
    s_cf_from = -1; s_cf_door = 0; s_cf_look = 0; s_cf_nlog = 0;
    s_cf_qn = 0; s_cf_block = 0; s_cf_scene = 0;
    s_gh_on = 0; s_gh_t = 0; s_gh_n = 0; s_gh_block = 0; s_gh_from = -1; s_gh_done = 0; s_gh_n5b = 0; s_gh_now = 0;
}
/* слот для нового существа: не живой и не из скрипта комнаты (сценарий и вошедшие за Региной - игре), с 9 вниз; -1 - нет */
static int cl_free_slot(const uint8_t *r) {
    for (int s = 9; s >= 0; s--)
        if (!(r[CH_ACT + 608u * (uint32_t)s + 48] & 1) && !((s_cl_mask >> s) & 1u)) return s;
    return -1;
}
static void cf_door_entry(uint8_t *r, int cs) {             /* стадия входа в дверь, как ставит 0x5B (+60 u32 = 0x2501) */
    const uint32_t c = CH_ACT + 608u * (uint32_t)cs;
    r[c + 60] = 1; r[c + 61] = 0x25; r[c + 62] = 0; r[c + 63] = 0;
}
/* раскладка набора движений: смещения 8 указателей его заголовка (у раптора и компсогната одна во всех комнатах, у урезанного
 * набора сцены ST10D - своя); 0 - не набор */
static uint32_t cf_motion_sig(const uint8_t *r, uint32_t mp) {
    const uint32_t m = (mp >> 24) == 0x80u ? ram_at(mp, 32u) : 0u;
    if (!m) return 0;
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < 8u; i++) {
        const uint32_t p = u32p(r + m + 4u * i);
        if ((p >> 24) != 0x80u || p < mp || p - mp > 0x40000u) return 0;
        h = (h ^ (p - mp)) * 16777619u;
    }
    return h ? h : 1u;
}
static int cf_model_bones(const uint8_t *r, uint32_t mp) {  /* как dc_actor_model_bones, по указателю модели */
    const uint32_t m = (mp >> 24) == 0x80u ? ram_at(mp, 24u) : 0u;
    return (m && !u16p(r + m + 22)) ? u16p(r + m + 20) : -1;
}
static int cf_lead_ok(const uint8_t *r, uint32_t a) {        /* может вести стаю (см. выше) */
    if ((r[a + 48] & 3) != 3 || (r[a + 39] != 2 && r[a + 39] != 8) || (r[a + 398] & 0x80) || rd16(r, a + 280) <= 0 ||
        r[a + 60] == 5) return 0;
    const int nb = dc_actor_model_bones(r, a);
    return nb == 21 || nb == 7;
}
/* снимок вожака слота s: k - запись состава (-2 - копия-вожак), own - чья стая: у её копий +0x198 = -(2 + own) */
static void cf_fill(const uint8_t *r, uint32_t s, int k, int own) {
    ClLead *L = &s_cf_now[s];
    const uint32_t a = CH_ACT + 608u * s;
    if (r[a + 60] != 1) {                                    /* не обычная стадия (удар, сцена): прежний снимок - до 2 с */
        if (L->on && L->k == k && L->own == own && L->stale < 60) L->stale++;
        else L->on = 0;
        return;
    }
    memset(L, 0, sizeof *L);
    for (uint32_t b = 0; b < 10u; b++) {
        const uint32_t c = CH_ACT + 608u * b;
        if (b != s && (r[c + 48] & 1) && (int8_t)r[c + 0x198] == -(2 + own) && rd16(r, c + 280) > 0 && L->n < 9)
            L->chp[L->n++] = rd16(r, c + 280);
    }
    int q = 0;
    for (int i = 0; i < s_cf_qn; i++) q += s_cf_q[i].lead == (int8_t)s;
    L->made = (uint8_t)(own != (int)s ? 255 : s_cl_made[s] > q ? s_cl_made[s] - q : 0);
    const uint32_t g = CH_ACT + 10u * 608u;
    const float dx = (float)(rd16(r, a + 32) - rd16(r, g + 32)), dz = (float)(rd16(r, a + 36) - rd16(r, g + 36));
    L->dist = (int)sqrtf(dx * dx + dz * dz);
    L->kind = r[a + 39]; L->ai = r[a + 398]; L->hp = rd16(r, a + 280);
    L->bones = (uint8_t)dc_actor_model_bones(r, a);
    L->msig = cf_motion_sig(r, u32p(r + a + 152));
    L->k = (int8_t)k; L->own = (int8_t)own;
    L->on = L->msig != 0;
}
static void cf_snap(const uint8_t *r) {
    unsigned led = 0;
    if ((s_cf_room & 0xFF) != r[CH_ROOM]) return;           /* номер комнаты уже сменился (уход): снимок - как был */
    for (uint32_t s = 0; s < 10u; s++) {                     /* вожаки: оригиналы состава, вошедшие сами, копии-вожаки */
        const uint32_t a = CH_ACT + 608u * s;
        const int ok = cf_lead_ok(r, a);
        int k = ok ? cf_ident(r, s) : -1;
        if (ok && k < 0 && (int8_t)r[a + 0x198] == -(2 + (int)s)) k = -2;
        if (k == -1) continue;
        cf_fill(r, s, k, (int)s);
        if (s_cf_now[s].on) led |= 1u << s;
    }
    for (uint32_t s = 0; s < 10u; s++) {                     /* копии без живого вожака: первая из них ведёт остальных */
        if ((led >> s) & 1u) continue;
        const uint32_t a = CH_ACT + 608u * s;
        const int o = cl_clone_of(r + a);
        int first = o >= 0 && o < 10 && o != (int)s && cf_lead_ok(r, a);
        if (first) {                                         /* голова стаи жива - стая ждёт её, а не идёт сама */
            const uint32_t oa = CH_ACT + 608u * (uint32_t)o;
            const int oc = cl_clone_of(r + oa);
            if ((r[oa + 48] & 1) && rd16(r, oa + 280) > 0 && (oc < 0 || oc == 10 || oc == o)) first = 0;
        }
        for (uint32_t b = 0; b < 10u && first; b++)
            if (((led >> b) & 1u) && s_cf_now[b].own == o) first = 0;
        if (!first) continue;
        cf_fill(r, s, -2, o);
        if (s_cf_now[s].on) led |= 1u << s;
    }
    for (uint32_t s = 0; s < 10u; s++)
        if (!((led >> s) & 1u)) s_cf_now[s].on = 0;
}
/* стая вожака слота s (только что вошёл) - входит разом с ним: его копии из прошлой комнаты (снимок L, со здоровьем) и не успевшие
 * там появиться; без снимка - сколько положено. Свежих копий рядом с ним больше не ставится */
static void cf_pack_start(const uint8_t *r, int s, const ClLead *L) {
    const uint32_t a = CH_ACT + 608u * (uint32_t)s;
    const int full = s_cl_mult - 1;
    if (full <= 0) return;
    int want = !L ? full : L->made == 255 ? L->n : L->n + (L->made < full ? full - L->made : 0);
    if (want > full) want = full;
    if (want > 9 - s_cf_qn) want = 9 - s_cf_qn;
    s_cl_made[s] = (uint8_t)full;
    if (!s_cf_qn) s_cf_block = 0;
    ClTpl t;
    cl_tpl_of(r, a, &t);
    for (int i = 0; i < want; i++) {
        CfCopy *q = &s_cf_q[s_cf_qn++];
        q->t = t; q->lead = (int8_t)s; q->fail = 0; q->t0 = s_cf_clock;
        q->hp = (int16_t)(L && i < L->n ? L->chp[i] : 0);
        q->x = rd16(r, a + 32); q->y = rd16(r, a + 34); q->z = rd16(r, a + 36);
        memcpy(q->rot, r + a + 42, 2);
    }
}
static int cf_queued(int lead) {
    int n = 0;
    for (int i = 0; i < s_cf_qn; i++) n += s_cf_q[i].lead == lead;
    return n;
}
/* вожак, которого завела за дверь игра (0x5B): новый в слоте оригинал состава во входе (+60 = 1, +61 = 0x25) или в сцене входа
 * (+60 = 4) - разом с ним, в той же сцене, его стая и остальные гнавшиеся. Каждый такт, и в сценах; первый взгляд после загрузки
 * сейва и включения только запоминает */
static void cf_watch(const uint8_t *r) {
    for (uint32_t s = 0; s < 10u; s++) {
        const uint32_t a = CH_ACT + 608u * s;
        const int ro = (int8_t)r[a + 0x198];
        const uint32_t sig = (r[a + 48] & 1) ? 0x10000u | ((uint32_t)r[a + 0x198] << 8) | r[a + 39] : 0u;
        if (sig == s_cf_sig[s]) continue;
        s_cf_sig[s] = sig;
        if (!sig || !s_cf_look || ro < 0 || cf_ident(r, s) != ro || (r[a + 398] & 0x80) || (r[a + 39] != 2 && r[a + 39] != 8)) continue;
        if (r[a + 60] != 4 && !(r[a + 60] == 1 && r[a + 61] == 0x25)) continue;
        const ClLead *L = NULL;
        for (int i = 0; i < 10 && !L; i++)
            if (s_cf_go[i].on && s_cf_go[i].k == ro) L = &s_cf_go[i];
        if (!s_cl_ready) s_cl_mask = cl_script_slots(r);     /* сцена входа до первого обычного такта: слоты скрипта - сейчас */
        cf_pack_start(r, (int)s, L);
        s_cf_scene = s_cf_clock;
        s_gh_now = 1;
        if (s_cf_nlog++ < 40)
            fprintf(stderr, "cheats: follow - roster dinosaur %d came in after Regina (actor slot %d, door point %d,%d,%d, mode %d), %d "
                    "copies%s come in with it%c", ro, (int)s, rd16(r, a + 32), rd16(r, a + 34), rd16(r, a + 36), r[CH_MODE],
                    cf_queued((int)s), L ? " of its pack" : "", 10);
    }
    s_cf_look = 1;
}
static void cf_pop(int i) {
    memmove(s_cf_q + i, s_cf_q + i + 1, sizeof(CfCopy) * (size_t)(s_cf_qn - i - 1));
    s_cf_qn--;
}
static int cf_drop(int lead) {                               /* остаток стаи вожака lead не идёт; сколько */
    int n = 0;
    for (int i = 0; i < s_cf_qn;)
        if (s_cf_q[i].lead == lead) { cf_pop(i); n++; } else i++;
    return n;
}
/* точка входа (x, y, z) свободна - Регина дальше 1.2 м, существа - 0.8 м (1); занята - место рядом с ней (2); 0 - места нет */
static int cf_spot(const uint8_t *r, int x, int y, int z, int *px, int *pz) {
    const uint32_t g = CH_ACT + 10u * 608u;
    long long dx = x - rd16(r, g + 32), dz = z - rd16(r, g + 36);
    int clear = dx * dx + dz * dz >= 1200ll * 1200ll;
    for (uint32_t s = 0; s < 10u && clear; s++) {
        const uint32_t o = CH_ACT + 608u * s;
        if (!(r[o + 48] & 1)) continue;
        dx = x - rd16(r, o + 32); dz = z - rd16(r, o + 36);
        if (dx * dx + dz * dz < 800ll * 800ll) clear = 0;
    }
    if (clear) { *px = x; *pz = z; return 1; }
    return cl_place_at(r, x, y, z, 0, px, pz) ? 2 : 0;
}
static int cf_pack(CPUState *cpu, uint8_t *r) {             /* очередная копия стаи - к её вожаку; 1 - звали игру */
    if (!s_cf_qn) return 0;
    CfCopy *q = &s_cf_q[0];
    {   const uint32_t la = CH_ACT + 608u * (uint32_t)q->lead;   /* вожак в сцене входа ещё не виден - стая появится с ним (до 2 с) */
        if ((r[la + 48] & 3) == 1 && s_cf_clock - q->t0 < 60) return 0; }
    const int cs = cl_free_slot(r);
    int x = q->x, z = q->z;
    const int got = cs < 0 ? 0 : cf_spot(r, q->x, q->y, q->z, &x, &z);
    if (!got) {
        if (++s_cf_block >= 300) {
            const int lead = q->lead, n = cf_drop(lead);
            fprintf(stderr, "cheats: follow - %s, %d copies of slot %d stay behind%c", cs < 0 ? "no free actor slot" : "no room at the door",
                    n, lead, 10);
            s_cf_block = 0;
        }
        return 0;
    }
    s_cf_block = 0;
    if (!cl_make_at(cpu, r, &q->t, cs, x, q->y, z, q->rot, CL_FLAG0 + cs, q->hp, -(2 + q->lead))) {
        if (s_cf_nlog++ < 40) fprintf(stderr, "cheats: follow - the game did not make a copy of slot %d in slot %d%c", q->lead, cs, 10);
        if (++q->fail >= 3) cf_pop(0);
        return 1;
    }
    const int with = s_cf_clock - q->t0 < 75;              /* вожак ещё входит - и она со входом, позже - сразу в бой */
    if (with) cf_door_entry(r, cs);
    const int lead = q->lead;
    cf_pop(0);
    if (s_cf_nlog++ < 40)
        fprintf(stderr, "cheats: follow - a copy of slot %d came in %s into slot %d at %d,%d%s (hp %d), %d more to come%c", lead,
                with ? "with it" : "after it", cs, x, z, got == 2 ? " beside the door point" : "",
                rd16(r, CH_ACT + 608u * (uint32_t)cs + 280), s_cf_qn, 10);
    return 1;
}
static void cf_5b_cb(const uint8_t *r, uint32_t sub, uint32_t start, uint32_t p, void *u) {   /* 0x5B из той комнаты */
    (void)sub; (void)u;
    if (r[p] != 0x5Bu || (int)r[p + 20] != s_cf_from || s_gh_n5b >= 8) return;
    s_gh_5b[s_gh_n5b][0] = start; s_gh_5b[s_gh_n5b][1] = p; s_gh_5bs[s_gh_n5b] = r[p + 25] ? 1 : 0;
    s_gh_n5b++;
}
/* 0x5B из той комнаты сейчас в ходу (задача скрипта - между началом его подпрограммы и концом команды): 2 - по сценарию, 1 - нет */
static int cf_game_follow_live(const uint8_t *r) {
    int v = 0;
    for (uint32_t i = 0; i < 10u; i++) {
        const uint32_t t = CH_TASKS + 176u * i, pc = u32p(r + t + 88u) & 0x1FFFFFu;
        if (!r[t + 5]) continue;
        for (int j = 0; j < s_gh_n5b; j++)
            if (pc >= s_gh_5b[j][0] && pc <= s_gh_5b[j][1] + 48u && v < 1 + s_gh_5bs[j]) v = 1 + s_gh_5bs[j];
    }
    return v;
}
typedef struct { const ClLead *L; ClTpl t; int rank; } CfFind;
static void cf_model_try(const uint8_t *r, CfFind *f, int rank, int kind, int var, uint32_t model, uint32_t motions) {
    if (rank <= f->rank || kind != f->L->kind || cf_model_bones(r, model) != f->L->bones) return;
    if (cf_motion_sig(r, motions) != f->L->msig) return;
    f->rank = rank;
    f->t.kind = (uint8_t)kind; f->t.var = (uint8_t)var; f->t.ai = f->L->ai; f->t.model = model; f->t.motions = motions;
}
static void cf_model_cb(const uint8_t *r, uint32_t sub, uint32_t start, uint32_t p, void *u) {
    const uint8_t *b = r + p;
    (void)sub; (void)start;
    if (b[0] == 0x5B) cf_model_try(r, (CfFind *)u, 3, b[2], b[3], u32p(b + 12), u32p(b + 16));
    else if (b[0] == 0x59) cf_model_try(r, (CfFind *)u, 2, b[2], b[3], u32p(b + 4), u32p(b + 8));
    else if (b[0] == 0x20 && b[1] < 10 && !(b[5] & 0x80)) cf_model_try(r, (CfFind *)u, 1, b[2], b[3], u32p(b + 16), u32p(b + 20));
}
/* модель и движения вида вожака L в этой комнате (кости и раскладка движений - те же): живые существа не из сцены (4), 0x5B (3),
 * 0x59 (2), 0x20 без ИИ 0x80 (1); 0 - нет */
static int cf_find_model(const uint8_t *r, const ClLead *L, ClTpl *t) {
    CfFind f;
    memset(&f, 0, sizeof f);
    f.L = L;
    for (uint32_t s = 0; s < 10u; s++) {
        const uint32_t a = CH_ACT + 608u * s;
        if ((r[a + 48] & 1) && !(r[a + 398] & 0x80))
            cf_model_try(r, &f, 4, r[a + 39], r[a + 47], u32p(r + a + 156), u32p(r + a + 152));
    }
    if (f.rank < 4) script_walk(r, cf_model_cb, &f);
    if (f.rank) *t = f.t;
    return f.rank;
}
static int cf_k_here(uint8_t *r, int k) {                    /* запись состава k уже здесь (или убита) */
    const uint32_t e = CH_ROSTER + 24u * (uint32_t)k;
    if (r[e + 1] == r[CH_ROOM] || flag_get(r, 4, r[e + 2])) return 1;
    for (uint32_t s = 0; s < 10u; s++) {
        const uint32_t a = CH_ACT + 608u * s;
        const int ro = (int8_t)r[a + 0x198];
        if ((r[a + 48] & 1) && (ro == -CL_GHOST0 - k || (ro == k && r[a + 355] == r[e + 2]))) return 1;
    }
    return 0;
}
/* первый обычный такт комнаты, «всегда»: кто гнался, тот войдёт сам - через дверь Регины */
static void cf_room_start(const uint8_t *r, int gh) {
    if (!gh || s_cf_from < 0) return;
    int n = 0, near = 0;
    for (int i = 0; i < 10; i++)
        if (s_cf_go[i].on) { n++; near += s_cf_go[i].dist <= CF_NEAR; }
    if (!near) return;
    if (ev_on(CH_FREEZE) || s_un_want) {
        fprintf(stderr, "cheats: follow - %d dinosaur(s) of room %02X stay there: they stand still or do not see Regina%c", near,
                s_cf_from, 10);
        return;
    }
    s_gh_x = rd16(r, CH_DOOR_TO); s_gh_y = rd16(r, CH_DOOR_TO + 2u); s_gh_z = rd16(r, CH_DOOR_TO + 4u);
    memcpy(s_gh_rot, r + CH_DOOR_TO + 6u, 2);
    s_gh_n5b = 0;
    script_walk(r, cf_5b_cb, NULL);
    s_gh_on = 1; s_gh_t = 0;
    fprintf(stderr, "cheats: follow - %d dinosaur(s) of room %02X chased Regina (%d of %d nearer than %d mm), they come in through her "
            "door at %d,%d,%d (the room script has %d 0x5B from that room)%c", near, s_cf_from, near, n, CF_NEAR, s_gh_x, s_gh_y, s_gh_z,
            s_gh_n5b, 10);
}
/* «всегда»: гнавшиеся, кого здесь нет, - через дверь Регины, все разом (по одному за такт, ближний первым, каждый со своей стаей):
 * сразу с вожаком, которого завела игра, а без него - через 1.5 с; 0x5B из той комнаты в ходу - ждём игру 5 с, по сценарию - пока
 * идёт */
static int cf_ghost(CPUState *cpu, uint8_t *r) {
    if (!s_gh_now) {
        if (s_gh_t < 45) return 0;
        const int live = cf_game_follow_live(r);
        if (live == 2 || (live == 1 && s_gh_t < 150)) return 0; /* игра ещё может завести его сама */
        s_gh_now = 1;
    }
    int best = -1;
    for (int i = 0; i < 10; i++) {
        const ClLead *L = &s_cf_go[i];
        if (!L->on || ((s_gh_done >> i) & 1u) || L->dist > CF_NEAR) continue;
        if (L->k >= 0 && cf_k_here(r, L->k)) { s_gh_done |= 1u << i; continue; }
        if (best < 0 || L->dist < s_cf_go[best].dist) best = i;
    }
    if (best < 0) { s_gh_on = 2; return 0; }
    const ClLead *L = &s_cf_go[best];
    const int cs = cl_free_slot(r);
    if (cs < 0) {
        fprintf(stderr, "cheats: follow - no free actor slot, the dinosaurs of room %02X stay there%c", s_cf_from, 10);
        s_gh_on = 2;
        return 0;
    }
    int x = s_gh_x, z = s_gh_z;
    const int got = cf_spot(r, s_gh_x, s_gh_y, s_gh_z, &x, &z);
    if (!got) {
        if (++s_gh_block >= 300) {
            fprintf(stderr, "cheats: follow - no room at the door, the dinosaurs of room %02X stay there%c", s_cf_from, 10);
            s_gh_on = 2;
        }
        return 0;
    }
    s_gh_block = 0;
    s_gh_done |= 1u << best;
    ClTpl t;
    const int rank = cf_find_model(r, L, &t);
    if (!rank) {
        fprintf(stderr, "cheats: follow - no model of kind %02X (%d bones) in this room, a dinosaur of room %02X stays there%c", L->kind,
                L->bones, s_cf_from, 10);
        return 0;
    }
    const int death = L->k >= 0 ? r[CH_ROSTER + 24u * (uint32_t)L->k + 2] : CL_FLAG0 + cs;
    if (!cl_make_at(cpu, r, &t, cs, x, s_gh_y, z, s_gh_rot, death, L->hp, L->k >= 0 ? -CL_GHOST0 - L->k : -(2 + cs))) {
        fprintf(stderr, "cheats: follow - the game did not make a dinosaur of room %02X in slot %d%c", s_cf_from, cs, 10);
        return 1;
    }
    cf_door_entry(r, cs);
    s_gh_n++;
    s_gh_from = s_cf_from;
    cf_pack_start(r, cs, L);
    static const char *const src[5] = { "", "a 0x20 command", "a 0x59 command", "a 0x5B command", "an actor" };
    const int hp = rd16(r, CH_ACT + 608u * (uint32_t)cs + 280);
    if (L->k >= 0)
        fprintf(stderr, "cheats: follow - roster dinosaur %d of room %02X came in by itself into slot %d at %d,%d (kind %02X, hp %d, model "
                "%08X from %s), %d copies behind it%c", L->k, s_cf_from, cs, x, z, t.kind, hp, t.model, src[rank], cf_queued(cs), 10);
    else
        fprintf(stderr, "cheats: follow - a copy of room %02X that leads its pack came in by itself into slot %d at %d,%d (kind %02X, hp %d, "
                "model %08X from %s), %d copies behind it%c", s_cf_from, cs, x, z, t.kind, hp, t.model, src[rank], cf_queued(cs), 10);
    return 1;
}
static int cf_tick(CPUState *cpu, uint8_t *r, int gh) {     /* 1 - звали игру: в этот такт копий больше не ставить */
    if (s_gh_on == 1) s_gh_t++;
    if (cf_pack(cpu, r)) return 1;
    return (gh && s_gh_on == 1 && !s_cf_qn) ? cf_ghost(cpu, r) : 0;
}

static void cl_arm(void) {                                   /* включили посреди комнаты: эта - как была */
    s_cl_pending = 0;
    s_cl_loads = g_savestate_loads;
    s_cl_mult = 1;
    s_cl_rearm = 1;
}
static void cl_visit(const uint8_t *r) {
    const int cur = sp_room_id(r), load = s_cl_loads != g_savestate_loads, from = s_cf_room & 0xFF;
    const int go = cl_follow_on() && !load && (s_cf_door || r[CH_SCREEN] == 6) && s_cf_room >= 0 && s_cf_room != cur &&
                   (s_cf_room >> 8) == (cur >> 8);                  /* дверь в другую комнату того же этапа */
    ClLead keep[10];
    memcpy(keep, s_cf_now, sizeof keep);
    s_cl_pending = 0;
    s_cl_loads = g_savestate_loads;
    s_cl_mult = 1 + (int)(ev(CH_ENEMY_COUNT) + .5f);
    if (s_cl_mult > 10) s_cl_mult = 10;              /* 02.11 ночь: до x10 - сколько влезет в свободные слоты 0..9 */
    s_cl_ready = 0;
    memset(s_cl_made, 0, sizeof s_cl_made); memset(s_cl_ok, 0, sizeof s_cl_ok); memset(s_cl_wait, 0, sizeof s_cl_wait);
    cf_reset();
    if (go) { memcpy(s_cf_go, keep, sizeof s_cf_go); s_cf_from = from; }
    s_cf_look = !load;
    s_cf_room = cur;
}
static void cl_tick(CPUState *cpu, uint8_t *r) {
    const int fl = cl_follow_on(), gh = s_gh_want && fl;
    if (s_cl_rearm) {
        s_cl_rearm = 0;
        s_cl_ready = 0;
        memset(s_cl_made, 0, sizeof s_cl_made); memset(s_cl_ok, 0, sizeof s_cl_ok); memset(s_cl_wait, 0, sizeof s_cl_wait);
        cf_reset();
        s_cf_room = sp_room_id(r);
    }
    if (s_cl_mult <= 1 && !gh) return;
    s_cf_clock++;
    if (fl) cf_watch(r);
    if (r[CH_SCREEN] != 3 || r[CH_MODE] != 1 || scripted(r) || rd16(r, CH_HP) <= 0 || flag_get(r, 1, 2) || flag_get(r, 1, 5)) {
        memset(s_cl_ok, 0, sizeof s_cl_ok);
        if (rd16(r, CH_HP) <= 0) for (int i = 0; i < 10; i++) s_cf_now[i].on = 0;   /* Регина погибла: за ней никто */
        else if (fl && s_cf_scene && s_cf_clock - s_cf_scene < 150 && r[CH_SCREEN] == 3 && (r[CH_MODE] == 1 || r[CH_MODE] == 4))
            cf_tick(cpu, r, gh);                             /* сцена входа вожака: стая и остальные гнавшиеся входят в ней же */
        return;
    }
    s_cf_door = 0;
    if (!s_cl_ready) {                                       /* комната пошла: слоты скрипта; копии из сейва - на счёт оригиналов */
        s_cl_ready = 1;
        s_cl_mask = cl_script_slots(r);
        int had = 0;
        for (uint32_t s = 0; s < 10u; s++) {
            const int of = cl_clone_of(r + CH_ACT + 608u * s);
            if ((r[CH_ACT + 608u * s + 48] & 1) && of >= 0) { had++; if (of < 10 && s_cl_made[of] < 255) s_cl_made[of]++; }
        }
        fprintf(stderr, "cheats: room %02X stage %d - dinosaurs x%d, the room script uses actor slots %03X, %d copies already here%c",
                r[CH_ROOM], r[CH_ROOM + 1u], s_cl_mult, s_cl_mask, had, 10);
        if (fl) cf_room_start(r, gh);
    }
    if (fl) {
        cf_snap(r);
        if (cf_tick(cpu, r, gh)) return;
    }
    if (s_cl_mult <= 1) return;
    int pick = -1;
    for (uint32_t s = 0; s < 10u; s++) {
        if (!cl_orig_ok(r, s)) { s_cl_ok[s] = 0; continue; }
        if (s_cl_ok[s] < 255) s_cl_ok[s]++;
        if (s_cl_wait[s]) { s_cl_wait[s]--; continue; }
        if (pick < 0 && s_cl_ok[s] >= 2 && s_cl_made[s] < s_cl_mult - 1) pick = (int)s;
    }
    if (pick < 0) return;
    const int cs = cl_free_slot(r);
    if (cs < 0) return;                                      /* свободных слотов нет: сколько влезло */
    const uint32_t a = CH_ACT + 608u * (uint32_t)pick;
    const int nb = dc_actor_model_bones(r, a);
    int x = 0, z = 0;
    static int nlog = 0;
    if (!cl_place(r, a, nb == 18, &x, &z)) {
        s_cl_wait[pick] = 30;
        if (++nlog <= 60) fprintf(stderr, "cheats: no room for a copy of slot %d yet%c", pick, 10);
        return;
    }
    if (!cl_make(cpu, r, pick, cs, x, z)) {
        s_cl_wait[pick] = 120;
        if (++nlog <= 60) fprintf(stderr, "cheats: the game did not make a copy of slot %d in slot %d%c", pick, cs, 10);
        return;
    }
    s_cl_made[pick]++;
    const uint32_t g = CH_ACT + 10u * 608u;
    const float dx = (float)(x - rd16(r, g + 32)), dz = (float)(z - rd16(r, g + 36));
    if (++nlog <= 60)
        fprintf(stderr, "cheats: copy %d/%d of slot %d (kind %02X, %d bones) -> slot %d at %d,%d,%d, %d mm from Regina, death flag %d%c",
                s_cl_made[pick], s_cl_mult - 1, pick, r[a + 39], nb, cs, x, rd16(r, a + 34), z, (int)sqrtf(dx * dx + dz * dz),
                CL_FLAG0 + cs, 10);
}
/* ----- шанс появления (02.11.2026) ----------------------------------------------------------------------------------------------
 * Договор: cheat.spawn 0-100 %, шаг 10 - «доля динозавров игры, которые появляются: 100 % - как в игре, 0 % - ни одного; сцены по
 * сценарию остаются»; NEXT_ROOM - при входе в комнату, один бросок на запись за визит. Процент берётся на первой команде динозавров
 * после входа в комнату (func_80047BDC) или загрузки сейва; включение посреди комнаты действует со следующей.
 *  - Состав этапа (10 записей по 24 байта, G+0x9EEC): бросок на каждую живую запись. Не прошедшая получает на этот визит бит 0
 *    «уже поставлен» (+3) перед командами 0x59 (ставит динозавра комнаты) и 0x5B (идёт за Региной): выбор игры (func_80059740) её
 *    пропускает. Бит снимает сама игра на входе в следующую комнату; скрипты бит 0 не читают (2B 06 00 00 FD снимает только бит
 *    1), запись назад при уходе (func_80059854) идёт от существ (+0x198), а не от бита. 0x5B с флагами (вход по сценарию: ST100
 *    s06, ST108 s13, ST112 s20) не держится: записи его комнаты возвращаются.
 *  - 0x5C «есть ли динозавры в комнате N» (музыка, ворота сцен ST100, ST303, ST10D) считает живые записи комнаты: если все они
 *    удержаны и существом не стоят, на время команды номер комнаты + 0x80 - игра видит пустую комнату, как после победы над ними.
 *  - Команда 0x20 (динозавров ставит сам скрипт): не прошедший бросок не ставится, как убитый раньше - на время команды её флаг
 *    смерти 149 (банк 4) и бит поднят, игра (func_80056F0C) такую запись пропускает целиком. Как в игре остаются: люди,
 *    тиранозавр, существа сцен (ИИ бит 0x80), записи, чей флаг смерти скрипт проверяет (0x26 / 0x18 банков 4, 5), слоты, которые
 *    упоминает подпрограмма с ожиданием (0x18 или 0x26 банка 3), записи подпрограммы, снимающей управление (25 01 02 v), и
 *    созданные, пока управление снято или идёт сцена (бит 0x04 0xB8F30). Диск v1.1: 20 таких записей на бросок, 16 - как в игре.
 *  - Временные правки (флаг 149, байт команды) возвращаются на ближайшем входе в функцию со стеком не ниже, чем у вызова команды
 *    (команда закончилась), и на входе ожидания кадра - до быстрого сохранения; пока правка стоит, debug_server.c зовёт
 *    dc_cheats_entry на каждом входе (g_dc_cheat_hooks = 2).
 * ГСЧ свой (xorshift), зерно игры не трогается. Откат - DC_CHEAT_SPAWN=0. */
#define SP_FLAG     149                         /* флаг смерти команды 0x20 на время её исполнения (банк 4; копии - с 150) */

typedef struct { uint32_t start; unsigned refs; uint8_t lock, wait; } SpSub;
static int s_sp_pct = 100;                      /* процент этого визита (100 - как в игре) */
static int s_sp_pending = 0, s_sp_loads = -1, s_sp_room = -1;
static unsigned s_sp_veto = 0;                  /* записи состава, которые в этот визит не появляются */
static unsigned s_sp_set = 0;                   /* из них - бит 0 «уже поставлен» поставили мы */
static uint32_t s_sp_rng = 1;
static uint32_t s_sp_key[64];                   /* броски команд 0x20 этого визита: флаг смерти и слот (без флага - адрес) */
static uint8_t s_sp_ok[64];
static int s_sp_nkeys = 0, s_sp_nlog = 0;
static SpSub s_sp_sub[512];                     /* подпрограммы скрипта: начало, слоты существ, снимает управление, ждёт */
static int s_sp_nsub = 0;
static uint8_t s_sp_tested[32];                 /* биты банков 4 / 5, которые проверяет скрипт */
static unsigned s_sp_scene = 0;                 /* слоты существ, которые упоминают подпрограммы с ожиданием */
static unsigned s_sp_said5c = 0;
#define SP_RS_MAX   8
static uint32_t s_rs_a[SP_RS_MAX], s_rs_sp = 0; /* временные правки RAM: адрес, маска, прежние биты */
static uint8_t s_rs_m[SP_RS_MAX], s_rs_v[SP_RS_MAX];
static int s_rs_loads = 0;

static uint32_t sp_rand(void) {
    uint32_t x = s_sp_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    s_sp_rng = x ? x : 0x2545F491u;
    return s_sp_rng;
}
static int sp_room_id(const uint8_t *r) { return (r[CH_ROOM + 1u] << 8) | r[CH_ROOM]; }
static int sp_has_actor(const uint8_t *r, int i) {          /* запись состава i стоит в комнате существом (+0x198 = i) */
    for (uint32_t s = 0; s < 10u; s++) {
        const uint32_t a = CH_ACT + 608u * s;
        if ((r[a + 48] & 1) && r[a + 0x198] == (uint8_t)i) return 1;
    }
    return 0;
}
static void sp_arm(void) {                                   /* включили посреди комнаты: эта - как была */
    const uint8_t *r = memory_get_ram_ptr();
    s_sp_pending = 0;
    s_sp_loads = g_savestate_loads;
    s_sp_room = r ? sp_room_id(r) : -1;
    s_sp_pct = 100;
}
static uint8_t *rs_byte(uint8_t *r, uint32_t a) {               /* 0x1F8000xx - байт scratchpad (кнопки), иначе RAM */
    return (a & 0xFFFFFC00u) == 0x1F800000u ? memory_get_scratchpad_ptr() + (a & 0x3FFu) : r + a;
}
static void sp_patch(CPUState *cpu, uint8_t *r, uint32_t a, uint8_t m, uint8_t v) {     /* до конца команды */
    if (s_rs_n >= SP_RS_MAX) return;
    if (!s_rs_n) { s_rs_sp = cpu->gpr[29] & 0x1FFFFFFFu; s_rs_loads = g_savestate_loads; }
    uint8_t *p = rs_byte(r, a);
    s_rs_a[s_rs_n] = a; s_rs_m[s_rs_n] = m; s_rs_v[s_rs_n] = (uint8_t)(*p & m);
    s_rs_n++;
    *p = (uint8_t)((*p & ~m) | (v & m));
    g_dc_cheat_hooks = 2;
}
/* команда закончилась (вход со стеком не ниже, чем у её вызова) или кадр отдан: правки - назад; после загрузки сейва - забыть */
static void sp_restore_check(CPUState *cpu, uint32_t fn) {
    if (s_rs_loads == g_savestate_loads && fn != 0x8008786Cu && (cpu->gpr[29] & 0x1FFFFFFFu) < s_rs_sp) return;
    uint8_t *r = memory_get_ram_ptr();
    if (r && s_rs_loads == g_savestate_loads)
        for (int i = s_rs_n - 1; i >= 0; i--) { uint8_t *p = rs_byte(r, s_rs_a[i]); *p = (uint8_t)((*p & ~s_rs_m[i]) | s_rs_v[i]); }
    s_rs_n = 0;
    g_dc_cheat_hooks = s_hooks_want;
}

static void sp_scan_cb(const uint8_t *r, uint32_t sub, uint32_t start, uint32_t p, void *u) {
    const uint8_t *b = r + p;
    (void)u;
    if (sub >= 512u) return;
    SpSub *s = &s_sp_sub[sub];
    s->start = start;
    if ((int)sub >= s_sp_nsub) s_sp_nsub = (int)sub + 1;
    if (b[0] == 0x18 || (b[0] == 0x26 && b[1] == 3)) s->wait = 1;
    if ((b[0] == 0x18 || b[0] == 0x26) && (b[1] == 4 || b[1] == 5)) s_sp_tested[b[2] >> 3] |= (uint8_t)(1u << (b[2] & 7));
    if (b[0] == 0x25 && b[1] == 1 && b[2] == 2 && b[3]) s->lock = 1;
    if ((b[0] == 0x22 || b[0] == 0x2F || b[0] == 0x48) && b[1] == 2 && b[2] < 10) s->refs |= 1u << b[2];
}
static void sp_scan(const uint8_t *r) {
    memset(s_sp_sub, 0, sizeof s_sp_sub);
    memset(s_sp_tested, 0, sizeof s_sp_tested);
    s_sp_nsub = 0;
    s_sp_scene = 0;
    if (!script_walk(r, sp_scan_cb, NULL)) { s_sp_scene = 0x3FFu; return; }  /* скрипт не читается: 0x20 - как в игре */
    for (int i = 0; i < s_sp_nsub; i++)
        if (s_sp_sub[i].wait) s_sp_scene |= s_sp_sub[i].refs;
}
static int sp_sub_locks(uint32_t c) {           /* подпрограмма команды c (ближайшее начало не дальше c) снимает управление */
    uint32_t best = 0;
    int lock = 0;
    for (int i = 0; i < s_sp_nsub; i++) {
        const uint32_t st = s_sp_sub[i].start;
        if (!st || st > c || st < best) continue;
        if (st > best) { best = st; lock = 0; }
        lock |= s_sp_sub[i].lock;
    }
    return lock;
}

static void sp_visit(uint8_t *r) {
    s_sp_pending = 0;
    s_sp_loads = g_savestate_loads;
    s_sp_room = sp_room_id(r);
    s_sp_veto = s_sp_set = 0;
    s_sp_nkeys = 0;
    s_sp_nlog = 0;
    s_sp_said5c = 0;
    s_sp_pct = (int)(ev(CH_SPAWN) + .5f);
    if (s_sp_pct < 0) s_sp_pct = 0;
    if (s_sp_pct >= 100) { s_sp_pct = 100; return; }
    s_sp_rng = ((uint32_t)SDL_GetTicks() * 2654435761u) ^ ((uint32_t)s_sp_room * 40503u) ^ 0x9E3779B9u;
    sp_rand();
    unsigned alive = 0;
    for (int i = 0; i < 10; i++) {
        const uint32_t e = CH_ROSTER + 24u * (uint32_t)i;
        if (flag_get(r, 4, r[e + 2])) continue;
        alive |= 1u << i;
        if ((int)(sp_rand() % 100u) >= s_sp_pct) s_sp_veto |= 1u << i;
        /* сейв посреди визита: удержанные до него (бит 0 «уже поставлен», а существа нет) удержаны и сейчас */
        if ((r[e + 3] & 1) && !sp_has_actor(r, i)) { s_sp_veto |= 1u << i; s_sp_set |= 1u << i; }
    }
    sp_scan(r);
    fprintf(stderr, "cheats: room %02X stage %d - appearance chance %d%%, roster dinosaurs held back %03X of alive %03X, "
            "0x20 kept for slots %03X used by waiting subs%c", r[CH_ROOM], r[CH_ROOM + 1u], s_sp_pct, s_sp_veto, alive, s_sp_scene, 10);
}
/* 0x20: слот, вид, вариант, флаг смерти (+4, 0 - без проверки), ИИ (+5), ... */
static void sp_actor(CPUState *cpu, uint8_t *r) {
    const uint32_t t = ram_at(cpu->gpr[4], 92u);
    const uint32_t c = t ? ram_at(u32p(r + t + 88u), 24u) : 0u;
    if (!c || r[c] != 0x20u) return;
    const int slot = r[c + 1], kind = r[c + 2], df = r[c + 4], ai = r[c + 5];
    if (slot >= 10 || (kind != 2 && kind != 5 && kind != 7 && kind != 8)) return;     /* люди, тиранозавр - как в игре */
    if (df && flag_get(r, 4, df)) return;                                              /* убит раньше: игра и так не ставит */
    const char *why = NULL;
    if (ai & 0x80) why = "a scene creature";
    else if (df && ((s_sp_tested[df >> 3] >> (df & 7)) & 1)) why = "the script tests its death flag";
    else if ((s_sp_scene >> slot) & 1u) why = "a waiting sub uses its slot";
    else if (sp_sub_locks(c)) why = "its sub takes the controls";
    else if (dc_scene_bit(r) || flag_get(r, 1, 2)) why = "a scene is on";
    if (why) {
        if (s_sp_nlog++ < 24) fprintf(stderr, "cheats: spawn - actor slot %d (kind %02X) stays: %s%c", slot, kind, why, 10);
        return;
    }
    const uint32_t key = df ? (0x10000u | ((uint32_t)df << 8) | (uint32_t)slot) : (0x80000000u | c);
    int k = 0, ok;
    while (k < s_sp_nkeys && s_sp_key[k] != key) k++;
    if (k < s_sp_nkeys) ok = s_sp_ok[k];
    else {
        ok = (int)(sp_rand() % 100u) < s_sp_pct;
        if (s_sp_nkeys < 64) { s_sp_key[s_sp_nkeys] = key; s_sp_ok[s_sp_nkeys] = (uint8_t)ok; s_sp_nkeys++; }
    }
    uint8_t *fb = flag_byte(r, 4, SP_FLAG);
    if (!ok && fb && s_rs_n + 2 <= SP_RS_MAX) {
        sp_patch(cpu, r, c + 4u, 0xFFu, (uint8_t)SP_FLAG);
        sp_patch(cpu, r, (uint32_t)(fb - r), (uint8_t)(1u << (SP_FLAG & 7)), 0xFFu);
    } else ok = 1;
    if (s_sp_nlog++ < 24)
        fprintf(stderr, "cheats: spawn - actor slot %d (kind %02X, death flag %d) %s%c", slot, kind, df, ok ? "placed" : "not placed", 10);
}
/* 0x59 (комната места - +16) и 0x5B (комната, откуда идёт, - +20; флаги - +25) */
static void sp_roster(CPUState *cpu, uint8_t *r, int follow) {
    const uint32_t t = ram_at(cpu->gpr[4], 92u);
    const uint32_t c = t ? ram_at(u32p(r + t + 88u), follow ? 44u : 20u) : 0u;
    if (!c || r[c] != (follow ? 0x5Bu : 0x59u)) return;
    const int room = r[c + (follow ? 20u : 16u)], pull = follow && r[c + 25];
    for (int i = 0; i < 10; i++) {
        const unsigned bit = 1u << i;
        const uint32_t e = CH_ROSTER + 24u * (uint32_t)i;
        if (r[e + 1] != room || !(s_sp_veto & bit)) continue;
        if (pull) {                                          /* вход по сценарию: держать нельзя */
            s_sp_veto &= ~bit;
            if (s_sp_set & bit) { r[e + 3] &= (uint8_t)~1u; s_sp_set &= ~bit; }
            if (s_sp_nlog++ < 24)
                fprintf(stderr, "cheats: spawn - roster dinosaur %d of room %02X is back for a scripted entrance (0x5B flags %d)%c",
                        i, room, r[c + 25], 10);
            continue;
        }
        if ((r[e + 3] & 1) || flag_get(r, 4, r[e + 2])) continue;
        r[e + 3] |= 1u;
        s_sp_set |= bit;
        if (s_sp_nlog++ < 24)
            fprintf(stderr, "cheats: spawn - roster dinosaur %d of room %02X held back (command %02X, actor slot %d)%c",
                    i, room, r[c], r[c + 1], 10);
    }
}
/* 0x5C: номер комнаты - +1 */
static void sp_count(CPUState *cpu, uint8_t *r) {
    const uint32_t t = ram_at(cpu->gpr[4], 92u);
    const uint32_t c = t ? ram_at(u32p(r + t + 88u), 4u) : 0u;
    if (!c || r[c] != 0x5Cu) return;
    const int room = r[c + 1];
    int live = 0, held = 0;
    for (int i = 0; i < 10; i++) {
        const uint32_t e = CH_ROSTER + 24u * (uint32_t)i;
        if (r[e + 1] != room || flag_get(r, 4, r[e + 2])) continue;
        if (((s_sp_veto >> i) & 1u) && !sp_has_actor(r, i)) held++;
        else live++;
    }
    if (!held || live || s_rs_n >= SP_RS_MAX) return;
    sp_patch(cpu, r, c + 1u, 0x80u, 0x80u);
    if (!((s_sp_said5c >> (room & 31)) & 1u)) {
        s_sp_said5c |= 1u << (room & 31);
        fprintf(stderr, "cheats: spawn - 0x5C asks about room %02X: its %d dinosaur(s) are held back, the game sees none%c", room, held, 10);
    }
}

/* «Идут за дверь» - 0x5B без флагов (с флагами +25 - вход по сценарию, он как в игре). Игра пробует один раз, когда камера сменила
 * ракурс зоной (флаг 21 банка 2) и ракурс (G+0x11C) - ракурс двери этой команды (+26); флаг снимается сразу. Попытка удаётся, если
 * слот +1 свободен, бросок rand(256) < +21 + 1, динозавров состава в комнате меньше предела её таблицы, а запись комнаты +20 жива,
 * не поставлена, без «не идёт» (+3 бит 1), не спит (+0x10 = 0) и при выходе Регины была от неё не дальше +22 (u16; запись +0x16 -
 * расстояние, его пишет func_80059854). Never - на время команды комната +20 = 0xFF: записи не найдётся; Always - бросок 255 и
 * предел 0xFFFF. Шаги входа (+34 не 0) +20..+23 уже не читают. */
static int s_fo_room = -1, s_fo_nlog = 0;
static void fo_follow(CPUState *cpu, uint8_t *r) {
    const uint32_t t = ram_at(cpu->gpr[4], 92u);
    const uint32_t c = t ? ram_at(u32p(r + t + 88u), 44u) : 0u;
    if (!c || r[c] != 0x5Bu || r[c + 25] || u16p(r + c + 34)) return;                     /* по сценарию или вход уже идёт */
    if ((r[CH_G + 0x1B5Au] & 0x80u) || !flag_get(r, 2, 21) || r[c + 26] != r[CH_G + 0x11Cu]) return;   /* попытки нет */
    const int kind = r[c + 2], mode = (int)(ev(CH_FOLLOW) + .5f);
    if ((kind != 2 && kind != 5 && kind != 7 && kind != 8) || s_rs_n + 3 > SP_RS_MAX) return;
    const int from = r[c + 20], chance = r[c + 21], dist = u16p(r + c + 22);
    if (mode != 1 && s_gh_n) {                               /* вожаки уже вошли сами («стаей за дверь» выше): игра их не дублирует */
        sp_patch(cpu, r, c + 20u, 0xFFu, 0xFFu);
        if (s_fo_room != sp_room_id(r)) { s_fo_room = sp_room_id(r); s_fo_nlog = 0; }
        if (s_fo_nlog++ < 16)
            fprintf(stderr, "cheats: follow - the dinosaurs of room %02X already came in by themselves, the game's 0x5B from room %02X is "
                    "held%c", s_gh_from, from, 10);
        return;
    }
    if (mode == 1) sp_patch(cpu, r, c + 20u, 0xFFu, 0xFFu);
    else {
        sp_patch(cpu, r, c + 21u, 0xFFu, 0xFFu);
        sp_patch(cpu, r, c + 22u, 0xFFu, 0xFFu);
        sp_patch(cpu, r, c + 23u, 0xFFu, 0xFFu);
    }
    if (s_fo_room != sp_room_id(r)) { s_fo_room = sp_room_id(r); s_fo_nlog = 0; }
    if (s_fo_nlog++ < 16)
        fprintf(stderr, "cheats: follow %s - room %02X, shot %d: a dinosaur of room %02X into actor slot %d (game: chance %d of 256, "
                "distance up to %d)%c", mode == 1 ? "never" : "always", r[CH_ROOM], r[c + 26], from, r[c + 1], chance + 1, dist, 10);
}

/* «Случайные предметы» - команда 0x28 зоны предмета (тип +2 = 4). Зона - сами байты команды: обработчик func_800573F0 кладёт
 * указатель +4 в G[0x1E8 + 4 i], подбор (func_8001B354) читает вид +28 и число +30 (u16) оттуда же. Меняются только предметы в
 * общем ящике (модель +36 = 0x80180000 - по виду не понять, что внутри): патроны пистолета, дробовика и гранатомёта и лечебные.
 * Дротики, штекеры, ключевые, предметы с моделью комнаты или без модели и случайные ящики самой игры (вид 0xFF: бросок по таблице
 * этапа G[0xAC] - 12 видов с порогами по числу продолжений G+0x9AAA, итог в G+0xA090 + флаг - 189) - как в игре. Новый вид -
 * из набора ниже по броску от зерна сеанса, этапа и флага взятия (+32): тот же предмет при каждом входе и после загрузки; число -
 * как у игры для этого вида (func_80047804). Байты команды живут до выхода из комнаты (скрипт грузится заново); включение посреди
 * комнаты действует со следующей. */
static const uint8_t s_ri_pool[][2] = {
    { 0x10, 5 }, { 0x11, 5 }, { 0x16, 17 }, { 0x17, 15 }, { 0x18, 3 }, { 0x19, 3 },   /* SG, Slag, 9mm, 40S&W, Grenade, Heat */
    { 0x1B, 1 }, { 0x1C, 1 }, { 0x1D, 1 }, { 0x1E, 1 }, { 0x1F, 1 },                 /* Hemostat, Med. Pak S / M / L, Resuscitation */
    { 0x20, 1 }, { 0x21, 1 }, { 0x22, 1 }, { 0x23, 1 },                               /* An. Aid, Recovery Aid, Intensifier, Multiplier */
};
#define RI_N        ((int)(sizeof s_ri_pool / sizeof s_ri_pool[0]))
static uint32_t s_ri_seed = 0;
static int s_ri_room = -1, s_ri_loads = -1, s_ri_skip = 0, s_ri_nlog = 0;
static void ri_arm(void) {                                   /* включили посреди комнаты: эта - как была */
    const uint8_t *r = memory_get_ram_ptr();
    s_ri_room = r ? sp_room_id(r) : -1;
    s_ri_loads = g_savestate_loads;
    s_ri_skip = 1;
}
static void ri_zone(CPUState *cpu, uint8_t *r) {
    const uint32_t t = ram_at(cpu->gpr[4], 92u);
    const uint32_t c = t ? ram_at(u32p(r + t + 88u), 44u) : 0u;
    if (!c || r[c] != 0x28u || r[c + 2] != 4u || u32p(r + c + 36) != 0x80180000u) return;
    if (s_ri_room != sp_room_id(r) || s_ri_loads != g_savestate_loads) {
        s_ri_room = sp_room_id(r); s_ri_loads = g_savestate_loads; s_ri_skip = 0; s_ri_nlog = 0;
    }
    if (s_ri_skip) return;
    const int id = u16p(r + c + 28), cnt = u16p(r + c + 30), flag = u16p(r + c + 32);
    int i = 0;
    while (i < RI_N && s_ri_pool[i][0] != id) i++;
    if (i == RI_N) return;
    if (!s_ri_seed) s_ri_seed = ((uint32_t)SDL_GetTicks() * 2654435761u) ^ 0x6A09E667u;
    uint32_t h = s_ri_seed ^ ((uint32_t)r[CH_ROOM + 1u] << 16) ^ ((uint32_t)flag * 0x9E3779B1u);
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    const int j = (int)(h % (uint32_t)RI_N);
    if (id == s_ri_pool[j][0] && cnt == s_ri_pool[j][1]) return;
    wr16(r, c + 28, s_ri_pool[j][0]);
    wr16(r, c + 30, s_ri_pool[j][1]);
    if (s_ri_nlog++ < 24)
        fprintf(stderr, "cheats: random items - room %02X, flag %d: item %02X x%d -> %02X x%d%c", r[CH_ROOM], flag, id, cnt,
                s_ri_pool[j][0], s_ri_pool[j][1], 10);
}

/* «Предметы не тратятся» - аптечки, гемостатики, реанимации (добавки только смешивают; смешивание тратит как в игре, штекеры -
 * free_boxes). «Использовать» в инвентаре: обработчик вида (таблица 0x800A5FA4 по байту 0 записи 0x800A576C + 12 id; у лечебных
 * 1 = func_8006BCD4) при успехе - func_8006BB1C (единственный вызов, из 0x8006B870) даёт ячейку сумки выбранной строки, и
 * 0x8006B884 вычитает 1 (на 0 - сжатие сумки). На входе func_8006BB1C той же ячейке заранее +1 - игра вычитает обратно, до 0 не
 * доходит. Реанимация тратится гибелью: при флаге «есть реанимация» (G+0x922E) код 0x8004874C вычитает 1 у первой 0x1F с числом
 * в сумке (G+0x9EAC) и в снимке G+0x9678 (с ним продолжение возвращает сумку) - на входе func_800614EC из 0x80048734 им же +1.
 * Предел обоих списков - G+0x9ADE ячеек. */
static int ii_cap(const uint8_t *r) { const int n = r[CH_G + 0x9ADEu]; return (n > 0 && n <= 32) ? n : 0; }
static void ii_use(CPUState *cpu, uint8_t *r) {
    if (cpu->gpr[31] != 0x8006B878u) return;
    const uint32_t inv = ram_at(cpu->gpr[5], 0x50u);
    const int cap = ii_cap(r);
    if (!inv || !cap) return;
    const uint32_t end = CH_G + 0x9EACu + 4u * (uint32_t)cap;
    uint32_t a = CH_G + 0x9EACu;
    int v = (int)(int8_t)r[inv + 0x4Du] * 5;    /* как func_8006BB1C: страница x 5 непустых, потом строка */
    if (v < 0) return;
    while (v) { if (a >= end) return; if (r[a + 1]) v--; a += 4u; }
    int row = r[inv + 0x4Eu];
    if (row) {
        a += 4u;
        do { if (a >= end) return; if (r[a + 1]) row--; a += 4u; } while (row);
        a -= 4u;
    }
    if (a >= end) return;
    const int id = r[a], n = r[a + 1];
    if (id < 0x1B || id > 0x23 || !n || n >= 255) return;
    r[a + 1] = (uint8_t)(n + 1);
    static int nlog = 0;
    if (nlog++ < 40) fprintf(stderr, "cheats: items not used up - item %02X used, %d left%c", id, n, 10);
}
static void ii_revive(CPUState *cpu, uint8_t *r) {
    if (cpu->gpr[31] != 0x80048734u || !r[CH_G + 0x922Eu]) return;
    const int cap = ii_cap(r);
    for (int l = 0; l < 2; l++) {
        const uint32_t b0 = CH_G + (l ? 0x9678u : 0x9EACu);
        for (int i = 0; i < cap; i++) {
            const uint32_t a = b0 + 4u * (uint32_t)i;
            if (r[a] != 0x1Fu || !r[a + 1]) continue;
            if (r[a + 1] < 255) r[a + 1]++;
            break;
        }
    }
    fprintf(stderr, "cheats: items not used up - the resuscitation stays%c", 10);
}

/* «Патронов с находки» (02.11; договор: «сколько патронов даёт находка, и первое содержимое ящиков (не то, что положил сам, и не
 * смешивание)... не больше предела переноски; первое содержимое ящика - один раз»). Множитель - общий ползунок × вид: пистолет -
 * 0x16 9mm и 0x17 40S&W, дробовик - 0x10 SG и 0x11 Slag, гранатомёт - 0x18 Grenade и 0x19 Heat (0x1A Inf. Grenades - нет),
 * дротики - 0x12..0x15. Итог округляется, не меньше 1 (0 % - один патрон: пустую находку игра не берёт) и не больше 255;
 * inf_ammo главнее. */
static float pk_k(int id) {
    int kind;
    if (id == 0x16 || id == 0x17) kind = CH_PICKUP_HG;
    else if (id == 0x10 || id == 0x11) kind = CH_PICKUP_SG;
    else if (id == 0x18 || id == 0x19) kind = CH_PICKUP_GL;
    else if (id >= 0x12 && id <= 0x15) kind = CH_PICKUP_DART;
    else return 1.f;
    if (!pk_env_on() || inf_ammo_of(id)) return 1.f;
    return ev(CH_PICKUP) / 100.f * ev(kind) / 100.f;
}
static int pk_scale(int n, float k) {
    if (k > .9999f && k < 1.0001f) return n;
    const int m = (int)((float)n * k + .5f);
    return m < 1 ? 1 : m > 255 ? 255 : m;
}
static int pk_max(const uint8_t *r, int id) { return r[0xA576Cu + 12u * (uint32_t)id + 1u]; }   /* предел стопки: байт +1 записи вида */
static int pk_flags(const uint8_t *r, int id) {  /* как func_8006FD00: 0x12..0x1F - таблица переходов 0x80019600 ("jr ra; li v0, N"), иначе 1 */
    if ((unsigned)(id - 0x12) >= 14u) return 1;
    const uint32_t t = ram_at(u32p(r + (0x80019600u & 0x1FFFFFu) + 4u * (uint32_t)(id - 0x12)), 8u);   /* 12.12: полный адрес - карта кода */
    const uint32_t w = t ? u32p(r + t + 4u) : 0u;
    return (w >> 16) == 0x2402u ? (int)(w & 0xFFu) : 1;
}

/* Находка: func_8001B4C0 (зона в a0; вид - 0x800B11BE, число - байт +26 зоны) делает пробный проход func_80068080 по копии сумки
 * и берёт находку, только если влезла вся (иначе «больше не унести»). На её входе число зоны = исходное × множитель; больше
 * исходного - не больше, чем влезет (стопки того же вида и флагов до предела, ячейки с числом 0 - по пределу: как func_80068080),
 * а если не влезает и исходное - как в игре. Исходное каждой зоны помнится до выхода из комнаты и загрузки: отказ и новая попытка
 * не умножают ещё раз, ползунок назад - число возвращается; случайные находки игры (вид 0xFF) пишут число заново сами. */
#define PK_N 16
static struct { uint32_t z; uint8_t id, orig, made; } s_pk[PK_N];
static int s_pk_room = -1, s_pk_loads = -1, s_pk_nlog = 0;
static int pk_fit(const uint8_t *r, int id) {
    const int cap = ii_cap(r), mx = pk_max(r, id), fl = pk_flags(r, id);
    int fit = 0;
    for (int i = 0; i < cap; i++) {
        const uint8_t *e = r + CH_G + 0x9EACu + 4u * (uint32_t)i;
        if (!e[1]) fit += mx;
        else if (e[0] == id && e[2] == fl && e[1] < mx) fit += mx - e[1];
    }
    return fit;
}
static void pk_pick(CPUState *cpu, uint8_t *r) {
    const uint32_t z = ram_at(cpu->gpr[4], 28u);
    if (!z) return;
    if (s_pk_room != sp_room_id(r) || s_pk_loads != g_savestate_loads) {
        s_pk_room = sp_room_id(r); s_pk_loads = g_savestate_loads; s_pk_n = 0; s_pk_nlog = 0;
    }
    const int id = r[0xB11BEu], now = r[z + 26u];
    if (id < 0x10 || id > 0x19 || !now) return;
    int i = 0;
    while (i < s_pk_n && s_pk[i].z != z) i++;
    const int orig = (i < s_pk_n && s_pk[i].id == id && s_pk[i].made == now) ? s_pk[i].orig : now;
    int want = pk_scale(orig, pk_k(id)), fit = -1;
    if (want > orig) {
        fit = pk_fit(r, id);
        want = fit < orig ? orig : want < fit ? want : fit;
    }
    if (i == s_pk_n) {
        if (want == now || s_pk_n == PK_N) return;      /* как в игре - помнить нечего; некуда запомнить - не трогать */
        s_pk_n++;
    }
    s_pk[i].z = z; s_pk[i].id = (uint8_t)id; s_pk[i].orig = (uint8_t)orig; s_pk[i].made = (uint8_t)want;
    if (want == now) return;
    wr16(r, z + 26u, want);
    if (s_pk_nlog++ < 24)
        fprintf(stderr, "cheats: ammo per pickup - room %02X, item %02X x%d -> x%d (bag fits %d)%c", r[CH_ROOM], id, orig, want, fit, 10);
}

/* Аварийные ящики: 17 записей по 44 байта с G+0x9BC0 ({0, ячеек, 0, 0} и 10 ячеек {предмет, число, флаги, 0}; снимок для
 * продолжения - G+0x938C). Новая игра заполняет их из таблицы уровня (func_8006FD5C: уровень по G+0xA2D2 - меньше 2 - 0, 2 - 1,
 * больше - 2; u32 [0x800A86F4 + 4 уровень] -> на запись n и n пар {предмет, число}). Запись, которая совпадает со своей строкой
 * (ящик не трогали), получает патроны × множитель: стопка - до предела вида, остаток - в пустые ячейки той же записи (не влез -
 * пропал); после этого со строкой она не совпадает и второй раз не умножится. Раз в кадр в мире при закрытом меню (меню листает
 * значения и применяет сразу); снимок не трогается: продолжение вернёт исходное, и оно умножится снова так же. */
static void pk_boxes(uint8_t *r) {
    const int v = r[CH_G + 0xA2D2u], lvl = v < 2 ? 0 : v == 2 ? 1 : 2;
    const uint32_t t = ram_at(u32p(r + 0xA86F4u + 4u * (uint32_t)lvl), 17u * 21u);
    if (!t) return;
    uint32_t s = t;
    for (uint32_t b = 0; b < 17u; b++) {
        const int n = r[s];
        if (n > 10) return;                                     /* не таблица */
        const uint8_t *src = r + s + 1u;
        s += 1u + 2u * (uint32_t)n;
        uint8_t *e = r + CH_G + 0x9BC0u + 44u * b + 4u;
        const int lim = (e[-3] >= 1 && e[-3] <= 10) ? e[-3] : 10;   /* в таблице игры у записи все 10 ячеек, пустые - {0, 0} */
        int same = 1, k;
        for (k = 0; k < 10 && same; k++) same = k < n ? (e[4 * k] == src[2 * k] && e[4 * k + 1] == src[2 * k + 1]) : !e[4 * k];
        if (!same) continue;
        char was[96], got[96];
        int wl = 0, gl = 0, free_k = 0, changed = 0;
        unsigned had = 0;                                           /* умножаются только стопки, что были до умножения */
        for (k = 0; k < 10; k++) if (e[4 * k] && e[4 * k + 1]) had |= 1u << k;
        for (k = 0; k < 10 && wl < 80; k++)
            if (had >> k & 1u) wl += snprintf(was + wl, sizeof was - (size_t)wl, " %02X:%d", e[4 * k], e[4 * k + 1]);
        for (k = 0; k < 10; k++) {
            if (!(had >> k & 1u)) continue;
            const int id = e[4 * k], cnt = e[4 * k + 1], mx = pk_max(r, id);
            const int want = pk_scale(cnt, pk_k(id));
            if (want == cnt || mx <= 0) continue;
            const int cap1 = cnt > mx ? cnt : mx;                    /* больше предела бывает только в самой таблице */
            int put = want < cap1 ? want : cap1, rest = want - put;
            e[4 * k + 1] = (uint8_t)put;
            while (rest > 0) {                                      /* остаток - в пустые ячейки записи */
                while (free_k < lim && (e[4 * free_k] || e[4 * free_k + 1])) free_k++;
                if (free_k >= lim) break;
                uint8_t *f = e + 4 * free_k;
                const int m = rest < mx ? rest : mx;
                f[0] = (uint8_t)id; f[1] = (uint8_t)m; f[2] = e[4 * k + 2]; f[3] = 0;
                rest -= m;
            }
            changed = 1;
        }
        if (!changed) continue;
        for (k = 0; k < 10 && gl < 80; k++)
            if (e[4 * k]) gl += snprintf(got + gl, sizeof got - (size_t)gl, " %02X:%d", e[4 * k], e[4 * k + 1]);
        static int nlog = 0;
        if (nlog++ < 40) fprintf(stderr, "cheats: ammo per pickup - emergency box %u, first contents%s ->%s%c", b, was, got, 10);
    }
}

/* «Ящики без штекеров» (02.11; договор: «аварийные ящики открываются без штекера, штекеры не тратятся»). Аварийный ящик - зона
 * типа 8 (обработчик func_8001B930, таблица типов 0x80098E4C): +24 - номер ящика 0..16 (запись G+0x9BC0 + 44 номер), +25 - цвет
 * (на диске у всех 17 - 1..3; 0 - ящик без замка). Ящик на замке открывается, если стоит флаг банка 9, бит 47 + номер (его ставит
 * штекер), иначе func_8001BAA8(1) - вопрос про штекер. Чит: на входе func_8001B930 байт +25 = 0 до конца вызова (sp_patch) - игра
 * открывает ящик сама (G+46 = номер, G+57 = 5); флаг не ставится (он идёт в сейв), штекер не тратится: выключил - ящики снова на
 * замке, открытые штекером остаются открытыми. */
static void fb_open(CPUState *cpu, uint8_t *r) {
    const uint32_t z = ram_at(cpu->gpr[4], 28u);
    if (!z) return;
    const int box = r[z + 24u], color = r[z + 25u];
    if (!color || box > 16 || flag_get(r, 9, 47 + box)) return;   /* без замка или уже открыт штекером - как в игре */
    sp_patch(cpu, r, z + 25u, 0xFFu, 0u);
    static int nlog = 0;
    if (nlog++ < 24) fprintf(stderr, "cheats: boxes without plugs - room %02X, box %d (color %d) opens without a plug%c", r[CH_ROOM],
                             box, color, 10);
}

/* «Костюм» (02.11; договор: «костюмы самой игры (обычно после прохождения)», со следующей комнаты). Костюм - байт G+0xA2D3
 * (0xC1B23): 0 Normal, 1 Army, 2 Battle, 3 Ancient; пишут его экран выбора костюма и сейв (системные данные копирует
 * 0x800479F8). Модель грузит одним файлом CORE0x только экран выбора: func_800554F4(10 + костюм) - список загрузок 0x8009E2EC
 * {u16 файл}, таблица файлов 0x80099310 {lba, размер}; в файле - текстура (видеопамять 896,0), палитра и блоки 0x8017D000,
 * 0x8017E000, 0x8017F000 и модель 0x80180000 (0x1F554 байт у всех; игра её не меняет: в сейвах RAM равна файлу байт в байт,
 * костюмы расходятся с +0x670). Дверь модель не грузит; инициализация Регины в каждой комнате (func_8004D294, режим 0) ставит
 * модель из 0x8018066C и набор движений по оружию (func_8004FEE8: у Ancient свой, +4). Байт костюма в игре читают ещё только
 * func_8004FEE8 и func_8002A178 (картинки предметов: у Ancient - файл 0x8D).
 * Чит: на входе func_8004D294, если в RAM не тот костюм, сам читает файл CORE0x с диска (cdrom_image_read_sector, файлы модов
 * тоже) и раскладывает его, как обработчики загрузчика игры (таблица 0x8009AB00): вид 7 (LZSS) - в RAM, текстура вида 8 -
 * плитками 32x32 по 2 КБ, палитра вида 2 - в видеопамять через GP0 (A0). Загрузчиком игры нельзя: текстуру он распаковывает
 * через 0x80100000, а там в мире комната (02.11: чёрный кадр за дверью). Блоки 0x8017D000/E000/F000 - по классу оружия, их
 * переписывает и файл движений (0x139.., у Ancient 0x80..), поэтому номер загруженного файла движений (0x8009CDE8, читает
 * только func_8004FEE8) сбрасывается: func_8004FEE8 той же инициализации грузит его заново, как игра после смены оружия.
 * Байт костюма не меняется (сейв и карта памяти - костюм игрока): func_8004FEE8 и func_8002A178 до конца вызова видят костюм,
 * который в RAM (sp_patch). Какой костюм в RAM - начало модели против CORE00..03 с диска: после загрузки быстрого сохранения и
 * после экранов вне мира (выбор костюма, карта памяти, титул). «Как выбран» (0) и выключенные читы - свой костюм игрока: чужой
 * в RAM (чит или быстрое сохранение с ним) вернётся в следующей комнате. */
extern int cdrom_image_read_sector(uint32_t lba, uint8_t *buf);
extern void gpu_write_gp0(uint32_t val);
#define CO_BYTE     0xC1B23u                    /* G+0xA2D3: костюм игрока */
#define CO_MODEL    0x180000u                   /* модель Регины (блок вида 7 файла CORE0x) */
#define CO_LIST     0x9E2ECu                    /* список загрузок func_800554F4: {u16 файл, u16}; 10 + костюм - CORE00..03 */
#define CO_FTAB     (0x80099310u & 0x1FFFFFu)                    /* таблица файлов: 12 байт {lba, размер, ?} */
#define CO_MOTION   0x9CDE8u                    /* u32: номер загруженного файла движений (func_8004FEE8) */
static const char *const s_co_name[4] = { "Normal", "Army", "Battle", "Ancient" };
static int s_co_have = -1;                      /* костюм в RAM: 0..3; -2 - ни один из файлов игры (не трогаем); -1 - не знаем */
static int s_co_loads = -1;                     /* s_co_have - для этой загрузки сейва */
static int co_own(const uint8_t *r) { return r[CO_BYTE] <= 3u ? r[CO_BYTE] : -1; }
static int co_known(void) { return s_co_have != -1 && s_co_loads == g_savestate_loads; }
/* LZSS загрузчика игры (вид 7): бит 1 - байт как есть, 0 - пара (смещение 12 бит, длина - старшие 4 бита + 2); как
 * spawn_all_lib.py, который распаковал модель байт в байт как в RAM. Не больше cap байт; 0 - не этот формат */
static uint32_t co_lzss(const uint8_t *in, uint32_t nin, uint8_t *out, uint32_t cap) {
    uint32_t p = 0, n = 0;
    unsigned ctrl = 0, bits = 0;
    while (n < cap && p < nin) {
        if (!bits) { ctrl = in[p++]; bits = 8; continue; }
        const unsigned bit = ctrl & 1u;
        ctrl >>= 1; bits--;
        if (bit) { out[n++] = in[p++]; continue; }
        if (p + 1u >= nin) break;
        const uint32_t off = ((uint32_t)(in[p + 1u] & 0x0Fu) << 8) | in[p], ln = (uint32_t)(in[p + 1u] >> 4) + 2u;
        p += 2u;
        if (!off || off > n) return 0;
        for (uint32_t k = 0; k < ln && n < cap; k++, n++) out[n] = out[n - off];
    }
    return n;
}
/* блоки файла: заголовок - записи по 16 байт {вид, размер, куда, параметр}, блоки - с 0x800 по границам секторов */
typedef struct { uint32_t t, sz, dest, prm, pos; } CoChunk;
static int co_chunks(const uint8_t *hdr, uint32_t size, CoChunk *ch, int max) {
    int n = 0;
    uint32_t pos = 0x800u;
    for (uint32_t o = 0; o < 0x800u && n < max; o += 16u) {
        const uint32_t t = u32p(hdr + o), sz = u32p(hdr + o + 4u);
        if (t > 20u || !sz || sz > size || pos + sz > size) break;
        ch[n].t = t; ch[n].sz = sz; ch[n].dest = u32p(hdr + o + 8u); ch[n].prm = u32p(hdr + o + 12u); ch[n].pos = pos;
        n++;
        pos = (pos + sz + 2047u) & ~2047u;
    }
    return n;
}
static int co_where(const uint8_t *r, int c, uint32_t *lba, uint32_t *size) {   /* файл костюма c: список загрузок, таблица файлов */
    const uint32_t f = (uint32_t)u16p(r + CO_LIST + 4u * (10u + (uint32_t)c));
    if (f >= 2000u) return 0;
    *lba = u32p(r + CO_FTAB + 12u * f);
    *size = u32p(r + CO_FTAB + 12u * f + 4u);
    return *lba && *size >= 0x1000u && *size <= 0x100000u;
}
/* начало модели костюма c (need байт): заголовок и первые секторы блока модели */
static int co_prefix(const uint8_t *r, int c, uint8_t *out, uint32_t need) {
    uint32_t lba, size;
    uint8_t hdr[2048];
    if (!co_where(r, c, &lba, &size) || !cdrom_image_read_sector(lba, hdr)) return 0;
    CoChunk ch[16];
    const int n = co_chunks(hdr, size, ch, 16);
    for (int i = 0; i < n; i++) {
        if (ch[i].t != 7u || ch[i].dest != 0x80000000u + CO_MODEL) continue;
        static uint8_t in[4u * 2048u];
        const uint32_t nin = ch[i].sz < (uint32_t)sizeof in ? ch[i].sz : (uint32_t)sizeof in;
        for (uint32_t s = 0; s < (nin + 2047u) / 2048u; s++)
            if (!cdrom_image_read_sector(lba + ch[i].pos / 2048u + s, in + 2048u * s)) return 0;
        return co_lzss(in, nin, out, need) == need;
    }
    return 0;
}
static void co_vram(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t *px) {   /* как LoadImage игры: GP0 A0 */
    gpu_write_gp0(0xA0000000u);
    gpu_write_gp0((y << 16) | x);
    gpu_write_gp0((h << 16) | w);
    for (uint32_t i = 0, nw = (w * h + 1u) / 2u; i < nw; i++) gpu_write_gp0(u32p(px + 4u * i));
}
/* файл костюма c - как обработчики видов 7, 8 и 2 загрузчика игры, без его буфера 0x80100000; число разложенных блоков */
static int co_load(uint8_t *r, int c) {
    uint32_t lba, size;
    if (!co_where(r, c, &lba, &size)) return 0;
    const uint32_t nsec = (size + 2047u) / 2048u;
    uint8_t *d = (uint8_t *)malloc((size_t)nsec * 2048u), *img = (uint8_t *)malloc(0x100000u);
    int done = 0;
    uint32_t s = 0;
    if (d && img)
        while (s < nsec && cdrom_image_read_sector(lba + s, d + 2048u * s)) s++;
    CoChunk ch[16];
    const int n = (d && img && s == nsec) ? co_chunks(d, size, ch, 16) : 0;
    for (int i = 0; i < n; i++) {
        const uint8_t *src = d + ch[i].pos;
        const uint32_t x = ch[i].dest & 0xFFFFu, y = ch[i].dest >> 16, w = ch[i].prm & 0xFFFFu, h = ch[i].prm >> 16;
        if (ch[i].t == 7u && (ch[i].dest & 0xFFE00000u) == 0x80000000u) {      /* в RAM */
            const uint32_t a = ch[i].dest & 0x1FFFFFu;
            if (co_lzss(src, ch[i].sz, r + a, 0x200000u - a)) done++;
        } else if (ch[i].t == 8u && w && h && x + w <= 1024u && y + h <= 512u) {
            /* текстура: плитки 32x32 по 2 КБ, ряд плиток по ширине; неполный последний блок игра не заливает */
            const uint32_t got = co_lzss(src, ch[i].sz, img, 0x100000u);
            uint32_t xo = 0, yo = 0;
            for (uint32_t k = 0; k + 2048u <= got && yo < h; k += 2048u) {
                co_vram(x + xo, y + yo, 32u, h - yo < 32u ? h - yo : 32u, img + k);
                if ((xo += 32u) >= w) { xo = 0; yo += 32u; }
            }
            if (got) done++;
        } else if (ch[i].t == 2u && w && h && x + w <= 1024u && y + h <= 512u && w * h * 2u <= ch[i].sz) {
            co_vram(x, y, w, h, src);                                          /* палитра как есть */
            done++;
        }
    }
    free(d);
    free(img);
    return done;
}
static int co_detect(const uint8_t *r) {        /* какой из четырёх костюмов в RAM; -2 - ни один (костюмы расходятся с +0x670) */
    static uint8_t buf[0x1000];
    for (int c = 0; c < 4; c++)
        if (co_prefix(r, c, buf, (uint32_t)sizeof buf) && !memcmp(buf, r + CO_MODEL, sizeof buf)) return c;
    return -2;
}
static void co_mis_set(const uint8_t *r) {
    const int own = co_own(r);
    const int mis = (s_co_have >= 0 && own >= 0 && s_co_have != own) ? 1 : 0;
    if (mis != s_co_mis) { s_co_mis = mis; recalc(); }
}
static void co_resolve(const uint8_t *r) {
    s_co_have = co_detect(r);
    s_co_loads = g_savestate_loads;
    const int own = co_own(r);
    static int nlog = 0, last = -9, last_own = -9;
    if ((s_co_have != last || own != last_own) && nlog++ < 24)
        fprintf(stderr, "cheats: costume in memory - %s (the player's own %s)%c",
                s_co_have >= 0 ? s_co_name[s_co_have] : "not one of the game's files", own >= 0 ? s_co_name[own] : "?", 10);
    last = s_co_have; last_own = own;
    co_mis_set(r);
}
/* вход в инициализацию Регины (func_8004D294): в RAM - костюм, который нужен (чит или свой игрока) */
static void co_room(uint8_t *r) {
    const int own = co_own(r);
    if (own < 0) return;
    const int want = s_co_want ? (int)(ev(CH_COSTUME) + .5f) - 1 : own;
    if (want < 0 || want > 3) return;
    if (!co_known()) co_resolve(r);
    if (s_co_have == want || (s_co_have == -2 && want == own)) return;   /* не файл игры (мод сменился на ходу?) - свой не навязываем */
    const int was = s_co_have;
    const int n = co_load(r, want);
    if (n) { const uint32_t none = 0xFFFFFFFFu; memcpy(r + CO_MOTION, &none, 4); }   /* файл движений - заново */
    s_co_have = co_detect(r);
    s_co_loads = g_savestate_loads;
    fprintf(stderr, "cheats: costume - %s loaded in room %02X, %d blocks (was %s, the player's own %s)%s%c", s_co_name[want],
            r[CH_ROOM], n, was >= 0 ? s_co_name[was] : "not one of the game's files", s_co_name[own],
            s_co_have == want ? "" : " - NOT IN MEMORY AFTER THE LOAD", 10);
    co_mis_set(r);
}
/* набор движений (func_8004FEE8) и картинки предметов (func_8002A178) до конца вызова видят костюм, который в RAM */
static void co_reader(CPUState *cpu, uint8_t *r) {
    const int own = co_own(r);
    if (own < 0) return;
    if (!co_known()) co_resolve(r);
    if (s_co_have >= 0 && s_co_have != own) sp_patch(cpu, r, CO_BYTE, 0xFFu, (uint8_t)s_co_have);
}
/* раз в кадр: экраны вне мира (выбор костюма, карта памяти, титул) могли сменить костюм в RAM - узнать заново в мире; после
 * загрузки быстрого сохранения - тоже */
static void co_tick(const uint8_t *r, int scr) {
    if (!co_env_on()) return;
    if (scr != 3 && scr != 5 && scr != 6) { s_co_have = -1; return; }
    if (scr == 3 && !co_known()) co_resolve(r);
}

#define CH_SBUF     0xC23A4u                    /* u32: буфер сейва; байт 0 - Operation Wipe Out, 1 - продолжить загруженное */
static int wipe_out(const uint8_t *r) { const uint32_t p = ram_at(u32p(r + CH_SBUF), 2u); return p && r[p]; }

/* «Открыть бонусы» (02.11; договор: «костюмы, Operation Wipe Out и бесконечный гранатомёт открыты, пока включено; свои открытия
 * не меняются | флаги системных данных только в RAM»). Открытия игры: маска костюмов G+0xA2D4 (бит на костюм; системные данные,
 * в сейв их пишет 0x80047A00) и бонусы прохождений G+0x9AAB (0x08 - Operation Wipe Out, 0x04 - Inf. Grenades в сумке новой
 * игры). Экран выбора костюма (фаза 5 титула, func_8007825C; его показывает LOAD GAME данных прохождения) открывает шкафы по
 * маске, после выбора - меню операций (фаза 4), если бонус 0x08, иначе старт. Сумку новой игры собирает func_80066F58(0) (и для
 * данных прохождения: 0x80049EFC снимает «продолжить загруженное»), бонус 0x04 - 0x1A в ячейке 9 (0x80067294). NEW GAME выбор
 * костюма не показывает: после сложности (фаза 0, шаг 1, 0x80078DCC) - старт с Normal. Чит: на входе раздатчика фаз титула
 * func_80077D64 (a0 - запись титула) фаза 0 шаг 1 -> фаза 5 шаг 0 (выбор костюма ждёт конца затемнения, как после LOAD GAME); на
 * входе func_8007825C маска |= 0x0F, на входе func_80066F58(0) бонус |= 0x04 - до конца вызова (sp_patch). Бонус 0x08 конец
 * выбора читает после загрузки файла костюма (func_800554F4), а загрузчик отдаёт кадр - временная правка к тому времени снята
 * (02.11, probe48: сразу старт, без меню операций). Поэтому бит 0x08 ставится на каждом входе func_8007825C, пока идёт выбор, и
 * в первом кадре после него (фаза титула не 3 и не 5) возвращается как был у игрока; загрузка быстрого сохранения его забывает. Сейв и
 * карта памяти видят открытия игрока: на титуле игра не сохраняет. */
static void ul_title(CPUState *cpu, uint8_t *r) {
    const uint32_t t = ram_at(cpu->gpr[4], 8u);
    if (!t || r[t + 3u] != 0 || r[t + 4u] != 1) return;
    r[t + 3u] = 5; r[t + 4u] = 0; r[t + 5u] = 0;
    fprintf(stderr, "cheats: unlock extras - New Game goes to the costume select%c", 10);
}
static int s_ul_bonus = -1;                     /* бит 0x08 бонусов игрока, пока идёт выбор костюма; -1 - бит не наш */
static int s_ul_loads = -1;
static uint32_t s_ul_t = 0;                     /* запись титула (a0 func_8007825C) */
static void ul_costume(CPUState *cpu, uint8_t *r) {
    const uint32_t t = ram_at(cpu->gpr[4], 8u);
    if (!t) return;
    static unsigned last = 0;
    const unsigned now = SDL_GetTicks();
    if (now - last > 2000u)
        fprintf(stderr, "cheats: unlock extras - costume select with every costume and Operation Wipe Out (own costumes %02X, "
                "own bonuses %02X)%c", r[CH_G + 0xA2D4u], s_ul_bonus < 0 ? r[CH_G + 0x9AABu] : (r[CH_G + 0x9AABu] & ~8) | s_ul_bonus, 10);
    last = now;
    sp_patch(cpu, r, CH_G + 0xA2D4u, 0x0Fu, 0x0Fu);
    if (s_ul_bonus < 0) { s_ul_bonus = r[CH_G + 0x9AABu] & 0x08; s_ul_loads = g_savestate_loads; s_ul_t = t; }
    r[CH_G + 0x9AABu] |= 0x08u;
}
/* раз в кадр (и при выключенных читах): выбор костюма кончился - бит 0x08 бонусов назад, как был у игрока */
static void ul_tick(uint8_t *r) {
    if (s_ul_bonus < 0) return;
    if (s_ul_loads == g_savestate_loads) {
        const int ph = r[s_ul_t + 3u];          /* 3 - выбор после LOAD GAME данных прохождения, 5 - после NEW GAME */
        if (ph == 3 || ph == 5) return;
        r[CH_G + 0x9AABu] = (uint8_t)((r[CH_G + 0x9AABu] & ~8) | s_ul_bonus);
        fprintf(stderr, "cheats: unlock extras - costume select over (title phase %d), own bonuses back to %02X%c", r[s_ul_t + 3u],
                r[CH_G + 0x9AABu], 10);
    }
    s_ul_bonus = -1;
}
static void ul_bag(CPUState *cpu, uint8_t *r) {
    if (cpu->gpr[4] != 0u) return;
    fprintf(stderr, "cheats: unlock extras - the new game's bag gets the endless grenades (own bonuses %02X)%c", r[CH_G + 0x9AABu], 10);
    sp_patch(cpu, r, CH_G + 0x9AABu, 0x04u, 0x04u);
}

/* «Бесконечный гранатомёт» (02.11; договор: «бонус игры за три прохождения: бесконечные гранаты кладутся в сумку сейчас |
 * предмет 0x1A»): Inf. Grenades нет ни в сумке, ни в гранатомёте (вид заряда 0x0A), ни в аварийных ящиках - в первую пустую ячейку
 * сумки {0x1A, 1, флаги вида, 0}, как бонус новой игры. Полная сумка - ждёт места. Убрал в ящик - не кладётся снова; выключил -
 * гранаты остаются */
static void ig_give(uint8_t *r) {
    const int cap = ii_cap(r);
    if (!cap) return;
    int free_i = -1;
    for (int i = 0; i < cap; i++) {
        const uint8_t *e = r + CH_INV + 4u * (uint32_t)i;
        if (e[0] == 0x1Au && e[1]) return;
        if (free_i < 0 && !e[1]) free_i = i;
    }
    if (r[CH_AMMO + 5u] == 0x0Au) return;
    for (uint32_t b = 0; b < 17u; b++)
        for (uint32_t k = 0; k < 10u; k++) {
            const uint8_t *e = r + CH_G + 0x9BC0u + 44u * b + 4u + 4u * k;
            if (e[0] == 0x1Au && e[1]) return;
        }
    static int full_said = 0;
    if (free_i < 0) {
        if (!full_said) fprintf(stderr, "cheats: endless grenade gun - the bag is full, waiting for a free slot%c", 10);
        full_said = 1;
        return;
    }
    full_said = 0;
    uint8_t *e = r + CH_INV + 4u * (uint32_t)free_i;
    e[0] = 0x1Au; e[1] = 1; e[2] = (uint8_t)pk_flags(r, 0x1A); e[3] = 0;
    fprintf(stderr, "cheats: endless grenade gun - Inf. Grenades put in bag slot %d%c", free_i, 10);
}

/* «Выдать предмет» (03.11, игрок: «забыл добавить патроны. Типа спаун патронов себе. В инвентарь... Выдать предмет какой-нибудь.
 * И так далее»): строка-кнопка Give вкладки CHEATS кладёт в сумку полную стопку выбранного предмета (предел - байт +1 записи
 * вида), как находка (func_80068080): стопки того же вида и флагов до предела, потом ячейки с числом 0; не влезла вся - сколько
 * влезет. Только в мире или в инвентаре, без сцены, при включённых читах. Возврат: сколько положено, 0 - сумка полна, -1 - не в
 * игре, -2 - читы выключены. DC_CHEAT_GIVE=0 - строк нет */
int dc_cheats_give_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_GIVE"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
/* 04.11: почему Give ничего не положил - строкой журнала (раньше отказ молчал, и по журналу игрока было не понять) */
static int give_refused(int code, const char *why, const uint8_t *r, int id) {
    static int n = 0;
    if (n++ < 40)
        fprintf(stderr, "cheats: give item %02X refused - %s (screen %d, mode %d, hold %02X, scene %d)%c", id, why,
                r ? r[CH_SCREEN] : -1, r ? r[CH_MODE] : -1, r ? r[CH_HOLD] : 0, r ? (dc_scene_bit(r) ? 1 : 0) : -1, 10);
    return code;
}
int dc_cheats_give(int id) {
    if (!dc_cheats_enabled() || !dc_cheats_give_on() || s_exe_ok != 1 || id < 0x10 || id > 0x23)
        return give_refused(-1, "cheats are not available for this game", NULL, id);
    uint8_t *r = memory_get_ram_ptr();
    if (!on()) return give_refused(-2, "cheats are off", r, id);
    if (!r) return -1;
    const int scr = r[CH_SCREEN];
    if ((scr != 3 && scr != 5) || scripted(r)) return give_refused(-1, "not during play", r, id);
    const int cap = ii_cap(r), mx = pk_max(r, id), fl = pk_flags(r, id);
    if (!cap || mx <= 0) return give_refused(-1, "no bag or no stack size", r, id);
    int left = mx;
    for (int pass = 0; pass < 2 && left; pass++)
        for (int i = 0; i < cap && left; i++) {
            uint8_t *e = r + CH_INV + 4u * (uint32_t)i;
            int add = 0;
            if (pass == 0 && e[1] && e[0] == id && e[2] == fl && e[1] < mx) add = mx - e[1];
            else if (pass == 1 && !e[1]) { add = mx; e[0] = (uint8_t)id; e[2] = (uint8_t)fl; e[3] = 0; }
            if (add > left) add = left;
            e[1] = (uint8_t)(e[1] + add);
            left -= add;
        }
    fprintf(stderr, "cheats: give item - %02X x%d put in the bag (a full stack is %d, screen %d)%c", id, mx - left, mx, scr, 10);
    /* 04.11: патроны - и в счёт игры (CH_POOL), иначе она заряжала по прежнему счёту (R после Give - 1 патрон) */
    if (id >= 0x10 && id <= 0x1A && mx > left) dc_qslot_pool_sync(r);
    return mx - left;
}

/* «Бесконечные продолжения» (02.11; договор: «после гибели всегда продолжение в той же комнате (в игре 5, потом - к последнему
 * сохранению)»). Счёт - G+0x9AAA (новая игра - 5, 0x80061380), его копия в снимке входа в комнату - G+0x9276. CONTINUE после
 * гибели (0x80048700): без реанимации (G+0x922E = 0) копия -1, потом func_800614EC(1) возвращает снимок, а с ним и счёт. Меню
 * гибели не даёт CONTINUE при счёте 0 (0x80048484; в Operation Wipe Out счёт не смотрит). Чит: на входе func_800614EC из
 * 0x80048734 копия +1 - счёт игрока не убывает; в мире счёт 0 -> 1, и копия тоже: иначе после выключения чита CONTINUE взял бы 1
 * из копии 0 (255 продолжений). Реанимацию (предмет 0x1F) игра при гибели тратит вместо продолжения (G+0x922E = 1, 0x800483C0) -
 * так и остаётся */
static void ic_continue(CPUState *cpu, uint8_t *r) {
    if (cpu->gpr[31] != 0x80048734u || r[CH_G + 0x922Eu]) return;
    r[CH_G + 0x9276u] = (uint8_t)(r[CH_G + 0x9276u] + 1u);
    static int nlog = 0;
    if (nlog++ < 24) fprintf(stderr, "cheats: unlimited continues - the continue is not counted (%d left)%c", r[CH_G + 0x9276u], 10);
}
/* «Стрельба без пауз» (02.11; договор: «стрельба без пауз», GS «Shooting Turbo» 80049208). Код GameShark - для японской SLPS-02180:
 * по 0x80049208 у неё шаг анимации, переход «счётчик ещё не дошёл до длины шага» (bne +7), правка +7 -> +1 - шаг всегда дошёл. В
 * v1.1 USA то же место - 0x800512D4 в func_800511D0 (40 инструкций совпадают): запись шага - существо +0x4C, счётчик +0x2D,
 * длина +0x2C, кадр держится, пока +0x16 не 0; дошёл - функция отдаёт 1, и вызвавший берёт следующее движение. У Регины
 * вызывает её код из оверлея (0x8017A1EC.. в v1.1), в exe вызов один - func_80054C58 другого класса существ. Чит: на входе
 * func_800511D0 для Регины в состоянии оружия (+0x3D = 6: 00 подъём, 01 прицел, 02 выстрел, 03 затвор дробовика, 04 опускание)
 * длина = счётчику до конца вызова (sp_patch) - шаг кончается сразу, как с кодом GameShark; удары, ходьба и другие существа - как
 * в игре (код GameShark резал шаги всем) */
#define CH_REGINA   (CH_ACT + 10u * 608u)
/* 05.12 (игрок, слот 37: «она просто один раз стреляет, как и стреляла раньше. Но при этом звуки проигрываются одновременно кучу
 * раз. Я думал, что Rapid Fire включает это, когда именно стрельба становится быстрой. То есть ускоряется там раза в 3-4»). Замер на
 * копии слота 37 (пистолет 22, огонь зажат): в игре выстрел раз в 57 развёрток; с обрывом шага - раз в 8-9, а отдачи не видно (шаг
 * выстрела - 27 кадров, 28 тактов по 2 развёртки, кончался на первом), щелчок длиннее 8 развёрток - два выстрела и их звуки
 * внахлёст. Теперь шаги оружия (+0x3E 00..04: подъём, прицел, выстрел, затвор, опускание) идут в DC_CHEAT_RAPID_FIRE_X раз быстрее
 * (5): за такт игры - лишние такты стоящего кадра (+0x16 вниз) и кадры вперёд (+0x2D), как прошли бы за k тактов (кадр стоит столько
 * тактов, сколько в байте 0 его записи: такт чтения ставит +0x16, func_80050EA0 в каждом такте отнимает 1). Первый кадр шага (у
 * выстрела - начало отдачи), кадр со звуком (байт 3 & 3, свой и следующий) и последний кадр не пропускаются; излишек тактов в
 * следующий шаг не переносится (иначе начало отдачи пропадало разом). Пистолет: выстрел раз в 17 развёрток вместо 57 (в 3.4 раза
 * чаще), из 27 кадров отдачи видны 7. Выстрел игра делает в начале шага 02, как и была, - по одному на шаг. Прицел без выстрела,
 * ходьба с оружием и другие состояния - как в игре. DC_CHEAT_RAPID_FIRE_X=0 - каждый шаг оружия кончается сразу, как было с 02.11 */
static float rf_k(void) {
    static float v = -1.f;
    if (v < 0.f) {
        const char *e = getenv("DC_CHEAT_RAPID_FIRE_X");
        v = (e && *e) ? (float)atof(e) : 5.f;
        v = v <= 0.f ? 0.f : clampf(v, 1.f, 16.f);
        if (v > 0.f)
            fprintf(stderr, "cheats: rapid fire - Regina's weapon steps (raise, aim, shot, shotgun slide, lower) go %.1f times faster "
                    "(DC_CHEAT_RAPID_FIRE_X=0 - each step over at once, as before)%c", v, 10);
        else
            fprintf(stderr, "cheats: rapid fire - each weapon step over at once (DC_CHEAT_RAPID_FIRE_X=0, as before)%c", 10);
    }
    return v;
}
/* ⭐ 06.12.2026 ночь - FIRE SPEED ВМЕСТО ПЕРЕКЛЮЧАТЕЛЯ (игрок: «измени немного опцию Rapid Fire. Вместо переключателя добавь
 * просто Fire Speed. И типа до X10»). Ключ файла прежний (cheat.rapid_fire, договор со студией): 0 - как в игре, 1 - прежнее «вкл»
 * (DC_CHEAT_RAPID_FIRE_X, по умолчанию 5), 2..10 - шаги оружия Регины (подъём, прицел, выстрел, затвор, опускание) идут во столько
 * раз быстрее, тем же rf_fast: первый кадр шага, кадр со звуком и последний не пропускаются, поэтому выстрелов в секунду
 * прибавляется меньше, чем в N раз. Меню - строка Fire Speed x1..x10 (main.cpp opt_chz_fire_*), x1 - «As in Game», файл 1
 * меню показывает своим множителем. DC_CHEAT_FIRE_SPEED=0 - как было: переключатель Rapid Fire, любое значение больше 0 -
 * DC_CHEAT_RAPID_FIRE_X */
int dc_cheat_fire_speed_on(void) {
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("DC_CHEAT_FIRE_SPEED");
        v = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "cheats: Fire Speed - the menu row sets how many times faster Regina's weapon steps go, x1 (as in the "
                "game) to x10; cheat.rapid_fire 2..10 is the factor, 1 - as before (DC_CHEAT_RAPID_FIRE_X) - %s "
                "(DC_CHEAT_FIRE_SPEED=0 - the Rapid Fire switch, as before)%c", v ? "on" : "off", 10);
    }
    return v;
}
static float rf_val_k(float v) {                /* множитель шагов оружия для значения файла (0 - шаг кончается сразу) */
    if (!dc_cheat_fire_speed_on() || v < 1.5f) return rf_k();
    return clampf(floorf(v + .5f), 2.f, 10.f);
}
float dc_cheat_fire_speed(void) {               /* для меню: 1 - как в игре, 2..10 */
    const float v = dc_cheat_get(CH_RAPID_FIRE);
    if (v < .5f) return 1.f;
    const float k = rf_val_k(v);
    return k <= 0.f ? 10.f : clampf(floorf(k + .5f), 2.f, 10.f);
}
static float s_rf_acc = 0.f;                    /* лишние такты шага оружия, ещё не отданные (меньше такта) */
static uint32_t s_rf_tab = 0u;                  /* таблица кадров шага в прошлом такте */
static void rf_fast(uint8_t *r, uint32_t c, float k) {
    const uint32_t tab = u32p(r + c + 0x0Cu) & 0x1FFFFFu, len = r[c + 0x2Cu];
    if (tab < 0x10000u || tab + 4u * (len + 2u) >= 0x200000u) { s_rf_acc = 0.f; return; }
    if (tab != s_rf_tab || !r[c + 0x2Du]) s_rf_acc = 0.f;   /* новый шаг: излишек прошлого не переносится */
    s_rf_tab = tab;
    s_rf_acc += k - 1.f;
    int held = 0, ahead = 0;
    for (;;) {
        const int h = r[c + 0x16u];
        if (h) {                                /* кадр стоит: его такты - из лишних */
            const int n = (int)s_rf_acc < h ? (int)s_rf_acc : h;
            if (n <= 0) break;
            r[c + 0x16u] = (uint8_t)(h - n);
            s_rf_acc -= (float)n;
            held += n;
            if (h > n) break;
            continue;
        }
        const uint32_t cnt = r[c + 0x2Du];      /* кадр cnt игра прочтёт в этом вызове; пропуск стоит его тактов */
        if (!cnt || cnt >= len) break;          /* первый кадр шага и последний читает игра */
        const int rev = (r[c + 0x10u] & 2u) != 0;
        const uint32_t i0 = rev ? len - cnt : cnt, i1 = rev ? len - cnt - 1u : cnt + 1u;
        const float cost = r[tab + 4u * i0] ? (float)r[tab + 4u * i0] : 1.f;   /* кадр стоит столько тактов, сколько в байте 0 */
        if (s_rf_acc < cost || (r[tab + 4u * i0 + 3u] & 3u) || (r[tab + 4u * i1 + 3u] & 3u)) break;
        r[c + 0x2Du] = (uint8_t)(cnt + 1u);
        s_rf_acc -= cost;
        ahead++;
    }
    if (s_rf_acc >= 1.f) s_rf_acc = fmodf(s_rf_acc, 1.f);   /* не отданное целиком (первый, последний кадр) не копится */
    static uint32_t seen[32];                   /* журнал - раз на состояние: оружие, +0x3C..+0x3E */
    static int nseen = 0;
    const uint32_t key = (uint32_t)r[CH_WEAPON] << 24 | (uint32_t)r[CH_REGINA + 0x3Cu] << 16 | (uint32_t)r[CH_REGINA + 0x3Du] << 8 |
                         r[CH_REGINA + 0x3Eu];
    int i = 0;
    while (i < nseen && seen[i] != key) i++;
    if (i == nseen && nseen < 32 && (held || ahead)) {
        seen[nseen++] = key;
        fprintf(stderr, "cheats: rapid fire - weapon %02X state %02X %02X %02X: the step goes %.1f times faster (frame %u of %u; this tick "
                "%d held ticks and %d frames on ahead)%c", r[CH_WEAPON], r[CH_REGINA + 0x3Cu], r[CH_REGINA + 0x3Du], r[CH_REGINA + 0x3Eu],
                k, (unsigned)r[c + 0x2Du], (unsigned)len, held, ahead, 10);
    }
}
static void rf_step(CPUState *cpu, uint8_t *r) {
    if ((cpu->gpr[4] & 0x1FFFFFu) != CH_REGINA) return;
    if (r[CH_REGINA + 0x3Du] != 6u) { s_rf_acc = 0.f; return; }
    const uint32_t c = CH_REGINA + 0x4Cu;
    const float kx = rf_val_k(ev(CH_RAPID_FIRE));   /* 06.12 ночь: Fire Speed - множитель из файла (1 - DC_CHEAT_RAPID_FIRE_X) */
    if (kx > 0.f) {
        if (r[CH_REGINA + 0x3Eu] <= 4u) rf_fast(r, c, kx);
        else s_rf_acc = 0.f;
        return;
    }
    if (r[c + 0x16u] || r[c + 0x2Du] >= r[c + 0x2Cu]) return;
    static uint32_t seen[32];                   /* журнал - раз на состояние: оружие, +0x3C..+0x3E */
    static int nseen = 0;
    const uint32_t k = (uint32_t)r[CH_WEAPON] << 24 | (uint32_t)r[CH_REGINA + 0x3Cu] << 16 | (uint32_t)r[CH_REGINA + 0x3Du] << 8 |
                       r[CH_REGINA + 0x3Eu];
    int i = 0;
    while (i < nseen && seen[i] != k) i++;
    if (i == nseen && nseen < 32) {
        const uint32_t sp = cpu->gpr[29] & 0x1FFFFFu;
        seen[nseen++] = k;
        fprintf(stderr, "cheats: rapid fire - step %d of %d over at once (weapon %02X, state %02X %02X %02X, return %08X, up %08X %08X)%c",
                r[c + 0x2Du], r[c + 0x2Cu], r[CH_WEAPON], r[CH_REGINA + 0x3Cu], r[CH_REGINA + 0x3Du], r[CH_REGINA + 0x3Eu],
                cpu->gpr[31], sp + 0x40u < 0x200000u ? u32p(r + sp + 0x24u) : 0u, sp + 0x40u < 0x200000u ? u32p(r + sp + 0x38u) : 0u, 10);
    }
    sp_patch(cpu, r, c + 0x2Cu, 0xFFu, r[c + 0x2Du]);
}
static void ic_floor(uint8_t *r) {
    if (wipe_out(r)) return;
    if (!r[CH_G + 0x9276u]) r[CH_G + 0x9276u] = 1;
    if (r[CH_G + 0x9AAAu]) return;
    r[CH_G + 0x9AAAu] = 1;
    fprintf(stderr, "cheats: unlimited continues - no continues were left, now 1%c", 10);
}
/* «Вырываться сразу» (02.11; договор: «сцены DANGER (жать кнопки) проходятся сразу», значение борьбы в максимум, пока на экране
 * подсказка). Команда скрипта 0x47 (0x800587D0): 1 - плашка DANGER, G+0x7C = 1 и счёт нажатий G+0x78 = 0 (func_80076800); пока
 * 7C стоит, каждое новое нажатие - счёт +1 (func_800767B8); 0 - плашка снята (func_80076894), скрипт берёт счёт (поле 0 выбора
 * 0, 0x80055E84) и сравнивает (ST605: WAIT 70, затем больше 10 - вырвалась). Чит держит счёт 999, пока стоит 7C: сцена идёт
 * своим временем, ветка - как у игрока, который успел */
#define CH_DANGER   (CH_G + 0x7Cu)              /* u16: «жми кнопки» */
#define CH_MASH     (CH_G + 0x78u)              /* u32: счёт нажатий */
static void de_tick(uint8_t *r) {
    if (!rd16(r, CH_DANGER)) return;
    const uint32_t n = u32p(r + CH_MASH);
    if (n >= 999u) return;
    r[CH_MASH] = 999u & 0xFFu; r[CH_MASH + 1u] = 999u >> 8; r[CH_MASH + 2u] = 0; r[CH_MASH + 3u] = 0;
    static int nlog = 0;
    if (nlog++ < 24) fprintf(stderr, "cheats: break free at once - DANGER presses %u -> 999 (room %02X%02X)%c", n, r[CH_ROOM + 1u],
                             r[CH_ROOM], 10);
}
/* «Вырываться сразу» - захваты (02.11): прижатая раптором Регина (режим 5, состояние 4) считает нажатия func_80064CD8 (новые
 * нажатия 0x1F80000A: 8 кнопок по 1, бит 0x2000 - 4); вызвавший вычитает их из счётчика борьбы +0x1CA (у раптора 40) и при нуле
 * отпускает, иначе таймер +0x1E6 доходит до конца - раптор добивает. Так же устроены все 10 вызовов, что нашлись (5 в exe, 3 в
 * оверлее раптора, 2 в оверлее ST40A), и ни один не читает кнопки после. Чит: на время вызова эти биты нажаты (sp_patch) - 12
 * нажатий за такт, раптор отпускает за 4 такта */
static void gf_mash(CPUState *cpu, uint8_t *r) {
    if (r[CH_SCREEN] != 3u) return;
    sp_patch(cpu, r, 0x1F80000Au, 0xFFu, 0xFFu);
    sp_patch(cpu, r, 0x1F80000Bu, 0x20u, 0x20u);
    static uint32_t last = 0;
    static int nlog = 0;
    const uint32_t now = u32p(r + CH_CLOCK);
    if (now - last > 30u && nlog < 24) {        /* журнал - раз на захват */
        nlog++;
        fprintf(stderr, "cheats: break free at once - struggle, 12 presses a tick (return %08X, Regina mode %u state %u, room %02X%02X)%c",
                cpu->gpr[31], r[CH_REGINA + 0x3Cu], r[CH_REGINA + 0x3Du], r[CH_ROOM + 1u], r[CH_ROOM], 10);
    }
    last = now;
}
/* «Скорость движения» (02.11; договор: 50-200 %, «ходьба и бег быстрее или медленнее», EXPERIMENTAL: столкновения). За такт
 * Регина (func_8004D034) сдвигается func_80062F94 на свой вектор +0x40 (x, y, z из кадра анимации, func_800658E8), повёрнутый
 * её матрицей; столкновения игра проверяет после. Чит: на время вызова x и z вектора умножены (sp_patch), y - как в игре. Ноги -
 * вместе с путём: запись шага анимации +0x4C (счётчик кадра +0x2D, длина +0x2C, такты кадра +0x16 - пока не 0, кадр стоит, флаги
 * +0x10: 0x20 стоп, 0x04 пропуск кадров по данным) медленнее - кадр стоит такт (+0x16 = 1 на время вызова), быстрее - счётчик на
 * кадр вперёд. Кадры со звуком шага (байт 3 записи кадра & 3, его читает func_8004D034 после шага) не стоят и не пропускаются -
 * шаги не двоятся и не теряются. Только управление игрока (режим 1) в ходьбе, беге, шаге назад и ходьбе с оружием; другие
 * состояния (толкание, лестницы, повороты) и сцены - как в игре, их журнал - раз на состояние */
static const char *const s_mv_what[5] = { "path", "legs slower", "legs faster", "legs slower (weapon step)", "legs faster (weapon step)" };
static int mv_ok(const uint8_t *r) {
    if (r[CH_SCREEN] != 3u || r[CH_MODE] != 1u || scripted(r)) return 0;
    const uint8_t st = r[CH_REGINA + 0x3Du], sub = r[CH_REGINA + 0x3Eu];
    return st == 1u || st == 2u || st == 5u || (st == 6u && (sub == 5u || sub == 6u));   /* ходьба, шаг назад, бег, ходьба с оружием */
}
static void mv_log(const uint8_t *r, int what, int ok) {
    static uint32_t seen[48];
    static int nseen = 0;
    const uint32_t k = (uint32_t)what << 24 | (uint32_t)ok << 16 | (uint32_t)r[CH_REGINA + 0x3Du] << 8 | r[CH_REGINA + 0x3Eu];
    int i = 0;
    while (i < nseen && seen[i] != k) i++;
    if (i < nseen || nseen >= 48) return;
    seen[nseen++] = k;
    fprintf(stderr, "cheats: move speed %.0f%% - %s, state %02X %02X%s (anim flags %02X, room %02X%02X)%c", ev(CH_SPEED), s_mv_what[what],
            r[CH_REGINA + 0x3Du], r[CH_REGINA + 0x3Eu], ok ? "" : " - as in game", r[CH_REGINA + 0x5Cu], r[CH_ROOM + 1u], r[CH_ROOM], 10);
}
/* «Скорость динозавров» (02.11; договор: 50-200 %, EXPERIMENTAL, «Динозавры стоят» главнее): то же для живых динозавров слотов
 * 0..9 - их ход (func_8002FAAC) сдвигает их тем же func_80062F94, шаги анимации - те же. Тиранозавр и не цели (люди) - как в
 * игре; только пока Регина под управлением (режим 1): захват и сцены ведут две анимации вместе. Решения и повороты - как в игре */
static int es_slot(const uint8_t *r, uint32_t a) {   /* a - начало существа: слот живого динозавра или -1 */
    if (a < CH_ACT || a >= CH_REGINA || (a - CH_ACT) % 608u) return -1;
    const uint8_t *p = r + a;
    if (!(p[48] & 1) || (p[373] & 0x80) || rd16(p, 280) <= 0 || trex_at(r, a)) return -1;
    return (int)((a - CH_ACT) / 608u);
}
static int es_ok(const uint8_t *r) { return r[CH_SCREEN] == 3u && r[CH_MODE] == 1u && !scripted(r); }
static void es_log(const uint8_t *r, uint32_t a, int what) {
    static uint32_t seen[64];
    static int nseen = 0;
    const uint32_t k = (uint32_t)what << 24 | (uint32_t)r[a + 80u] << 16 | (uint32_t)r[a + 0x3Du] << 8 | r[a + 0x3Eu];
    int i = 0;
    while (i < nseen && seen[i] != k) i++;
    if (i < nseen || nseen >= 64) return;
    seen[nseen++] = k;
    fprintf(stderr, "cheats: dinosaur speed %.0f%% - %s, slot %u kind %02X state %02X %02X %02X (anim flags %02X, room %02X%02X)%c",
            ev(CH_ENEMY_SPEED), s_mv_what[what], (a - CH_ACT) / 608u, r[a + 80u], r[a + 0x3Cu], r[a + 0x3Du], r[a + 0x3Eu],
            r[a + 0x5Cu], r[CH_ROOM + 1u], r[CH_ROOM], 10);
}
static void vec_scale(CPUState *cpu, uint8_t *r, uint32_t v, float k) {   /* x и z вектора v * k до конца вызова; y - как в игре */
    if (SP_RS_MAX - s_rs_n < 4) return;
    for (uint32_t c = 0; c <= 4u; c += 4u) {
        const int o = rd16(r, v + c);
        if (!o) continue;
        const float f = (float)o * k;
        int n = (int)(f < 0.f ? f - .5f : f + .5f);
        n = n > 32767 ? 32767 : n < -32768 ? -32768 : n;
        sp_patch(cpu, r, v + c, 0xFFu, (uint8_t)n);
        sp_patch(cpu, r, v + c + 1u, 0xFFu, (uint8_t)((unsigned)n >> 8));
    }
}
static void mv_move(CPUState *cpu, uint8_t *r) {   /* вход func_80062F94: a0 - существо, a1 - его вектор (+0x40) */
    const uint32_t a = cpu->gpr[4] & 0x1FFFFFu, v = a + 0x40u;
    if ((cpu->gpr[5] & 0x1FFFFFu) != v || v + 6u > 0x200000u || (!rd16(r, v) && !rd16(r, v + 4u))) return;
    if (a == CH_REGINA) {
        if (!s_mv_want) return;
        const int ok = mv_ok(r);
        mv_log(r, 0, ok);
        if (ok) vec_scale(cpu, r, v, ev(CH_SPEED) / 100.f);
        return;
    }
    if (!s_es_want || !es_ok(r) || es_slot(r, a) < 0) return;
    es_log(r, a, 0);
    vec_scale(cpu, r, v, ev(CH_ENEMY_SPEED) / 100.f);
}
static int fr_event(const uint8_t *r, uint32_t tab, uint32_t i) {   /* у кадра событие: удар или выстрел (байт 2), звук шага (байт 3) */
    return r[tab + 4u * i + 2u] || (r[tab + 4u * i + 3u] & 3u);
}
/* шаг анимации записи a (существо +0x4C) в k раз: 1 - кадр постоял такт, 2 - кадр вперёд, 0 - как в игре */
static int legs_step(CPUState *cpu, uint8_t *r, uint32_t a, float k, float *acc) {
    if (r[a + 0x10u] & 0x24u) { *acc = 0.f; return 0; }
    if (r[a + 0x16u]) return 0;                 /* кадр и так стоит (такты кадра из данных) - кадр вперёд игра не берёт */
    const uint32_t tab = u32p(r + a + 0x0Cu) & 0x1FFFFFu;
    const uint32_t c = r[a + 0x2Du], len = r[a + 0x2Cu];
    if (tab < 0x10000u || tab + 4u * (len + 2u) >= 0x200000u) return 0;
    *acc = clampf(*acc + k - 1.f, -2.f, 2.f);
    if (*acc <= -1.f) {                         /* медленнее: кадр стоит этот такт */
        if (fr_event(r, tab, c) || s_rs_n >= SP_RS_MAX) return 0;
        sp_patch(cpu, r, a + 0x16u, 0xFFu, 1u);
        *acc += 1.f;
        return 1;
    }
    if (*acc >= 1.f) {                          /* быстрее: кадр вперёд, шаг игры - следующий */
        if (c + 1u >= len || fr_event(r, tab, c + 1u)) return 0;
        r[a + 0x2Du] = (uint8_t)(c + 1u);
        *acc -= 1.f;
        return 2;
    }
    return 0;
}
static void mv_legs(CPUState *cpu, uint8_t *r, uint32_t fn) {   /* вход шага анимации (func_80060B0C, func_800511D0): a0 - запись +0x4C */
    const uint32_t a = (cpu->gpr[4] & 0x1FFFFFu) - 0x4Cu;
    const int w = fn == 0x800511D0u ? 2 : 0;
    if (a == CH_REGINA) {
        if (!s_mv_want) return;
        if (!mv_ok(r)) { s_mv_acc = 0.f; return; }
        const int d = legs_step(cpu, r, a + 0x4Cu, ev(CH_SPEED) / 100.f, &s_mv_acc);
        if (d) mv_log(r, d + w, 1);
        return;
    }
    if (!s_es_want) return;
    const int s = es_slot(r, a);
    if (s < 0) return;
    if (!es_ok(r)) { s_es_acc[s] = 0.f; return; }
    const int d = legs_step(cpu, r, a + 0x4Cu, ev(CH_ENEMY_SPEED) / 100.f, &s_es_acc[s]);
    if (d) es_log(r, a, d + w);
}
/* «Невидимость для динозавров» (02.11; договор: EXPERIMENTAL, ИИ). ИИ динозавров видит Регину только через общий блок
 * (G+0x1A3C - она, G+0x1A5C - её место): расстояние до неё на каждом ходу (func_80063204 -> +0x20C), угол (func_8006485C),
 * прямая видимость (func_80080DA0, func_8008106C), путь по зонам (func_80077524 -> +0x1C7). Раптор в покое (состояние 0)
 * замечает её ближе 7000 (глаза в 45° и шум шагов), выстрел - ближе 8000, и от попадания (+0x208 бит 0); встревоженный в
 * покой сам не возвращается. Чит: на время хода каждого живого динозавра (цикл существ func_8004A41C зовёт ход с адресом
 * возврата 0x8004A488 - обёртка в hle_dispatch.c; ход раптора бывает и в оверлее этапа) её x, z - за ближайшим краем зон
 * его области (+0x48), не ближе 9000: не видит и не слышит, путь к ней не строится (0xFF) - он идёт к своей запасной точке
 * (+0x21C), как когда она недостижима. После хода - её место назад. Тиранозавр, не цели (люди, существа сцен), захват
 * (режим 5) и сцены - как в игре. Откат - DC_CHEAT_UNSEEN=0 */
static int16_t s_un_x, s_un_z;                  /* её место на время хода */
static int s_un_on = 0;
static void un_decoy(const uint8_t *r, uint32_t a, int *ox, int *oz, int bb[4]) {
    const int x = rd16(r, a + 0x20u), z = rd16(r, a + 0x24u);
    int x0 = 32767, x1 = -32768, z0 = 32767, z1 = -32768;
    const uint32_t zt = u32p(r + CH_G + 0x150u) & 0x1FFFFFu;   /* зоны: по области 8 байт (число, -, смещение u16), зона
                                                                * 48 байт: x0, z0, ширина, глубина (func_80077384) */
    if (zt >= 0x10000u && zt < 0x1FF000u) {
        const uint32_t e = zt + 8u * r[a + 0x48u];
        const unsigned n = r[e];
        const uint32_t q0 = e + (uint32_t)(r[e + 2u] | r[e + 3u] << 8);
        if (n && q0 + 0x30u * n < 0x200000u)
            for (unsigned i = 0; i < n; i++) {
                const uint32_t q = q0 + 0x30u * i;
                const int qx = rd16(r, q), qz = rd16(r, q + 2u), w = (uint16_t)rd16(r, q + 4u), d = (uint16_t)rd16(r, q + 6u);
                if (qx < x0) x0 = qx;
                if (qx + w > x1) x1 = qx + w;
                if (qz < z0) z0 = qz;
                if (qz + d > z1) z1 = qz + d;
            }
    }
    if (x0 > x1) { x0 = x1 = x; z0 = z1 = z; }      /* зон нет - от него самого */
    bb[0] = x0; bb[1] = x1; bb[2] = z0; bb[3] = z1;
    const int c[4] = { (x0 - 1500 < x - 9000) ? x0 - 1500 : x - 9000, (x1 + 1500 > x + 9000) ? x1 + 1500 : x + 9000,
                       (z0 - 1500 < z - 9000) ? z0 - 1500 : z - 9000, (z1 + 1500 > z + 9000) ? z1 + 1500 : z + 9000 };
    int best = -1, bd = 0;
    for (int k = 0; k < 4; k++) {                   /* ближний край, за которым точка влезает в s16 (квадраты - в int) */
        const int v = c[k] < -32000 ? -32000 : c[k] > 32000 ? 32000 : c[k];
        const int dd = abs(v - (k < 2 ? x : z));
        const int out = k == 0 ? v < x0 : k == 1 ? v > x1 : k == 2 ? v < z0 : v > z1;
        if (out && dd >= 8500 && (best < 0 || dd < bd)) { best = k; bd = dd; }
    }
    if (best < 0) best = 1;
    const int v = c[best] < -32000 ? -32000 : c[best] > 32000 ? 32000 : c[best];
    *ox = best < 2 ? v : x;
    *oz = best < 2 ? z : v;
}
static void un_log(const uint8_t *r, uint32_t a, int x, int z, const int bb[4]) {
    static uint32_t seen[64];
    static int nseen = 0;
    const uint32_t k = (a - CH_ACT) / 608u << 24 | (uint32_t)r[a + 80u] << 16 | (uint32_t)r[a + 0x3Du] << 8 | r[a + 0x3Cu];
    int i = 0;
    while (i < nseen && seen[i] != k) i++;
    if (i < nseen || nseen >= 64) return;
    seen[nseen++] = k;
    fprintf(stderr, "cheats: unseen - slot %u kind %02X mode %u state %u: Regina shown at %d,%d (real %d,%d), zones x %d..%d z %d..%d,"
            " room %02X%02X%c", (a - CH_ACT) / 608u, r[a + 80u], r[a + 0x3Cu], r[a + 0x3Du], x, z, s_un_x, s_un_z, bb[0], bb[1], bb[2],
            bb[3], r[CH_ROOM + 1u], r[CH_ROOM], 10);
}
/* hle_dispatch.c: перед ходом существа (a0) из цикла; 1 - место Регины подменено, после хода - dc_cheats_call_post */
int dc_cheats_call_pre(CPUState *cpu, uint32_t addr) {
    uint8_t *r;
    (void)addr;
    if (!s_un_want || s_un_on || !cpu || !(r = memory_get_ram_ptr())) return 0;
    const uint32_t a = cpu->gpr[4] & 0x1FFFFFu;
    if (!es_ok(r) || es_slot(r, a) < 0) return 0;
    int x, z, bb[4];
    un_decoy(r, a, &x, &z, bb);
    s_un_x = rd16(r, CH_REGINA + 0x20u);
    s_un_z = rd16(r, CH_REGINA + 0x24u);
    wr16(r, CH_REGINA + 0x20u, x);
    wr16(r, CH_REGINA + 0x24u, z);
    s_un_on = 1;
    un_log(r, a, x, z, bb);
    return 1;
}
void dc_cheats_call_post(CPUState *cpu) {
    uint8_t *r;
    (void)cpu;
    if (!s_un_on) return;
    s_un_on = 0;
    if ((r = memory_get_ram_ptr())) {
        wr16(r, CH_REGINA + 0x20u, s_un_x);
        wr16(r, CH_REGINA + 0x24u, s_un_z);
    }
}

/* debug_server.c: вход в комнату (func_80047BDC) - число копий и процент берутся заново; вход ожидания кадра (func_8008786C) - не
 * больше одной копии за кадр; команды 0x20 / 0x59 / 0x5B / 0x5C - шанс появления, 0x5B - ещё «Идут за дверь»; 0x28 - «Случайные
 * предметы»; func_8006BB1C и func_800614EC - «Предметы не тратятся»; func_8001B4C0 - «Патронов с находки»; func_8001B930 -
 * «Ящики без штекеров»; func_8004D294, func_8004FEE8, func_8002A178 и загрузки списка (func_800554F4) - «Костюм»; func_80077D64,
 * func_8007825C и func_80066F58 - «Открыть бонусы»; func_800614EC - ещё «Бесконечные продолжения»; func_800511D0 - «Стрельба без
 * пауз»; func_80064CD8 - «Вырываться сразу» (захваты); func_80062F94 (сдвиг на вектор) и шаги анимации func_80060B0C, func_800511D0 -
 * «Скорость движения» и «Скорость динозавров»; пока стоит временная правка - каждый вход (её возврат) */
void dc_cheats_entry(CPUState *cpu, uint32_t fn) {
    if (s_cl_busy || !cpu || !g_dc_cheat_hooks) return;
    if (s_rs_n) sp_restore_check(cpu, fn);
    uint8_t *r;
    switch (fn) {
    case 0x80047BDCu:
        s_cl_pending = 1;
        s_sp_pending = 1;
        s_pk_n = 0;
        return;
    case 0x8008786Cu:
        if (!(s_cl_want || s_gh_want) || !(r = memory_get_ram_ptr())) return;
        if (r[CH_SCREEN] == 6) s_cf_door = 1;               /* дверь: снимок вожаков пойдёт за Региной */
        if (s_cl_pending || s_cl_loads != g_savestate_loads) cl_visit(r);
        cl_tick(cpu, r);
        return;
    case 0x80056F0Cu: case 0x800599ECu: case 0x80059D80u: case 0x8005A60Cu:
        if (!(r = memory_get_ram_ptr())) return;
        if (s_sp_want) {
            if (s_sp_pending || s_sp_loads != g_savestate_loads || s_sp_room != sp_room_id(r)) sp_visit(r);
            if (s_sp_pct < 100) {
                if (fn == 0x80056F0Cu) sp_actor(cpu, r);
                else if (fn == 0x8005A60Cu) sp_count(cpu, r);
                else sp_roster(cpu, r, fn == 0x80059D80u);
            }
        }
        if (s_fo_want && fn == 0x80059D80u) fo_follow(cpu, r);
        return;
    case 0x800573F0u:
        if (s_ri_want && (r = memory_get_ram_ptr())) ri_zone(cpu, r);
        return;
    case 0x8006BB1Cu:
        if (s_ii_want && (r = memory_get_ram_ptr())) ii_use(cpu, r);
        return;
    case 0x800614ECu:
        if (!(r = memory_get_ram_ptr())) return;
        if (s_ii_want) ii_revive(cpu, r);
        if (s_ic_want) ic_continue(cpu, r);
        return;
    case 0x8001B4C0u:
        if ((s_pk_want || s_pk_n) && (r = memory_get_ram_ptr())) pk_pick(cpu, r);
        return;
    case 0x8001B930u:
        if (s_fb_want && (r = memory_get_ram_ptr())) fb_open(cpu, r);
        return;
    case 0x8004D294u:
        if (co_env_on() && (r = memory_get_ram_ptr())) co_room(r);
        return;
    case 0x8004FEE8u: case 0x8002A178u:
        if (co_env_on() && (r = memory_get_ram_ptr())) co_reader(cpu, r);
        return;
    case 0x800554F4u:                           /* загрузка игрой: список 0 - CORE.DAT (модель Normal), 10..13 - CORE00..03 */
        { const uint32_t i = cpu->gpr[4] & 0xFFFFu; if (i == 0u || (i >= 10u && i <= 13u)) s_co_have = -1; }
        return;
    case 0x80077D64u:
        if (s_ul_want && (r = memory_get_ram_ptr())) ul_title(cpu, r);
        return;
    case 0x8007825Cu:
        if (s_ul_want && (r = memory_get_ram_ptr())) ul_costume(cpu, r);
        return;
    case 0x80066F58u:
        if (s_ul_want && (r = memory_get_ram_ptr())) ul_bag(cpu, r);
        return;
    case 0x800511D0u:
        if (!(r = memory_get_ram_ptr())) return;
        if ((s_mv_want || s_es_want) && mvl_env_on()) mv_legs(cpu, r, fn);   /* до «Стрельбы без пауз»: стоящий кадр она не трогает */
        if (s_rf_want) rf_step(cpu, r);
        return;
    case 0x80064CD8u:
        if (s_de_want && (r = memory_get_ram_ptr())) gf_mash(cpu, r);
        return;
    case 0x80062F94u:
        if ((s_mv_want || s_es_want) && (r = memory_get_ram_ptr())) mv_move(cpu, r);
        return;
    case 0x80060B0Cu:
        if ((s_mv_want || s_es_want) && mvl_env_on() && (r = memory_get_ram_ptr())) mv_legs(cpu, r, fn);
        return;
    default:
        return;
    }
}

/* ----- раз в кадр игры -----------------------------------------------------------------------------------------------------
 * «Динозавры стоят»: слепок слота (кроме здоровья и полей попадания) возвращается каждый кадр - походка, решения и атака не идут
 * дальше первого кадра, попадания ранят, но не сбивают. Умер, исчез, сменился вид, сцена, дверь, загрузка - слепок снят; пока Регину держит
 * динозавр или она сбита (режим 5), слепки сняты тоже: застывший захват не отпустил бы её. Тиранозавр и не цели (люди) - как
 * в игре. Слепок берётся только в обычной стадии существа (+60 = 1): в стадии 2 (появление, реакция на попадание) игра урона
 * не даёт, и снятый в ней слепок делал существо неуязвимым (раптор слота 32 после загрузки стоял в 2/2, выстрелы не ранили).
 * DC_CHEAT_FREEZE_POS=1 - держать только место и поворот (как actor_hold отладочного порта). */
static uint8_t s_fz[10][608];
static uint8_t s_fz_have[10];
static int s_fz_loads = -1;
static void freeze_release(void) { memset(s_fz_have, 0, sizeof s_fz_have); }
static void freeze_tick(uint8_t *r, int run) {
    static int pos_only = -1;
    if (pos_only < 0) { const char *e = getenv("DC_CHEAT_FREEZE_POS"); pos_only = (e && *e == '1') ? 1 : 0; }
    if (s_fz_loads != g_savestate_loads) { s_fz_loads = g_savestate_loads; freeze_release(); }
    if (!run) { freeze_release(); return; }
    for (uint32_t s = 0; s < 10u; s++) {
        uint8_t *a = r + CH_ACT + 608u * s;
        const int live = (a[48] & 1) && !(a[373] & 0x80) && !trex_at(r, CH_ACT + 608u * s) && rd16(a, 280) > 0;
        if (!live || (s_fz_have[s] && s_fz[s][80] != a[80])) { s_fz_have[s] = 0; continue; }
        if (!s_fz_have[s]) {
            if (a[60] != 1) continue;                           /* дойдёт до обычной стадии - тогда */
            memcpy(s_fz[s], a, 608); s_fz_have[s] = 1;
            static int n = 0;
            if (++n <= 40) fprintf(stderr, "cheats: slot %u (kind %02X) frozen%c", s, a[80], 10);
            continue;
        }
        if (pos_only) {
            static const uint16_t offs[] = { 0x20, 0x22, 0x24, 0x2A, 0x34, 0x36, 0x38, 0x13C, 0x13E };
            for (unsigned i = 0; i < sizeof offs / sizeof offs[0]; i++) { a[offs[i]] = s_fz[s][offs[i]]; a[offs[i] + 1] = s_fz[s][offs[i] + 1]; }
            continue;
        }
        /* по игре живут здоровье (+280), флаги попадания (+286, 0x80 - «попадание ждёт») и сведения о выстреле (+416): выстрел
         * кладёт попадание в запись, урон применяет ход самого существа в следующем кадре (0x8002FAAC снимает флаг и зовёт
         * обработчик) - слепок между кадрами стирал попадание, и замороженные были неуязвимы */
        static const uint16_t keep[][2] = { { 280, 282 }, { 286, 287 }, { 416, 418 } };
        uint32_t from = 0;
        for (unsigned i = 0; i < sizeof keep / sizeof keep[0]; i++) {
            memcpy(a + from, s_fz[s] + from, keep[i][0] - from);
            from = keep[i][1];
        }
        memcpy(a + from, s_fz[s] + from, 608u - from);
    }
}

/* 02.11 ночь (игрок: «сначала выбрал все оружие... потом выбрал только лучшее. Все оружие не пропало, то есть не было заменено»):
 * «Только лучшее» оставляет у каждого класса лучший вариант, как улучшение в самой игре: младшие варианты (биты 0x02EE) уходят -
 * в мире, сценарий не держит; оружие в руках - когда она возьмёт другое. Патроны у класса общие, ничего не теряется. Выключение
 * оружие не забирает, как было (учёт «что выдал чит» общий на все сейвы забрал бы у игрока своё в другом сейве).
 * DC_CHEAT_AW_TAKE=0 - как было (только выдаёт) */
static int aw_env_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CHEAT_AW_TAKE"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static unsigned aw_in_hand(const uint8_t *r) {   /* бит оружия в руках: 0xB94CC - класс (1 дробовик, 2 пистолет, 3 гранатомёт) и вариант */
    const int w = r[CH_WEAPON], c = w >> 4, base = c == 1 ? 1 : c == 2 ? 5 : c == 3 ? 9 : 0;
    const int b = base ? base + (w & 0xF) : 0;
    return (b >= 1 && b <= 10) ? 1u << b : 0u;
}

void dc_cheats_tick(void) {
    if (!dc_cheats_enabled()) return;
    const unsigned now = SDL_GetTicks();
    static unsigned last = 0;
    unsigned dt = last ? now - last : 0;
    last = now;
    if (dt > 100u) dt = 100u;
    ch_file_tick(now);   /* 15.11.2026 (P3): не раз в секунду, а когда файл могли поменять */
    uint8_t *r = memory_get_ram_ptr();
    if (!r) return;
    if (s_exe_ok < 0) {                         /* 02.11: образ - USA v1.1? (s_exe_sig) */
        s_exe_ok = exe_check(r);
        if (s_exe_ok < 0) return;
        fprintf(stderr, s_exe_ok ? "cheats: the game's code checked - cheats on%c"
                                 : "cheats: the game's code is not the one known - no cheats (DC_CHEATS_ANY_EXE=1 - no check)%c", 10);
        recalc();
        if (!s_exe_ok) { write_caps(); return; }
    }
    const int scr = r[CH_SCREEN];
    co_tick(r, scr);                            /* «Костюм»: какой в RAM (и при выключенных читах - вернуть свой) */
    ul_tick(r);                                 /* «Открыть бонусы»: бит Operation Wipe Out - после выбора костюма назад */
    const int ingame = on() && (scr == 3 || scr == 5);
    const int run = ingame && !scripted(r);
    static float regen_acc = 0.f;
    if (!ingame) { regen_acc = 0.f; freeze_tick(r, 0); return; }
    if (ev_on(CH_DANGER_ESCAPE) && de_env_on()) de_tick(r);   /* «Вырываться сразу»: и в сцене - DANGER идёт в сценах */

    /* Регина: всегда полное и восстановление */
    {   int hp = rd16(r, CH_HP);
        const int mx = rd16(r, CH_HP_MAX);
        if (hp > 0 && mx > 0 && hp < mx) {
            if ((int)(ev(CH_HEALTH) + .5f) == 1) hp = mx;
            else if (ev(CH_REGEN) > 0.f && run) {
                regen_acc += (float)mx * ev(CH_REGEN) * .01f * (float)dt * .001f;   /* 02.11: % полного в секунду */
                const int add = (int)regen_acc;
                if (add > 0) { regen_acc -= (float)add; hp = hp + add > mx ? mx : hp + add; }
            }
            if (hp != rd16(r, CH_HP)) wr16(r, CH_HP, hp);
        } else regen_acc = 0.f;
    }
    /* «Без кровотечения» (02.11; договор: «снимать признак каждый кадр»): бит 0x04 слова флагов Регины (+448, G+0x1BFC) и таймер
     * +0x1E8. Ход Регины func_8004D480: пока бит стоит - таймер -1 за кадр, раз в 18 кадров здоровье -1 (не ниже 1), капли крови;
     * таймер кончился - 0 и бит снят. Гемостат и Med. Pak L (func_8006BCD4) снимают бит; без бита гемостат не тратится. Чит
     * кончает кровотечение так же, как сама игра */
    if (ev_on(CH_NO_BLEED) && nb_env_on() && (r[CH_RFLAGS] & 4u)) {
        const int left = rd16(r, CH_BLEED_T);
        r[CH_RFLAGS] &= (uint8_t)~4u;
        wr16(r, CH_BLEED_T, 0);
        static int nlog = 0;
        if (nlog++ < 24) fprintf(stderr, "cheats: no bleeding - bleeding ended (%d frames were left, hp %d)%c", left, rd16(r, CH_HP), 10);
    }
    /* всё оружие и все карты: держится, пока чит включён. 02.11 (студия): 2 - только лучшее, своё оружие остаётся. Бит i -
     * предмет i таблицы 0x800A576C: 1 дробовик, 2 Custom, 3 с прикладом, 4 Custom с прикладом, 5 пистолет, 6 с прицелом,
     * 7 Custom, 8 Custom с прицелом, 9 гранатомёт, 10 Custom; лучшее - 4, 8, 10 */
    /* 02.11: при закрытом меню - меню листает значения по кругу и применяет сразу, а выданное остаётся: считается только
     * значение, на котором игрок остановился */
    /* 02.11 ночь: «Только лучшее» и убирает младшие варианты (aw_*) */
    if (ev_on(CH_ALL_WEAPONS) && !dc_menu_is_open()) {
        const int best = ev(CH_ALL_WEAPONS) > 1.5f;
        const unsigned wb = (uint16_t)rd16(r, CH_WEAPONS);
        unsigned nw = wb | (best ? 0x0510u : 0x07FEu);
        if (best && aw_env_on() && run && scr == 3) nw &= ~(0x02EEu & ~aw_in_hand(r));
        static int n = 0;
        if (nw != wb) {
            wr16(r, CH_WEAPONS, (int)nw);
            if (++n <= 40) fprintf(stderr, "cheats: %s (bits %04X -> %04X)%c", best ? "the best weapons" : "all weapons", wb, nw, 10);
        }
    }
    if (ev_on(CH_ALL_MAPS)) {
        int give = 0;
        for (uint32_t i = 0; i < 12u; i++) if (r[CH_MAPS + i] != 0xFF) { r[CH_MAPS + i] = 0xFF; give = 1; }
        if (give) fprintf(stderr, "cheats: all maps%c", 10);
    }
    /* «Бесконечный гранатомёт» и счёт «Бесконечных продолжений»: в мире, сценарий не держит, меню закрыто (меню листает значения и
     * применяет сразу) */
    if (run && scr == 3 && !dc_menu_is_open()) {
        if (ev_on(CH_INF_GL) && ig_env_on()) ig_give(r);
        if (s_ic_want) ic_floor(r);
    }
    /* «Патронов с находки»: первое содержимое аварийных ящиков */
    if (s_pk_want && scr == 3 && !dc_menu_is_open()) pk_boxes(r);
    if (ev_on(CH_FREEZE)) freeze_tick(r, run && r[CH_MODE] != 5);
    else freeze_tick(r, 0);
}
