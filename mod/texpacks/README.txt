DC ME Studio S112 - texture packs module, built inside the game (08.12.2026)

What it does
  mods\Third-Party Texture Packs\<a folder of pictures> -> the game's textures in
  Third-Party Texture Packs -> its textures\index.txt and mod.json. The steps and the files
  of the studio's CLI "texpacks" (S108 C4E2BE27; S109 to S112 run this same code).
  S110: on every core - the same files, byte for byte, as S109, whatever the cores.
  S111: the folder is Third-Party Texture Packs (till S110: Texture Packs) - the same files
  but for the name.
  S112: the disc read on every core too, and once for all the packs of a run (S111 read the
  index again for each pack) - the same files, byte for byte, as S111; stage 0 of the
  progress moves: done of total files of the disc.
  A pack taken moves into Third-Party Texture Packs\.packs\.
  Nothing new: the image is not opened (0.3 s).
  Folders only. An archive (.zip .rar .7z .tar .tgz .tar.gz .tar.xz .tar.bz2) is not opened:
    texture pack <name>: not taken - an archive: unpack it into a folder in
    Third-Party Texture Packs   (one line)
  It is listed in Third-Party Texture Packs\.packs\skip.txt: the line comes once, not at
  every start (again when the archive changes, or skip.txt is gone).

The old folder (S111)
  Each call first moves mods\Texture Packs (S109, S110) to mods\Third-Party Texture Packs:
    the folder renamed whole - .packs and skip.txt with it (the packs taken stay taken,
    the ones left stay left);
    its line in load_order.txt gets the new name in its place ("-" in front kept: on or off
    as it was; every other line as it was);
    the name in its mod.json "Texture Packs" -> "Third-Party Texture Packs" (a name of the
    player's own is kept).
    One line:  texture packs: mods\Texture Packs is now mods\Third-Party Texture Packs
  Both folders there, the new one with no file in it (made by hand over the old one, by the
  README or in Explorer; empty folders in it are nothing): it is taken away and the old one
  moved, as above.
  Both folders there, a file in the new one: nothing merged, the new one is used; one line at
  each call:
    texture packs: mods\Texture Packs is left as it is - the packs are in
    mods\Third-Party Texture Packs (nothing merged)
  The old one cannot be renamed (a file in it open in another program; or the empty new one
  cannot be taken away): returns 1 with one line, nothing imported, no file changed - tried
  again at the next call:
    texture packs: mods\Texture Packs could not be renamed to Third-Party Texture Packs
    (open in another program?) - nothing imported, tried again next time
  So the game calls it before it opens any file in either folder, and also when only the old
  folder is there (nothing new: no image opened, the move alone).

Entry - src\dcme_texpacks.h
  #define DCME_TEXPACKS_DIR      "Third-Party Texture Packs"   the packs' folder in mods
  #define DCME_TEXPACKS_OLD_DIR  "Texture Packs"               its name till S110
  extern "C" int dcme_texpacks(const char* image_utf8, const char* mods_utf8,
                               void (*line)(const char* utf8, void* ud), void* ud);
  image_utf8   the game's image: its .cue (or .bin / .iso)
  mods_utf8    the mods folder (the one holding Third-Party Texture Packs)
  line, ud     each line of the report, UTF-8, English; the last one starts with "texture packs: "
  returns      0 - done, or nothing new; 1 - a pack not taken (an archive too) or an error
  Once per run, from a worker thread; one call at a time.
  Nothing is thrown out of it: an error is its last line ("texture packs: stopped: ...").
  On return it keeps no memory and no thread.

  S110 - the same with the progress for a window:
  extern "C" int dcme_texpacks2(const char* image_utf8, const char* mods_utf8,
                                void (*line)(const char* utf8, void* ud),
                                void (*progress)(int stage, int done, int total,
                                                 const char* name_utf8, void* ud),
                                void* ud);
  progress     NULL - none (dcme_texpacks is dcme_texpacks2 with NULL)
    stage 0    the disc read                  S112: done of total files of the disc - the
                                              textures' catalog (236 files on USA v1.1), then
                                              the index the pictures are placed by (238), read
                                              once for all the packs of a run; name - the pack
                                              ("HD"); 0 of 0, name empty, while the image
                                              opens; a pack after the one that read the
                                              index: done = total at once. A run whose new
                                              packs hold no picture reads no index: it ends
                                              in stage 0, short of its total (the line
                                              "not taken - no pictures in it")
                                              (S110, S111: done = total = 0 all the while)
    stage 1    the pictures placed            done of total pictures; name - the picture,
                                              relative to Third-Party Texture Packs
                                              ("HD\ST105\p21.png")
    stage 2    the textures written           done of total textures; name - the picture
                                              they are made from
    stage 3    the lists built                done = total = 0; name empty
    0, 1, 2 again for each pack; 3 once, after them.
  Its calls never at once (nor with line's); from any of its threads (line: from the calling
  thread); at most one in about 30 ms (from the end of the call before), but a new stage and
  done = total always; done never goes back in a stage. Nothing new: no call at all. name:
  UTF-8, valid during the call only.
  16.12.2026 - the game (DC ME, not the studio): the same with the game's list of its disc:
  extern "C" int dcme_texpacks3(const char* image_utf8, const char* mods_utf8,
                                const char* files_tsv,
                                void (*line)(const char* utf8, void* ud),
                                void (*progress)(int stage, int done, int total,
                                                 const char* name_utf8, void* ud),
                                void* ud);
  files_tsv    NULL - as dcme_texpacks2: only USA's disc (boot exe SLUS_009.22 or the file
               /SLUS_009.22) with ST100.DAT and CORE.DAT in its ISO directory; any other
               image: "texture packs: the image is not Dino Crisis", nothing taken.
               Not NULL - the game vouches for the disc (its setup recognised the image):
               the files the game reads, a line each, "path<TAB>first sector<TAB>bytes"
               ("" - none). The disc is taken by its data alone (ST100.DAT and CORE.DAT, any
               boot exe: PAL, Japan, the translations), and a file of the list the ISO
               directory does not show is added (the Brazilian Portuguese translation hides
               them). The line "texture packs: the game's disc, boot exe X" says so, with
               ", N of its files from the game's list (its directory does not show them)".
               The list is kept only for the call.
  The game (runtime\src\dc_mods.c texpacks_run) passes the files it took from the disc;
  DC_TEXPACKS_GAME_DISC=0 there - NULL, as 1.08.
  28.12.2026 - the game (DC ME, not the studio): the same with folders that lie elsewhere in mods:
  extern "C" int dcme_texpacks4(const char* image_utf8, const char* mods_utf8,
                                const char* files_tsv, const char* folders_utf8,
                                line, progress, ud - as in dcme_texpacks3);
  folders_utf8 NULL or "" - as dcme_texpacks3. Else folders with pictures named the way HD packs name them, full paths, a line
               each. Each is a pack like the ones in Third-Party Texture Packs, but its folder is never moved: it stays where
               it is and is written into .packs\skip.txt as ..\<folder>|bytes|time|taken, so the next start takes it as done.
  The game (runtime\src\dc_mods.c tpl_find, DC_MODS_ANY=0 - off) finds them: a folder of the mods itself, an emulator's
  textures\SLUS-00922 tree, loose pictures (gathered into Third-Party Texture Packs\Pictures).
  dat.cpp, the same day: a reference with offset 0 ends an LZSS block. The translations pad a
  re-packed room with zeros up to its old size; S112 threw such a room away (the Russian VIT:
  47 textures of 1432). DC_TEXPACKS_LZSS_END=0 - an error again, as S112.

  The time of the stages - the CLI's "texpacks" (the same code) with the progress on; the
  start of the process before the first call counted in stage 0; i9-13900KF, 32 processors,
  the files on a fast SSD; peak - the peak private bytes. A copy of the player's pack of 661
  pictures, 1432 textures:
                                whole  stage 0  stage 1  stage 2  stage 3     peak
  all 32 processors     S112   37.3 s    1.3 s   17.9 s   16.0 s    2.1 s  2066 MB
                        S111   42.6 s    6.6 s   18.0 s   15.9 s    2.1 s  2043 MB
  4 processors          S112  135.0 s    2.1 s   53.3 s   77.4 s    2.1 s   685 MB
                        S111  139.8 s    6.5 s   53.7 s   77.5 s    2.1 s   677 MB
  2 processors          S112  252.1 s    3.8 s   99.6 s  146.8 s    2.0 s   555 MB
                        S111  256.2 s    6.7 s   99.8 s  147.6 s    2.1 s   544 MB
  all, memory 300 MB    S112  125.1 s    1.2 s   36.5 s   85.4 s    2.0 s   492 MB
                        S111  128.5 s    6.5 s   35.2 s   84.7 s    2.1 s   478 MB
  HD\ST100 (4 pictures, 39 textures):
  all 32 processors     S112    3.9 s    0.8 s    0.7 s    0.9 s    1.5 s   368 MB
                        S111    9.0 s    6.1 s    0.7 s    0.9 s    1.3 s   347 MB
  4 processors          S112    4.9 s    1.7 s    0.7 s    1.1 s    1.3 s   352 MB
                        S111    9.2 s    6.0 s    0.8 s    1.1 s    1.3 s   346 MB
  2 processors          S112    7.2 s    3.2 s    0.6 s    2.0 s    1.4 s   279 MB
                        S111   10.0 s    6.1 s    0.6 s    2.0 s    1.3 s   273 MB
  1 processor           S112   12.6 s    6.6 s    1.4 s    3.2 s    1.3 s   248 MB
                        S111   12.6 s    6.6 s    1.4 s    3.2 s    1.3 s   249 MB
  all, memory 300 MB    S112    3.6 s    0.8 s    0.7 s    0.9 s    1.3 s   352 MB
                        S111    9.0 s    6.0 s    0.7 s    0.9 s    1.4 s   345 MB

Build
  Compile the 18 .cpp of FILES.txt. Keep src\ and deps\ side by side (src includes "../deps/...").
  UTF-8 sources without BOM (some comments are Russian): MSVC needs /utf-8.
  MSVC (VS 18):  /std:c++20 /utf-8 /EHsc
                 with the game's dev flags (/GS- /guard:cf- /Ob2 /W3 /MD, NOMINMAX WIN32_LEAN_AND_MEAN):
                 6 warnings C4996 (sscanf, _wfopen, getenv, sprintf) - _CRT_SECURE_NO_WARNINGS
                 on these files takes them away (the studio builds them so).
  clang (llvm-mingw 23.1.3):  -std=gnu++20 -O2 -DNDEBUG -include exception -fno-auto-import
                              -DNOMINMAX -DWIN32_LEAN_AND_MEAN   - 0 warnings.
  Libraries: windowscodecs ole32 user32 uuid - the game links them already.
  Names: namespace dc, the C entry dcme_texpacks, and stb's stbi_* / stbi_write_*.
  stb: src\png.cpp holds the stb_image and stb_image_write implementations -
  the game must not define STB_IMAGE_IMPLEMENTATION or STB_IMAGE_WRITE_IMPLEMENTATION itself.
  xxHash: header only (XXH_INLINE_ALL in hd_import.cpp).

Inside
  No processes, no windows, no Media Foundation. Pictures: stb_image, and WIC for the rest.
  WIC: COM on the thread that reads (CoInitializeEx multithreaded, undone after; a thread
  with COM on already is used as it is).
  S110 - threads: as many as the processors the game may run on (its affinity mask, no more
  than the machine has), below normal priority (THREAD_PRIORITY_BELOW_NORMAL: the game's own
  threads go first); each picture read, decoded and compared on one of them, each texture made
  on one of them; all joined before it returns.
  S112 - the disc the same way: each of its files read and analysed on one of these threads,
  taken back in the files' order (so the catalog and the index are the same as one file after
  another); at most two files a thread in work at once.
  Memory: as many pictures decoded at once as half the free memory holds (GlobalMemoryStatusEx:
  the physical memory free when the step starts); a picture bigger than that goes alone. In the
  writing a picture is decoded once for all its textures (kept while textures of it are to come).
  Disk: 3 files read or written at once.
  S112 - memory on many processors: the disc's files in work take up to 174 MB at once on 32
  threads (two a thread; the import's memory is half the free memory, never less than 256 MB),
  and the process heap stays fragmented by stage 0's threads - the peak 10-26 MB above S111's
  on 32 processors (the player's pack in 300 MB: 488-504 MB against 478; stage 0 on one thread:
  476/474 MB, but 6.6 s instead of 1.3; HeapOptimizeResources gives nothing back); on 1-4
  processors -1..+11 MB.
  Environment: DC_HD_DEBUG (the studio's debug lines; not set in the game);
  DC_TEXPACKS_LZSS_END=0 (16.12.2026, the game: a zero LZSS offset an error, as S112).

Checked (S112 stage: eq_s112.py, 59 checks, on each build of it)
  The module of S112 = S111's, every file of mods and every line: one pack; two (S111 read the
  index twice); three on one thread; a pack with no picture first (it reads no index, the next
  one does) and alone (stage 0 only, short of its total); a pack of noise first (it reads the
  index, places nothing; the next takes it).
  The progress on each: stage 0 ends at done = total (474 of 474 on USA v1.1) for each pack,
  never at once, none sooner than 30 ms but a new stage and done = total, done never back.
  The studio's CLI on zips and folders mixed: S112 = S111. The CLI's catalog, species, motions,
  pieces, the files' list, the index of 11 files (hdtiles), the converter and hdimport -
  byte for byte as S111's, on all threads and on one.
  MSVC release and debug CRT (nothing left allocated, threads before = after), the game's dev
  flags, clang llvm-mingw.
  The player's pack of 661 pictures: the same 1435 files, byte for byte, and the same lines
  as S111 - on all 32 processors, on 4 and 2, and in 300 MB of memory (DCME_TP_MEMORY_MB);
  the module with the game's dev flags = the CLI.

Checked (S111 stage: eq_s111.py, 87 checks, on each build of it)
  The module of S111 on the new folder = S110's on the old one: every file and line, the name
  mapped (the folder; the name in mod.json, load_order.txt, skip.txt); what S110 leaves moved;
  load_order.txt in 8 cases; both folders, held open, an archive, S110's skip.txt read.

Checked (S110 stage: eq_s110.py, 37 checks, 38 with the debug CRT, on each build of it)
  hd_st100.zip unpacked into Texture Packs\hd_st100 gives the same 43 files, byte for byte,
  as the CLI of S108 on the zip: 39 textures, textures\index.txt, mod.json, load_order.txt -
  with 1, 2 and 4 threads and all of them; the module and the CLI of S108 read each other's
  skip.txt; the player's pack: the same 1435 files as S109 on 1, 2, 4 and 32 processors and in
  300 MB of memory.

Licences: THIRD-PARTY.txt
