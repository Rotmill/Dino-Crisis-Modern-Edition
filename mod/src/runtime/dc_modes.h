/* dc_modes.h - GAME MODES, THE GAME SIDE (13.12.2026).
 * The player: "Start the work on the modes... so that through the studio I could use anything, all of the studio, to make a new
 * mode"; "a framework of modes where each mode can have its own preset of settings and cheats... Any settings: you change them,
 * and for this mode it is all kept". The contract with the studio: WORKS\WORK_2026-12-13_MODES\MODES_SPEC.md (sections 0-12).
 *
 * A mode is a folder laid out like a package of mods (mod.json with a "mode" block, rooms, characters, textures...):
 *   his modes  - DC_MODES_DIR\<id>\ (the dev bat: DevMod\modes), else modes\<id>\ next to the game's data (the release: data\modes);
 *   user modes - a package of mods (mods\<folder>\) whose mod.json has the "mode" block; an off package is not offered.
 * The difficulty screen shows a row for each mode under NORMAL / EASY (main.cpp). Picking one turns it on: the game's files are
 * read as the game + the player's packages + the mode's "uses" + the mode's folder on top (dc_mods.c view); its own settings
 * and cheats (dc_settings.c, dc_cheats.c: the mode's mode.cfg, then the player's changes in that mode,
 * saves\<id>\mode_user.cfg); its start (start.json) once its NEW GAME gives the control. Back on the title - the game as it was.
 * DC_MODES=0 - off: no rows, no profiles, the game as before. */
#ifndef DC_MODES_H
#define DC_MODES_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

int  dc_modes_enabled(void);                 /* DC_MODES=0 - off */
void dc_modes_set_exe(const char *path);     /* the game's PS-X EXE (game.toml exe): which disc it is, for the block's "disc" */
const char *dc_modes_disc(void);             /* "usa11", "pl", ...; "unknown" - an exe not in the table */

/* the modes found (his first, then the users', each by "order", then by title); reading again logs only a change */
int  dc_modes_scan(void);
int  dc_modes_count(void);
const char *dc_modes_id(int i);
const char *dc_modes_title(int i);           /* up to 16 ASCII characters */
const char *dc_modes_about(int i);           /* "" or up to 40 characters (UTF-8) */
const char *dc_modes_version(int i);         /* 14.12: mod.json "version" (top level), "" - none */
int  dc_modes_find(const char *id);          /* index or -1 */

/* on / off. dc_modes_begin reads its mode.cfg, start.json and the player's file, sets its layers; 0 - it did not start (the
 * reason in the log: "modes: <id> did not start: ..."). The caller turns the profiles and the view (main.cpp dc_mode_on). */
int  dc_modes_begin(int i);
void dc_modes_end(const char *why);
int  dc_modes_active(void);
const char *dc_modes_active_id(void);        /* "" when off */
int  dc_modes_base_easy(void);               /* the block's "base": 1 easy, 0 normal */
int  dc_modes_player_cheats(void);           /* 0 - the author locked the cheats ("player_cheats": false) */
int  dc_modes_his(void);                     /* 1 - the active one is one of his modes (DC_MODES_DIR / modes) */
const char *dc_modes_active_title(void);     /* 14.12: "" when off */
const char *dc_modes_active_version(void);

/* 14.12.2026 (stage 3, MODES_SPEC.md 7) - the saves of a mode: saves\<id>\ next to dc_user.cfg - its memory cards, its
 * quicksaves, mode.txt (id, version, title of the mode that used the folder last) */
void dc_modes_saves_dir(const char *id, char *out, size_t cap);
int  dc_modes_saves_prepare(void);           /* the active mode: the folder made, mode.txt written if it differs; 1 - ok */
int  dc_modes_saves_found(int i);            /* bits: 1 - a save on one of its cards, 2 - a quicksave */
const char *dc_modes_saves_version(int i, char *out, size_t cap);   /* version= of its mode.txt ("" - none) */

/* key=value maps of the active mode: its mode.cfg (read at dc_modes_begin) and the player's saves\<id>\mode_user.cfg */
typedef void (*DcModesKv)(const char *key, const char *val, void *ud);
void dc_modes_cfg_each(DcModesKv cb, void *ud);
int  dc_modes_cfg_count(void);
const char *dc_modes_user_get(const char *key);
void dc_modes_user_set(const char *key, const char *val);
void dc_modes_user_del(const char *key);
void dc_modes_user_each(DcModesKv cb, void *ud);
void dc_modes_user_flush(void);              /* writes the file when something changed (tmp + replace) */

/* the layers of the active mode for the view of mods (dc_mods.c) */
#define DC_MODES_USES 16
typedef struct {
    int  on;
    char dir[600];                           /* the mode's folder (UTF-8, absolute or from the current folder) - the top layer */
    char pack[96];                           /* a user mode: its package folder in mods (not a normal layer), "" - his mode */
    char skip[2][64];                        /* its settings and start files (not files of the game) */
    int  nuses;
    char uses[DC_MODES_USES][96];            /* the "uses" packages: their folders in mods */
} DcModeLayers;
void dc_modes_layers_get(DcModeLayers *out);
int  dc_modes_json_is_mode(const char *text, size_t n);   /* a mod.json with the "mode" block (such a package is no normal layer) */

/* the start of the active mode (start.json); NULL - none (the game's own NEW GAME) */
#define DC_MODES_FLAGS 256
typedef struct DcModeStart {
    char room[8];                            /* "ST106" */
    int  stage, room_no;                     /* 0x800C12F1, 0x800C12F0 */
    int  has_at, at[4];                      /* x, y, z, turn (0x800B789C..A3) */
    int  scene;                              /* the door scene (0x800B7897) */
    int  has_bag, nbag;                      /* has_bag and nbag 0 - an empty bag */
    unsigned char bag[32][2];                /* item, count */
    int  has_weapons, weapons;               /* bits 1..10 */
    int  nflags;
    struct { short bank, bit; unsigned char on; } flags[DC_MODES_FLAGS];
} DcModeStart;
const DcModeStart *dc_modes_start(void);

#ifdef __cplusplus
}
#endif
#endif
