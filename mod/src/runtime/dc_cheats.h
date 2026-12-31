/* ЧИТЫ (01.11.2026): сторона игры договора со студией - dc_cheats.c. Номера ключей - для меню (вкладка CHEATS). */
#ifndef DC_CHEATS_H
#define DC_CHEATS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* порядок - как в CHEATS_SPEC.md студии */
enum {
    CH_ON,
    CH_HEALTH, CH_DMG_TAKEN, CH_REGEN, CH_NO_BLEED, CH_SPEED, CH_COSTUME, CH_PLAY_AS, CH_UNSEEN,
    CH_INF_AMMO, CH_NO_RELOAD, CH_DMG_DEALT, CH_ONE_HIT, CH_RAPID_FIRE, CH_ALL_WEAPONS, CH_INF_GL,
    CH_PICKUP, CH_PICKUP_HG, CH_PICKUP_SG, CH_PICKUP_GL, CH_PICKUP_DART, CH_HEAL, CH_INF_ITEMS, CH_FREE_BOXES, CH_ALL_MAPS,
    CH_SPAWN, CH_ENEMY_SPEED, CH_FOLLOW, CH_FREEZE, CH_DINO_KIND,
    CH_FREEZE_TIMERS, CH_STOP_CLOCK, CH_SAVE_ANY, CH_UNLOCK,
    /* 01.11.2026 вечер (игрок): число динозавров, случайные предметы, общие ползунки здоровья динозавров и урона + отдельные
     * по видам и по оружию - в конце, чтобы прежние номера не сдвигались */
    CH_ENEMY_COUNT, CH_RAND_ITEMS, CH_ENEMY_HP, CH_ENEMY_HP_RAPTOR, CH_ENEMY_HP_PTERA, CH_ENEMY_HP_TREX,
    CH_DMG_TAKEN_RAPTOR, CH_DMG_TAKEN_PTERA, CH_DMG_TAKEN_TREX, CH_DMG_HG, CH_DMG_SG, CH_DMG_GL, CH_DMG_DART,
    /* 02.11.2026 (разбор студии, пункт 21): скорость игры, бесконечные продолжения, вырваться сразу */
    CH_GAME_SPEED, CH_INF_CONTINUES, CH_DANGER_ESCAPE,
    /* 02.11.2026 вечер (игрок: «Есть же еще терезинозавры, и есть эти мелкие динозаврики»): теризинозавр и компсогнаты -
     * свои множители «по видам» (прежде шли как рапторы) */
    CH_ENEMY_HP_THERI, CH_ENEMY_HP_COMPY, CH_DMG_TAKEN_THERI, CH_DMG_TAKEN_COMPY,
    /* 06.12.2026 (игрок: «health bar для противников и для Регины... Это все опции в разделе «Читы»»): шкалы здоровья - у Регины
     * в левом верхнем углу экрана, у динозавров над телом (gpu_vk_raster.cpp dcvk_hpbars_dma) */
    CH_HPBAR_REGINA, CH_HPBAR_ENEMY,
    /* 14.12.2026 вечер (игрок: «Трупы в выпуске. Выключить, сделать пунктом в читс»): трупы на месте убийства - пункт
     * Bodies Stay вкладки CHEATS (прежде шли без выключателя читов, только откат DC_CHEAT_CORPSES) */
    CH_CORPSES,
    CH_COUNT
};

int   dc_cheats_enabled(void);          /* DC_CHEATS=0 - откат: ни файлов, ни читов, ни вкладки */
void  dc_cheats_init(void);             /* после dc_menu_load: dc_cheats_caps.cfg и первое чтение dc_cheats.cfg */
void  dc_cheats_tick(void);             /* раз в кадр игры, у чтения пада */
float dc_cheat_get(int k);              /* значение из файла (для меню) */
void  dc_cheat_set(int k, float v);     /* из меню: значение и сразу файл */
int   dc_cheat_supported(int k);
/* 06.12.2026 ночь: Fire Speed (строка меню x1..x10 вместо переключателя Rapid Fire, ключ cheat.rapid_fire) - во сколько раз
 * быстрее шаги оружия Регины (1 - как в игре); dc_cheat_fire_speed_on() - 0 при откате DC_CHEAT_FIRE_SPEED=0 (переключатель) */
float dc_cheat_fire_speed(void);
int   dc_cheat_fire_speed_on(void);
int   dc_cheats_hpbars(void);          /* 06.12.2026: шкалы здоровья - бит 0 Регина, бит 1 динозавры (0 - читы сняты или ключи выкл);
                                        * бит 2 / 3 - Always (иначе After Damage: видна после удара, Регина 5 с, динозавр 3 с) */
float dc_cheats_game_speed(void);      /* 02.11: «Скорость игры» 0.5..3 (1 - как в игре): main.cpp делит на неё период такта сетки,
                                        * выдача звука - на неё же */
void  dc_cheats_reset(void);
int   dc_cheats_preset_save(int slot);  /* 16.11: пресет 1..10 (08.12, было 1..5) - dc_cheats_preset<N>.cfg; 1 записан, -1 нет */
/* 13.12.2026: game modes (dc_modes.c) - the mode's own cheats: the defaults, its author's mode.cfg, the player's changes in
 * the mode (saves\<id>\mode_user.cfg); dc_cheats.cfg is not read or written while it is on. locked - the author's
 * "player_cheats": false (the menu changes nothing). The end reads dc_cheats.cfg again. */
void  dc_cheats_mode_begin(int locked);
void  dc_cheats_mode_end(void);
int   dc_cheats_mode_locked(void);
int   dc_cheats_preset_load(int slot);  /* 16.11: 1 загружен, 0 пресет пуст (файла нет), -1 нет */            /* всё по умолчанию, файл - один раз */
/* 03.11: «Выдать предмет» - полная стопка предмета id (0x10..0x23) в сумку: сколько положено, 0 - сумка полна, -1 - не в игре,
 * -2 - читы выключены; dc_cheats_give_on() - 0 при откате DC_CHEAT_GIVE=0 (строк нет) */
int   dc_cheats_give(int id);
int   dc_cheats_give_on(void);
/* 02.11 ночь (слот 49 игрока): бит 0x04 0xB8F30 «сцена на движке» - байт состояния актёра слота 8 (+356, в сценах там напарник);
 * у динозавра в слоте 8 (копия «Числа динозавров» или динозавр комнаты) это его ИИ, не сцена. 1 - сцена (memory.c) */
int   dc_scene_bit(const uint8_t *r);
extern int g_dc_cheat_wf;               /* не 0 - записи игры в поля читов идут через dc_cheat_filter */
uint32_t dc_cheat_filter(uint32_t phys, uint32_t val, int w);
void  dc_cheats_wslow(void (*mark)(uint32_t lo, uint32_t hi));
/* 01.11 ночь: больше динозавров (x2 / x3), 02.11: шанс появления - debug_server.c зовёт на входе в комнату (func_80047BDC), в
 * ожидание кадра (func_8008786C), в команды 0x20, 0x28, 0x59, 0x5B, 0x5C скрипта комнаты, в выдачу ячейки сумки на «Использовать»
 * (func_8006BB1C), в трату реанимации (func_800614EC), в подбор находки (func_8001B4C0), в аварийный ящик (func_8001B930) и для
 * «Костюма» - в инициализацию Регины (func_8004D294), набор движений (func_8004FEE8), картинки предметов (func_8002A178) и
 * загрузку списка (func_800554F4), пока g_dc_cheat_hooks не 0; 2 - на каждом входе в функцию (стоит временная правка) */
extern volatile int g_dc_cheat_hooks;
struct CPUState;
void  dc_cheats_entry(struct CPUState *cpu, uint32_t fn);

#ifdef __cplusplus
}
#endif
#endif
