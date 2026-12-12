/* ===== БЫСТРЫЕ СЛОТЫ: ОРУЖИЕ, ПАТРОНЫ, ПЕРЕЗАРЯДКА, ЛЕЧЕНИЕ КНОПКОЙ (04.11.2026) ==================================================
 * GitHub #19 (ChrisLynn94, «Modernize how equipping weapons work»): смена патронов и оружия на ходу, кнопка перезарядки, «то же для
 * лечения». План игрока 03.11 (задачи 6-8): как в ремейках RE - оружие на крестовине (Modern) влево / вправо, колесо мыши и 1-4,
 * патроны - крестовина вниз / T, лечение - вверх / H, перезарядка в прицеле - X геймпада / R; всё переназначается в Controls.
 * 04.11 вечер (игрок: полоса слотов вертикальная, «нажимаешь там вверх-вниз, это переключаешь»): оружие - крестовина вверх / вниз,
 * лечение - влево, патроны - вправо (dc_binds.c, DC_QS_PAD_UPDOWN=0 - как было); полоса - ниже, «ПОЛОСА БЫСТРЫХ СЛОТОВ».
 * Слоты - оружие Регины (биты CH_WEAPONS) по порядку: пистолеты, дробовики, гранатомёты. Смена - кодом игры, как выход из
 * инвентаря (func_80066BEC): оружие в руках, набор движений и оверлей (func_8004FEE8, грузит с диска и ждёт), слово Регины +60 = 1
 * и поза (func_800539DC(R, 0, 1, 0)), счёт патронов сумки (func_8006AC78). Заряженное считается и в сумке, поэтому при смене ничего
 * не переносится. Патроны - пара {счёт, вид} класса оружия (+580 Регины) = {0, новый вид} и тот же код игры (движения зависят от
 * вида: дротики у дробовика); в прицеле она сразу перезаряжается. Перезарядка: игра сама перезаряжает пустое оружие по ✕ в
 * прицеле - счёт 0 и ✕ игры на 6 кадров (g_dc_qslot_fire, main.cpp); долив = min(магазин, сумка), магазин запоминается по первому
 * доливу меньше сумки - полный магазин потом не перезаряжается. Лечение - обработчик игры func_8006BCD4(a1 = запись свойств
 * предмета): кровотечение - гемостат, иначе Med. Pak L; рана до 300 - S, иначе M, L, S; при успехе минус один из ячейки (на 0 сумка
 * сжимается, как у игры). Вызовы кода игры - в потоке игры, в конце такта главной задачи (вход func_80020784 из 0x80047944,
 * debug_server.c): загрузка оружия уступает кадры главному потоку и ждёт диск, как при выходе из инвентаря (из ожидания кадра
 * func_8008786C - главного потока - уступать некому, игра вставала). Не работает в сценах, на лестнице, в захвате, при выстреле и
 * перезарядке: только мир, управление (режим 1), стойки 0, 1, 5 и прицел без выстрела. Только USA v1.1 (сверка кода).
 * game.quickslots (GAME -> Quick Slots), DC_QUICKSLOTS=0 - как в оригинале. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <SDL.h>
#include "cpu_state.h"
#include "gpu.h"
#include "pgxp_addr.h"                         /* 25.11 вечер: psx_rb_f/psx_wb_f - файл оружия из памяти (DC_QS_WMEM) */

extern uint8_t *memory_get_ram_ptr(void);
extern void dc_osd(const char *fmt, ...);
extern int dc_menu_is_open(void);

/* ⭐ 02.12.2026 ночь (игрок: «лечение убери. Ну, пока что. Просто выключи лечение»; «вот эти всплывающие надписи слева сверху
 * о том, что там переключились на другие патроны или нельзя там перезарядиться... не нужны при механике оружия»):
 * - быстрое лечение выключено: кнопка ничего не делает (dc_qslot_request), строки Quick Heal в Controls скрыты (main.cpp
 *   opt_row_visible); DC_QS_HEAL_OFF=0 - лечение как было;
 * - строки OSD быстрых слотов (оружие и патроны, «no ammo», «no other ammo», «no spare ammo», «magazine full», «Aim to reload»,
 *   лечение) не выводятся - смену показывают полоса слотов, плашка патронов и сама Регина; DC_QS_OSD_OFF=0 - строки как были. */
static int s_qs_heal_off = -1, s_qs_osd_off = -1;
int dc_qslot_heal_off(void) {
    if (s_qs_heal_off < 0) {
        const char *e = getenv("DC_QS_HEAL_OFF");
        s_qs_heal_off = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "quickslots: Quick Heal %s (DC_QS_HEAL_OFF=0 - on, as before)\n",
                s_qs_heal_off ? "off: its button does nothing, its Controls rows are hidden" : "on");
    }
    return s_qs_heal_off;
}
static int qs_osd_off(void) {
    if (s_qs_osd_off < 0) {
        const char *e = getenv("DC_QS_OSD_OFF");
        s_qs_osd_off = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "quickslots: on-screen lines %s (DC_QS_OSD_OFF=0 - shown, as before)\n", s_qs_osd_off ? "off" : "on");
    }
    return s_qs_osd_off;
}
#define qs_osd(...) do { if (!qs_osd_off()) dc_osd(__VA_ARGS__); } while (0)
extern int dc_stairs_drive_now(void);           /* 25.11.2026 поздно: dc_stairs.c (DC_STAIRS_PLAY) - лестницу ведём мы, в режиме 1: слоты закрыты */
extern void func_8004FEE8(CPUState *cpu);
extern void func_800539DC(CPUState *cpu);
extern void func_8006AC78(CPUState *cpu);
extern void func_8006BCD4(CPUState *cpu);
extern void func_8005C9A4(CPUState *cpu);       /* звук игры (a0 - объект, 0 - интерфейс; a1 - номер) */
#ifndef DCME_RELEASE
extern void dc_spu_se_solo_window(int open);    /* spu.c: DC_SE_SOLO - запись звуков игры чистыми */
#endif

#define QS_SCREEN   0xB7878u                    /* экран: 3 - мир */
#define QS_MODE     0xB92C8u                    /* режим Регины: 1 - управление */
#define QS_SCENE    0xB8F30u                    /* бит 0x04 - сцена */
#define QS_HOLD     0xB7890u                    /* GS+64: бит 0x04 - скрипт держит Регину */
#define QS_REG      0xB928Cu                    /* Регина (G + 6716); стойка - байты +0x3C..+0x3F */
#define QS_HP       (QS_REG + 280u)             /* s16, максимум следом */
#define QS_RFLAGS   (QS_REG + 448u)             /* бит 0x04 - кровотечение */
#define QS_WEAPON   (QS_REG + 576u)             /* 0xB94CC: класс << 4 | вариант (1 дробовик, 2 пистолет, 3 гранатомёт) */
#define QS_AMMO     (QS_REG + 580u)             /* 0xB94D0: пары {счёт, вид} классов 1, 2, 3; вид FF - не заряжали */
#define QS_INV      0xC16FCu                    /* сумка: ячейки {предмет, число, флаги, 0}; патроны - 0x10 + вид */
#define QS_INV_CAP  0xC132Eu                    /* G + 0x9ADE: ячеек */
#define QS_WEAPONS  0xC13D8u                    /* u16: биты оружия (1-4 дробовик, 5-8 пистолет, 9-10 гранатомёт) */
#define QS_ATTR     0xA576Cu                    /* свойства предметов, 12 байт: +2 класс оружия (0x20 - пистолет от варианта 2) */

/* ⭐ 12.12.2026 (игрок: «Во всех версиях, помимо английской, должно все работать так же, как и в английской»): адреса кода
 * сверки - полные (0x80...), их переносит на другие диски tools\make_version.py картой кода (7 из 9 команд вокруг - те же);
 * пятизначные он видел только картой данных, и на любом другом диске слоты молча выключались. Слово сверяется как в
 * make_version.py eqv(): у j/jal - только код операции, у команд с полем-числом - верхние 16 бит (ссылки на данные
 * переведённого exe другие). Данные (свойства 9mm) - пятизначный адрес, карта данных, как было. */
static const struct { uint32_t a, w; } s_qs_sig[] = {
    { 0x8004FEE8u, 0x27BDFFD0u }, { 0x8004FEECu, 0xAFB50024u },   /* func_8004FEE8 - движения и оверлей оружия */
    { 0x800539DCu, 0x27BDFFD8u }, { 0x800539E0u, 0xAFB00010u },   /* func_800539DC - поза */
    { 0x8006AC78u, 0x27BDFFE8u }, { 0x8006AC7Cu, 0x3C02800Cu },   /* func_8006AC78 - счёт патронов сумки */
    { 0x8006BCD4u, 0x27BDFFE8u }, { 0x8006BCD8u, 0x3C061F80u },   /* func_8006BCD4 - лечение */
    { 0x80020784u, 0x27BDFFE8u }, { 0x80047940u, 0x24040001u },   /* func_80020784 - уступить кадр, его вызов в главной задаче */
    { 0xA5874u, 0x06022250u },                                    /* свойства 0x16 (9mm) */
};
static int qs_sig_eqv(uint32_t got, uint32_t want) {               /* как eqv() в make_version.py */
    if (got == want) return 1;
    const uint32_t op = want >> 26;
    if (op != got >> 26) return 0;
    if (op == 2u || op == 3u) return 1;
    if ((op >= 0x08u && op <= 0x0Fu) || (op >= 0x20u && op <= 0x2Eu) || (op >= 0x30u && op <= 0x3Bu)) return (got >> 16) == (want >> 16);
    return 0;
}

enum { QS_OP_NEXT = 1, QS_OP_PREV, QS_OP_SLOT, QS_OP_AMMO, QS_OP_RELOAD, QS_OP_HEAL, QS_OP_SE };   /* QS_OP_SE - порт: звук arg */

int g_dc_quickslots = 1;                        /* строка меню GAME (main.cpp) */
volatile int g_dc_qslot_pending = 0;            /* debug_server.c: dc_qslot_frame на входе func_8008786C */
volatile int g_dc_qslot_fire = 0;               /* main.cpp: ✕ игры ещё столько кадров */
static int s_qs_on = -1;                        /* DC_QUICKSLOTS и сверка кода; 0 - нет */
static volatile int s_op = 0, s_arg = 0;
static int s_busy = 0;
static uint8_t s_cap[64];                       /* магазин по байту оружия, 0 - ещё не знаем */
static int s_watch = 0, s_watch_w = 0, s_watch_tot = 0;   /* после перезарядки - ждём долива */
static int s_aim_reload = 0;                    /* после смены патронов в прицеле - перезарядить, как встанет в прицел */

/* ===== СМЕНА ОРУЖИЯ ЗА ПАРУ КАДРОВ (04.11.2026 вечер, слот 36) =================================================================
 * Игрок: «когда слишком быстро мышку крутишь... Регина визуально начинает лагать... ограничить скорость переключения»; «при смене
 * оружия перекрестие просто пропадает... когда Регина в прицел входит - новое появляется»; «камера резко сбрасывается... скачок»;
 * «правый стик в сторону - камера моментально поворачивается»; «Регина останавливалась, но резких скачков камеры не хотелось бы»;
 * «нельзя просто парой кадров деспавнить старое оружие и позу и спавнить новое?». Замер (probe_qs36.py, копия слота 36):
 * func_8004FEE8 читает движения и оверлей оружия с диска ~12 кадров игры, поток CD включал ускорение загрузок (main.cpp
 * ff_trigger), и окно с хвостом DC_FF_TAIL (~31 кадр) шло без темпа за ~60 мс: остановка Регины, выход камеры из прицела и
 * поворот правым стиком («рад за кадр») проскакивали разом. Теперь:
 *  - ускоряются только кадры самой загрузки (dc_qslot_loading - пока идёт func_8004FEE8, задача игры стоит и ничего не
 *    двигается): на экране 1-2 кадра; хвоста DC_FF_TAIL после неё нет, и дочитывание привода сразу после неё ускорение не
 *    включает (dc_qslot_cd_quiet); DC_QS_FF=0 - как было (окно с хвостом). ⛔ Быстрые сектора CD (опыт 04.11 вечер, 8000 тактов
 *    только на файл оружия) вешают загрузчик DC навсегда, как и общий DC_FAST_LOAD - не делать;
 *  - Регина останавливается: замок пада nOTS на смену и его хвост DC_CUT_LOCK_TAIL (main.cpp, dc_qslot_hold_pad) - как и было
 *    при ускорении, только в обычном темпе;
 *  - камера держит прицел или бег, пока идут смена и замок (dc_qslot_cam_hold, memory.c): без отъезда и наезда; DC_QS_CAM_HOLD=0;
 *  - перекрестие спрятано с нажатия до конца замка (dc_qslot_xhair_hide), потом - новое, как обычно; DC_QS_XHAIR_HOLD=0;
 *  - сразу после загрузки игра 2-4 развёртки шлёт кадр без мира (очистка и текст) - он выходил чёрным; пока идёт смена и 10
 *    развёрток после неё, такой кадр не показывается, на экране прежняя картинка (dc_qslot_hold_picture, main.cpp); DC_QS_PIC_HOLD=0;
 *    и эти развёртки тоже идут ускоренно, до первого кадра с миром игры (dc_qslot_ff_post): смена - за пару кадров; DC_QS_FF_POST=0;
 *  - смены не чаще DC_QS_GAP (0.3 с): первое нажатие - сразу, следующие копятся (выделение полосы идёт за ними), взятие - через
 *    DC_QS_GAP после прошлой смены и 0.12 с после последнего нажатия; DC_QS_GAP=0 - каждое нажатие. */
extern uint64_t s_frame_count;                  /* debug_server.c: развёртки */
extern int dc_qs_input_aim(void);               /* main.cpp: прицел нажат (мышь, курок, порт) */
extern int dc_qs_input_move(void);              /* main.cpp: направление нажато */
extern int dc_qs_pad_locked(void);              /* main.cpp: замок пада nOTS (сцена, загрузка, хвост) */
static double s_qs_gap = -1.0, s_qs_settle = 0.12;
static int s_qs_ff = 1, s_qs_camhold = 1, s_qs_xhold = 1, s_qs_pichold = 1, s_qs_ffpost = 1;
static int s_qs_want = -1;                      /* отложенная цель - байт оружия; -1 - нет */
static double s_qs_rq_t = -1e9, s_qs_eq_t = -1e9, s_qs_want_t = 0.0;
static uint64_t s_qs_eq_f = 0;                  /* развёртка, когда взято оружие */
static int s_qs_eq_n = 0, s_qs_loading = 0;
static int s_ch = 0; static double s_ch_t = 0.0;   /* камера: 2 - держать прицел, 1 - бег */
static int s_xh = 0; static double s_xh_t = 0.0;   /* перекрестие: 1 - смена запрошена, 2 - оружие взято */
/* ⭐ 10.12.2026 (игрок, слот 20: «перекрестие сначала меняется на переключенное оружие, потом меняется обратно на предыдущее
 * оружие, потом снова меняется на переключенное... меняешь оружие, оно подгрузилось, появляется его перекрестие. Все»; «это ты
 * уже фиксил, но оно вернулось»). Вернулось с DC_QS_WMEM (25.11): файл оружия раскладывается из памяти, загрузка - 0 развёрток,
 * и оружие берётся в ту же развёртку, что и нажатие. Замок пада этой смены (dc_qslot_hold_pad) ставит слой ввода только на
 * следующей развёртке, а правило 04.11 снимало скрытие, как только оружие взято и замка нет: замер (копия слота 20, его
 * настройки, кадры DC_PRESDUMP) - 4 развёртки новые дуги при старом пистолете в старой стойке, потом 17 развёрток без
 * перекрестия (замок с хвостом, стойка сброшена), потом дуги снова. Теперь скрытие держится и в окне, где замок смены
 * вот-вот встанет (qs_eq_lock_window - то же окно, что у dc_qslot_hold_pad): перекрестие прошлого оружия до нажатия, дальше
 * ничего, новое - когда она снова входит в прицел после замка. DC_QS_XHAIR_EQ=0 - как было. */
static int s_qs_xheq = 1;
static int qs_eq_lock_window(void);
/* ===== 12.11.2026 вечер (C2): СМЕНА НА ХОДУ - СНАЧАЛА ОСТАНОВКА =============================================================
 * Игрок (слот 1): «...ее саму модельку Mesh не одним кадром переводить в дефолтное идол состояние, а все-таки плавнее и с той
 * анимации, в которой она была... Это еще и на камеру действует, она резко останавливается». Замер (WORK_2026-11-12_WAVE\c2\
 * c2_probe.py, копия слота 1): смена на ходу обрывала шаг - корень 54 ед. за такт -> 0 в один такт (func_800539DC ставит
 * стойку), а камера держит её место жёстко и вставала так же. Обычная остановка (отпустил стик) - своя анимация игры: ещё 6-7
 * тактов ход корня ~50 ед. Теперь на ходу (идёт, бежит или ещё доезжает остановкой - место сменилось за такт: +0x20/+0x24
 * против копий прошлого такта +0x34/+0x38) смена ждёт, пока она встанет: замок пада (dc_qslot_hold_pad) - игра играет свою
 * остановку, камера идёт за ней, как при обычной; встала - оружие берётся; не дольше DC_QS_STOP_MAX развёрток (40). Только с
 * камерой nOTS (замок пада есть только там). DC_QS_STOP_FIRST=0 - как было. Поза после смены - pt_anim.c (DC_QS_POSE_BLEND). */
#define QS_POSX  (QS_REG + 0x20u)               /* 0xB92AC: место X (s16) */
#define QS_POSZ  (QS_REG + 0x24u)               /* 0xB92B0: место Z */
#define QS_PREVX (QS_REG + 0x34u)               /* 0xB92C0: X прошлого такта */
#define QS_PREVZ (QS_REG + 0x38u)               /* 0xB92C4: Z прошлого такта */
extern int dc_nots_active(void);                /* memory.c: камера nOTS (с ней - замок пада main.cpp) */
static int s_qs_stopfirst = 1, s_qs_stop_max = 40;
static int s_qs_stop_w = -1;                    /* оружие ждёт её остановки; -1 - нет */
static uint64_t s_qs_stop_f = 0;                /* развёртка, с которой ждёт */
static uint64_t s_qs_eq_f0 = 0;                 /* развёртка начала последней смены (до загрузки) - pt_anim.c */

static double qs_t(void) { return (double)SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency(); }
static void qs_opts(void) {
    if (s_qs_gap >= 0.0) return;
    const char *e = getenv("DC_QS_GAP");
    s_qs_gap = e ? atof(e) : 0.3;
    if (s_qs_gap < 0.0) s_qs_gap = 0.0;
    e = getenv("DC_QS_FF");         s_qs_ff = (e && *e == '0') ? 0 : 1;
    e = getenv("DC_QS_CAM_HOLD");   s_qs_camhold = (e && *e == '0') ? 0 : 1;
    e = getenv("DC_QS_XHAIR_HOLD"); s_qs_xhold = (e && *e == '0') ? 0 : 1;
    e = getenv("DC_QS_PIC_HOLD");   s_qs_pichold = (e && *e == '0') ? 0 : 1;
    e = getenv("DC_QS_FF_POST");    s_qs_ffpost = (e && *e == '0') ? 0 : 1;
    fprintf(stderr, "quickslots: switch gap %.2f s, load-only fast-forward %d (+frames before the world %d), camera hold %d, crosshair hold %d, picture hold %d\n",
            s_qs_gap, s_qs_ff, s_qs_ffpost, s_qs_camhold, s_qs_xhold, s_qs_pichold);
    e = getenv("DC_QS_XHAIR_EQ");   s_qs_xheq = (e && *e == '0') ? 0 : 1;
    fprintf(stderr, s_qs_xheq ? "quickslots: the crosshair hold also covers the vblanks before the switch's own pad lock starts "
                                "(a weapon taken at once): no new crosshair over the old stance, it shows when she aims again "
                                "(DC_QS_XHAIR_EQ=0 - as before)\n"
                              : "quickslots: the crosshair hold ends when the weapon is taken and no pad lock is on (DC_QS_XHAIR_EQ=0, as before)\n");
    e = getenv("DC_QS_STOP_FIRST"); s_qs_stopfirst = (e && *e == '0') ? 0 : 1;
    e = getenv("DC_QS_STOP_MAX");
    if (e) { s_qs_stop_max = atoi(e); if (s_qs_stop_max < 2) s_qs_stop_max = 2; if (s_qs_stop_max > 120) s_qs_stop_max = 120; }
    fprintf(stderr, s_qs_stopfirst ? "quickslots: a weapon switch on the move first lets her stop by the game's own stop, then takes the weapon "
                                     "(at most %d vblanks; DC_QS_STOP_FIRST=0 - at once, as before)\n"
                                   : "quickslots: a weapon switch on the move takes the weapon at once (DC_QS_STOP_FIRST=0; %d)\n", s_qs_stop_max);
}

static const char *const s_ammo_name[11] = {
    "SG Bullets", "Slag Bullets", "Anesthetic Dart S", "Anesthetic Dart M", "Anesthetic Dart L", "Poison Dart",
    "9mm Parabellum", "40S&W Bullets", "Grenade Bullets", "Heat Bullets", "Endless Grenades",
};

static uint32_t rd32(const uint8_t *r, uint32_t a) {
    return (uint32_t)r[a] | ((uint32_t)r[a + 1] << 8) | ((uint32_t)r[a + 2] << 16) | ((uint32_t)r[a + 3] << 24);
}
static int rd16(const uint8_t *r, uint32_t a) { return (int16_t)(r[a] | (r[a + 1] << 8)); }
/* 12.11 вечер (C2): идёт, бежит или стоит, но ещё доезжает остановкой (место сменилось за последний такт); прицел - нет */
static int qs_moving(const uint8_t *r) {
    const int act = r[QS_REG + 0x3Du];
    if (act == 1 || act == 5) return 1;
    return act == 0 && (rd16(r, QS_POSX) != rd16(r, QS_PREVX) || rd16(r, QS_POSZ) != rd16(r, QS_PREVZ));
}

static int qs_ready(const uint8_t *r) {
    if (s_qs_on < 0) {
        const char *e = getenv("DC_QUICKSLOTS");
        if (e && *e == '0') { s_qs_on = 0; fprintf(stderr, "quickslots: off (DC_QUICKSLOTS=0)\n"); }
        else {
            if (!rd32(r, s_qs_sig[0].a & 0x1FFFFFu)) return 0;  /* exe ещё не в RAM */
            s_qs_on = 1;
            for (unsigned k = 0; k < sizeof s_qs_sig / sizeof s_qs_sig[0]; k++)
                if (!qs_sig_eqv(rd32(r, s_qs_sig[k].a & 0x1FFFFFu), s_qs_sig[k].w)) {
                    if (s_qs_on) fprintf(stderr, "quickslots: the code at %08X is not the one known (%08X, USA v1.1 %08X)\n",
                                         (unsigned)(s_qs_sig[k].a | 0x80000000u), (unsigned)rd32(r, s_qs_sig[k].a & 0x1FFFFFu),
                                         (unsigned)s_qs_sig[k].w);
                    s_qs_on = 0;
                }
            fprintf(stderr, s_qs_on ? "quickslots: on (the code checked; DC_QUICKSLOTS=0 - off)\n"
                                    : "quickslots: off - the game's code is not the one known\n");
        }
    }
    return s_qs_on == 1 && g_dc_quickslots;
}

/* ⭐ 16.11.2026 (игрок, слот 49: «попробуй переключить оружие - переключения не будет, вместо этого Регина будет ходить; оно
 * включается то ли через время, то ли при определённом нажатии кнопок»). 0x800B8F30 - байт +356 актёра в слоте 8: в сценах
 * там напарник (03 -> 07 -> 02), а в слоте 49 - копия динозавра «Числа динозавров» (байт 05): бит 0x04 поднят без сцены.
 * Слоты читали бит сырым - «сцена»: крестовина уходила ходьбе, смены не было, пока динозавр не сменит состояние. Теперь
 * бит - через dc_scene_bit (memory.c, 02.11: динозавр в слоте 8 - не сцена), как у читов, камеры и захвата.
 * DC_QS_SCENE8=0 - как было (сырой бит). */
extern int dc_scene_bit(const uint8_t *r);
static int qs_scene(const uint8_t *r) {
    static int en = -1;
    if (en < 0) { const char *e = getenv("DC_QS_SCENE8"); en = (e && *e == '0') ? 0 : 1; }
    return en ? dc_scene_bit(r) : (r[QS_SCENE] & 4) != 0;
}

/* main.cpp: кнопки геймпада, назначенные и ходьбе, и слотам (крестовина Modern), в живом мире идут слотам */
int dc_qslot_world(void) {
    const uint8_t *r = memory_get_ram_ptr();
    return r && qs_ready(r) && r[QS_SCREEN] == 3 && !qs_scene(r);
}

static const char *qs_weapon_name(int w) {
    const int c = w >> 4;
    return c == 1 ? "Shotgun" : c == 2 ? "Handgun" : c == 3 ? "Grenade Gun" : "Weapon";
}
static uint32_t qs_pair(int w) { return QS_AMMO + 2u * (uint32_t)((w >> 4) - 1); }

/* оружие Регины по порядку слотов: пистолеты, дробовики, гранатомёты */
static int qs_weapons(const uint8_t *r, uint8_t *w) {
    static const struct { int cls, b0, n; } order[3] = { { 2, 5, 4 }, { 1, 1, 4 }, { 3, 9, 2 } };
    const unsigned bits = (unsigned)(r[QS_WEAPONS] | r[QS_WEAPONS + 1] << 8);
    int n = 0;
    for (int g = 0; g < 3; g++)
        for (int v = 0; v < order[g].n; v++)
            if (bits & (1u << (order[g].b0 + v))) w[n++] = (uint8_t)(order[g].cls << 4 | v);
    return n;
}

static int qs_bag_cap(const uint8_t *r) { const int c = r[QS_INV_CAP]; return c > 16 ? 16 : c; }
static int qs_bag_count(const uint8_t *r, int id) {
    int n = 0;
    for (int i = 0, cap = qs_bag_cap(r); i < cap; i++) if (r[QS_INV + 4u * i] == id) n += r[QS_INV + 4u * i + 1];
    return n;
}
static int qs_cell(const uint8_t *r, int id) {
    for (int i = 0, cap = qs_bag_cap(r); i < cap; i++) if (r[QS_INV + 4u * i] == id && r[QS_INV + 4u * i + 1]) return i;
    return -1;
}
/* 04.11.2026 (игрок: «перезарядка, кажется, не работает»): заряжает игра по СВОЕМУ счёту патронов - u16 на вид, 0x800C60C8 +
 * 2 * (предмет - 0x10): func_80050B4C(Регина, класс) ставит заряженное = min(магазин, счёт) (магазин пистолета: 9mm 17, 40S&W 15);
 * счёт строит из сумки func_8006AC78 (инвентарь, находки, смена оружия), выстрел его убавляет. Ячейки сумки, поменянные мимо игры
 * (читы: Give, бесконечные патроны), его не трогали: в слоте 0 игрока счёт 9mm был 1 при 7 в сумке, и R заряжал 1 патрон (и
 * запоминал магазин 1). Перед перезарядкой и после Give счёт - заново из сумки, как цикл func_8006AC78, без её func_80050D20 (та
 * сразу заряжает всё оружие). Только USA v1.1 (зовут после сверки кода). Возврат - сколько видов поправлено. DC_QS_POOL_SYNC=0 -
 * как было */
#define QS_POOL     0xC60C8u
int dc_qslot_pool_sync(uint8_t *r) {
    static int en = -1, nlog = 0;
    if (en < 0) { const char *e = getenv("DC_QS_POOL_SYNC"); en = (e && *e == '0') ? 0 : 1; }
    if (!en || !r) return 0;
    int t[11] = { 0 }, n = 0;
    for (int i = 0, cap = qs_bag_cap(r); i < cap; i++) {
        const int id = r[QS_INV + 4u * i];
        if (id >= 0x10 && id <= 0x1A) t[id - 0x10] += r[QS_INV + 4u * i + 1];
    }
    for (int k = 0; k < 11; k++) {
        const uint32_t a = QS_POOL + 2u * (uint32_t)k;
        const int was = r[a] | r[a + 1] << 8;
        if (was == t[k]) continue;
        if (nlog++ < 40) fprintf(stderr, "quickslots: the game's ammo count %02X %d -> %d (from the bag)\n", 0x10 + k, was, t[k]);
        r[a] = (uint8_t)t[k]; r[a + 1] = (uint8_t)(t[k] >> 8);
        n++;
    }
    return n;
}
/* вид патронов k (предмет 0x10 + k) подходит оружию w: класс в свойствах; 40S&W (0x20) - пистолет от варианта 2, как func_8004FEE8 */
static int qs_kind_ok(const uint8_t *r, int w, int k) {
    const uint8_t *a = r + QS_ATTR + 12u * (uint32_t)(0x10 + k);
    if ((a[2] & 0x0F) != (w >> 4)) return 0;
    return !(a[2] & 0x20) || (w & 3) >= 2;
}

/* можно ли сейчас: мир, управление, стойка 0 / 1 / 5 или прицел без выстрела (aim - только прицел) */
static int qs_can(const uint8_t *r, int aim) {
    if (r[QS_SCREEN] != 3 || r[QS_MODE] != 1 || qs_scene(r) || (r[QS_HOLD] & 4) || dc_stairs_drive_now()) return 0;
    const uint8_t *s = r + QS_REG + 0x3Cu;
    if (s[0] != 1) return 0;
    const int steady = (s[1] == 6 && s[2] == 1);
    return aim ? steady : (steady || s[1] == 0 || s[1] == 1 || s[1] == 5);
}
static int qs_aiming(const uint8_t *r) { return qs_can(r, 1); }

static void qs_call(CPUState *cpu, void (*fn)(CPUState *), uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t *v0) {
    uint32_t keep[32], gd[32], gc[32];
    memcpy(keep, cpu->gpr, sizeof keep); memcpy(gd, cpu->gte_data, sizeof gd); memcpy(gc, cpu->gte_ctrl, sizeof gc);
    const uint32_t hi = cpu->hi, lo = cpu->lo, pc = cpu->pc;
    cpu->gpr[4] = a0; cpu->gpr[5] = a1; cpu->gpr[6] = a2; cpu->gpr[7] = a3;
    cpu->gpr[31] = 0x80047944u;
    fn(cpu);
    if (v0) *v0 = cpu->gpr[2];
    memcpy(cpu->gpr, keep, sizeof keep); memcpy(cpu->gte_data, gd, sizeof gd); memcpy(cpu->gte_ctrl, gc, sizeof gc);
    cpu->hi = hi; cpu->lo = lo; cpu->pc = pc;
}

/* ⭐ 19.11.2026 (игрок, слот 6: «нужны звуки при переключении между оружием и типом патронов. Возьми звуки из UI основного,
 * ну, инвентаря... Выбери какие-то по дефолту. Если мне не понравится, я укажу»): смена оружия и вида патронов - звуком
 * интерфейса игры, как в инвентаре: func_8005C9A4(0, номер) в потоке игры. Замер 19.11 (WORK_2026-11-19_ROUND\s6_snd.py,
 * DC_SE_LOG=1): инвентарь играет только 0 - курсор (вверх/вниз по меню и по вещам), 1 - назад и закрыть, 2 - открыть и выбор.
 * По умолчанию смена оружия - курсор (0), смена вида патронов - выбор (2). DC_QS_SND_WEAPON / DC_QS_SND_AMMO - другой
 * номер (-1 - без звука; записи 0..11 - WORK_2026-11-19_ROUND\sounds), DC_QS_SND=0 - без звуков, как было. */
static int s_snd_on = -1, s_snd_w = 0, s_snd_a = 2;
static void qs_snd_opts(void) {
    if (s_snd_on >= 0) return;
    const char *e = getenv("DC_QS_SND");
    s_snd_on = (e && *e == '0') ? 0 : 1;
    e = getenv("DC_QS_SND_WEAPON"); if (e && *e) s_snd_w = atoi(e);
    e = getenv("DC_QS_SND_AMMO"); if (e && *e) s_snd_a = atoi(e);
    if (s_snd_on) fprintf(stderr, "quickslots: sounds - weapon switch %d, ammo change %d (the game's interface sounds; DC_QS_SND=0 - none)\n",
                          s_snd_w, s_snd_a);
    else fprintf(stderr, "quickslots: no sounds (DC_QS_SND=0)\n");
}
static void qs_se(CPUState *cpu, int id) {
    if (id < 0 || id > 0xFFFF) return;
    qs_call(cpu, func_8005C9A4, 0, (uint32_t)id, 0, 0, NULL);
}
/* ⭐ 21.11.2026 вечер (r) (игрок: «переключение оружия процентов 10, 20, наверное, проигрывается звук только. Звук ты выбрал
 * правильный, но проигрывается он не всегда»). Звук шёл в такт нажатия, а сразу за ним - загрузка оружия (func_8004FEE8) с
 * ускорением (dc_qslot_loading, потом dc_qslot_ff_post): пока окно ускорения открыто, игра бежит быстрее устройства звука, и SPU
 * эти такты не крутит («SPU ждёт устройство»), а драйвер звука игры свои такты считает - короткий звук курсора включался и
 * гас, не прозвучав. Слышно было, только когда оружие бралось не сразу (на ходу - ждёт её остановки; частые нажатия - копятся).
 * Теперь звук смены (и вида патронов) ждёт конца загрузки и окна ускорения (g_dc_ff_window) и звучит в темпе игры; не дольше
 * 90 развёрток. DC_QS_SND_AFTER=0 - в такт нажатия, как было. */
extern int g_dc_ff_window;                       /* interrupts.c: окно ускорения загрузок */
static int s_snd_after = -1, s_snd_pend = -1;
static uint64_t s_snd_pend_f = 0;
static void qs_snd(CPUState *cpu, int ammo) {
    qs_snd_opts();
    if (!s_snd_on) return;
    if (s_snd_after < 0) {
        const char *e = getenv("DC_QS_SND_AFTER"); s_snd_after = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "quickslots: the switch sound waits until the weapon has loaded and the fast-forward is over: %s "
                        "(DC_QS_SND_AFTER=0 off)\n", s_snd_after ? "on" : "off");
    }
    const int id = ammo ? s_snd_a : s_snd_w;
    if (!s_snd_after) { qs_se(cpu, id); return; }
    s_snd_pend = id; s_snd_pend_f = s_frame_count;
    g_dc_qslot_pending = 1;
}
static void qs_snd_tick(CPUState *cpu) {         /* dc_qslot_frame: отложенный звук смены */
    if (s_snd_pend < 0 || s_qs_loading) return;
    const uint64_t w = s_frame_count - s_snd_pend_f;
    if (g_dc_ff_window && w < 90) return;
    const int id = s_snd_pend;
    s_snd_pend = -1;
    static int nl = 0;
    if (nl++ < 40) fprintf(stderr, "quickslots: switch sound %d after %llu vblanks%s f=%llu\n", id, (unsigned long long)w,
                           g_dc_ff_window ? " (the fast-forward still on - the limit)" : "", (unsigned long long)s_frame_count);
    qs_se(cpu, id);
}
/* порт (qslot op 7): звук arg - чтобы послушать и записать звуки игры (DC_SE_SOLO=1 + DC_AUDIO_WAV: только его голоса) */
static int s_se_win = 0;
static void qs_port_se(CPUState *cpu, int id) {
#ifndef DCME_RELEASE
    dc_spu_se_solo_window(1);
    s_se_win = 4;                                /* голоса, взятые за 4 такта, - этого звука (DC_SE_SOLO) */
#endif
    fprintf(stderr, "quickslots: port sound %d f=%llu\n", id, (unsigned long long)s_frame_count);
    qs_se(cpu, id);
}

/* ⭐ 25.11.2026 вечер: ФАЙЛ ОРУЖИЯ - СРАЗУ ИЗ ПАМЯТИ (DC_QS_WMEM) ==========================================================
 * Игрок: «камерой вращал 360 вокруг Регины и менял оружие... был скачок у камеры... Она вот как шла плавно, так она должна
 * продолжать. Это не должно зависеть друг от друга»; «ты можешь просто всегда держать в памяти инфу необходимую этого самого
 * оружия и что там вообще подгружается при смене оружия». Причина скачка: смена грузила файл оружия с диска (func_8004FEE8 ->
 * func_80029FE4), это 12-14 развёрток, они шли ускоренно без показа, и камера за них уезжала разом. Образ диска и так держится в
 * памяти (ISOReader), поэтому теперь файл раскладывается сразу, тем же способом, что и загрузчик игры (обработчики кусков
 * 0x8009AB00 по типу): каталог - сектор 0 файла, записи по 16 байт {тип, размер, параметр, x}, тип 10 и больше - конец;
 * тип 3 - копия в банк 0x8009E538[x >> 16], курсор 0x800C5EC8 = банк + 2048 на сектор куска (func_8002AE1C); тип 4 - в SPU RAM
 * с адреса «параметр» кусками по сектору, каждый округлён вверх до 64 байт (func_8002AF78, SpuWrite); тип 0 - копия по адресу
 * «параметр» (func_8002ABC4); тип 7 - распаковка LZSS игры по адресу «параметр» (func_8002B138). Потом номер файла пишется в
 * 0x8009CDE8, и func_8004FEE8 видит, что файл уже на месте: загрузку пропускает, свою раскладку делает как обычно. Смена идёт в
 * том же такте, без развёрток загрузки и ускорения; привод не трогается (голос XA не обрывается). Номер файла считается, как в
 * func_8004FEE8 (только чтение); загрузчик занят, незнакомый кусок или сектор не прочитан - грузит сама игра, как было; номер
 * разошёлся с тем, что взяла игра, - она сама догружает свой файл с диска (строка «wmem mismatch» в журнале).
 * DC_QS_WMEM=0 - с диска, как было. */
extern int cdrom_image_read_sector(uint32_t lba, uint8_t *buf);          /* cdrom.c: сектор образа (с подменой модами) */
extern int dc_mods_virtual_raw(uint32_t lba, uint8_t *raw);              /* dc_mods.c: увеличенный файл мода (LBA от 300000) */
extern void spu_host_upload(uint32_t addr, const uint8_t *src, uint32_t n);   /* spu.c: байты прямо в SPU RAM */
static int s_wmem = -1;
static int s_qs_eq_load = 1;                    /* на последней смене шли развёртки (файл грузила игра с диска) */
static void qs_wmem_opts(void) {
    if (s_wmem >= 0) return;
    const char *e = getenv("DC_QS_WMEM");
    s_wmem = (e && *e == '0') ? 0 : 1;
    fprintf(stderr, "quickslots: the weapon file is laid out from the disc image in memory at once: %s "
                    "(DC_QS_WMEM=0 - the game loads it from the disc, as before)\n", s_wmem ? "on" : "off");
}
/* номер файла оружия w - как его считает func_8004FEE8 (только чтение, флаг 0x40 не трогаем); 0 - не знаем */
static uint32_t qs_wfile(int w) {
    const uint32_t cls = (uint32_t)w >> 4, g5 = (uint32_t)w & 3u;
    if (cls < 1u || cls > 3u) return 0;
    const uint32_t P = 0x80000000u | QS_REG;
    const uint32_t g4 = (uint32_t)psx_rh_f(P + 448u + (cls - 1u) * 2u + 132u) >> 8;   /* вид патронов класса */
    uint32_t v = g5;
    if (cls == 2u && v >= 2u && g4 != 7u) v = g5 - 2u;
    if (cls == 1u && (v & 0xFFu) == 1u && g4 - 2u < 4u) v = 0;
    if (g4 == 9u) v += 2u;
    if (psx_rb_f(psx_rw_f(0x1F800000u) + 0x8000u + 8915u) == 3u) v += 4u;
    if ((v & 0xFFu) > 7u) return 0;
    const uint32_t tab = psx_rw_f(0x8009CD98u + (cls - 1u) * 4u);
    if ((tab & 0x1FFFFFFFu) >= 0x200000u) return 0;
    const uint32_t id = psx_rw_f(tab + (v & 0xFFu) * 4u);
    return (id > 0u && id < 1024u) ? id : 0;
}
/* распаковка LZSS игры (func_8002B138): байт флагов, младший бит первым; 1 - байт как есть, 0 - ссылка lo, hi: назад на
 * ((hi & 15) << 8 | lo) от места записи, длина (hi >> 4) + 2; копия побайтно из памяти игры (перекрытие - как у игры);
 * конец - когда кончились байты куска */
static void qs_lzss(const uint8_t *src, uint32_t n, uint32_t dst) {
    uint32_t i = 0, flags = 0, bits = 0;
    while (i < n) {
        if (!bits) { flags = src[i++]; bits = 8; if (i >= n) break; }
        bits--;
        if (flags & 1u) psx_wb_f(dst++, src[i++]);
        else {
            const uint32_t lo = src[i++];
            if (i >= n) break;
            const uint32_t hi = src[i++];
            const uint32_t len = (hi >> 4) + 2u;
            uint32_t p = dst - (((hi & 0xFu) << 8) | lo);
            for (uint32_t k = 0; k < len; k++) psx_wb_f(dst++, psx_rb_f(p++));
        }
        flags >>= 1;
    }
}
#define QS_WMEM_MAXSEC 64u
static uint8_t s_wm_buf[QS_WMEM_MAXSEC * 2048u];
static int qs_wmem_sector(uint32_t lba, uint8_t *dst) {   /* как привод: сначала увеличенный файл мода, потом образ */
    static uint8_t raw[2352];
    if (dc_mods_virtual_raw(lba, raw)) { memcpy(dst, raw + 24, 2048); return 1; }
    return cdrom_image_read_sector(lba, dst);
}
static int qs_ram_ok(uint32_t a, uint32_t n) {
    const uint32_t ph = a & 0x1FFFFFFFu;
    return (a >> 29) == 4u && ph < 0x200000u && n <= 0x200000u - ph;
}
/* файл id - в память игры, как его разложил бы загрузчик; 1 - разложен, 0 - нет (why - причина), тогда грузит игра */
static int qs_wmem_load(uint32_t id, char *why, size_t wn) {
    if (psx_rb_f(0x800C315Au)) { snprintf(why, wn, "the loader is busy"); return 0; }
    const uint32_t ent = 0x80099310u + id * 12u;
    const uint32_t lba = psx_rw_f(ent), size = psx_rw_f(ent + 4u);
    const uint32_t ns = (size + 2047u) / 2048u;
    if (ns < 2u || ns > QS_WMEM_MAXSEC) { snprintf(why, wn, "file %u: %u bytes", id, size); return 0; }
    for (uint32_t k = 0; k < ns; k++)
        if (!qs_wmem_sector(lba + k, s_wm_buf + k * 2048u)) { snprintf(why, wn, "file %u: sector %u not read", id, lba + k); return 0; }
    /* проход 1: каталог - только знакомые куски, в пределах файла и памяти */
    uint32_t sec = 1, nch = 0;
    for (uint32_t off = 0; off + 16u <= 2048u; off += 16u) {
        const uint32_t t = rd32(s_wm_buf, off), csz = rd32(s_wm_buf, off + 4u), prm = rd32(s_wm_buf, off + 8u),
                       x = rd32(s_wm_buf, off + 12u);
        if (t >= 10u) break;
        const uint32_t cns = (csz + 2047u) / 2048u;
        int ok = csz >= 1u && csz <= 0x40000u && sec + cns <= ns;
        if (ok && t == 3u) ok = (x >> 16) < 16u && qs_ram_ok(psx_rw_f(0x8009E538u + (x >> 16) * 4u), csz);
        else if (ok && t == 0u) ok = qs_ram_ok(prm, csz);
        else if (ok && t == 7u) ok = qs_ram_ok(prm, 1u);
        else if (ok && t == 4u) ok = prm < 0x80000u && prm + cns * 2048u <= 0x80000u;
        else if (ok) ok = 0;
        if (!ok) { snprintf(why, wn, "file %u: chunk %u type %u size %u param %08X", id, nch, t, csz, prm); return 0; }
        sec += cns; nch++;
    }
    if (!nch) { snprintf(why, wn, "file %u: no chunks", id); return 0; }
    /* проход 2: раскладка - по порядку каталога, как загрузчик */
    sec = 1;
    for (uint32_t off = 0; off + 16u <= 2048u; off += 16u) {
        const uint32_t t = rd32(s_wm_buf, off), csz = rd32(s_wm_buf, off + 4u), prm = rd32(s_wm_buf, off + 8u),
                       x = rd32(s_wm_buf, off + 12u);
        if (t >= 10u) break;
        const uint32_t cns = (csz + 2047u) / 2048u;
        const uint8_t *src = s_wm_buf + sec * 2048u;
        if (t == 3u) {
            const uint32_t dst = psx_rw_f(0x8009E538u + (x >> 16) * 4u);
            for (uint32_t k = 0; k < csz; k++) psx_wb_f(dst + k, src[k]);
            psx_ww_f(0x800C5EC8u, dst + 2048u * cns);
        } else if (t == 0u) {
            for (uint32_t k = 0; k < csz; k++) psx_wb_f(prm + k, src[k]);
        } else if (t == 4u) {
            uint32_t a = prm, rem = csz;
            for (uint32_t k = 0; k < cns; k++) {
                uint32_t m = rem < 2048u ? rem : 2048u;
                rem -= m;
                m = (m + 63u) & ~63u;
                spu_host_upload(a, src + k * 2048u, m);
                a += m;
            }
        } else if (t == 7u) {
            qs_lzss(src, csz, prm);
        }
        sec += cns;
    }
    psx_ww_f(0x8009CDE8u, id);
    return 1;
}

/* оружие w в руки (или прежнее с новым видом патронов) - как выход из инвентаря */
static void qs_equip(CPUState *cpu, uint8_t *r, int w) {
    const Uint64 t0 = SDL_GetPerformanceCounter();
    const uint64_t f0 = s_frame_count;
    qs_opts();
    const int act0 = r[QS_REG + 0x3Du];
    const int ch = !s_qs_camhold ? 0 : act0 == 6 ? 2 : act0 == 5 ? 1 : 0;   /* 04.11: камера держит стойку до смены */
    r[QS_WEAPON] = (uint8_t)w;
    s_qs_eq_f0 = f0;                            /* 12.11 (C2): поза до этой развёртки - исходная для плавного перехода (pt_anim.c) */
    s_qs_loading = 1;                           /* 04.11: пока грузится - замок пада и ускорение только этих кадров (main.cpp) */
    { extern void qs_wt_begin(void); qs_wt_begin(); }   /* 25.11 вечер: замер записей загрузки (DC_QS_WTRACK=1, дев) */
    uint32_t wid = 0; int wm = 0;               /* 25.11 вечер: файл оружия - сразу из образа в памяти (DC_QS_WMEM) */
    qs_wmem_opts();
    if (s_wmem) {
        const Uint64 m0 = SDL_GetPerformanceCounter();
        const uint32_t cur = psx_rw_f(0x8009CDE8u);
        char why[96] = "no file id";
        wid = qs_wfile(w);
        if (wid && wid != cur) wm = qs_wmem_load(wid, why, sizeof why);
        static int nl = 0;
        if ((wm || wid != cur || !wid) && nl++ < 60) {
            const double mms = (double)(SDL_GetPerformanceCounter() - m0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
            if (wm) fprintf(stderr, "quickslots: wmem: weapon %02X file %u laid out from memory (%.2f ms)\n", w, wid, mms);
            else fprintf(stderr, "quickslots: wmem: weapon %02X file %u - the game loads it from the disc (%s)\n", w, wid, why);
        }
    }
    qs_call(cpu, func_8004FEE8, 0x80000000u | QS_REG, (uint32_t)w, 0, 0, NULL);
    { extern void qs_wt_end(int); qs_wt_end(w); }
    if (wm && psx_rw_f(0x8009CDE8u) != wid)
        fprintf(stderr, "quickslots: wmem mismatch: weapon %02X - laid out file %u, the game took %u\n", w, wid, psx_rw_f(0x8009CDE8u));
    r[QS_REG + 60u] = 1; r[QS_REG + 61u] = 0; r[QS_REG + 62u] = 0; r[QS_REG + 63u] = 0;
    qs_call(cpu, func_800539DC, 0x80000000u | QS_REG, 0, 1, 0, NULL);
    qs_call(cpu, func_8006AC78, 0, 0, 0, 0, NULL);
    s_qs_loading = 0;
    s_qs_eq_f = s_frame_count; s_qs_eq_t = qs_t(); s_qs_eq_n++;
    s_qs_eq_load = s_frame_count != f0;         /* 25.11 вечер: без развёрток загрузки - без ускорения после (dc_qslot_ff_post) */
    if (ch) { s_ch = ch; s_ch_t = s_qs_eq_t; }
    if (s_xh) s_xh = 2;
    const double ms = (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
    fprintf(stderr, "quickslots: weapon %02X, ammo %d:%02X (%.1f ms, %d frames, act %d, camera hold %d)\n", w, r[qs_pair(w)],
            r[qs_pair(w) + 1], ms, (int)(s_frame_count - f0), act0, ch);
}

static void qs_show(const uint8_t *r, int w, int slot, int n) {
    const uint32_t pa = qs_pair(w);
    const int cnt = r[pa], k = r[pa + 1];
    if (k > 10) { qs_osd("%d/%d  %s - no ammo", slot + 1, n, qs_weapon_name(w)); return; }
    const int tot = qs_bag_count(r, 0x10 + k);
    qs_osd("%d/%d  %s - %s %d + %d", slot + 1, n, qs_weapon_name(w), s_ammo_name[k], cnt, tot > cnt ? tot - cnt : 0);
}

/* ===== ПОЛОСА БЫСТРЫХ СЛОТОВ (04.11.2026) =======================================================================================
 * Игрок 04.11: «вертикальную полосу... ячейки вертикальные. Выделена та, которая текущая. Нажимаешь там вверх-вниз, это
 * переключаешь... с анимацией... оформлено именно UI оригинальной Dino Crisis... картинки, фоны, цвета». Ячейка - плашка вкладки
 * инвентаря (ITEM / EQUIP / MAP: страница 832,256, палитра 912,501, 56x24, у игры 55x23 в строках 240), на ней значок оружия из
 * списка оружия EQUIP (832,0, палитра 800,501: дробовик u 176, пистолет 192, гранатомёт 208) и число патронов в сумке - вида,
 * заряженного в это оружие (как EQUIPPED AMMO; заряженное - в счёте сумки), цифрами EQUIP (768,256, палитра 800,504). Значок и
 * цифры крупнее, чем в инвентаре (24x12 и 8x8 против 16x8 и 8x4): у края экрана мелкие не читались (макеты mock2_*). Порядок -
 * порядок слотов (сверху пистолеты, дробовики, гранатомёты). Выделенная - цветом выделенной вкладки игры (C84068) и выдвинута
 * на 6 точек; выделение плывёт к новому слоту, полоса выезжает справа и через 1.5 с без нажатий уезжает. Всё - текстуры самой
 * игры: они лежат в видеопамяти и в мире (замер 04.11, probe_bar1.py: мир, ITEM, EQUIP, список оружия, мир после - те же);
 * сверка FNV-1a по значкам, плашке, цифрам и палитрам при показе и в каждом кадре показа - не те, строка OSD, как было.
 * Рисуется прямо в поток растра (как блиты VRAM, dcvk_mirror_blit) в конце передачи списка кадра (dma.c), после мира и сеток
 * модов: в видеопамять игры ничего не пишется, глубины PGXP и отметки «диалог на экране» (gpu.c ui_input_count - слой руления
 * перешёл бы на танковое) у полосы нет. В 16:9 интерфейс ужимается к центру (gpu_vk_raster.cpp dc_ui_squeeze_tri, x' = c +
 * (x - c) * k) - место полосы считается обратно, чтобы после сжатия она стояла у правого края экрана с полем вкладок
 * инвентаря (13 из 320 в 4:3). DC_QS_BAR=0 - строка OSD, как было; DC_QS_BAR_HOLD - секунд показа (1.5); дев: DC_QS_BAR_LOG=1 -
 * строка qsbar: (сколько передач списка кадра за кадр). */
extern int dcvk_enabled(void);
extern void dcvk_push_tri(const float *v, int semi_mode, int ztest);
extern void dcvk_set_prim_clip(int on, int x1, int y1, int x2, int y2);
extern int g_dcvk_ui2d;
extern void gpu_get_draw_offset(int *ox, int *oy);
extern uint64_t gpu_flip_seq(void);
extern float dc_ws_sq(void);
extern int dc_ui43_squeeze(void);

#define QB_SIG 0x3C055C2Cu                      /* FNV-1a значков, плашки, цифр и палитр (USA v1.1, все экраны замера) */
/* 12.12.2026 (игрок: «Во всех версиях, помимо английской, должно все работать так же, как и в английской»): у четырёх дисков
 * из 22 (PT-BR, русские Акелла, Paradox, RGR) переводчики перерисовали цифры (800,464), и сверка с числом США выключала полосу.
 * Ожидаемое значение теперь берётся и с диска, который играется: файл интерфейса игры (блок вида 8 на 768,0 256x480 и вида 1 на
 * 832,0 64x432; на диске США это файл 49 таблицы) раскрывается так, как его кладёт в видеопамять загрузчик игры, и хешируется
 * теми же областями (qb_disc_sigs). Правило сверено с живой видеопамятью США (оба хеша - байт в байт) и посчитано для всех
 * 22 дисков (WORKS\WORK_2026-12-12_VERSIONS_ALL\qb_all.py). DC_QS_DISCSIG=0 - только число США, как было. */
static const short s_qb_rg[6][4] = { { 876, 16, 12, 16 }, { 832, 408, 14, 24 }, { 800, 464, 20, 8 },
                                     { 800, 501, 16, 1 }, { 912, 501, 16, 1 }, { 800, 504, 16, 1 } };
static int qb_tex_ok(uint32_t sg);
static int s_qb_on = -1;                        /* DC_QS_BAR; 0 - строка OSD */
static int s_qb_tex = 0;                        /* текстуры игры на месте (сверка при показе) */
static double s_qb_last = -1e9, s_qb_t = 0.0, s_qb_hold = 1.5;
static float s_qb_off = 1.f;                    /* 0 - на месте, 1 - уехала за край */
static float s_qb_sel = 0.f;                    /* выделение, плавно */
static uint64_t s_qb_flip = ~0ull;              /* раз на кадр */
/* gpu_vk_raster.cpp dc_ui_squeeze_tri: свои треугольники полосы стоят правее колонки интерфейса нарочно (после сжатия
 * 3/4 - у правого края широкого экрана), растр их иначе не сжимает и они уходят за холст */
int g_dc_qsbar_now = 0;

static double qb_now(void) { return (double)SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency(); }

static int qb_enabled(void) {
    if (s_qb_on < 0) {
        const char *e = getenv("DC_QS_BAR");
        s_qb_on = (e && *e == '0') ? 0 : 1;
        e = getenv("DC_QS_BAR_HOLD");
        if (e && atof(e) >= 0.2) s_qb_hold = atof(e);
        if (!s_qb_on) fprintf(stderr, "quickslots: bar off (DC_QS_BAR=0), the OSD line instead\n");
    }
    return s_qb_on == 1 && dcvk_enabled();
}

static uint32_t qb_sig(void) {
    const uint16_t *vr = gpu_get_vram();
    if (!vr) return 0;
    uint32_t h = 2166136261u;
    for (int k = 0; k < 6; k++)
        for (int y = s_qb_rg[k][1]; y < s_qb_rg[k][1] + s_qb_rg[k][3]; y++)
            for (int x = s_qb_rg[k][0]; x < s_qb_rg[k][0] + s_qb_rg[k][2]; x++) {
                const uint16_t p = vr[y * 1024 + x];
                h = (h ^ (uint32_t)(p & 0xFFu)) * 16777619u;
                h = (h ^ (uint32_t)(p >> 8)) * 16777619u;
            }
    return h;
}

/* показать полосу; from - слот, от которого плывёт выделение, если полоса была спрятана. 0 - полосы нет (нужна строка OSD) */
static int qb_show(int from) {
    if (!qb_enabled()) return 0;
    const uint32_t sg = qb_sig();
    s_qb_tex = qb_tex_ok(sg);
    if (!s_qb_tex) {
        static int said = 0;
        if (!said++) fprintf(stderr, "quickslots: bar off - the game's interface textures are not in VRAM (%08X), the OSD line instead\n", sg);
        return 0;
    }
    const double now = qb_now();
    if (s_qb_off > 0.95f) { s_qb_sel = (float)from; s_qb_t = now; }
    s_qb_last = now;
    return 1;
}

/* квад текстуры игры в поток растра - как зеркало спрайта (gpu_sw_renderer.c dcvk_mirror_rect): 13 чисел на вершину.
 * ⭐ 05.11.2026 (игрок: «иконок при быстрой смене оружия... там тоже ты можешь взять полутона. Чтобы они не выглядели такими
 * обрубленными, вырезанными»): края плашек, значков и цифр сглаживает шейдер растра по MLAA (dc_raster.frag uiMlaa, флаг
 * F_UIEDGE - бит 13): лесенки текселей - прямыми наклонными краями, углы и форма знаков - как есть, переход - на точку
 * экрана (первая проба 05.11 - xBR: пила на пологих краях плашек, оплывшие «1» и «4»). Квад идёт полупрозрачным (режим 0):
 * край с долей 1/4..3/4 - половина на половину с тем, что под ним, середина - непрозрачно. Окно квада для шейдера (соседний
 * значок страницы не лезет в край): начало - UV первой вершины (оба треугольника начинаются с неё), ширина - биты 14..19
 * флагов, высота - биты 15..20 поля CLUT x (биты 10..14 - окно текстуры игры, их не трогаем). DC_QS_BAR_SMOOTH=0 - как 04.11.
 * ⭐ 05.11 вечер (игрок: «у этих вот иконок черные вот эти края, черные точки, это на самом деле прозрачность»): dark - правило
 * шейдера (dc_raster.frag uxT), биты 20..21 поля CLUT y: 2 - плашка, тёмные края, сглаженные художником под чёрный фон
 * инвентаря, - доля прозрачности; 0 - значки и цифры как есть. DC_QS_BAR_DARK=0 - правила нет (MLAA остаётся).
 * ⭐ 05.11 ночь (игрок: «тебе нужно превратить его было в градиент прозрачности, по сути... И обводку вокруг значков оружия
 * самого не нужно было вырезать»): прозрачность края плашки - плавная (непрозрачность = яркость / яркость соседа внутри),
 * полоса идёт конвейером с настоящей альфой (gpu_vk_raster.cpp dcvk_push_tri, DC_QS_BAR_ALPHA=0 - режим 0); обводка значков
 * оружия снова рисуется (значки - режим 0). */
static int s_qb_smooth = -1, s_qb_dark = -1;
static void qb_quad(float x0, float y0, float x1, float y1, int u0, int v0, int u1, int v1, int tp, int clut,
                    float cr, float cg, float cb, int dark) {
    if (s_qb_smooth < 0) {
        const char *e = getenv("DC_QS_BAR_SMOOTH");
        s_qb_smooth = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "quickslots: bar edges %s (DC_QS_BAR_SMOOTH=0 - off)\n",
                s_qb_smooth ? "smoothed by MLAA in the raster shader" : "as the game's texels");
        e = getenv("DC_QS_BAR_DARK");
        s_qb_dark = (e && *e == '0') ? 0 : 1;
        if (s_qb_smooth)
            fprintf(stderr, "quickslots: dark plate edges %s (DC_QS_BAR_DARK=0 - drawn); icon outline drawn\n",
                    s_qb_dark ? "are a transparency gradient" : "are drawn");
    }
    const int W = u1 - u0, H = v1 - v0;
    const int sm = s_qb_smooth && W >= 1 && W <= 64 && H >= 1 && H <= 64;
    float q[4][13];
    const float xs[4] = { x0, x1, x0, x1 }, ys[4] = { y0, y0, y1, y1 };
    const int us[4] = { u0, u1, u0, u1 }, vs[4] = { v0, v0, v1, v1 };
    for (int i = 0; i < 4; i++) {
        float *o = q[i];
        o[0] = xs[i]; o[1] = ys[i]; o[2] = (float)us[i]; o[3] = (float)vs[i];
        o[4] = cr; o[5] = cg; o[6] = cb; o[7] = 0.f;
        o[8] = (float)tp; o[9] = (float)((clut & 0x3F) * 16 + (sm ? (H - 1) << 15 : 0)); o[10] = (float)(((clut >> 6) & 0x1FF) + (sm && s_qb_dark ? (dark & 3) << 20 : 0));
        o[11] = sm ? (float)(1 + 2 + 8192 + ((W - 1) << 14)) : 1.f;   /* текстура (+ полупрозрачно, MLAA, ширина окна) */
        o[12] = 1.f;                                                  /* без глубины */
    }
    float t[3 * 13];
    if (sm) {                                                         /* оба треугольника - с первой вершины (окно UV) */
        memcpy(t, q[0], sizeof q[0]); memcpy(t + 13, q[1], sizeof q[1]); memcpy(t + 26, q[3], sizeof q[3]);
        dcvk_push_tri(t, 0, 0);
        memcpy(t, q[0], sizeof q[0]); memcpy(t + 13, q[3], sizeof q[3]); memcpy(t + 26, q[2], sizeof q[2]);
        dcvk_push_tri(t, 0, 0);
        return;
    }
    memcpy(t, q[0], sizeof q[0]); memcpy(t + 13, q[1], sizeof q[1]); memcpy(t + 26, q[2], sizeof q[2]);
    dcvk_push_tri(t, -1, 0);
    memcpy(t, q[1], sizeof q[1]); memcpy(t + 13, q[3], sizeof q[3]); memcpy(t + 26, q[2], sizeof q[2]);
    dcvk_push_tri(t, -1, 0);
}

/* ⭐ 17.11.2026 (игрок, слот 4, загадка CODE в ST203: «ты можешь отсюда взять кнопки, фон именно кнопок... длинные, которые у
 * Enter, Delete... они аккуратные, они ровные... использовать для фоновых кнопок при переключении оружия. А иконки... и прочее,
 * все оставляешь. Замени фон, короче. И центрируй хорошенько... иконки внутри этих кнопок»): фон плашки полосы - длинная кнопка
 * загадки. В игре кнопка - два квада страницы 704,0 (8 бит, палитра 768,498): тело u 0..30 v 192..204 и правый край u 24..30
 * v 160..172, вместе 38x13 точек; надписи ENTER/DELETE/EXIT - отдельные квады поверх, фон чистый. Страница - текстура комнат с
 * такими загадками (на диске США семь файлов: ST107, ST203, ST304, ST309, ST506, ST507 и ещё один), в мире её в видеопамяти нет,
 * поэтому при первом показе полосы файл читается с диска игрока (с модами, cdrom_image_read_sector): таблица файлов игры
 * (0x80099310) - заголовок каждого файла, блок вида 8 на 704,0 размером 64x512 - распаковка (LZSS загрузчика игры, плитки 32x32),
 * рисунок проверяется по форме кнопки (светлая верхняя строка, тёмные нижняя строка и левый столбец, пустые столбец 31 и строки
 * 205..207 - из 71 файла с этой страницей подходят ровно семь), палитра - блок вида 2 того же файла. С модом ничего из игры не
 * идёт. Растр читает только видеопамять PS1, свободного места там нет, поэтому кнопка рисуется ровными прямоугольниками своих
 * цветов (строки одного цвета, одинаковые строки подряд - одним, 44 прямоугольника): 38x13 точек кнопки - на 55x17 точек полосы,
 * между рядами зазор 2, как в загадке. Значок и число - группой в середине кнопки по их видимой части (столбцы и строки
 * непрозрачных текселей значка и цифр - из видеопамяти, текстуры сверены QB_SIG), значок и цифры - по высоте в середине.
 * Выделение - прежние сдвиг на 6 и оттенок C84068. Нет файла или рисунок не тот - прежняя плашка инвентаря.
 * DC_QS_BAR_BUTTON=0 - как было. */
extern int cdrom_image_read_sector(uint32_t lba, uint8_t *buf);
#define QB_FTAB   (0x80099310u & 0x1FFFFFu)     /* таблица файлов игры: 12 байт {lba, размер, ?} (как dc_cheats.c CO_FTAB);
                                                 * 12.12.2026: полный адрес - его переносит карта кода другого диска */
#define QB_BW     38                            /* кнопка: тело u 0..30 + край u 24..30 */
#define QB_BH     13
static const float QB_BTN_TOP = 3.f, QB_BTN_H = 17.f, QB_BTN_W = 55.f, QB_GAP = 4.f;
typedef struct { uint8_t c0, r0, c1, r1; uint16_t col; } QbRect;
static QbRect s_qb_br[QB_BW * QB_BH];
static int s_qb_nbr = 0, s_qb_btn = -1;         /* -1 - не читали; 0 - нет (выключено или нет на диске); 1 - есть */
static float s_qb_iext[3][4], s_qb_dext[10][2]; /* видимая часть значков (столбцы, строки текселей; конец - за последним) и цифр */
static int s_qb_ext = 0;
/* 19.11.2026 (слот 6): клавиша букв загадки CODE (u 0..19 v 160..171 той же страницы) - фон значка вида патронов */
#define QB_KW     20
#define QB_KH     12
static const float QB_AM_W = 29.f, QB_AM_GAP = 2.f;   /* 20x12 текселей - на 29x17 точек, как кнопка (38 -> 55) */
static QbRect s_qb_kr[QB_KW * QB_KH];
static int s_qb_nkr = 0;
static float s_qb_aext[4][4];                   /* видимая часть значков патронов */

static uint32_t qb_lzss(const uint8_t *in, uint32_t nin, uint8_t *out, uint32_t cap) {   /* как co_lzss (dc_cheats.c) */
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
/* тексель 8 бит страницы 64x512 слов: плитки 32x32 слова по 2 КБ, по две в ряд */
static int qb_tex8(const uint8_t *img, int u, int v) {
    const int x = u >> 1;
    const uint32_t k = ((uint32_t)((v >> 5) * 2 + (x >> 5)) << 11) + ((uint32_t)(((v & 31) << 5) + (x & 31)) << 1);
    return (u & 1) ? img[k + 1u] : img[k];
}
static int qb_btn_shape(const uint8_t *img) {
    const int T = qb_tex8(img, 2, 192), B = qb_tex8(img, 0, 204);
    if (!T || !B || T == B) return 0;
    for (int u = 2; u <= 30; u++) if (qb_tex8(img, u, 192) != T) return 0;
    for (int u = 24; u <= 29; u++) if (qb_tex8(img, u, 160) != T) return 0;
    for (int u = 0; u <= 30; u++) if (qb_tex8(img, u, 204) != B) return 0;
    for (int u = 24; u <= 30; u++) if (qb_tex8(img, u, 172) != B) return 0;
    for (int v = 192; v <= 204; v++) if (qb_tex8(img, 0, v) != B) return 0;
    for (int v = 192; v <= 207; v++) if (qb_tex8(img, 31, v)) return 0;
    for (int v = 205; v <= 207; v++) for (int u = 0; u <= 31; u++) if (qb_tex8(img, u, v)) return 0;
    return 1;
}
/* 19.11: клавиша букв - светлая верхняя строка, тёмные левый столбец и нижняя строка, под ней и справа пусто */
static int qb_key_shape(const uint8_t *img) {
    const int T = qb_tex8(img, 2, 160), L = qb_tex8(img, 0, 160), B = qb_tex8(img, 1, 171);
    if (!T || !L || !B || T == B || T == L) return 0;
    for (int u = 2; u <= 17; u++) if (qb_tex8(img, u, 160) != T) return 0;
    for (int v = 160; v <= 171; v++) if (qb_tex8(img, 0, v) != L) return 0;
    for (int u = 1; u <= 18; u++) if (qb_tex8(img, u, 171) != B) return 0;
    for (int u = 0; u <= 23; u++) if (qb_tex8(img, u, 172)) return 0;
    for (int v = 160; v <= 172; v++) for (int u = 20; u <= 23; u++) if (qb_tex8(img, u, v)) return 0;
    return 1;
}
/* цвета W x H (0xFFFF - прозрачно) - прямоугольниками: строки одного цвета, одинаковые строки подряд - одним */
static int qb_rects(const uint16_t *c, int W, int H, QbRect *out) {
    int open[64], nopen[64], nr = 0;
    for (int x = 0; x < W; x++) open[x] = -1;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) nopen[x] = -1;
        for (int x = 0; x < W; ) {
            const uint16_t cc = c[y * W + x];
            int x1 = x + 1;
            while (x1 < W && c[y * W + x1] == cc) x1++;
            if (cc != 0xFFFFu) {
                const int o = open[x];
                if (o >= 0 && out[o].c1 == x1 && out[o].col == cc) { out[o].r1 = (uint8_t)(y + 1); nopen[x] = o; }
                else {
                    QbRect *q = &out[nr];
                    q->c0 = (uint8_t)x; q->c1 = (uint8_t)x1; q->r0 = (uint8_t)y; q->r1 = (uint8_t)(y + 1); q->col = cc;
                    nopen[x] = nr++;
                }
            }
            x = x1;
        }
        memcpy(open, nopen, (size_t)W * sizeof open[0]);
    }
    return nr;
}
/* 1 - кнопка прочитана с диска (s_qb_br); файл и lba - для журнала */
static int qb_btn_load(uint32_t *fno, uint32_t *flba, int *tried) {
    const uint8_t *r = memory_get_ram_ptr();
    uint8_t hdr[2048], pal[4096];
    uint8_t *img = (uint8_t *)malloc(65536u), *cz = (uint8_t *)malloc(0x20000u);
    int ok = 0;
    *tried = 0;
    for (uint32_t f = 0; r && img && cz && f < 2000u && !ok; f++) {
        const uint32_t lba = rd32(r, QB_FTAB + 12u * f), size = rd32(r, QB_FTAB + 12u * f + 4u);
        if (!lba || size < 0x5000u || size > 0x400000u || !cdrom_image_read_sector(lba, hdr)) continue;
        uint32_t pos = 0x800u, tp = 0, tsz = 0, pp = 0;
        for (uint32_t o = 0; o < 0x800u; o += 16u) {               /* блоки: {вид, размер, куда, параметр}, с 0x800 по секторам */
            const uint32_t t = rd32(hdr, o), sz = rd32(hdr, o + 4u), dst = rd32(hdr, o + 8u), prm = rd32(hdr, o + 12u);
            if (t > 20u || !sz || sz > size || pos + sz > size) break;
            if (t == 8u && dst == 704u && prm == ((512u << 16) | 64u) && !tsz) { tp = pos; tsz = sz; }
            const uint32_t x0 = dst & 0xFFFFu, y0 = dst >> 16, w = prm & 0xFFFFu, h = prm >> 16;
            if (t == 2u && !pp && x0 <= 768u && x0 + w >= 1024u && y0 <= 498u && y0 + h > 498u && w * h * 2u <= sz)
                pp = pos + ((498u - y0) * w + (768u - x0)) * 2u;
            pos = (pos + sz + 2047u) & ~2047u;
        }
        if (!tsz || !pp || tsz > 0x20000u) continue;
        (*tried)++;
        const uint32_t ns = (tsz + 2047u) / 2048u;
        uint32_t s = 0;
        while (s < ns && cdrom_image_read_sector(lba + tp / 2048u + s, cz + 2048u * s)) s++;
        if (s < ns || qb_lzss(cz, tsz, img, 65536u) < 13u * 2048u || !qb_btn_shape(img)) continue;
        if (!cdrom_image_read_sector(lba + pp / 2048u, pal) ||
            ((pp & 2047u) + 512u > 2048u && !cdrom_image_read_sector(lba + pp / 2048u + 1u, pal + 2048u))) continue;
        const uint8_t *P = pal + (pp & 2047u);
        uint16_t c[QB_BH * QB_BW];
        for (int y = 0; y < QB_BH; y++)
            for (int x = 0; x < QB_BW; x++) {
                const int ix = x < 31 ? qb_tex8(img, x, 192 + y) : qb_tex8(img, x - 31 + 24, 160 + y);
                const uint16_t col = (uint16_t)(P[2 * ix] | (P[2 * ix + 1] << 8));
                c[y * QB_BW + x] = col ? (uint16_t)(col & 0x7FFFu) : 0xFFFFu;  /* 0000 - прозрачно, 8000 - чёрный */
            }
        s_qb_nbr = qb_rects(c, QB_BW, QB_BH, s_qb_br);
        s_qb_nkr = 0;                                                     /* 19.11: клавиша букв - фон значка патронов */
        if (s_qb_nbr > 0 && qb_key_shape(img)) {
            uint16_t ck[QB_KH * QB_KW];
            for (int y = 0; y < QB_KH; y++)
                for (int x = 0; x < QB_KW; x++) {
                    const int ix = qb_tex8(img, x, 160 + y);
                    const uint16_t col = (uint16_t)(P[2 * ix] | (P[2 * ix + 1] << 8));
                    ck[y * QB_KW + x] = col ? (uint16_t)(col & 0x7FFFu) : 0xFFFFu;
                }
            s_qb_nkr = qb_rects(ck, QB_KW, QB_KH, s_qb_kr);
        }
        ok = s_qb_nbr > 0;
        *fno = f; *flba = lba;
    }
    free(img);
    free(cz);
    return ok;
}
/* 19.11.2026 (слот 6): значки патронов игры. Значок предмета - старшие 4 бита байта 0 его свойств (QS_ATTR), так рисует EQUIP
 * (func_8006795C: таблица 0x8001948C -> спрайты 16x16 в 0x8019EB00), страница и палитра - как у значков оружия. У 11 видов
 * патронов значков четыре: 4 - гранаты (коробка), 5 - патроны пистолета, 6 - дробь и шлак (полосатая коробка), 11 - дротики.
 * Сверка FNV-1a их клеток (USA v1.1: мир двух комнат, ITEM, EQUIP - 044099F0); не те - плашки патронов нет */
static const struct { uint8_t ic, u, v; } s_qb_amic[4] = { { 4, 224, 16 }, { 5, 240, 16 }, { 6, 176, 32 }, { 11, 216, 48 } };
#define QB_AMSIG 0x044099F0u
static uint32_t qb_am_sig(void) {
    const uint16_t *vr = gpu_get_vram();
    if (!vr) return 0;
    uint32_t h = 2166136261u;
    for (int k = 0; k < 4; k++)
        for (int y = s_qb_amic[k].v; y < s_qb_amic[k].v + 16; y++)
            for (int x = 832 + s_qb_amic[k].u / 4; x < 832 + s_qb_amic[k].u / 4 + 4; x++) {
                const uint16_t p = vr[y * 1024 + x];
                h = (h ^ (uint32_t)(p & 0xFFu)) * 16777619u;
                h = (h ^ (uint32_t)(p >> 8)) * 16777619u;
            }
    return h;
}
/* 12.12.2026: хеши QB_SIG и QB_AMSIG по файлу интерфейса диска (см. QB_SIG) - один раз, только если видеопамять дала не число
 * США. Блоки файла (как в qb_btn_load): вид 8 - LZSS загрузчика, вид 1 - без сжатия, оба плитками 32x32 слова по 2 КБ; вид 2 -
 * строки палитр. Строке палитры 501 игра ставит бит полупрозрачности у ненулевых цветов (замер на видеопамяти США). */
static uint32_t s_qb_dsig = 0, s_qb_damsig = 0;
static void qb_disc_sigs(void) {
    static int done = 0;
    const uint8_t *r = memory_get_ram_ptr();
    if (done || !r) return;
    done = 1;
    const char *e = getenv("DC_QS_DISCSIG");
    if (e && *e == '0') { fprintf(stderr, "quickslots: the disc's interface textures are not read (DC_QS_DISCSIG=0)\n"); return; }
    uint8_t hdr[2048];
    uint16_t *v = (uint16_t *)calloc(256u * 512u, sizeof(uint16_t));     /* x 768..1023, y 0..511 */
    uint8_t *cz = (uint8_t *)malloc(0x40000u), *img = (uint8_t *)malloc(256u * 512u * 2u);
    uint32_t fno = 0, flba = 0;
    for (uint32_t f = 0; v && cz && img && f < 2000u && !flba; f++) {
        const uint32_t lba = rd32(r, QB_FTAB + 12u * f), size = rd32(r, QB_FTAB + 12u * f + 4u);
        if (!lba || size < 0x5000u || size > 0x400000u || !cdrom_image_read_sector(lba, hdr)) continue;
        int has8 = 0, has1 = 0;
        for (uint32_t o = 0; o < 0x800u; o += 16u) {
            const uint32_t t = rd32(hdr, o), dst = rd32(hdr, o + 8u), prm = rd32(hdr, o + 12u);
            if (t > 20u || !rd32(hdr, o + 4u)) break;
            if (t == 8u && dst == 768u && prm == ((480u << 16) | 256u)) has8 = 1;
            if (t == 1u && dst == 832u && prm == ((432u << 16) | 64u)) has1 = 1;
        }
        if (!has8 || !has1) continue;
        uint32_t pos = 0x800u;
        int bad = 0;
        memset(v, 0, 256u * 512u * sizeof(uint16_t));
        for (uint32_t o = 0; o < 0x800u && !bad; o += 16u) {
            const uint32_t t = rd32(hdr, o), sz = rd32(hdr, o + 4u), dst = rd32(hdr, o + 8u), prm = rd32(hdr, o + 12u);
            if (t > 20u || !sz || sz > size || pos + sz > size) break;
            const uint32_t x0 = dst & 0xFFFFu, y0 = dst >> 16, w = prm & 0xFFFFu, h = prm >> 16;
            if ((t == 1u || t == 2u || t == 8u) && x0 >= 768u && w && h && x0 + w <= 1024u && y0 + h <= 512u) {
                const uint32_t ns = (sz + 2047u) / 2048u;
                if (ns * 2048u > 0x40000u) { bad = 1; break; }
                uint32_t s = 0;
                while (s < ns && cdrom_image_read_sector(lba + pos / 2048u + s, cz + 2048u * s)) s++;
                if (s < ns) { bad = 1; break; }
                const uint8_t *src = cz;
                uint32_t n = ns * 2048u;
                if (t == 8u) {
                    if (w * h * 2u > 256u * 512u * 2u) { bad = 1; break; }
                    n = qb_lzss(cz, sz, img, w * h * 2u);
                    src = img;
                    /* 12.12.2026: поток короче прямоугольника - игра берёт, сколько вышло (бразильский перевод перепаковал
                     * блок: 245548 байт из 245760, хвост последней плитки вне сверяемых мест); остаток - нули. Ничего не
                     * вышло (ссылка за начало) - блок битый */
                    if (!n) { bad = 1; break; }
                    if (n < w * h * 2u) memset(img + n, 0, w * h * 2u - n);
                    n = w * h * 2u;
                }
                if (t == 2u) {
                    if (n < w * h * 2u) { bad = 1; break; }
                    for (uint32_t y = 0; y < h; y++)
                        for (uint32_t x = 0; x < w; x++)
                            v[(y0 + y) * 256u + x0 - 768u + x] = (uint16_t)(src[2u * (y * w + x)] | (src[2u * (y * w + x) + 1u] << 8));
                } else {
                    const uint32_t tpr = w / 32u;
                    for (uint32_t y = 0; y < h; y++)
                        for (uint32_t x = 0; x < w; x++) {
                            const uint32_t k = (((y >> 5) * tpr + (x >> 5)) << 11) + ((((y & 31u) << 5) + (x & 31u)) << 1);
                            if (k + 1u < n) v[(y0 + y) * 256u + x0 - 768u + x] = (uint16_t)(src[k] | (src[k + 1u] << 8));
                        }
                }
            }
            pos = (pos + sz + 2047u) & ~2047u;
        }
        if (bad) continue;
        fno = f; flba = lba;
    }
    if (flba) {
        for (int x = 0; x < 256; x++) if (v[501 * 256 + x]) v[501 * 256 + x] |= 0x8000u;
        uint32_t hq = 2166136261u, ha = 2166136261u;
        for (int k = 0; k < 6; k++)                                       /* как qb_sig */
            for (int y = s_qb_rg[k][1]; y < s_qb_rg[k][1] + s_qb_rg[k][3]; y++)
                for (int x = s_qb_rg[k][0]; x < s_qb_rg[k][0] + s_qb_rg[k][2]; x++) {
                    const uint16_t p = v[y * 256 + x - 768];
                    hq = (hq ^ (uint32_t)(p & 0xFFu)) * 16777619u;
                    hq = (hq ^ (uint32_t)(p >> 8)) * 16777619u;
                }
        for (int k = 0; k < 4; k++)                                       /* как qb_am_sig */
            for (int y = s_qb_amic[k].v; y < s_qb_amic[k].v + 16; y++)
                for (int x = 832 + s_qb_amic[k].u / 4; x < 832 + s_qb_amic[k].u / 4 + 4; x++) {
                    const uint16_t p = v[y * 256 + x - 768];
                    ha = (ha ^ (uint32_t)(p & 0xFFu)) * 16777619u;
                    ha = (ha ^ (uint32_t)(p >> 8)) * 16777619u;
                }
        s_qb_dsig = hq; s_qb_damsig = ha;
        fprintf(stderr, "quickslots: the interface textures of this disc (file %u, lba %u): %08X, ammo icons %08X (USA v1.1 %08X, %08X)\n",
                (unsigned)fno, (unsigned)flba, (unsigned)hq, (unsigned)ha, (unsigned)QB_SIG, (unsigned)QB_AMSIG);
    } else
        fprintf(stderr, "quickslots: the interface file of this disc is not found - only the USA v1.1 textures are known\n");
    free(v);
    free(cz);
    free(img);
}
static int qb_tex_ok(uint32_t sg) {
    if (sg == QB_SIG) return 1;
    qb_disc_sigs();
    return s_qb_dsig && sg == s_qb_dsig;
}
static int qb_am_ok(uint32_t sg) {
    if (sg == QB_AMSIG) return 1;
    qb_disc_sigs();
    return s_qb_damsig && sg == s_qb_damsig;
}
/* значок вида k (0..10) - индекс в s_qb_amic, -1 - нет */
static int qb_am_icon(const uint8_t *r, int k) {
    if (k < 0 || k > 10) return -1;
    const int ic = r[QS_ATTR + 12u * (uint32_t)(0x10 + k)] >> 4;
    for (int i = 0; i < 4; i++) if (s_qb_amic[i].ic == ic) return i;
    return -1;
}
/* видимая часть значков патронов - один раз, когда их клетки сверены (qb_am_sig) */
static void qb_am_ext_once(void) {
    static int done = 0;
    const uint16_t *vr = gpu_get_vram();
    if (done || !vr) return;
    done = 1;
    for (int k = 0; k < 4; k++) {
        int x0 = 99, x1 = -1, y0 = 99, y1 = -1;
        for (int v = 0; v < 16; v++)
            for (int u = 0; u < 16; u++) {
                const int uu = s_qb_amic[k].u + u;
                const int ix = (vr[(s_qb_amic[k].v + v) * 1024 + 832 + (uu >> 2)] >> ((uu & 3) * 4)) & 15;
                if (!vr[501 * 1024 + 800 + ix]) continue;
                if (u < x0) x0 = u; if (u > x1) x1 = u; if (v < y0) y0 = v; if (v > y1) y1 = v;
            }
        if (x1 < 0) { x0 = 0; x1 = 15; y0 = 0; y1 = 15; }
        s_qb_aext[k][0] = (float)x0; s_qb_aext[k][1] = (float)(x1 + 1); s_qb_aext[k][2] = (float)y0; s_qb_aext[k][3] = (float)(y1 + 1);
    }
    fprintf(stderr, "quickslots: ammo plate - visible icon columns %.0f-%.0f, %.0f-%.0f, %.0f-%.0f, %.0f-%.0f of 16\n",
            s_qb_aext[0][0], s_qb_aext[0][1], s_qb_aext[1][0], s_qb_aext[1][1], s_qb_aext[2][0], s_qb_aext[2][1],
            s_qb_aext[3][0], s_qb_aext[3][1]);
}
/* видимая часть значков (страница 832,0, 4 бита, палитра 800,501) и цифр (768,256, палитра 800,504): непрозрачные тексели */
static void qb_ext_once(void) {
    if (s_qb_ext) return;
    const uint16_t *vr = gpu_get_vram();
    if (!vr) return;
    for (int ic = 0; ic < 3; ic++) {
        int x0 = 99, x1 = -1, y0 = 99, y1 = -1;
        for (int v = 0; v < 16; v++)
            for (int u = 0; u < 16; u++) {
                const int uu = 176 + 16 * ic + u;
                const int ix = (vr[(16 + v) * 1024 + 832 + (uu >> 2)] >> ((uu & 3) * 4)) & 15;
                if (!vr[501 * 1024 + 800 + ix]) continue;
                if (u < x0) x0 = u; if (u > x1) x1 = u; if (v < y0) y0 = v; if (v > y1) y1 = v;
            }
        if (x1 < 0) { x0 = 0; x1 = 15; y0 = 0; y1 = 15; }
        s_qb_iext[ic][0] = (float)x0; s_qb_iext[ic][1] = (float)(x1 + 1); s_qb_iext[ic][2] = (float)y0; s_qb_iext[ic][3] = (float)(y1 + 1);
    }
    for (int d = 0; d < 10; d++) {
        int x0 = 99, x1 = -1;
        for (int v = 0; v < 8; v++)
            for (int u = 0; u < 8; u++) {
                const int uu = 128 + 8 * d + u;
                const int ix = (vr[(256 + 208 + v) * 1024 + 768 + (uu >> 2)] >> ((uu & 3) * 4)) & 15;
                if (!vr[504 * 1024 + 800 + ix]) continue;
                if (u < x0) x0 = u; if (u > x1) x1 = u;
            }
        if (x1 < 0) { x0 = 0; x1 = 7; }
        s_qb_dext[d][0] = (float)x0; s_qb_dext[d][1] = (float)(x1 + 1);
    }
    s_qb_ext = 1;
    fprintf(stderr, "quickslots: bar - visible icon columns %.0f-%.0f, %.0f-%.0f, %.0f-%.0f of 16 (rows %.0f-%.0f, %.0f-%.0f, %.0f-%.0f)\n",
            s_qb_iext[0][0], s_qb_iext[0][1], s_qb_iext[1][0], s_qb_iext[1][1], s_qb_iext[2][0], s_qb_iext[2][1],
            s_qb_iext[0][2], s_qb_iext[0][3], s_qb_iext[1][2], s_qb_iext[1][3], s_qb_iext[2][2], s_qb_iext[2][3]);
}
static int qb_btn_ready(void) {
    if (s_qb_btn < 0) {
        const char *e = getenv("DC_QS_BAR_BUTTON");
        if (e && *e == '0') {
            s_qb_btn = 0;
            fprintf(stderr, "quickslots: bar plates - the inventory plate (DC_QS_BAR_BUTTON=0)\n");
        } else {
            uint32_t f = 0, l = 0;
            int tried = 0;
            s_qb_btn = qb_btn_load(&f, &l, &tried);
            if (s_qb_btn)
                fprintf(stderr, "quickslots: bar plates - the long button of the CODE puzzle read from the disc (game file %u, lba %u, %d rects; DC_QS_BAR_BUTTON=0 - the inventory plate); its letter key %s (%d rects)\n",
                        f, l, s_qb_nbr, s_qb_nkr ? "for the ammo plate" : "not found - no ammo plate", s_qb_nkr);
            else
                fprintf(stderr, "quickslots: bar plates - no puzzle button on the disc (%d files with its page), the inventory plate\n", tried);
        }
    }
    if (s_qb_btn == 1) qb_ext_once();
    return s_qb_btn == 1 && s_qb_ext;
}
/* ровный непрозрачный прямоугольник в поток растра (как dc_map_qol.c nm_quad) */
static void qb_flat(float x0, float y0, float x1, float y1, float cr, float cg, float cb) {
    float q[4][13];
    const float xs[4] = { x0, x1, x0, x1 }, ys[4] = { y0, y0, y1, y1 };
    memset(q, 0, sizeof q);
    for (int i = 0; i < 4; i++) {
        q[i][0] = xs[i]; q[i][1] = ys[i]; q[i][4] = cr; q[i][5] = cg; q[i][6] = cb;
        q[i][12] = 1.f;                                               /* ровный цвет, без глубины */
    }
    float t[3 * 13];
    memcpy(t, q[0], sizeof q[0]); memcpy(t + 13, q[1], sizeof q[1]); memcpy(t + 26, q[2], sizeof q[2]);
    dcvk_push_tri(t, -1, 0);
    memcpy(t, q[1], sizeof q[1]); memcpy(t + 13, q[3], sizeof q[3]); memcpy(t + 26, q[2], sizeof q[2]);
    dcvk_push_tri(t, -1, 0);
}
/* кнопка в x,y размером w,h; tr,tg,tb - оттенок, как цвет вершины текстуры PS1 (128 - как есть). Границы столбцов и строк - одни
 * на соседние прямоугольники: швов нет */
static void qb_rects_draw(const QbRect *R, int nr, int W, int H, float x, float y, float w, float h, float tr, float tg, float tb) {
    float xb[65], yb[65];
    if (W > 64 || H > 64) return;
    for (int i = 0; i <= W; i++) xb[i] = x + w * (float)i / (float)W;
    for (int i = 0; i <= H; i++) yb[i] = y + h * (float)i / (float)H;
    const float k = 255.f / 31.f / 128.f;
    for (int i = 0; i < nr; i++) {
        const QbRect *q = &R[i];
        float cr = (float)(q->col & 31u) * k * tr, cg = (float)((q->col >> 5) & 31u) * k * tg, cb = (float)((q->col >> 10) & 31u) * k * tb;
        if (cr > 255.f) cr = 255.f;
        if (cg > 255.f) cg = 255.f;
        if (cb > 255.f) cb = 255.f;
        qb_flat(xb[q->c0], yb[q->r0], xb[q->c1], yb[q->r1], cr, cg, cb);
    }
}
static void qb_btn_draw(float x, float y, float w, float h, float tr, float tg, float tb) {
    qb_rects_draw(s_qb_br, s_qb_nbr, QB_BW, QB_BH, x, y, w, h, tr, tg, tb);
}

/* ⭐ 19.11.2026 (игрок, слот 6: «Рядом с значком оружия, когда меняешь... тип патрона, показывай значок этого типа патрона...
 * для типа патронов просто показывай при смене на там секунду или пару секунд слева от выбранного оружия... с вот этой вот
 * фоновой кнопочкой, которая слева на скриншоте, и вот в ней значок типа патронов»): после смены вида патронов (qs_ammo) слева
 * от плашки этого оружия выезжает из-под неё клавиша букв загадки CODE (20x12 текселей с диска, как кнопка - на 29x17 точек, тот
 * же оттенок, что у плашки оружия) со значком нового вида (как EQUIPPED AMMO, 24x12, видимой частью в середине), держится
 * DC_QS_AMMO_HOLD секунд (как полоса, 1.5) и уезжает обратно; смена оружия её убирает. DC_QS_AMMO_ICON=0 - без неё. */
static int s_qb_am_on = -1, s_qb_am_w = -1, s_qb_am_k = -1;
static double s_qb_am_t = -1e9, s_qb_am_hold = 1.5;
static float s_qb_am = 0.f;                     /* 0 - под плашкой оружия, 1 - выехала */
static void qb_am_opts(void) {
    if (s_qb_am_on >= 0) return;
    const char *e = getenv("DC_QS_AMMO_ICON");
    s_qb_am_on = (e && *e == '0') ? 0 : 1;
    e = getenv("DC_QS_AMMO_HOLD");
    if (e && atof(e) >= 0.2) s_qb_am_hold = atof(e);
    fprintf(stderr, "quickslots: ammo plate %s\n", s_qb_am_on ? "on an ammo change (DC_QS_AMMO_ICON=0 - off)" : "off (DC_QS_AMMO_ICON=0)");
}
static void qb_am_show(int w, int k) {
    qb_am_opts();
    if (!s_qb_am_on) return;
    s_qb_am_w = w; s_qb_am_k = k; s_qb_am_t = qb_now();
}
static void qb_am_hide(void) { s_qb_am_t = -1e9; }
/* плашка патронов оружия X,Y (его плашка) с оттенком tr,tg,tb; dt - с прошлого кадра */
static void qb_am_draw(const uint8_t *r, float X, float Y, float tr, float tg, float tb, double now, double dt) {
    const float tgt = (now - s_qb_am_t < s_qb_am_hold) ? 1.f : 0.f;
    s_qb_am += (tgt - s_qb_am) * (float)(1.0 - exp(-dt / 0.05));
    if (tgt < 0.5f && s_qb_am < 0.01f) { s_qb_am = 0.f; return; }
    const int ai = qb_am_icon(r, s_qb_am_k);
    static int bad = 0;
    if (!qb_am_ok(qb_am_sig())) {
        if (!bad++) fprintf(stderr, "quickslots: ammo plate off - the game's ammo icons are not in VRAM (%08X)\n", qb_am_sig());
        return;
    }
    qb_am_ext_once();
    const float x = X - (QB_AM_W + QB_AM_GAP) * s_qb_am, y = Y + QB_BTN_TOP;
    qb_rects_draw(s_qb_kr, s_qb_nkr, QB_KW, QB_KH, x, y, QB_AM_W, QB_BTN_H, tr, tg, tb);
    if (ai < 0) return;
    const float *e = s_qb_aext[ai];
    const float ix = x + QB_AM_W * 0.5f - 1.5f * (e[0] + e[1]) * 0.5f, iy = y + QB_BTN_H * 0.5f - 0.75f * (e[2] + e[3]) * 0.5f;
    const int u = s_qb_amic[ai].u, v = s_qb_amic[ai].v;
    qb_quad(ix, iy, ix + 24.f, iy + 12.f, u, v, u + 16, v + 16, 0x2D, 0x7D72, 128.f, 128.f, 128.f, 0);
}

/* dma.c: конец передачи списка команд (sync_mode 2) после sw1x_walk_end; ot_mask - списки кадра игры */
void dc_qsbar_dma(uint32_t ot_mask) {
#ifndef DCME_RELEASE
    { static int lg = -1, cnt = 0, mn = 99, mx = 0, nf = 0; static uint64_t f0 = ~0ull;
      if (lg < 0) { const char *e = getenv("DC_QS_BAR_LOG"); lg = (e && *e == '1') ? 1 : 0; }
      if (lg && ot_mask) {
          const uint64_t f = gpu_flip_seq();
          if (f != f0) {
              if (f0 != ~0ull) {
                  if (cnt < mn) mn = cnt; if (cnt > mx) mx = cnt;
                  if (++nf % 120 == 0) { fprintf(stderr, "qsbar: frame list transfers per frame %d..%d (120 frames)\n", mn, mx); mn = 99; mx = 0; }
              }
              f0 = f; cnt = 0;
          }
          cnt++;
      } }
#endif
    if (!ot_mask || s_qb_on != 1 || !s_qb_tex) return;
    const double now = qb_now();
    if (s_qb_off >= 1.f && now - s_qb_last >= s_qb_hold) return;          /* спрятана - почти всегда */
    const uint64_t fl = gpu_flip_seq();
    if (fl == s_qb_flip) return;
    s_qb_flip = fl;
    uint8_t *r = memory_get_ram_ptr();
    if (!r || !qs_ready(r) || r[QS_SCREEN] != 3 || qs_scene(r) || dc_menu_is_open() || !dcvk_enabled() ||
        !qb_tex_ok(qb_sig())) {                                              /* не мир или текстуры уже не те - убрать */
        s_qb_off = 1.f; s_qb_last = -1e9;
        return;
    }
    double dt = now - s_qb_t;
    s_qb_t = now;
    if (dt < 0.0) dt = 0.0;
    if (dt > 0.1) dt = 0.1;
    const float tgt = (now - s_qb_last < s_qb_hold) ? 0.f : 1.f;
    s_qb_off += (tgt - s_qb_off) * (float)(1.0 - exp(-dt / 0.05));
    if (tgt > 0.5f && s_qb_off > 0.995f) { s_qb_off = 1.f; return; }
    uint8_t w[12];
    const int n = qs_weapons(r, w);
    if (n <= 0) return;
    int cur = -1;
    /* 13.11 (игрок, слот 4: «кнопки сначала переходят типа на дробовик, потом на пистолет, потом на дробовик... и только потом на
     * гранатомет»): на ходу оружие ждёт её остановки (s_qs_stop_w, C2 12.11), а выделение плыло к оружию в руках и только после
     * остановки - к новому, туда-обратно через соседние плашки. Теперь цель выделения - и ждущее остановки оружие.
     * DC_QS_BAR_STOPW=0 - как было. */
    static int stopw = -1;
    if (stopw < 0) { const char *e = getenv("DC_QS_BAR_STOPW"); stopw = (e && *e == '0') ? 0 : 1; }
    const int selw = (stopw && s_qs_stop_w >= 0) ? s_qs_stop_w : s_qs_want >= 0 ? s_qs_want : r[QS_WEAPON];   /* 04.11: отложенная смена - выделение уже на ней */
    if (stopw && s_qs_stop_w >= 0) { static int said = 0;
        if (said++ < 20) fprintf(stderr, "quickslots: bar - the selection goes to weapon %02X that waits for her stop, not to the one in hand %02X (DC_QS_BAR_STOPW=0 off)\n",
                                 s_qs_stop_w, r[QS_WEAPON]); }
    for (int i = 0; i < n; i++) if (w[i] == selw) cur = i;
    if (cur >= 0) s_qb_sel += ((float)cur - s_qb_sel) * (float)(1.0 - exp(-dt / 0.035));
    GpuDisplayInfo di;
    gpu_get_display_info(&di);
    if (di.width < 64 || di.height < 64) return;
    int ox = 0, oy = 0;
    gpu_get_draw_offset(&ox, &oy);
    float k = dc_ui43_squeeze() ? dc_ws_sq() : 1.f;                         /* сжатие интерфейса растром (16:9 - 0.75) */
    if (k < 0.2f || k > 1.f) k = 1.f;
    const float cx = (float)di.display_x + (float)di.width * 0.5f;
    /* правый край плашки ПОСЛЕ сжатия: поле вкладок инвентаря; уехавшая - за краем */
    const float right = cx + (float)di.width * 0.5f - 13.f * k + 76.f * k * s_qb_off;
    const float y0 = (float)(int)((float)di.height * 0.5f - (19.f * (float)(n - 1) + 23.f) * 0.5f) + (float)oy;
    float X[12], Y[12], T[12];
    for (int i = 0; i < n; i++) {
        float d = (float)i - s_qb_sel;
        if (d < 0.f) d = -d;
        T[i] = (cur >= 0 && d < 1.f) ? 1.f - d : 0.f;
        X[i] = cx + (right - 6.f * k * T[i] - cx) / k - 55.f;               /* до сжатия */
        Y[i] = y0 + 19.f * (float)i;
    }
    g_dcvk_ui2d = 1;
    g_dc_qsbar_now = 1;
    dcvk_set_prim_clip(0, 0, 0, 0, 0);
    const int btn = qb_btn_ready();             /* 17.11: фон - кнопка загадки CODE (выше qb_btn_load) */
    if (btn && s_qb_nkr > 0 && s_qb_am_on == 1) {   /* 19.11: плашка патронов - раньше плашек оружия, выезжает из-под своей */
        int ai = -1;
        for (int i = 0; i < n; i++) if (w[i] == s_qb_am_w) ai = i;
        if (ai >= 0) qb_am_draw(r, X[ai], Y[ai], 128.f - 24.f * T[ai], 128.f - 64.f * T[ai], 128.f + 72.f * T[ai], now, dt);
        else s_qb_am = 0.f;
    }
    for (int i = n - 1; i >= 0; i--) {          /* плашки снизу вверх, как вкладки инвентаря */
        if (btn) qb_btn_draw(X[i], Y[i] + QB_BTN_TOP, QB_BTN_W, QB_BTN_H, 128.f - 24.f * T[i], 128.f - 64.f * T[i], 128.f + 72.f * T[i]);
        else qb_quad(X[i], Y[i], X[i] + 55.f, Y[i] + 23.f, 0, 152, 55, 175, 0x3D, 0x7D79,
                     128.f - 24.f * T[i], 128.f - 64.f * T[i], 128.f + 72.f * T[i], 2);   /* 808080 -> C84068 */
    }
    for (int i = 0; i < n; i++) {
        const int cls = w[i] >> 4, ic = cls == 1 ? 0 : cls == 2 ? 1 : 2, iu = 176 + 16 * ic;
        const uint32_t pa = qs_pair(w[i]);
        int kd = r[pa + 1];
        if (kd > 10 || !qs_kind_ok(r, w[i], kd)) {
            kd = -1;
            for (int q = 0; q <= 10; q++) if (qs_kind_ok(r, w[i], q) && qs_bag_count(r, 0x10 + q) > 0) { kd = q; break; }
        }
        int cnt = kd >= 0 ? qs_bag_count(r, 0x10 + kd) : 0;
        if (cnt > 999) cnt = 999;
        char s[8];
        const int len = snprintf(s, sizeof s, "%d", cnt);
        const float dw = len >= 3 ? 6.f : 8.f;
        float ix = X[i] + 8.f, iy = Y[i] + 7.f, xd = X[i] + 50.f - dw * (float)len, yd = Y[i] + 9.f;
        if (btn && len > 0) {
            /* значок 16x16 текселей - на 24x12 точек (1.5 и 0.75), цифра 8x8 - на dw x 8; группа «видимый значок, зазор, видимые
             * цифры» - в середине кнопки, значок и цифры - серединами видимой части по высоте на середине кнопки */
            const float *e = s_qb_iext[ic], sc = dw / 8.f;
            const float iv0 = 1.5f * e[0], iv1 = 1.5f * e[1];
            const float dv0 = sc * s_qb_dext[s[0] - '0'][0], dv1 = dw * (float)(len - 1) + sc * s_qb_dext[s[len - 1] - '0'][1];
            const float gl = X[i] + QB_BTN_W * 0.5f - ((iv1 - iv0) + QB_GAP + (dv1 - dv0)) * 0.5f;
            const float cy = Y[i] + QB_BTN_TOP + QB_BTN_H * 0.5f;
            ix = gl - iv0;
            iy = cy - 0.75f * (e[2] + e[3]) * 0.5f;
            xd = gl + (iv1 - iv0) + QB_GAP - dv0;
            yd = cy - 4.f;
        }
        qb_quad(ix, iy, ix + 24.f, iy + 12.f, iu, 16, iu + 16, 32, 0x2D, 0x7D72, 128.f, 128.f, 128.f, 0);
        for (int c = 0; c < len; c++, xd += dw) {
            const int u = 128 + 8 * (s[c] - '0');
            qb_quad(xd, yd, xd + dw, yd + 8.f, u, 208, u + 8, 216, 0x3C, 0x7E32, 128.f, 128.f, 128.f, 0);
        }
    }
    g_dc_qsbar_now = 0;
    g_dcvk_ui2d = 0;
    { static int said = 0;
      if (!said++) fprintf(stderr, "quickslots: bar drawn (%d weapons, interface squeeze %.4f, offset %d,%d)\n", n, k, ox, oy); }
}

/* ни разу не заряжали или вид не подходит (пара одна на класс: 40S&W от варианта 2, а оба пистолета сразу - читом) - первый
 * подходящий вид из сумки, заряженное и так в счёте сумки */
static void qs_fix_pair(uint8_t *r, int w) {
    const uint32_t pa = qs_pair(w);
    if (r[pa + 1] > 10 || !qs_kind_ok(r, w, r[pa + 1]))
        for (int k = 0; k <= 10; k++)
            if (qs_kind_ok(r, w, k) && qs_bag_count(r, 0x10 + k) > 0) { r[pa] = 0; r[pa + 1] = (uint8_t)k; break; }
}
static void qs_take(CPUState *cpu, uint8_t *r, int w) {
    qs_fix_pair(r, w);
    s_aim_reload = 0;
    /* 12.11 вечер (C2): на ходу - сначала её остановка (замок пада), оружие возьмёт dc_qslot_frame, когда встанет */
    if (s_qs_stopfirst && dc_nots_active() && qs_moving(r)) {
        if (s_qs_stop_w < 0) {
            static int n = 0;
            s_qs_stop_f = s_frame_count;
            if (n++ < 40) fprintf(stderr, "quickslots: weapon %02X waits until she has stopped (act %d sub %d) f=%llu\n", w,
                                  r[QS_REG + 0x3Du], r[QS_REG + 0x3Eu], (unsigned long long)s_frame_count);
        }
        s_qs_stop_w = w;
        return;
    }
    s_qs_stop_w = -1;
    qs_equip(cpu, r, w);
}

static void qs_switch(CPUState *cpu, uint8_t *r, int op, int arg) {
    if (!qs_can(r, 0)) return;
    uint8_t w[12];
    const int n = qs_weapons(r, w);
    if (n <= 0) return;
    qs_opts();
    /* 04.11 вечер: от отложенной цели, если она есть (быстрые нажатия копятся), иначе - от оружия в руках */
    int cur = -1, real = -1, to;
    const int pend = s_qs_stop_w >= 0 ? s_qs_stop_w : s_qs_want;   /* 12.11 (C2): оружие, ждущее её остановки, - тоже цель */
    for (int i = 0; i < n; i++) {
        if (w[i] == r[QS_WEAPON]) real = i;
        if (pend >= 0 && w[i] == pend) cur = i;
    }
    if (cur < 0) { cur = real; s_qs_want = -1; s_qs_stop_w = -1; }
    if (op == QS_OP_SLOT) { if (arg < 0 || arg >= n) return; to = arg; }
    else to = cur < 0 ? 0 : (cur + (op == QS_OP_NEXT ? 1 : n - 1)) % n;
    const int bar = qb_show(cur < 0 ? to : cur);  /* 04.11: полоса слотов - до загрузки оружия, видна сразу */
    if (to != cur) { qb_am_hide(); qs_snd(cpu, 0); }   /* 19.11 (слот 6): звук смены; плашка патронов прежнего - прочь */
    /* шаг через край (последний -> первый): выделение въезжает из-за края списка, а не проходит все слоты */
    if (bar && cur >= 0 && op != QS_OP_SLOT && n > 1) {
        if (op == QS_OP_NEXT && to < cur) s_qb_sel = -1.f;
        else if (op != QS_OP_NEXT && to > cur) s_qb_sel = (float)n;
    }
    const double now = qs_t();
    s_qs_rq_t = now;
    if (to == real) {                            /* обратно к оружию в руках - отложенную снять */
        s_qs_want = -1;
        if (s_qs_stop_w >= 0) {                  /* 12.11 (C2): и ожидание остановки - замок пада снят, идёт дальше */
            s_qs_stop_w = -1;
            fprintf(stderr, "quickslots: back to the weapon in hand - no wait for her stop f=%llu\n", (unsigned long long)s_frame_count);
        }
    }
    else if (s_qs_stop_w >= 0) {                 /* 12.11 (C2): ещё ждёт её остановки - сменить только цель ожидания */
        s_qs_stop_w = w[to];
        qs_fix_pair(r, w[to]);
    }
    else if (s_qs_gap > 0.0 && now - s_qs_eq_t < s_qs_gap) {   /* рано: копить, взять потом (dc_qslot_frame) */
        if (s_qs_want < 0) s_qs_want_t = now;
        s_qs_want = w[to];
        qs_fix_pair(r, w[to]);
    } else {
        s_qs_want = -1;
        qs_take(cpu, r, w[to]);
    }
    if (!bar) qs_show(r, w[to], to, n);
}

/* ⭐ 19.11.2026 вечер (игрок, слот 6: «при смене типа патрона надо включать анимацию перезарядки у Регины, чтобы она проиграла
 * анимацию перезарядки. Как будто бы перезарядила оружие»): после смены вида патронов (qs_ammo) - перезарядка самой игры с её
 * анимацией, как по R: стойка прицела, пустой магазин и ✕ игры, игра доливает новый вид по своему счёту. Прежде смена сразу
 * доливала магазин (func_8006AC78), и перезарядка после неё молчала («magazine full»). Игрок в прицеле - как встанет в стойку
 * после смены. Без прицела прицел игры (R1) держим мы: она вскидывает оружие, перезаряжает и опускает; пока идёт - замок пада
 * (стоит, как при смене оружия), камера и перекрестие - как без прицела (dc_qslot_aim_ours: memory.c штанга, main.cpp
 * перекрестие). Не вышло за 4 с (удар, сцена, отпустил прицел) - бросить; пустым магазин не оставлять (смена заново доливает).
 * DC_QS_AMMO_RELOAD=0 - как было (без анимации), =1 - только в прицеле. */
static int s_rg_mode = -1;
static int s_rg = 0;                             /* 1 - ждём стойку прицела, 2 - перезарядка (ждём долив), 3 - опускает */
static int s_rg_own = 0;                         /* прицел держим мы, не игрок */
static int s_rg_w = 0;
static uint64_t s_rg_f0 = 0, s_rg_f = 0;
volatile int g_dc_qslot_aim = 0;                 /* main.cpp: R1 игры, пока 1 (после замка пада) */
/* ⭐ 24.11.2026 (игрок, слот 33: «вот это доезжание камеры нужно исправить»). Смена патронов на бегу: R1 поднимался в том же
 * такте, игра входила в прицел с бега (act 6 sub 5: проскальзывание ~50-100 без шага назад), а опускание (sub 4) всё равно
 * делало шаг вперёд ~209 - Регина кончала перезарядку ~290 впереди места, где корень капсулы держал камеру (memory.c
 * DC_CAM_ROOT), и камера потом доезжала на неё. Теперь, пока она в движении (не стоит и не в прицеле), R1 ждёт: замок пада
 * уже снял направление, игра сама её останавливает (act 0), и стойка поднимается стоя (sub 0: шаг назад и возврат, итог
 * 27-80, как у перезарядки на месте). Не встала за DC_QS_RELOAD_STOP_MAX развёрток (30) - поднять, как прежде.
 * DC_QS_RELOAD_STOP=0 - R1 сразу, как было. */
static int s_rg_stop = -1, s_rg_stop_max = 30;
static int s_rg_wait = 0;                        /* R1 ждёт её остановки */
static int s_rg_noaim = 0;                       /* 26.11 ночь: эта перезарядка - по R без прицела (не смена патронов) */
static void qs_rg_begin(uint8_t *r, int w, int aim);
static void qs_rg_end(CPUState *cpu, uint8_t *r, const char *why) {
    const uint32_t pa = qs_pair(s_rg_w);
    const int empty = r && r[QS_WEAPON] == s_rg_w && r[pa] == 0 && r[pa + 1] <= 10 && qs_bag_count(r, 0x10 + r[pa + 1]) > 0;
    fprintf(stderr, "quickslots: ammo reload %s after %d vblanks (act %d sub %d, magazine %d)%s\n", why,
            (int)(s_frame_count - s_rg_f0), r ? r[QS_REG + 0x3Du] : -1, r ? r[QS_REG + 0x3Eu] : -1, r ? r[pa] : -1,
            empty ? " - refilled by the equip" : "");
    if (empty && cpu && qs_ready(r)) qs_equip(cpu, r, s_rg_w);   /* пустым не оставлять: смена заново доливает */
    s_rg = 0; s_rg_wait = 0; g_dc_qslot_aim = 0;
}
static void qs_rg_start(uint8_t *r, int w, int aim) {
    if (s_rg_mode < 0) {
        const char *e = getenv("DC_QS_AMMO_RELOAD");
        s_rg_mode = (e && *e) ? atoi(e) : 2;
        fprintf(stderr, "quickslots: ammo change - %s (DC_QS_AMMO_RELOAD=0 - no animation, =1 - only when aiming)\n",
                s_rg_mode == 0 ? "no reload animation" : s_rg_mode == 1 ? "the reload animation when aiming" : "the reload animation always");
    }
    if (s_rg_mode == 0 || (s_rg_mode == 1 && !aim)) { s_aim_reload = aim ? 45 : 0; return; }
    s_aim_reload = 0;
    s_rg_noaim = 0;
    qs_rg_begin(r, w, aim);
}
/* 26.11 ночь: сам ход перезарядки (её зовут и смена патронов, и R без прицела - qs_reload_noaim) */
static void qs_rg_begin(uint8_t *r, int w, int aim) {
    if (s_rg_stop < 0) {
        const char *e = getenv("DC_QS_RELOAD_STOP");
        s_rg_stop = (e && *e == '0') ? 0 : 1;
        e = getenv("DC_QS_RELOAD_STOP_MAX");
        if (e && *e) s_rg_stop_max = atoi(e);
        if (s_rg_stop_max < 2) s_rg_stop_max = 2;
        if (s_rg_stop_max > 120) s_rg_stop_max = 120;
        fprintf(stderr, "quickslots: an ammo reload on the move %s (DC_QS_RELOAD_STOP=0 - the weapon is raised at once, as before)\n",
                s_rg_stop ? "waits until the game has stopped her, then she raises the weapon standing" : "raises the weapon at once");
    }
    const int act = r[QS_REG + 0x3Du];
    s_rg = 1; s_rg_w = w; s_rg_own = !aim; s_rg_f0 = s_rg_f = s_frame_count;
    s_rg_wait = s_rg_own && s_rg_stop && act != 0 && act != 6;
    g_dc_qslot_aim = s_rg_own && !s_rg_wait;
    fprintf(stderr, "quickslots: ammo reload - %s (act %d sub %d) f=%llu\n",
            !s_rg_own ? "in the aim" : s_rg_wait ? "she moves - the weapon waits until she stops" : "she raises the weapon for it",
            act, r[QS_REG + 0x3Eu], (unsigned long long)s_frame_count);
}
static void qs_rg_tick(CPUState *cpu, uint8_t *r) {
    const uint64_t now = s_frame_count;
    const int act = r[QS_REG + 0x3Du], sub = r[QS_REG + 0x3Eu];
    const uint32_t pa = qs_pair(s_rg_w);
    if (!qs_ready(r) || r[QS_SCREEN] != 3 || r[QS_MODE] != 1 || qs_scene(r) || dc_stairs_drive_now() || r[QS_WEAPON] != s_rg_w) { qs_rg_end(cpu, r, "dropped (no control)"); return; }
    if (s_rg == 3) {                             /* опускает: камера как без прицела, пока не вышла из него */
        if (act != 6 || now - s_rg_f > 60) { s_rg = 0; g_dc_qslot_aim = 0;
            fprintf(stderr, "quickslots: ammo reload - lowered (act %d) after %d vblanks\n", act, (int)(now - s_rg_f0)); }
        return;
    }
    if (now - s_rg_f0 > 240) { qs_rg_end(cpu, r, "dropped (4 s)"); return; }
    if (s_rg == 1) {
        if (s_rg_wait) {                         /* 24.11: R1 ждёт, пока игра её остановит (замок пада снял направление) */
            if (act != 0 && now - s_rg_f0 < (uint64_t)s_rg_stop_max) return;
            s_rg_wait = 0; g_dc_qslot_aim = 1; s_rg_f = now;
            fprintf(stderr, "quickslots: ammo reload - %s after %d vblanks (act %d sub %d) - she raises the weapon\n",
                    act == 0 ? "she has stopped" : "she has not stopped", (int)(now - s_rg_f0), act, sub);
            return;
        }
        if (!s_rg_own && act != 6 && !dc_qs_input_aim() && now - s_rg_f0 > 20) { qs_rg_end(cpu, r, "dropped (the aim released)"); return; }
        if (!qs_aiming(r)) return;               /* стойка прицела ещё не встала */
        dc_qslot_pool_sync(r);                   /* игра дольёт по своему счёту - он из сумки */
        if (s_rg_noaim) {                        /* 26.11 ночь: R без прицела - как qs_reload: узнать вместимость магазина */
            s_watch = 90; s_watch_w = s_rg_w; s_watch_tot = r[pa + 1] <= 10 ? qs_bag_count(r, 0x10 + r[pa + 1]) : 0;
        }
        r[pa] = 0;
        g_dc_qslot_fire = 6;
        s_rg = 2; s_rg_f = now;
        fprintf(stderr, "quickslots: ammo reload - the game's reload (%d vblanks to the stance)\n", (int)(now - s_rg_f0));
        return;
    }
    /* 2: долито, и стойка снова ровная (анимация кончилась) */
    if (r[pa] > 0 && act == 6 && sub == 1 && now - s_rg_f > 12) {
        fprintf(stderr, "quickslots: ammo reload - done, %d in the magazine (%d vblanks)\n", r[pa], (int)(now - s_rg_f));
        if (s_rg_own) { s_rg = 3; s_rg_f = now; g_dc_qslot_aim = 0; } else s_rg = 0;
        return;
    }
    if (r[pa] == 0 && act == 6 && sub == 1 && now - s_rg_f > 40 && g_dc_qslot_fire == 0) {   /* ✕ не дошёл - ещё раз */
        g_dc_qslot_fire = 6; s_rg_f = now;
        fprintf(stderr, "quickslots: ammo reload - the fire again (no reload yet)\n");
    }
}
/* memory.c (штанга) и main.cpp (перекрестие): стойка прицела - наша, ради перезарядки, игрок не целится */
int dc_qslot_aim_ours(void) { return s_rg && s_rg_own; }

/* следующий вид патронов того же оружия, какой есть в сумке */
static void qs_ammo(CPUState *cpu, uint8_t *r) {
    if (!qs_can(r, 0)) return;
    const int w = r[QS_WEAPON];
    if ((w >> 4) < 1 || (w >> 4) > 3) return;
    const uint32_t pa = qs_pair(w);
    const int cur = r[pa + 1] <= 10 ? r[pa + 1] : -1, aim = qs_aiming(r);
    for (int i = 1; i <= 11; i++) {
        const int k = (cur + i + 11) % 11;
        if (k == cur || !qs_kind_ok(r, w, k) || qs_bag_count(r, 0x10 + k) <= 0) continue;
        r[pa] = 0; r[pa + 1] = (uint8_t)k;
        uint8_t ws[12];
        const int n = qs_weapons(r, ws);
        int slot = 0;
        for (int j = 0; j < n; j++) if (ws[j] == w) slot = j;
        qb_show(slot);                           /* 04.11: полоса - число нового вида; его название - строкой OSD */
        qb_am_show(w, k);                        /* 19.11 (слот 6): плашка вида патронов слева от оружия и звук */
        qs_snd(cpu, 1);
        qs_equip(cpu, r, w);
        qs_rg_start(r, w, aim || dc_qs_input_aim());   /* 19.11 вечер: анимация перезарядки (прежде s_aim_reload = aim ? 45 : 0) */
        qs_show(r, w, slot, n);
        return;
    }
    qs_osd("%s - no other ammo", qs_weapon_name(w));
}

/* ⭐ 26.11.2026 ночь (игрок: «Для перезагрузки не обязательно... в прицеливании вставать. Можно и без прицеливания, чтобы
 * регина перезаряжалась»): R (клавиша, мышь) без прицела - перезарядка самой игры с её анимацией тем же ходом, что после смены
 * патронов (qs_rg_begin): прицел игры держим мы, она вскидывает оружие, перезаряжает и опускает; на ходу сначала встаёт
 * (DC_QS_RELOAD_STOP); камера и перекрестие - как без прицела (dc_qslot_aim_ours). Кнопка геймпада Modern без прицела - бег,
 * как была (main.cpp зовёт сюда только не с геймпада). DC_QS_RELOAD_NOAIM=0 - как было («Aim to reload»). */
#define QS_ARG_NOAIM 100
static int s_rl_noaim = -1;
static int qs_rl_noaim_on(void) {
    if (s_rl_noaim < 0) {
        const char *e = getenv("DC_QS_RELOAD_NOAIM");
        s_rl_noaim = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "quickslots: R without the aim %s (DC_QS_RELOAD_NOAIM=0 - only \"Aim to reload\", as before)\n",
                s_rl_noaim ? "reloads: she raises the weapon, the game reloads it, she lowers it" : "only says \"Aim to reload\"");
    }
    return s_rl_noaim;
}

/* say: нажата кнопка - отказ строкой OSD (04.11: R при всех патронах в оружии молчал, игрок решил, что перезарядка не работает);
 * noaim: R без прицела (26.11 ночь) - те же проверки, перезарядка нашим прицелом */
static int qs_reload_go(uint8_t *r, int say, int noaim) {
    if (!noaim && !qs_aiming(r)) return 0;       /* перезаряжает только прицел - так в игре */
    if (noaim && !qs_can(r, 0)) return 0;        /* 26.11 ночь: к кадру игры управление ушло (дверь, удар, сцена) */
    const int w = r[QS_WEAPON];
    if ((w >> 4) < 1 || (w >> 4) > 3) return 0;
    const uint32_t pa = qs_pair(w);
    const int k = r[pa + 1];
    if (k > 10) { if (say) qs_osd("%s - no ammo", qs_weapon_name(w)); return 0; }
    const int cnt = r[pa], tot = qs_bag_count(r, 0x10 + k), cap = s_cap[w & 0x3F];
    if (tot <= cnt || (cap && cnt >= cap)) {     /* в сумке больше нет или магазин полон */
        if (say) qs_osd(tot <= cnt ? "%s - no spare ammo" : "%s - magazine full", qs_weapon_name(w));
        return 0;
    }
    if (noaim) {
        if (s_rg) return 0;                      /* уже идёт (смена патронов или прошлое R) */
        fprintf(stderr, "quickslots: reload %02X without the aim (%d of %d) - our aim for the game's reload (the \"ammo reload\" lines below)\n",
                w, cnt, tot);
        s_rg_noaim = 1;
        qs_rg_begin(r, w, 0);
        return 1;
    }
    dc_qslot_pool_sync(r);                       /* 04.11: игра дольёт по своему счёту - он из сумки */
    r[pa] = 0;
    g_dc_qslot_fire = 6;
    s_watch = 90; s_watch_w = w; s_watch_tot = tot;
    fprintf(stderr, "quickslots: reload %02X (%d of %d)\n", w, cnt, tot);
    return 1;
}
static int qs_reload(uint8_t *r, int say) { return qs_reload_go(r, say, 0); }

static void qs_watch(const uint8_t *r) {
    const int w = s_watch_w;
    if (--s_watch <= 0 || r[QS_WEAPON] != w) { s_watch = 0; return; }
    const int cnt = r[qs_pair(w)];
    if (!cnt) return;
    if (cnt < s_watch_tot && !s_cap[w & 0x3F]) {
        s_cap[w & 0x3F] = (uint8_t)cnt;
        fprintf(stderr, "quickslots: weapon %02X holds %d\n", w, cnt);
    }
    s_watch = 0;
}

static void qs_bag_take(uint8_t *r, int c) {     /* минус один; на 0 - ячейки ниже поднимаются, как у игры */
    if (--r[QS_INV + 4u * c + 1]) return;
    const int cap = qs_bag_cap(r);
    for (int i = c; i + 1 < cap; i++) memcpy(r + QS_INV + 4u * i, r + QS_INV + 4u * (i + 1), 4);
    memset(r + QS_INV + 4u * (cap - 1), 0, 4);
}

static void qs_heal(CPUState *cpu, uint8_t *r) {
    static const char *const nm[4] = { "Hemostat", "Med. Pak S", "Med. Pak M", "Med. Pak L" };
    if (!qs_can(r, 0)) return;
    const int hp = rd16(r, QS_HP), mx = rd16(r, QS_HP + 2u), bleed = (r[QS_RFLAGS] & 4) != 0;
    int id = -1;
    if (bleed) id = qs_cell(r, 0x1B) >= 0 ? 0x1B : (qs_cell(r, 0x1E) >= 0 ? 0x1E : -1);
    if (id < 0 && hp < mx) {
        static const int lo[3] = { 0x1C, 0x1D, 0x1E }, hi[3] = { 0x1D, 0x1E, 0x1C };
        const int *o = (mx - hp <= 300) ? lo : hi;
        for (int i = 0; i < 3 && id < 0; i++) if (qs_cell(r, o[i]) >= 0) id = o[i];
    }
    if (id < 0) { qs_osd(bleed || hp < mx ? "No healing items" : "Health is full"); return; }
    uint32_t used = 0;
    qs_call(cpu, func_8006BCD4, 0, 0x80000000u | (QS_ATTR + 12u * (uint32_t)id), 0, 0, &used);
    fprintf(stderr, "quickslots: heal %02X -> %u, hp %d -> %d of %d, bleeding %d -> %d\n", id, used, hp, rd16(r, QS_HP), mx,
            bleed, (r[QS_RFLAGS] & 4) != 0);
    if (!used) return;
    const int c = qs_cell(r, id);
    if (c >= 0) qs_bag_take(r, c);
    qs_osd("%s used", nm[id - 0x1B]);
}

/* main.cpp (кнопки) и порт: op - QS_OP_*, arg - слот для QS_OP_SLOT (0..3). 1 - принято (сделает ближайший кадр игры) */
int dc_qslot_request(int op, int arg) {
    uint8_t *r = memory_get_ram_ptr();
    if (!r || !qs_ready(r) || dc_menu_is_open() || op < QS_OP_NEXT || op > QS_OP_SE) return 0;
    if (op == QS_OP_HEAL && dc_qslot_heal_off()) return 0;   /* 02.12 ночь: лечение выключено (DC_QS_HEAL_OFF=0 - как было) */
    if (op == QS_OP_RELOAD && !qs_aiming(r)) return 0;
    /* 04.11 вечер: смена оружия или патронов в прицеле - перекрестие спрятать с нажатия до нового прицела (dc_qslot_xhair_hide) */
    if (op != QS_OP_RELOAD && op != QS_OP_HEAL && op != QS_OP_SE) {
        qs_opts();
        if (s_qs_xhold && (r[QS_REG + 0x3Du] == 6 || dc_qs_input_aim())) { s_xh = 1; s_xh_t = qs_t(); }
    }
    s_arg = arg; s_op = op; g_dc_qslot_pending = 1;
    return 1;
}
/* 04.11.2026: R (клавиша, мышь) не в прицеле молчал - подсказка; у кнопки геймпада Modern без прицела другое дело (бег), ей - нет.
 * 26.11 ночь: с DC_QS_RELOAD_NOAIM - не подсказка, а перезарядка без прицела (qs_reload_go, ближайший кадр игры) */
void dc_qslot_reload_hint(void) {
    const uint8_t *r = memory_get_ram_ptr();
    if (r && qs_ready(r) && !dc_menu_is_open() && qs_can(r, 0) && !qs_aiming(r)) {
        if (qs_rl_noaim_on()) { s_arg = QS_ARG_NOAIM; s_op = QS_OP_RELOAD; g_dc_qslot_pending = 1; }
        else qs_osd("Aim to reload");
    }
}

/* debug_server.c: вход func_80020784 из главной задачи (конец такта), пока g_dc_qslot_pending */
void dc_qslot_frame(CPUState *cpu) {
    uint8_t *r = memory_get_ram_ptr();
    if (s_busy || !r) return;
#ifndef DCME_RELEASE
    if (s_se_win > 0 && --s_se_win == 0) dc_spu_se_solo_window(0);   /* 19.11: окно голосов звука из порта закрыто */
#endif
    if (s_snd_pend >= 0) { s_busy = 1; qs_snd_tick(cpu); s_busy = 0; }   /* 21.11 (r): звук смены - после загрузки оружия */
    if (s_watch > 0) qs_watch(r);
    if (s_rg) qs_rg_tick(cpu, r);                /* 19.11 вечер: перезарядка после смены патронов */
    if (s_aim_reload > 0) {
        s_aim_reload--;
        if (qs_aiming(r) && qs_reload(r, 0)) s_aim_reload = 0;
    }
    const int op = s_op, arg = s_arg;
    s_op = 0;
    if (op && qs_ready(r)) {
        s_busy = 1;
        if (op == QS_OP_AMMO) qs_ammo(cpu, r);
        else if (op == QS_OP_SE) qs_port_se(cpu, arg);
        else if (op == QS_OP_RELOAD) qs_reload_go(r, 1, arg == QS_ARG_NOAIM && !qs_aiming(r));   /* 26.11 ночь: R без прицела */
        else if (op == QS_OP_HEAL) qs_heal(cpu, r);
        else qs_switch(cpu, r, op, arg);
        s_busy = 0;
    }
    /* 04.11 вечер: отложенная смена - когда прошло DC_QS_GAP от прошлой и нажатия улеглись; за 3 с не вышло - забыть */
    if (!op && s_qs_want >= 0) {
        const double now = qs_t();
        if (now - s_qs_want_t > 3.0 || !qs_ready(r)) s_qs_want = -1;
        else if (now - s_qs_eq_t >= s_qs_gap && now - s_qs_rq_t >= s_qs_settle && qs_can(r, 0)) {
            uint8_t w[12];
            const int n = qs_weapons(r, w), want = s_qs_want;
            int ok = 0;
            for (int i = 0; i < n; i++) if (w[i] == want) ok = 1;
            s_qs_want = -1;
            if (ok && want != r[QS_WEAPON]) { s_busy = 1; qs_take(cpu, r, want); s_busy = 0; }
        }
    }
    /* 12.11 вечер (C2): оружие ждёт её остановки - встала (место то же, что тактом раньше) или вышел срок - взять */
    if (!op && s_qs_stop_w >= 0) {
        const int waited = (int)(s_frame_count - s_qs_stop_f), want = s_qs_stop_w;
        static int nl = 0;
        if (!qs_ready(r) || (waited >= s_qs_stop_max && !qs_can(r, 0))) {
            s_qs_stop_w = -1;
            if (nl++ < 40) fprintf(stderr, "quickslots: weapon %02X dropped - no control after %d vblanks (act %d)\n", want, waited,
                                   r[QS_REG + 0x3Du]);
        } else if (qs_can(r, 0) && (!qs_moving(r) || waited >= s_qs_stop_max)) {
            uint8_t w[12];
            const int n = qs_weapons(r, w);
            int ok = 0;
            for (int i = 0; i < n; i++) if (w[i] == want) ok = 1;
            s_qs_stop_w = -1;
            if (nl++ < 40) fprintf(stderr, "quickslots: %s after %d vblanks (act %d sub %d) - weapon %02X\n",
                                   qs_moving(r) ? "she has not stopped" : "she has stopped", waited, r[QS_REG + 0x3Du], r[QS_REG + 0x3Eu], want);
            if (ok && want != r[QS_WEAPON]) { s_busy = 1; qs_equip(cpu, r, want); s_busy = 0; }
        }
    }
    if (s_xh == 1 && s_qs_want < 0 && s_qs_stop_w < 0 && !s_op) s_xh = 0;   /* смены не было (отказ, то же оружие) - перекрестие как было */
    g_dc_qslot_pending = s_op || s_watch > 0 || s_aim_reload > 0 || s_qs_want >= 0 || s_qs_stop_w >= 0 || s_se_win > 0 || s_rg ||
                         s_snd_pend >= 0;
}

/* ===== 04.11 вечер: что видят камера, перекрестие, замок пада и ускорение загрузок, пока идёт смена ========================== */
/* memory.c (штанга nOTS): 2 - камера прицела, 1 - бега, 0 - своя. Держит, пока грузится и стоит замок; потом - пока ввод
 * тот же, а Регина ещё не вернулась в прицел (не пошла); не дольше 2 с */
int dc_qslot_cam_hold(void) {
    static uint64_t lockf = 0;                   /* последняя развёртка под замком: ввод после него оживает не в тот же кадр */
    if (!s_ch) return 0;
    const uint8_t *r = memory_get_ram_ptr();
    if (!r || r[QS_SCREEN] != 3 || r[QS_MODE] != 1 || qs_scene(r) || dc_stairs_drive_now()) { s_ch = 0; return 0; }
    int done = qs_t() - s_ch_t > 2.0;
    /* ⭐ 23.11.2026 (игрок, слот 33: «перезарядки, когда ты во время бега нажимаешь это, почему-то камера остается в режиме
     * отдаления при беге... если регина остановилась, она в дефолтное положение приходит, как обычно»). Смена патронов на бегу:
     * наша перезарядка (s_rg, прицел держим мы) стоит под замком пада (dc_qslot_hold_pad), замок каждый кадр обновлял lockf -
     * удержание бега (s_ch 1) жило до предела 2 с, штанга оставалась беговой, пока Регина стоит и перезаряжается. Теперь
     * удержание бега снимается, как только идёт наша перезарядка: штанга ведёт себя, как при обычной остановке (бег - пока
     * игра ещё бежит, потом своя). Удержание прицела (s_ch 2) и смена оружия без перезарядки - как были.
     * DC_QS_RELOAD_RUNCAM=0 - как было. */
    static int rlrun = -1;
    if (rlrun < 0) { const char *e = getenv("DC_QS_RELOAD_RUNCAM"); rlrun = (e && *e == '0') ? 0 : 1;
        fprintf(stderr, "quickslots: the run camera hold %s during the reload after an ammo change (DC_QS_RELOAD_RUNCAM=0 - kept, as before)\n",
                rlrun ? "is let go" : "is kept"); }
    const int rl_free = rlrun && s_ch == 1 && s_rg && s_rg_own;
    if (rl_free) done = 1;
    else if (s_qs_loading || dc_qs_pad_locked() || s_frame_count - s_qs_eq_f < 4) lockf = s_frame_count;
    else if (!done && s_frame_count - lockf > 3) {
        const int act = r[QS_REG + 0x3Du];
        done = (s_ch == 2) ? (act == 6 || !dc_qs_input_aim()) : (act != 0 || !dc_qs_input_move());
    }
    if (done) {
        static int n = 0;
        if (n++ < 40) fprintf(stderr, "quickslots: camera hold %d released (act %d)%s f=%llu\n", s_ch, r[QS_REG + 0x3Du],
                              rl_free ? " - our reload, she stands" : "", (unsigned long long)s_frame_count);
        s_ch = 0;
        return 0;
    }
    return s_ch;
}
/* main.cpp (перекрестие): с нажатия смены в прицеле до конца загрузки и замка после неё; не дольше 3 с */
int dc_qslot_xhair_hide(void) {
    if (s_rg && s_rg_own) return 1;             /* 19.11 вечер: стойка ради перезарядки - не прицел игрока */
    if (!s_xh) return 0;
    if (qs_t() - s_xh_t > 3.0) { s_xh = 0; return 0; }
    if (s_xh == 2 && !s_qs_loading && s_qs_want < 0 && !dc_qs_pad_locked() &&
        !(s_qs_xheq && qs_eq_lock_window())) {   /* 10.12: и не в развёртках до замка смены (DC_QS_XHAIR_EQ) */
        static int n = 0;
        if (n++ < 40) fprintf(stderr, "quickslots: crosshair hold released %llu vblanks after the weapon was taken f=%llu\n",
                              (unsigned long long)(s_frame_count - s_qs_eq_f), (unsigned long long)s_frame_count);
        s_xh = 0; return 0;
    }
    return 1;
}
/* 10.12.2026: развёртки сразу после взятия оружия, пока замок пада этой смены ещё не встал (его ставит слой ввода следующей
 * развёртки) - одно определение для замка (dc_qslot_hold_pad) и для перекрестия (dc_qslot_xhair_hide) */
static int qs_eq_lock_window(void) {
    return s_qs_eq_n && s_frame_count - s_qs_eq_f < 2;
}
/* main.cpp (замок пада nOTS): идёт смена оружия - Регина стоит; хвост замка DC_CUT_LOCK_TAIL - его */
int dc_qslot_hold_pad(void) {
    return s_qs_loading || s_qs_stop_w >= 0 || qs_eq_lock_window() ||   /* 12.11 (C2): и пока ждём остановки */
           (s_rg && s_rg_own);                   /* 19.11 вечер: перезарядка после смены патронов без прицела - стоит */
}
/* main.cpp (удержания показа): идёт смена оружия или с её конца прошло меньше 10 развёрток - кадр без мира игры не показывать */
int dc_qslot_hold_picture(void) {
    if (!s_qs_pichold) return 0;
    return s_qs_loading || (s_qs_eq_n && s_frame_count - s_qs_eq_f < 10);
}
/* main.cpp (ускорение загрузок): загрузка кончилась, а игра ещё не прислала свой мир (2-4 развёртки, в них ничего не движется) -
 * их тоже ускорить; до первого кадра с миром игры и не дольше 8 развёрток после смены. DC_QS_FF_POST=0 - не ускорять */
int dc_qslot_ff_post(int world_now) {
    static uint64_t done_eq = ~(uint64_t)0;
    if (!s_qs_ff || !s_qs_ffpost || s_qs_loading || !s_qs_eq_n || done_eq == s_qs_eq_f) return 0;
    if (!s_qs_eq_load) return 0;                /* 25.11 вечер: смена без загрузки (DC_QS_WMEM) - кадр мира и так в такт */
    if (world_now || s_frame_count - s_qs_eq_f >= 8) { done_eq = s_qs_eq_f; return 0; }
    return 1;
}
/* main.cpp (ускорение загрузок, штамп проектора, 12.11 вечер C1): идёт загрузка оружия или с её конца меньше 12 развёрток */
int dc_qslot_switch_window(void) {
    return s_qs_loading || (s_qs_eq_n && s_frame_count - s_qs_eq_f < 12);
}
/* pt_anim.c (12.11 вечер C2, поза после смены): номер последней смены (-1 - идёт загрузка), развёртки её начала и конца */
int dc_qslot_pose_switch(uint64_t *f0, uint64_t *f1) {
    if (f0) *f0 = s_qs_eq_f0;
    if (f1) *f1 = s_qs_eq_f;
    return s_qs_loading ? -1 : s_qs_eq_n;
}
/* main.cpp (ускорение загрузок): идёт func_8004FEE8 - ускорить только эти кадры (задача игры стоит, мир не движется); без хвоста */
int dc_qslot_loading(void) {
    return s_qs_loading && s_qs_ff;
}
/* main.cpp (ускорение загрузок по потоку CD): привод дочитывает сразу после загрузки оружия - это не новая загрузка, ускорять
 * нечего. Зовут, только пока поток идёт: пропуск развёртки = привод замолк, следующий поток - уже другая загрузка (дверь) */
int dc_qslot_cd_quiet(void) {
    static uint64_t last = 0, eq = 0;
    static int on = 0;
    const uint64_t f = s_frame_count;
    if (!s_qs_ff || s_qs_loading || !s_qs_eq_n) return 0;
    if (eq != s_qs_eq_f) { eq = s_qs_eq_f; on = (f <= eq + 2); last = f; }   /* первый вызов после смены оружия */
    if (on && (f > last + 1 || f > eq + 60)) on = 0;
    if (on) last = f;
    return on;
}
