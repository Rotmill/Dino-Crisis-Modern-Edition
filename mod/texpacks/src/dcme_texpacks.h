/* Dino Crisis ME Studio: the HD texture pack import built inside the game (07.12.2026, S109) - the C entry; the steps are
   texpacks.h's. image_utf8 - the game's image as the studio opens it; mods_utf8 - the game's mods folder (the packs: its
   DCME_TEXPACKS_DIR, folders of pictures; an archive is left with a line). line - each line of the report (UTF-8, English),
   the last one "texture packs: ..."; ud - passed to it. Returns 0 - done or nothing new, 1 - a pack not taken or an error.
   Once per run, from a worker thread; on return it keeps no memory and no thread.
   08.12.2026 (S110): on every core of the machine (the processors the game may run on), below normal priority, with as many
   pictures in memory at once as half the free memory holds and 3 files read or written at once.
   08.12.2026 (S112): the disc's textures (the catalog and the index the pictures are placed by) read on every core too, the
   index once for all the packs. */
#ifndef DCME_TEXPACKS_H
#define DCME_TEXPACKS_H

/* 08.12.2026 (S111, the player: "rename texture packs - it is unclear here, something like third-party texture packs"; mods
   has textures too, the studio's own): the packs' folder in mods - the package of their textures, its .packs and
   .packs\skip.txt. Till S110 it was DCME_TEXPACKS_OLD_DIR: dcme_texpacks moves that one here first, whole (the packs it took
   stay taken), with its line of load_order.txt (in its place, on or off as it was) and the name in its mod.json, one line
   "texture packs: mods\Texture Packs is now mods\Third-Party Texture Packs". Both there: a new one with no file in it (made
   by hand, by the README or in Explorer) is taken away and the old one moved; else nothing merged, one line, the new one
   used. The old one cannot be renamed (a program has it open): one line, the last, 1 - nothing imported, tried again next
   time. */
#define DCME_TEXPACKS_DIR "Third-Party Texture Packs"
#define DCME_TEXPACKS_OLD_DIR "Texture Packs"

#ifdef __cplusplus
extern "C" {
#endif

int dcme_texpacks(const char* image_utf8, const char* mods_utf8, void (*line)(const char* utf8, void* ud), void* ud);

/* 08.12.2026 (S110): the same with the progress for a window. progress (NULL - none) gets the stage: 0 - the image opened and
   its textures read (S112: done of total files of the disc - the textures' catalog, then the index the pictures are placed
   by, read once for all the packs of a run, on every core; name - the pack, "HD"; 0 of 0 and an empty name while the image
   opens; a pack after the one that read the index - done = total), 1 - the pack's pictures placed (done of
   total pictures; name - the picture relative to DCME_TEXPACKS_DIR, "HD\ST105\p21.png"), 2 - the textures written (done of total
   textures; name - the picture they are made from), 3 - the lists built (done = total = 0, name empty); 0, 1, 2 again for each
   pack. Calls never at once, from any of the import's threads (line's too: from the calling thread), once in about 30 ms at
   most, but a new stage and done = total always; done never goes back in a stage. Nothing new: no progress call at all (it
   returns at once). name - UTF-8, valid during the call only. */
int dcme_texpacks2(const char* image_utf8, const char* mods_utf8, void (*line)(const char* utf8, void* ud),
                   void (*progress)(int stage, int done, int total, const char* name_utf8, void* ud), void* ud);

/* ⭐ 16.12.2026 (the game; the player: the packs on every disc version the game is installed from): the same with the game's
   own list of its disc's files - files_tsv, "path<TAB>first sector<TAB>bytes" lines (UTF-8; dc_mods.c builds it from the files
   it reads, the directory's or the version's list). The files the ISO directory does not show are taken from it, and the disc
   is Dino Crisis by its data (ST100.DAT and CORE.DAT) whatever its boot exe is called - PAL, Japanese, translations. files_tsv
   NULL - as dcme_texpacks2. */
int dcme_texpacks3(const char* image_utf8, const char* mods_utf8, const char* files_tsv,
                   void (*line)(const char* utf8, void* ud),
                   void (*progress)(int stage, int done, int total, const char* name_utf8, void* ud), void* ud);

/* 28.12.2026 (the game; the player: what people put into mods is to be told by what it is, wherever it lies): the same with the
   folders of pictures the game has found, folders_utf8 - full paths, UTF-8, a line each: these are the packs of the run. One in
   DCME_TEXPACKS_DIR moves into .packs when it is taken, as ever; one elsewhere in mods stays where it is and is listed in
   .packs\skip.txt as taken ("..\<folder>|bytes|time|taken, it stays where it is") - taken again when it changes. Archives are
   still looked for in DCME_TEXPACKS_DIR. folders_utf8 NULL - as dcme_texpacks3. */
int dcme_texpacks4(const char* image_utf8, const char* mods_utf8, const char* files_tsv, const char* folders_utf8,
                   void (*line)(const char* utf8, void* ud),
                   void (*progress)(int stage, int done, int total, const char* name_utf8, void* ud), void* ud);

#ifdef __cplusplus
}
#endif

#endif
