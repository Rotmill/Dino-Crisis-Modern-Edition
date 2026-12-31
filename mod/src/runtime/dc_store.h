/* dc_store.h - 25.12.2026: THE DATA OF THE ROOMS IS READ ONCE, WHEN THE GAME STARTS (dc_store.cpp).
 * The player, not for the first time: "Let all of this be learned when the game starts ... the data of the rooms, of the light, the maps, the meshes is read once, everything is ready ... No
 * detecting in real time"; "I have said it so many times ... each time you do not fix it and keep reading everything in real time. The data is static". Measured before it (filetrace): 251 looks
 * at files in 16 seconds of play with two quick loads - the lamps of the room, the base of the light, the lists of the materials checked every second, the light, the rules, the collision, the
 * script of a room opened on every entry.
 * At the start every small file of the rooms goes into the memory (mods: rooms, collision; RoomBake: display, export, lights, tint, zfight; exported_rooms\collision; the tuning files dc_*.cfg
 * beside the game), with the time and the size of the big ones (the light maps, the baked AO). After that the loaders take them from here: the disk is not touched. A file changed while the game
 * runs (the studio saved it, a package of mods switched) is told by the system, not looked for: that file is read again and dc_store_gen() grows - whoever keeps something of a file compares one
 * number. DC_STORE=0 - as before (the disk every time, the checks once a second). */
#ifndef DC_STORE_H
#define DC_STORE_H
#include <stddef.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
void dc_store_start(void);                                             /* main.cpp, once the folders of the mods are known: threads of its own list and read */
void dc_store_wait(void);                                              /* everything is in the memory */
int dc_store_on(void);                                                 /* 0 - DC_STORE=0 */
int dc_store_started(void);                                            /* 1 - the folders are known, the reading has begun */
int dc_store_watches(void);                                            /* 1 - the folder of the game is watched too: a file of the tuning changed there makes dc_store_gen() grow */
void dc_store_mods_changed(void);                                      /* dc_mods.c: the folder of the mods was read again */
void dc_store_touch(const char *path);                                 /* the game itself wrote this file: it is read again now */
unsigned dc_store_gen(void);                                           /* grows with every change */
int dc_store_stat(const char *path, long long *mt, long long *sz);     /* 1 - there is such a file: its time and size (else both are -1) */
int dc_store_any(const char *pattern);                                 /* folder\begin*.ext - 1: there is such a file (or the store does not answer for that folder), 0: there is none */
/* a file as the C library gives it, from the memory; one that is not in the folders above - from the disk */
typedef struct DcSF DcSF;
DcSF *dc_sf_open(const char *path, const char *mode);                  /* "r", "rb" */
char *dc_sf_gets(char *b, int cap, DcSF *f);
size_t dc_sf_read(void *d, size_t size, size_t n, DcSF *f);
int dc_sf_seek(DcSF *f, long o, int whence);
long dc_sf_tell(DcSF *f);
void dc_sf_close(DcSF *f);
int dc_arm_files(void);                                                /* DC_ARM_FILES=1 - the dev's trigger files (nots_dump.on, primburst.on) are looked for while the game runs; else never */
#ifdef __cplusplus
}
#endif
#endif
