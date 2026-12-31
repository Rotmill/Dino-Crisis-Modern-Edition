/* dc_mods — моды: файл из папки mods подменяет файл игры с тем же именем.
 *
 * ⭐ 04.10.2026 (вечер, 7), игрок: «не забудь про поддержку модов — нужна папка mods с подпапками в директории, куда игра
 * установится»; «ещё папки sounds (со своим разделением), characters, videos. В общем, весь контент игры надо сделать
 * доступным для подмены и моддинга. Всё это — подпапки mods»; «всё, что туда положишь с правильным именем, будет подменять
 * контент игры»; «никаких опций по моддингу внутри игры не должно быть… приложение отдельное должно быть для моддинга —
 * там вьювер и по минимуму инструменты» (выгрузка, просмотр и конвертер — в нём, не в игре).
 *
 * ПОДМЕНА — на уровне файлов диска. Игра читает свои файлы секторами через привод (cdrom.c); если в
 * <папка игры>\mods\<подпапка>\ лежит файл с именем файла игры, сектора этого файла приходят из него — для любого
 * контента сразу, логика игры (её таблицы, скрипты, коллизия) не меняется. Подпапки — по тому, что в файле:
 *   rooms\            ST*.DAT — комнаты (с врагами, которые в них живут) и стадии ST1..ST9
 *   doors\            DOOR*, UP*, DOWN*, WIRE* — сцены дверей, лестниц и тросов
 *   characters\       CORE*.DAT — Регина и костюмы; P10..P33 / H10..H33 — её движения и оружие
 *   items\            ITEM*.DAT — картинки предметов
 *   screens\          заставки и экраны: TITLE, CAPLOGO, WARNING, OPTION, LOAD, OVER, CLEAR, ENDING, OMAKE, WIPE…
 *   movie\            MOVIE\*.STR — ролики                                  (V3: videos\)
 *   sound\bgm\        ME*, MF*, MR*, MS*, MT*, M__* — музыкальные банки     (V3: sounds\effects\, sounds\stage\)
 *   sound\se\         STAGE00.XAS — шумы и гул                              (V3: sounds\speech\)
 *   sound\voice\      STAGE01..06.XAS — речь                                (V3: sounds\speech\)
 *   other\            DEMO*.TRG — записи демо-режима
 * (textures — под обычные форматы следующих версий; collision\ и наши комнаты rooms\room_*.dcroom подменяет в релизе
 * dc_pak.c тем же правилом.)
 * Форматы — родные: файлы данных (DAT, TRG) — как есть; потоки (XAS, STR) — сырыми секторами по 2352 байта (или 2336, без
 * синхронизации и заголовка). Файл не может быть длиннее места, которое он занимает на диске: игра читает его по своей
 * таблице — длиннее пропускается со строкой в журнале. Обычные форматы (PNG, WAV, glTF/GLB, FBX, OBJ, видео) — следующими
 * версиями, по категориям (что обязательно конвертировать в формат игры — запись памяти dc_modding_plan).
 *
 * DC_MODS=0 — без подмены; DC_MODS_DIR — своя папка модов (автотест).
 *
 * ⭐ 06.10.2026, player: "the mods must be picked up by themselves... think about optimization, nothing must cost the game".
 * MODS PICKED UP ON THE FLY (the end of this file). A thread waits on Windows for changes in the mods folder (it sleeps while
 * nothing changes); the folder of a changed file says what to read again; 0.7 s after the last change the work is handed
 * over. The emulation thread looks at it with one read per drive step; when no command is in flight and no data file was
 * read for 0.5 s (a room is never taken half old, half new), dc_mods_reload reads again only what changed:
 *   game files - by size and time of the mod file (the rest are not touched);
 *   other\SLUS_009.22 and the file table entries of bigger rooms - only bytes that differ from RAM are written;
 *   meshes (dc_meshrep.cpp) - read in their own thread, swapped in with a new frame; models whose folder did not change stay;
 *   textures and screens PNG (gpu_vk_raster.cpp) - a changed picture is decoded again into the same place;
 *   sounds WAV and movies MP4 - a file with the same size and time keeps its decoded sound.
 * The game reads a room, a door scene or a sound bank when it gets there, so a change shows at the next entry.
 * DC_MODS_LIVE=0 - off (the mods are read once, at the start). */
#include "dc_mods.h"
#include "dc_modes.h"
#include "dc_store.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef DCME_RELEASE
#include "dc_pak.h"   /* ME 1.08 room edits: the pack reader (roomedit/rooms/STxxx.DAT) */
#endif

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <fcntl.h>
#  include <io.h>
#endif
/* 17.11.2026: Linux - the same Win32 calls over POSIX ('\' is a separator, names are found case-insensitively); dc_fopen
 * is fopen with those path rules (plain fopen on Windows) */
#include "dc_platform.h"
#ifndef _WIN32
#  include <dirent.h>
#  include <pthread.h>
#  include <sys/stat.h>
#endif

#ifndef MAX_PATH
#  define MAX_PATH 260
#endif

extern int iso_read_sector(void *handle, uint32_t lba, uint8_t *buffer, int size);
extern uint8_t *memory_get_ram_ptr(void);
extern uint8_t *memory_get_scratchpad_ptr(void);   /* 14.12.2026: dc_light_table_tick (ctx+348) */

enum { M_NONE = 0, M_DATA = 1, M_RAW2352 = 2, M_RAW2336 = 3 };

typedef struct {
    char        name[32];          /* имя на диске без ";1" */
    char        dir[24];           /* 16.12.2026: its folder on the disc ("/PSX/DATA/") - the game's list for the texture packs */
    const char *cat;               /* подпапка mods / data */
    const char *old_cat;           /* подпапка V3 (запасная), NULL — та же */
    uint32_t    lba, nsec, size;
    uint8_t     stream;            /* XA / STR: сектора целиком */
    uint8_t     mode;              /* M_* — подменён ли и как читать мод */
    FILE       *fp;
    uint32_t    msize;
    uint32_t    vlba, vnsec;       /* 06.10.2026: a room bigger than its place on the disc - read from virtual sectors */
    uint32_t    vcap;              /* 06.10.2026: virtual sectors kept for it (a later save of the same room reuses them) */
    const char *cat0;              /* 06.10.2026: its own folder (cat may point at the V3 one it was found in) */
    uint64_t    stamp;             /* 06.10.2026: time and size of the mod file when opened (0 - none): what changed */
#ifdef DCME_RELEASE
    const unsigned char *mem;      /* ME 1.08 room edits: the bytes of a room built into the program (no file in mods) */
#endif
} DiscFile;

/* 06.10.2026: virtual sectors for room files bigger than their place on the disc: past the end of the disc (~177500
 * sectors with the audio track), below the 99-minute limit of SetLoc (449849) */
static uint32_t s_vnext = 300000u;
static void     *s_iso;
static DiscFile *s_f;
static int       s_n, s_cap, s_active;
static char      s_root[MAX_PATH];        /* папка exe с '\' в конце */

static int env_on(const char *k, int def)
{
    const char *e = getenv(k);
    return e ? (*e != '0') : def;
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

/* 06.10.2026: a mod file is held open while the game runs - with every sharing, so the Studio or any editor can write it or
 * put a new file in its place (picked up on the fly: it is opened again) */
static FILE *open_shared(const char *p)
{
#ifdef _WIN32
    HANDLE h = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    const int fd = _open_osfhandle((intptr_t)h, _O_RDONLY | _O_BINARY);
    if (fd < 0) { CloseHandle(h); return NULL; }
    FILE *fp = _fdopen(fd, "rb");
    if (!fp) _close(fd);
    return fp;
#else
    return dc_fopen(p, "rb");   /* POSIX: an open file never blocks writers or a rename over it */
#endif
}

/* 06.10.2026: size and time of a file as its folder lists it (0 - no such file): what "changed" means on the fly */
static uint64_t fd_stamp(const WIN32_FIND_DATAA *fd)
{
    const uint64_t t = (uint64_t)fd->ftLastWriteTime.dwHighDateTime << 32 | fd->ftLastWriteTime.dwLowDateTime;
    const uint64_t s = (uint64_t)fd->nFileSizeHigh << 32 | fd->nFileSizeLow;
    return (t ^ (s * 0x9E3779B97F4A7C15ull)) | 1u;
}
static uint64_t file_stamp(const char *p)
{
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FindClose(h);
    return (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 0 : fd_stamp(&fd);
}

static void root_dir(void)
{
    if (s_root[0]) return;
    DWORD n = GetModuleFileNameA(NULL, s_root, (DWORD)sizeof s_root);
    if (n == 0 || n >= sizeof s_root) { strcpy(s_root, ".\\"); return; }
#ifdef _WIN32
    char *sl = strrchr(s_root, '\\');
#else
    char *sl = dc_last_sep(s_root);   /* "/home/.../DinoCrisisME" - the rest of the code appends "mods\\..." */
#endif
    if (sl) sl[1] = 0; else strcpy(s_root, ".\\");
}

/* 05.10.2026 (игрок: «посмотри для примера на структуру папок в PC-версии… может поменяешь где-то нейминг, иерархию»,
 * «всё это касается mods и source»): по образцу PC (Movie, Sound\BGM, Sound\SE, Sound\VOICE) — movie, sound\bgm,
 * sound\se, sound\voice. Все ME*, MF*, MR*, MS*, MT*, M__* — музыкальные банки (у PC это треки Sound\BGM me_XX, mf_XX…),
 * STAGE00.XAS — шумы и гул (не речь), STAGE01..06.XAS — речь. Прежние папки V3 (videos, sounds\speech, sounds\effects,
 * sounds\stage) читаются запасными — old_cat_of. Та же раскладка — в приложении Dino Crisis ME Studio (папка source). */
static const char *cat_of(const char *dir, const char *n, uint8_t *stream)
{
    *stream = 0;
    if (strcmp(dir, "/PSX/MOVIE/") == 0)   { *stream = 1; return "movie"; }
    if (strcmp(dir, "/PSX/DATA_XA/") == 0) { *stream = 1; return strcmp(n, "STAGE00.XAS") == 0 ? "sound\\se" : "sound\\voice"; }
    /* 05.10: оверлеи этапов (ростер динозавров — данные; код оверлея исполняет интерпретатор из RAM) */
    if (strcmp(dir, "/PSX/BIN/") == 0)
        return (n[0] == 'S' && n[1] == 'T' && n[2] >= '1' && n[2] <= '9' && strcmp(n + 3, ".BIN") == 0) ? "other" : NULL;
    if (strcmp(dir, "/PSX/DATA/") != 0) return NULL;
    if (n[0] == 'S' && n[1] == 'T' && isxdigit((unsigned char)n[2])) return "rooms";
    if (!strncmp(n, "DOOR", 4) || !strncmp(n, "UP", 2) || !strncmp(n, "DOWN", 4) || !strncmp(n, "WIRE", 4)) return "doors";
    if (!strncmp(n, "CORE", 4) ||
        ((n[0] == 'P' || n[0] == 'H') && isdigit((unsigned char)n[1]) && isdigit((unsigned char)n[2]) && n[3] == '.'))
        return "characters";
    if (!strncmp(n, "ITEM", 4)) return "items";
    if (n[0] == 'M' && n[1] && strchr("EFRST_", n[1]) && (n[2] == '_' || isxdigit((unsigned char)n[2]))) return "sound\\bgm";
    if (!strncmp(n, "DEMO", 4)) return "other";
    return "screens";
}

/* папка V3 (04.10) для того же файла — если в новой его нет */
static const char *old_cat_of(const char *dir, const char *n)
{
    if (strcmp(dir, "/PSX/MOVIE/") == 0)   return "videos";
    if (strcmp(dir, "/PSX/DATA_XA/") == 0) return "sounds\\speech";
    if (strcmp(dir, "/PSX/DATA/") != 0) return NULL;
    if (n[0] == 'M' && (n[1] == 'E' || n[1] == 'F') && isxdigit((unsigned char)n[2])) return "sounds\\effects";
    if (n[0] == 'M' && n[1] && n[2] == '_') return "sounds\\stage";
    return NULL;
}

static void add_file(const char *dir, const char *name, uint32_t lba, uint32_t size)
{
    uint8_t stream = 0;
    const char *cat = cat_of(dir, name, &stream);
    if (!cat || size == 0) return;
    if (s_n == s_cap) {
        int nc = s_cap ? s_cap * 2 : 512;
        DiscFile *nf = (DiscFile *)realloc(s_f, (size_t)nc * sizeof *nf);
        if (!nf) return;
        s_f = nf; s_cap = nc;
    }
    DiscFile *f = &s_f[s_n++];
    memset(f, 0, sizeof *f);
    snprintf(f->name, sizeof f->name, "%s", name);
    snprintf(f->dir, sizeof f->dir, "%s", dir);
    f->cat = cat; f->cat0 = cat; f->lba = lba; f->size = size; f->nsec = (size + 2047u) / 2048u; f->stream = stream;
    f->old_cat = old_cat_of(dir, name);
}

static void walk(uint32_t lba, uint32_t size, const char *prefix, int depth)
{
    if (depth > 4 || size == 0 || size > 1u << 20) return;
    const uint32_t nsec = (size + 2047u) / 2048u;
    uint8_t *d = (uint8_t *)malloc((size_t)nsec * 2048u);
    if (!d) return;
    for (uint32_t i = 0; i < nsec; i++)
        if (!iso_read_sector(s_iso, lba + i, d + (size_t)i * 2048u, 2048)) { free(d); return; }
    uint32_t off = 0;
    while (off < size) {
        const uint32_t rl = d[off];
        if (rl == 0) { off = (off / 2048u + 1u) * 2048u; continue; }
        if (off + rl > nsec * 2048u || rl < 34) break;
        const uint8_t *r = d + off;
        const uint32_t elba = le32(r + 2), elen = le32(r + 10);
        const uint8_t flags = r[25], nl = r[32];
        off += rl;
        if (nl == 1 && (r[33] == 0 || r[33] == 1)) continue;            /* . и .. */
        char nm[40]; int k = 0;
        for (int i = 0; i < nl && k < 39 && r[33 + i] != ';'; i++) nm[k++] = (char)r[33 + i];
        nm[k] = 0;
        if (flags & 0x02) {
            char sub[96];
            snprintf(sub, sizeof sub, "%s%s/", prefix, nm);
            walk(elba, elen, sub, depth + 1);
        } else {
            add_file(prefix, nm, elba, elen);
        }
    }
    free(d);
}

static int cmp_lba(const void *a, const void *b)
{
    const DiscFile *x = (const DiscFile *)a, *y = (const DiscFile *)b;
    return x->lba < y->lba ? -1 : x->lba > y->lba ? 1 : 0;
}

/* настоящая папка mods (DC_MODS_DIR - своя, автотест) */
static void mods_src(char *out, size_t cap)
{
    const char *e = getenv("DC_MODS_DIR");
    if (e && *e) snprintf(out, cap, "%s\\", e);
    else { root_dir(); snprintf(out, cap, "%smods\\", s_root); }
}

/* ======================================================================================================================
 * ПАКЕТЫ МОДОВ (10.10.2026, игрок: «моды пакетами: каждый мод в своей папке, менеджер в студии - включать, выключать, порядок»).
 * Пакет - подпапка mods с файлом mod.json (пишет студия; игре важно только, что он есть) и той же раскладкой внутри
 * (textures, characters, rooms, sound, other...). Порядок и выключенные - mods\load_order.txt (пишет менеджер студии): строка -
 * имя папки пакета, «-» в начале - выключен; пакеты, которых в списке нет, включены и идут после перечисленных, по алфавиту.
 * Слои: свои файлы mods (вне пакетов) - первый, дальше включённые пакеты по порядку; файл с тем же путём берётся из последнего
 * слоя. Списки сливаются по строкам: textures\index.txt (ключ - 8 полей до пути), screens\index.txt (3), names.txt (3),
 * прочие index.txt моделей (2), "face <id> <costume>" of textures\index.txt (3, 25.12.2026); строка с тем же ключом - из последнего слоя. other\SLUS_009.22 - байты, которыми каждый слой
 * отличается от программы игры, по порядку (slus_apply). Игра читает собранный вид <папка игры>\data\mods_view\ (жёсткие
 * ссылки на файлы, копия - если ссылка не вышла): загрузчики (комнаты, звуки, ролики, текстуры, модели) читают его как mods и о
 * пакетах не знают. Вид пересобирается при старте и на ходу (сторож mods), если что-то поменялось (отпечаток .stamp). Нет ни
 * одного включённого пакета - вида нет, всё как было. Отчёт - data\mods_view\view.txt (слои, чей файл взят). DC_MODS_PACKS=0 -
 * пакеты не читаются.
 * ====================================================================================================================== */
#define VP 1024                                   /* WCHAR в пути вида и пакетов */
typedef struct { WCHAR *rel, *abs; int layer, kind; uint64_t size, mt; } VFile;
enum { VK_PLAIN = 0, VK_LIST = 1, VK_EXE = 2 };
static VFile  *s_vf;
static int     s_nvf, s_cvf;
/* ⭐ 22.12.2026: no limit on the number of packages. The player (through the studio): «есть папка mods в установленной игре, и в
 * нее человек будет кидать всякие моды. Может кидать их сколько угодно, и, соответственно, игра будет решать, сортировать это все,
 * решать, что куда дается, да, по приоритету какому-то». Before, the 65th package folder and the next ones were left out without a
 * word (which ones - by the order of FindFirstFile, not by load_order.txt); now every array of names and layers grows with the
 * folder (VPacks, VLayers, s_vlay, s_vexe). The order stays: load_order.txt, then the rest alphabetically, a later one wins. */
typedef WCHAR VName[96];                          /* a package folder's name (up to 94 characters) */
static VName  *s_vlay;                            /* имена слоёв: [0] - «mods», дальше папки пакетов и слой режима */
static int     s_nvlay, s_cvlay;
static WCHAR (*s_vexe)[VP];                       /* other\SLUS_009.22 каждого слоя, по порядку (slus_apply) */
static int     s_nvexe, s_cvexe;
static int     s_npack_off;                       /* выключенных пакетов */
static int     s_vpack_long;                      /* 22.12.2026: package folders not taken for a name of 95+ characters */

/* 22.12.2026: room for n names of layers / n programs of layers (they grow, never shrink) */
static int vlay_reserve(int n)
{
    if (n <= s_cvlay) return 1;
    VName *nv = (VName *)realloc(s_vlay, (size_t)n * sizeof *nv);
    if (!nv) return 0;
    s_vlay = nv; s_cvlay = n;
    return 1;
}
static int vexe_reserve(int n)
{
    if (n <= s_cvexe) return 1;
    WCHAR (*nv)[VP] = (WCHAR (*)[VP])realloc(s_vexe, (size_t)n * sizeof *nv);
    if (!nv) return 0;
    s_vexe = nv; s_cvexe = n;
    return 1;
}

static int vlist_fields(const WCHAR *rel)         /* сколько полей - ключ строки списка (0 - не список) */
{
    if (!_wcsicmp(rel, L"names.txt")) return 3;
    if (!_wcsicmp(rel, L"textures\\index.txt")) return 8;
    if (!_wcsicmp(rel, L"screens\\index.txt")) return 3;
    const size_t n = wcslen(rel);
    if (n >= 10 && !_wcsicmp(rel + n - 10, L"\\index.txt")) return 2;
    return 0;
}

static void vf_add(const WCHAR *rel, const WCHAR *abs, int layer, const WIN32_FIND_DATAW *fd)
{
    if (s_nvf == s_cvf) {
        const int nc = s_cvf ? s_cvf * 2 : 256;
        VFile *nv = (VFile *)realloc(s_vf, (size_t)nc * sizeof *nv);
        if (!nv) return;
        s_vf = nv; s_cvf = nc;
    }
    VFile *f = &s_vf[s_nvf++];
    f->rel = _wcsdup(rel); f->abs = _wcsdup(abs);
    f->layer = layer;
    f->kind = !_wcsicmp(rel, L"other\\SLUS_009.22") ? VK_EXE : (vlist_fields(rel) ? VK_LIST : VK_PLAIN);
    f->size = ((uint64_t)fd->nFileSizeHigh << 32) | fd->nFileSizeLow;
    f->mt = ((uint64_t)fd->ftLastWriteTime.dwHighDateTime << 32) | fd->ftLastWriteTime.dwLowDateTime;
}

static void vf_free(void)
{
    for (int i = 0; i < s_nvf; i++) { free(s_vf[i].rel); free(s_vf[i].abs); }
    s_nvf = 0;
}

/* 25.12.2026: a mod's folder made by hand has no mod.json (the studio writes it) and was passed over without a word. The player: "if he simply puts his texture into mods ... into his own mod of some
 * kind ... the game picks it up". A folder of mods that is none of the game's own and has one of them inside (characters, rooms, textures ...) is a package as well: on, after the ones load_order.txt
 * lists, by the alphabet; "-Name" there switches it off, and so does a name of the folder that begins with "-", "_" or ".". DC_MODS_PLAIN_FOLDER=0 - only with mod.json, as before */
static int vcat_dir(const WCHAR *nm)
{
    static const WCHAR *const c[] = { L"rooms", L"doors", L"characters", L"items", L"weapons", L"screens", L"textures", L"other", L"movie", L"videos", L"sound", L"sounds", L"collision" };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) if (!_wcsicmp(nm, c[i])) return 1;
    return 0;
}
/* 28.12.2026: WHATEVER A PLAYER PUTS INTO MODS. A player on itch.io: "I hope you can make the classic rebirth HD movies pack work ... I tried installing it into your mod many times but I can't get them to work" - a handful of MP4 with the names
 * of the PC version (E_OP, E_Maku, E_ED1 ...), and the game took a movie only as movie\OPENING\OPENING.mp4. His words on it: can what people put into the third-party folder or into mods be made universal, "these movies not by the names, say,
 * not only by the name told and recognised ... the same with the textures, the hierarchy and so on". So the folder is looked through once (at the start and when it changes) and each thing goes where it belongs by what it is:
 *  - a movie - by its picture (dc_movie.cpp dc_movie_tell), by its name when the picture is none of the game's (a film of the mod's own); any name, any folder, .packs of the texture packs too;
 *  - a mod - at any depth: "Mod v1.2\Mod\rooms\..." - its root is the folder with mod.json, or the one that has the game's folders in it;
 *  - a model under its name of names.txt - in any folder (regina.glb, or a folder regina with a model in it);
 *  - a folder of pictures that is no mod - to the import of texture packs, which tells them by the picture (texpacks_run); from mods itself too, and pictures with no folder.
 * A folder with mod.json at its top and what lies in the game's own folders - as before. DC_MODS_ANY=0 - all of it as before */
static int any_on(void) { static int v = -1; if (v < 0) v = env_on("DC_MODS_ANY", 1); return v; }
static int vext_in(const WCHAR *nm, const WCHAR *const *x)
{
    const WCHAR *d = wcsrchr(nm, L'.');
    if (d) for (; *x; x++) if (!_wcsicmp(d + 1, *x)) return 1;
    return 0;
}
static const WCHAR *const k_vx_movie[] = { L"mp4", L"m4v", L"mov", L"mkv", L"avi", L"wmv", L"webm", L"mpg", L"mpeg", NULL };
static const WCHAR *const k_vx_pic[] = { L"png", L"jpg", L"jpeg", L"bmp", L"tga", L"webp", L"dds", L"jxl", L"tif", L"tiff", NULL };
static const WCHAR *const k_vx_model[] = { L"glb", L"gltf", L"fbx", L"obj", NULL };
static const WCHAR *const k_vx_data[] = { L"json", L"wav", L"dat", L"dcroom", L"dclm", L"dcao", L"bin", L"mtl", L"xas", L"str", L"cfg", NULL };      /* in one of the game's folders: made for this game */
static int movies_on(void) { return any_on() && env_on("DC_MODS_MOVIE", 1); }
/* the names of the disc's movies, and those the PC version gives them */
static const struct { const WCHAR *stem, *as; } k_mov_name[] = {
    { L"OPENING", L"OPENING" }, { L"DEMO", L"DEMO" }, { L"MAKU", L"MAKU" }, { L"END1", L"END1" }, { L"END2", L"END2" }, { L"END3", L"END3" }, { L"STUFF", L"STUFF" }, { L"VIRGIN", L"VIRGIN" },
    { L"OPENING", L"E_OP" }, { L"MAKU", L"E_MAKU" }, { L"END1", L"E_ED1" }, { L"END2", L"E_ED2" }, { L"END3", L"E_ED3" }, { L"STUFF", L"STAFF" } };
static const WCHAR *mov_name(const WCHAR *nm)                      /* a file's name -> the movie of the disc it is called by, NULL - none */
{
    const WCHAR *d = wcsrchr(nm, L'.');
    const size_t n = d ? (size_t)(d - nm) : wcslen(nm);
    for (size_t i = 0; i < sizeof k_mov_name / sizeof k_mov_name[0]; i++) if (wcslen(k_mov_name[i].as) == n && !_wcsnicmp(k_mov_name[i].as, nm, n)) return k_mov_name[i].stem;
    return NULL;
}
/* names.txt: the models of the game by name - "regina" -> characters\regina */
typedef struct { WCHAR name[48], dir[96]; } VModelName;
static VModelName *s_vmn;
static int s_nvmn = -1;
static void mods_src(char *out, size_t cap);
static char *vread_all(const WCHAR *p, size_t *n);
static const WCHAR *vmodel_dir(const WCHAR *nm, size_t n)
{
    if (s_nvmn < 0) {
        s_nvmn = 0;
        char *t = vread_all(L"names.txt", NULL);
        if (!t) {
            char a[MAX_PATH]; WCHAR w[VP], p[VP];
            mods_src(a, sizeof a);
            if (MultiByteToWideChar(CP_ACP, 0, a, -1, w, VP)) { _snwprintf(p, VP, L"%lsnames.txt", w); p[VP - 1] = 0; t = vread_all(p, NULL); }
        }
        int cap = 0;
        for (char *s = t; s && *s; ) {
            char *e = s;
            while (*e && *e != '\n') e++;
            char *next = *e ? e + 1 : e, path[160] = "";
            *e = 0;
            if (*s != '#' && sscanf(s, "%*s %*s %*s %159[^\t\r]", path) == 1) {
                char *a = strrchr(path, '/');
                if (a) { *a = 0; char *b = strrchr(path, '/');
                    if (b && b[1] && strlen(b + 1) < 48 && strlen(path) < 96) {
                        VModelName m; memset(&m, 0, sizeof m);
                        for (int i = 0; b[1 + i]; i++) m.name[i] = (WCHAR)(unsigned char)b[1 + i];
                        for (int i = 0; path[i]; i++) m.dir[i] = path[i] == '/' ? L'\\' : (WCHAR)(unsigned char)path[i];
                        int have = 0;
                        for (int i = s_nvmn - 1; i >= 0 && !have; i--) have = !_wcsicmp(s_vmn[i].name, m.name);
                        if (!have) {
                            if (s_nvmn == cap) { const int nc = cap ? cap * 2 : 256; VModelName *q = (VModelName *)realloc(s_vmn, (size_t)nc * sizeof *q); if (!q) break; s_vmn = q; cap = nc; }
                            s_vmn[s_nvmn++] = m;
                        }
                    } }
            }
            s = next;
        }
        free(t);
    }
    for (int i = 0; i < s_nvmn; i++) if (wcslen(s_vmn[i].name) == n && !_wcsnicmp(s_vmn[i].name, nm, n)) return s_vmn[i].dir;
    return NULL;
}
static const WCHAR *vmodel_file(const WCHAR *nm) { const WCHAR *d = wcsrchr(nm, L'.'); return d && vext_in(nm, k_vx_model) ? vmodel_dir(nm, (size_t)(d - nm)) : NULL; }
static int vskip_name(const WCHAR *nm) { return nm[0] == L'.' || nm[0] == L'-' || nm[0] == L'_' || !_wcsicmp(nm, L"source"); }

/* what is in a folder, at any depth */
typedef struct { int roots, data, named, pics, movies, models, known; } VLook;      /* roots - mod.json and the game's folders; data - files made for this game in them; named - pictures under the game's own names; known - models that are in names.txt */
static void vlook_walk(const WCHAR *dir, int depth, const WCHAR *cat, VLook *k)
{
    WCHAR p[VP];
    WIN32_FIND_DATAW fd;
    _snwprintf(p, VP, L"%ls\\*", dir); p[VP - 1] = 0;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    const WCHAR *own = wcsrchr(dir, L'\\');
    own = own ? own + 1 : dir;
    do {
        const WCHAR *nm = fd.cFileName;
        if (nm[0] == L'.') continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || depth >= 8 || (!cat && vskip_name(nm))) continue;
            const int c = !cat && vcat_dir(nm);
            if (c) k->roots++;
            _snwprintf(p, VP, L"%ls\\%ls", dir, nm); p[VP - 1] = 0;
            vlook_walk(p, depth + 1, c ? nm : cat, k);
        } else if (vext_in(nm, k_vx_movie)) k->movies++;
        else if (vext_in(nm, k_vx_pic)) {
            k->pics++;
            if (cat && ((nm[0] == L't' && nm[1] == L'p' && wcslen(nm) > 12 && !_wcsnicmp(nm + 6, L"_cx", 3)) || (!_wcsicmp(cat, L"screens") && !_wcsnicmp(nm, L"image", 5)))) k->named++;
        } else if (vext_in(nm, k_vx_model)) { k->models++; if (cat) k->data++; else if (vmodel_file(nm) || vmodel_dir(own, wcslen(own))) k->known++; }
        else if (!_wcsicmp(nm, L"mod.json")) { k->roots++; k->data++; }
        else if (cat && (vext_in(nm, k_vx_data) || !_wcsicmp(nm, L"index.txt") || !_wcsicmp(nm, L"colors.txt") || !_wcsicmp(nm, L"script.txt") || !_wcsicmp(nm, L"manifest.txt"))) k->data++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static VLook vlook(const WCHAR *dir)
{
    VLook k;
    memset(&k, 0, sizeof k);
    vlook_walk(dir, 0, NULL, &k);
    return k;
}
/* a mod of this game somewhere in it. packs - a folder of Third-Party Texture Packs: pictures alone are the import's there, under the game's own names too (as before) */
static int vlook_mod(const VLook *k, int packs) { return k->roots && (k->data || (!packs && (k->named || (!k->pics && !k->movies)))); }
static int vlook_pics(const VLook *k, int packs) { return k->pics && !k->models && !vlook_mod(k, packs); }      /* a pack of pictures */
static int vroot_here(const WCHAR *dir)            /* 2 - mod.json right in it, 1 - one of the game's folders, 0 - neither */
{
    WCHAR p[VP];
    _snwprintf(p, VP, L"%ls\\mod.json", dir); p[VP - 1] = 0;
    const DWORD a = GetFileAttributesW(p);
    if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) return 2;
    _snwprintf(p, VP, L"%ls\\*", dir); p[VP - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int is = 0;
    do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && vcat_dir(fd.cFileName)) is = 1; } while (!is && FindNextFileW(h, &fd));
    FindClose(h);
    return is;
}

static int is_pack_dir(const WCHAR *dir)
{
    WCHAR p[VP];
    _snwprintf(p, VP, L"%ls\\mod.json", dir); p[VP - 1] = 0;
    const DWORD a = GetFileAttributesW(p);
    if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) return 1;
    const WCHAR *nm = wcsrchr(dir, L'\\');
    nm = nm ? nm + 1 : dir;
    if (nm[0] == L'.' || nm[0] == L'-' || nm[0] == L'_' || vcat_dir(nm) || !_wcsicmp(nm, L"source") || !_wcsicmp(nm, L"modes") || !_wcsicmp(nm, L"Third-Party Texture Packs") || !_wcsicmp(nm, L"Texture Packs") || !env_on("DC_MODS_PLAIN_FOLDER", 1)) return 0;
    if (any_on()) { const VLook k = vlook(dir); return vlook_mod(&k, 0) || k.known || (k.movies && movies_on()); }      /* 28.12.2026: at any depth */
    _snwprintf(p, VP, L"%ls\\*", dir); p[VP - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int is = 0;
    do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && vcat_dir(fd.cFileName)) is = 1; } while (!is && FindNextFileW(h, &fd));
    FindClose(h);
    return is;
}

/* 13.12.2026 (modes): the layer of the active mode - its settings and start (mode.cfg, start.json or the names of its block)
 * are not game files */
static int   s_vmode_layer = -1;
static WCHAR s_vmode_skip[4][64];
static int vmode_skip(const WCHAR *nm)
{
    for (int i = 0; i < 4; i++) if (s_vmode_skip[i][0] && !_wcsicmp(nm, s_vmode_skip[i])) return 1;
    return 0;
}

/* 28.12.2026: the movies of the layers, wherever they lie; vmovies_put gives each its place in the view */
typedef struct { WCHAR *abs; int layer, own; WIN32_FIND_DATAW fd; } VMovie;      /* own: 2 - movie\OPENING\OPENING.mp4, the game's own place, 1 - movie\OPENING.mp4, 0 - anywhere else */
static VMovie *s_vmo;
static int s_nvmo, s_cvmo, s_vmo_moved;            /* moved - movies the loaders would not find without the view */
static void vmovie_add(const WCHAR *abs, const WCHAR *rel, int layer, const WIN32_FIND_DATAW *fd)
{
    for (int i = 0; i < s_nvmo; i++) if (!_wcsicmp(s_vmo[i].abs, abs)) return;
    if (s_nvmo == s_cvmo) {
        const int nc = s_cvmo ? s_cvmo * 2 : 16;
        VMovie *q = (VMovie *)realloc(s_vmo, (size_t)nc * sizeof *q);
        if (!q) return;
        s_vmo = q; s_cvmo = nc;
    }
    VMovie *m = &s_vmo[s_nvmo++];
    m->abs = _wcsdup(abs); m->layer = layer; m->fd = *fd; m->own = 0;
    const WCHAR *st = mov_name(fd->cFileName);
    if (st && !_wcsnicmp(rel, L"movie\\", 6)) {
        WCHAR a[96];
        const WCHAR *d = wcsrchr(fd->cFileName, L'.');
        _snwprintf(a, 96, L"%ls\\%ls%ls", st, st, d ? d : L""); a[95] = 0;
        if (!_wcsicmp(rel + 6, a)) m->own = 2;
        else { _snwprintf(a, 96, L"%ls%ls", st, d ? d : L""); a[95] = 0; if (!_wcsicmp(rel + 6, a)) m->own = 1; }
    }
}
static void vwalk(const WCHAR *dir, const WCHAR *rel, int layer, int top);
/* what lies outside the mods of a folder: movies, and models under their names. cat - inside one of the game's folders: movies alone */
static void vloose(const WCHAR *dir, int layer, int depth, int cat)
{
    WCHAR p[VP];
    WIN32_FIND_DATAW fd;
    _snwprintf(p, VP, L"%ls\\*", dir); p[VP - 1] = 0;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const WCHAR *nm = fd.cFileName;
        if (nm[0] == L'.') continue;
        _snwprintf(p, VP, L"%ls\\%ls", dir, nm); p[VP - 1] = 0;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || depth >= 8 || (!cat && vskip_name(nm))) continue;
            const WCHAR *md = cat || vcat_dir(nm) ? NULL : vmodel_dir(nm, wcslen(nm));
            if (md) { const VLook k = vlook(p); if (k.models) { vwalk(p, md, layer, 0); continue; } }
            vloose(p, layer, depth + 1, cat || vcat_dir(nm));
        } else if (vext_in(nm, k_vx_movie)) vmovie_add(p, L"", layer, &fd);
        else if (!cat) {
            const WCHAR *md = vmodel_file(nm);
            if (!md) continue;
            if (!_wcsicmp(nm + wcslen(nm) - 4, L".glb")) { WCHAR r[VP]; _snwprintf(r, VP, L"%ls\\%ls", md, nm); r[VP - 1] = 0; vf_add(r, p, layer, &fd); }
            else vwalk(dir, md, layer, 0);         /* its .bin and pictures lie beside it */
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static int vtp_dir(const WCHAR *nm) { return !_wcsicmp(nm, L"Third-Party Texture Packs") || !_wcsicmp(nm, L"Texture Packs"); }

/* файлы слоя: top - сама папка слоя (там пропускаются пакеты у mods и служебные файлы) */
static void vwalk(const WCHAR *dir, const WCHAR *rel, int layer, int top)
{
    const WCHAR *own = wcsrchr(dir, L'\\');
    const int packs = any_on() && vtp_dir(own ? own + 1 : dir);      /* 28.12.2026: the folder of the texture packs: the game's folders in it are the import's work, the rest - packs, taken or not: their movies */
    WCHAR pat[VP];
    _snwprintf(pat, VP, L"%ls\\*", dir); pat[VP - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const WCHAR *nm = fd.cFileName;
        WCHAR sub[VP], srel[VP];
        _snwprintf(sub, VP, L"%ls\\%ls", dir, nm); sub[VP - 1] = 0;
        if (packs && (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (!_wcsicmp(nm, L".packs") || (nm[0] != L'.' && !vcat_dir(nm)))) { vloose(sub, layer, 0, 1); continue; }
        if (nm[0] == L'.') continue;              /* «.», «..» и скрытое своё (.stamp) */
        if (rel[0]) { _snwprintf(srel, VP, L"%ls\\%ls", rel, nm); srel[VP - 1] = 0; }
        else { wcsncpy(srel, nm, VP - 1); srel[VP - 1] = 0; }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (top && layer == 0 && is_pack_dir(sub)) continue;   /* пакеты - свои слои */
            if (top && layer == 0 && any_on() && !vcat_dir(nm) && !vtp_dir(nm)) { const VLook k = vlook(sub); if (vlook_pics(&k, 0)) continue; }      /* 28.12.2026: a pack of pictures - the import's */
            vwalk(sub, srel, layer, 0);
        } else {
            if (top && !_wcsicmp(nm, L"load_order.txt")) continue;
            /* 02.11: flags.json (и его .tmp) - имена флагов сюжета студии, игра их не читает */
            if (top && layer > 0 && (!_wcsicmp(nm, L"mod.json") || !_wcsicmp(nm, L"preview.png") ||
                                     !_wcsicmp(nm, L"readme.txt") || !_wcsicmp(nm, L"flags.json") ||
                                     !_wcsicmp(nm, L"flags.json.tmp"))) continue;
            if (top && layer == s_vmode_layer && vmode_skip(nm)) continue;
            if (vext_in(nm, k_vx_movie) && movies_on()) { vmovie_add(sub, srel, layer, &fd); continue; }      /* 28.12.2026: told by its picture (vmovies_put) */
            vf_add(srel, sub, layer, &fd);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

/* 28.12.2026: which movie of the game each of them is - by the picture; one of the mod's own (none of the game's pictures) - by its name. A file in the game's own place is what its name says, whatever is in it. Of several for one
 * movie - the later layer's, and in one layer the one in the game's own place */
extern void dc_movie_tell(const wchar_t *cache, const wchar_t *const *path, int n, int *movie, double *off, float *diff);
static const wchar_t *vmovies_kept(void) { static wchar_t w[MAX_PATH]; if (!w[0]) { char a[MAX_PATH]; root_dir(); snprintf(a, sizeof a, "%sdata\\movies.txt", s_root); MultiByteToWideChar(CP_ACP, 0, a, -1, w, MAX_PATH); } return w; }
extern const char *dc_movie_stem(int movie);
static void vmovies_put(void)
{
    static uint64_t said;
    s_vmo_moved = 0;
    if (!s_nvmo) return;
    const int n = s_nvmo;
    const wchar_t **pa = (const wchar_t **)calloc((size_t)n, sizeof *pa);
    int *mv = (int *)calloc((size_t)n, sizeof *mv);
    double *off = (double *)calloc((size_t)n, sizeof *off);
    float *df = (float *)calloc((size_t)n, sizeof *df);
    WCHAR (*stem)[16] = (WCHAR (*)[16])calloc((size_t)n, sizeof *stem);
    if (pa && mv && off && df && stem) {
        uint64_t sg = 0xCBF29CE484222325ull;
        for (int i = 0; i < n; i++) { pa[i] = s_vmo[i].abs; sg = (sg ^ s_vmo[i].fd.ftLastWriteTime.dwLowDateTime ^ (uint64_t)s_vmo[i].fd.nFileSizeLow * 31u) * 0x100000001B3ull; }
        dc_movie_tell(vmovies_kept(), pa, n, mv, off, df);
        for (int i = 0; i < n; i++) {
            const WCHAR *nm = mov_name(s_vmo[i].fd.cFileName);
            const char *pic = mv[i] >= 0 ? dc_movie_stem(mv[i]) : NULL;
            if (nm && (s_vmo[i].own || !pic)) wcscpy(stem[i], nm);
            else if (pic) for (int k = 0; pic[k] && k < 15; k++) stem[i][k] = (WCHAR)(unsigned char)pic[k];
            if (sg == said) continue;
            char u[300] = "?", l[300] = "mods", st[16] = "";
            WideCharToMultiByte(CP_UTF8, 0, s_vmo[i].fd.cFileName, -1, u, sizeof u, NULL, NULL);
            if (s_vmo[i].layer > 0 && s_vmo[i].layer < s_nvlay) WideCharToMultiByte(CP_UTF8, 0, s_vlay[s_vmo[i].layer], -1, l, sizeof l, NULL, NULL);
            for (int k = 0; stem[i][k]; k++) st[k] = (char)stem[i][k];
            if (!st[0]) fprintf(stderr, "mods: the movie %s (%s) - not taken: its picture is none of the game's movies and its name is not one of theirs (OPENING, MAKU, END1, END2, END3, STUFF, DEMO)\n", u, l);
            else if (pic) fprintf(stderr, "mods: the movie %s (%s) - the game's %s by its picture (%.0f of 128 off), it starts %.2f s in%s\n", u, l, pic, (double)df[i], off[i], strcmp(pic, st) ? "; taken for the one its name says" : "");
            else fprintf(stderr, "mods: the movie %s (%s) - the game's %s by its name\n", u, l, st);
        }
        said = sg;
        for (int i = 0; i < n; i++) {
            if (!stem[i][0]) continue;
            int win = 1;
            for (int j = 0; j < n && win; j++)
                if (j != i && !_wcsicmp(stem[j], stem[i]))
                    win = s_vmo[j].layer != s_vmo[i].layer ? s_vmo[j].layer < s_vmo[i].layer : s_vmo[j].own != s_vmo[i].own ? s_vmo[j].own < s_vmo[i].own : j < i;
            if (!win) continue;
            WCHAR r[VP];
            const WCHAR *d = wcsrchr(s_vmo[i].fd.cFileName, L'.');
            _snwprintf(r, VP, L"movie\\%ls\\%ls%ls", stem[i], stem[i], d ? d : L".mp4"); r[VP - 1] = 0;
            vf_add(r, s_vmo[i].abs, s_vmo[i].layer, &s_vmo[i].fd);
            if (s_vmo[i].own != 2) s_vmo_moved++;
        }
    }
    free((void *)pa); free(mv); free(off); free(df); free(stem);
}

static int vf_cmp(const void *a, const void *b)
{
    const VFile *x = (const VFile *)a, *y = (const VFile *)b;
    const int c = _wcsicmp(x->rel, y->rel);
    return c ? c : (x->layer - y->layer);
}

static void vdel_tree(const WCHAR *dir)
{
    WCHAR pat[VP];
    _snwprintf(pat, VP, L"%ls\\*", dir); pat[VP - 1] = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            WCHAR sub[VP];
            _snwprintf(sub, VP, L"%ls\\%ls", dir, fd.cFileName); sub[VP - 1] = 0;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) vdel_tree(sub);
            else { SetFileAttributesW(sub, FILE_ATTRIBUTE_NORMAL); DeleteFileW(sub); }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}

static void vmkdirs(const WCHAR *path)           /* все папки пути (последняя часть - тоже папка) */
{
    WCHAR p[VP];
    wcsncpy(p, path, VP - 1); p[VP - 1] = 0;
    for (WCHAR *s = p + 3; *s; s++)
        if (*s == L'\\') { *s = 0; CreateDirectoryW(p, NULL); *s = L'\\'; }
    CreateDirectoryW(p, NULL);
}

static void vparent_dirs(const WCHAR *file)
{
    WCHAR p[VP];
    wcsncpy(p, file, VP - 1); p[VP - 1] = 0;
    WCHAR *sl = wcsrchr(p, L'\\');
    if (sl) { *sl = 0; vmkdirs(p); }
}

static uint64_t vfnv(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001B3ull; }
    return h;
}

/* текст файла целиком (UTF-8 как есть) */
static char *vread_all(const WCHAR *p, size_t *n)
{
    FILE *fp = _wfopen(p, L"rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    const long L = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    char *b = (L >= 0) ? (char *)malloc((size_t)L + 1) : NULL;
    if (b && fread(b, 1, (size_t)L, fp) != (size_t)L) { free(b); b = NULL; }
    fclose(fp);
    if (b) { b[L] = 0; if (n) *n = (size_t)L; }
    return b;
}

/* ключ строки списка: первые nf полей через пробел или табуляцию */
static size_t vline_key(const char *s, int nf)
{
    size_t i = 0;
    for (int f = 0; f < nf; f++) {
        while (s[i] == ' ' || s[i] == '\t') i++;
        if (!s[i] || s[i] == '\r' || s[i] == '\n') return 0;
        while (s[i] && s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n') i++;
    }
    return i;
}

/* ⭐ 25.12.2026: A PICTURE PUT INTO A MOD BY HAND. The player, of the pictures for the faces and all the rest: "if he simply puts his texture into mods, into the folder, into his own mod of some kind ... the
 * game picks it up, sees it and works it out by default, with the default mask". A picture is told from the others by its line of textures\\index.txt, and the studio writes that; one put there by hand was
 * in no list and was never drawn. The game knows the names of all of them (dc_texnames.inc: characters\\gail\\tp008a_cx768_cy510_u0-127_v0-247.png - the name the studio gives it when it takes the pictures out
 * of the game) and makes the lines itself, before the lists of the packages are merged: a later package wins as ever. A picture its own list names - as it says there; one the table does not know (a model's
 * own) - left alone. With no package on, the pictures of the mods folder itself - the same, by a view of that one folder. DC_MODS_PNG_BY_NAME=0 - as before */
#include "dc_texnames.inc"
static char **s_vauto;                            /* by the layer: the lines made for it, NULL - none */
static int    s_cvauto, s_vput, s_vputl;          /* the pictures and the lines of the last count */
static int tn_find(const char *name)              /* the name with '/', from the folder of the layer -> its number in k_texname, -1 */
{
    int a = 0, b = K_TEXNAMES - 1;
    while (a <= b) {
        const int m = (a + b) / 2, c = _stricmp(name, k_texname[m].name);
        if (!c) return m;
        if (c < 0) b = m - 1; else a = m + 1;
    }
    return -1;
}
static int vtex_index(const WCHAR *rel) { return !_wcsicmp(rel, L"textures\\index.txt"); }
static int tn_ptr_cmp(const void *a, const void *b) { return _stricmp(*(const char *const *)a, *(const char *const *)b); }
static void vauto_free(void)
{
    for (int i = 0; i < s_cvauto; i++) { free(s_vauto[i]); s_vauto[i] = NULL; }
    s_vput = s_vputl = 0;
}
static void vauto_build(void)                     /* after the files of the layers are listed (s_vf) */
{
    vauto_free();
    if (!env_on("DC_MODS_PNG_BY_NAME", 1)) return;
    if (s_nvlay > s_cvauto) {
        char **n = (char **)realloc(s_vauto, (size_t)s_nvlay * sizeof *n);
        if (!n) return;
        for (int i = s_cvauto; i < s_nvlay; i++) n[i] = NULL;
        s_vauto = n; s_cvauto = s_nvlay;
    }
    typedef struct { int f, k; } Cand;            /* a picture of the files, its number in the table */
    Cand *c = NULL;
    int nc = 0, cc = 0;
    for (int i = 0; i < s_nvf; i++) {
        const WCHAR *r = s_vf[i].rel;
        const size_t n = wcslen(r);
        if (s_vf[i].kind != VK_PLAIN || n < 12 || n >= 160 || _wcsicmp(r + n - 4, L".png")) continue;
        char u[164];
        size_t k = 0;
        for (; k < n && r[k] < 128; k++) u[k] = r[k] == L'\\' ? '/' : (char)r[k];
        if (k < n) continue;
        u[n] = 0;
        const int t = tn_find(u);
        if (t < 0) continue;
        if (nc == cc) {
            const int ncc = cc ? cc * 2 : 64;
            Cand *nn = (Cand *)realloc(c, (size_t)ncc * sizeof *nn);
            if (!nn) break;
            c = nn; cc = ncc;
        }
        c[nc].f = i; c[nc].k = t; nc++;
    }
    for (int L = 0; L < s_nvlay && nc; L++) {
        int any = 0;
        for (int i = 0; i < nc && !any; i++) any = s_vf[c[i].f].layer == L;
        if (!any) continue;
        /* the pictures the layer's own list names: the ninth field and on, from textures\\ */
        char *own = NULL;
        const char **nm = NULL;
        int nn = 0, cn = 0;
        for (int i = 0; i < s_nvf && !own; i++) if (s_vf[i].layer == L && s_vf[i].kind == VK_LIST && vtex_index(s_vf[i].rel)) own = vread_all(s_vf[i].abs, NULL);
        for (char *s = own; s && *s; ) {
            char *e = s;
            while (*e && *e != '\n') e++;
            char *next = *e ? e + 1 : e;
            while (e > s && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t')) e--;
            *e = 0;
            const size_t kl = *s == '#' || !strncmp(s, "face ", 5) || !strncmp(s, "face\t", 5) ? 0 : vline_key(s, 8);
            if (kl) {
                char *q = s + kl;
                while (*q == ' ' || *q == '\t') q++;
                for (char *z = q; *z; z++) if (*z == '\\') *z = '/';
                if (!strncmp(q, "../", 3)) q += 3;
                else if (q - s >= 9) { q -= 9; memcpy(q, "textures/", 9); }      /* over the fields before it: they are read already */
                if (nn == cn) {
                    const int ncn = cn ? cn * 2 : 256;
                    const char **nq = (const char **)realloc((void *)nm, (size_t)ncn * sizeof *nq);
                    if (!nq) break;
                    nm = nq; cn = ncn;
                }
                nm[nn++] = q;
            }
            s = next;
        }
        if (nn) qsort((void *)nm, (size_t)nn, sizeof *nm, tn_ptr_cmp);
        char *out = NULL;
        size_t len = 0, cap = 0;
        for (int i = 0; i < nc; i++) {
            if (s_vf[c[i].f].layer != L) continue;
            const char *name = k_texname[c[i].k].name;
            if (nn && bsearch(&name, nm, (size_t)nn, sizeof *nm, tn_ptr_cmp)) continue;
            char path[200];                       /* as the file is called on the disk, from textures\\ */
            {
                const WCHAR *r = s_vf[c[i].f].rel;
                const int in = !_wcsnicmp(r, L"textures\\", 9);
                size_t k = 0;
                if (!in) { memcpy(path, "../", 3); k = 3; }
                for (r += in ? 9 : 0; *r && k < sizeof path - 1; r++) path[k++] = *r == L'\\' ? '/' : (char)*r;
                path[k] = 0;
            }
            s_vput++;
            for (const char *s = k_texname[c[i].k].lines; *s; ) {
                const char *e = strchr(s, '\n');
                const size_t m = e ? (size_t)(e - s) : strlen(s), need = m + strlen(path) + 3;
                if (len + need > cap) {
                    const size_t nq = (cap ? cap * 2 : 4096) + need;
                    char *no = (char *)realloc(out, nq);
                    if (!no) break;
                    out = no; cap = nq;
                }
                memcpy(out + len, s, m); len += m;
                len += (size_t)sprintf(out + len, " %s\n", path);
                s_vputl++;
                s += m + (e ? 1 : 0);
            }
        }
        s_vauto[L] = out;
        free((void *)nm);
        free(own);
    }
    free(c);
}

/* список из всех слоёв: строки в порядке первого появления, строка с тем же ключом - из последнего слоя.
 * 25.12.2026: put - with the lines made for the pictures of a layer (vauto_build), after its own */
static int vlist_write(const VFile *g, int ng, const WCHAR *dst, int nf, int put)
{
    typedef struct { char *line; size_t klen; } Ln;
    Ln *L = NULL;
    int nl = 0, cl = 0;
    for (int k = 0, a = 0; k < ng || (put && a < s_nvlay); ) {
        char *t;
        if (put && a < s_nvlay && (k >= ng || a < g[k].layer)) { t = s_vauto && a < s_cvauto && s_vauto[a] ? _strdup(s_vauto[a]) : NULL; a++; }
        else t = vread_all(g[k++].abs, NULL);
        if (!t) continue;
        for (char *s = t; *s; ) {
            char *e = s;
            while (*e && *e != '\n') e++;
            const size_t len = (size_t)(e - s) + (*e == '\n' ? 1 : 0);
            if (s[0] != '#' && s[0] != '\r' && s[0] != '\n') {
                /* 25.12.2026: textures\index.txt also has "face <id> <costume> <file>" - a mod's contours of a face */
                const int face = nf == 8 && !strncmp(s, "face", 4) && (s[4] == ' ' || s[4] == '\t');
                const size_t kl = vline_key(s, face ? 3 : nf);
                if (kl) {
                    int at = -1;
                    for (int i = 0; i < nl; i++)
                        if (L[i].klen == kl && !memcmp(L[i].line, s, kl)) { at = i; break; }
                    char *ln = (char *)malloc(len + 2);
                    if (ln) {
                        memcpy(ln, s, len); ln[len] = 0;
                        if (len == 0 || ln[len - 1] != '\n') { ln[len] = '\n'; ln[len + 1] = 0; }
                        if (at >= 0) { free(L[at].line); L[at].line = ln; }
                        else {
                            if (nl == cl) { cl = cl ? cl * 2 : 256; L = (Ln *)realloc(L, (size_t)cl * sizeof *L); }
                            L[nl].line = ln; L[nl].klen = kl; nl++;
                        }
                    }
                }
            }
            s += len ? len : 1;
            if (!len) break;
        }
        free(t);
    }
    FILE *fp = _wfopen(dst, L"wb");
    if (fp) {
        for (int i = 0; i < nl; i++) fputs(L[i].line, fp);
        fclose(fp);
    }
    for (int i = 0; i < nl; i++) free(L[i].line);
    free(L);
    return fp != NULL;
}

/* порядок пакетов: load_order.txt, потом не перечисленные - по алфавиту.
 * 10.12.2026: рабочие массивы и счёт выключенных - свои у каждого вызова: порядок слоёв читает и обход комнаты
 * (dc_mods_layer_files - правки комнат модов, pt_renderer.c), а вид пересобирает сторож модов (view_prepare).
 * 22.12.2026: без предела числа пакетов - p->all (все папки пакетов на диске) и p->on (включённые, по порядку) растут сами,
 * освобождает vpacks_free; p->nlong - папки с именем от 95 знаков (не берутся). Возврат - p->non. */
typedef struct { VName *all, *on; int nall, non, noff, nlong; } VPacks;
static void vpacks_free(VPacks *p)
{
    free(p->all);
    free(p->on);
    memset(p, 0, sizeof *p);
}
static int vname_cmp(const void *a, const void *b) { return _wcsicmp(*(const VName *)a, *(const VName *)b); }
static int vpack_order_r(const WCHAR *src, VPacks *p)
{
    memset(p, 0, sizeof *p);
    int cap = 0;
    {   /* пакеты на диске */
        WCHAR pat[VP];
        _snwprintf(pat, VP, L"%ls\\*", src); pat[VP - 1] = 0;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
                WCHAR sub[VP];
                _snwprintf(sub, VP, L"%ls\\%ls", src, fd.cFileName); sub[VP - 1] = 0;
                if (!is_pack_dir(sub)) continue;
                if (wcslen(fd.cFileName) >= 95) { p->nlong++; continue; }
                if (p->nall == cap) {
                    const int nc = cap ? cap * 2 : 64;
                    VName *nv = (VName *)realloc(p->all, (size_t)nc * sizeof *nv);
                    if (!nv) break;
                    p->all = nv; cap = nc;
                }
                wcscpy(p->all[p->nall++], fd.cFileName);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
    if (!p->nall) return 0;
    unsigned char *used = (unsigned char *)calloc((size_t)p->nall, 1);
    p->on = (VName *)malloc((size_t)p->nall * sizeof *p->on);
    if (!used || !p->on) { free(used); vpacks_free(p); return 0; }
    {   /* load_order.txt (UTF-8): имя папки в строке, «-» - выключен, «#» - пометка */
        WCHAR lp[VP];
        _snwprintf(lp, VP, L"%ls\\load_order.txt", src); lp[VP - 1] = 0;
        char *t = vread_all(lp, NULL);
        if (t) {
            for (char *s = t; *s; ) {
                char *e = s;
                while (*e && *e != '\n') e++;
                const char save = *e; *e = 0;
                char *b = s;
                while (*b == ' ' || *b == '\t' || (unsigned char)*b == 0xEF || (unsigned char)*b == 0xBB || (unsigned char)*b == 0xBF) b++;
                size_t L = strlen(b);
                while (L && (b[L - 1] == '\r' || b[L - 1] == ' ' || b[L - 1] == '\t')) b[--L] = 0;
                if (L && b[0] != '#') {
                    const int off = b[0] == '-';
                    WCHAR w[96];
                    if (MultiByteToWideChar(CP_UTF8, 0, b + off, -1, w, 96) > 0)
                        for (int i = 0; i < p->nall; i++)
                            if (!used[i] && !_wcsicmp(p->all[i], w)) {
                                used[i] = 1;
                                if (off) p->noff++;
                                else wcscpy(p->on[p->non++], p->all[i]);
                                break;
                            }
                }
                *e = save;
                s = *e ? e + 1 : e;
            }
            free(t);
        }
    }
    {   /* не перечисленные - по алфавиту (22.12.2026: qsort - их может быть сколько угодно) */
        const int n0 = p->non;
        for (int i = 0; i < p->nall; i++)
            if (!used[i]) wcscpy(p->on[p->non++], p->all[i]);
        qsort(p->on + n0, (size_t)(p->non - n0), sizeof *p->on, vname_cmp);
    }
    free(used);
    return p->non;
}

/* 13.12.2026 (modes): a package whose mod.json has the "mode" block is a layer only with its mode on */
static int vpack_is_mode(const WCHAR *dir)
{
    WCHAR p[VP];
    _snwprintf(p, VP, L"%ls\\mod.json", dir); p[VP - 1] = 0;
    size_t n = 0;
    char *t = vread_all(p, &n);
    const int is = t && dc_modes_json_is_mode(t, n);
    free(t);
    return is;
}

/* 13.12.2026 (modes, dc_modes.c): the layers after «mods» - the switched-on packages but mode packages; with a mode on - its
 * "uses" (switched off too) and its own folder on top. ly->dir - the layer's folder, ly->name - its name in view.txt;
 * ly->mode_at - the index of the mode's layer or -1; *ml - the mode's layers as they were taken. The view (view_prepare) and the
 * room edits of each layer (dc_mods_layer_files) read the same list. Returns how many (ly->n).
 * 22.12.2026: the arrays grow with the number of packages; vlayers_free frees them. */
typedef struct { WCHAR (*dir)[VP]; VName *name; unsigned char *loose; int n, cap, mode_at, noff, nlong; } VLayers;      /* 28.12.2026: loose - not a mod itself: the movies and the models that lie in it outside the mods */
static void vlayers_free(VLayers *ly)
{
    free(ly->dir);
    free(ly->name);
    free(ly->loose);
    ly->dir = NULL;
    ly->name = NULL;
    ly->loose = NULL;
    ly->n = ly->cap = 0;
    ly->mode_at = -1;
}
static int vlay_put(VLayers *ly, const WCHAR *dir, const WCHAR *name, int loose)
{
    if (ly->n == ly->cap) {
        const int nc = ly->cap ? ly->cap * 2 : 16;
        WCHAR (*d)[VP] = (WCHAR (*)[VP])realloc(ly->dir, (size_t)nc * sizeof *d);
        if (d) ly->dir = d;
        VName *m = (VName *)realloc(ly->name, (size_t)nc * sizeof *m);
        if (m) ly->name = m;
        unsigned char *l = (unsigned char *)realloc(ly->loose, (size_t)nc);
        if (l) ly->loose = l;
        if (!d || !m || !l) return 0;
        ly->cap = nc;
    }
    wcsncpy(ly->dir[ly->n], dir, VP - 1); ly->dir[ly->n][VP - 1] = 0;
    wcsncpy(ly->name[ly->n], name, 95); ly->name[ly->n][95] = 0;
    ly->loose[ly->n++] = (unsigned char)loose;
    return 1;
}
/* 28.12.2026: the mods inside a folder, each a layer under the folder's name */
static void vlay_roots(VLayers *ly, const WCHAR *dir, const WCHAR *name, int depth, int packs)
{
    WCHAR p[VP];
    WIN32_FIND_DATAW fd;
    _snwprintf(p, VP, L"%ls\\*", dir); p[VP - 1] = 0;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || vskip_name(fd.cFileName) || (packs && !depth && vcat_dir(fd.cFileName))) continue;
        _snwprintf(p, VP, L"%ls\\%ls", dir, fd.cFileName); p[VP - 1] = 0;
        const VLook k = vlook(p);
        if (!vlook_mod(&k, packs)) continue;
        if (!vroot_here(p)) { if (depth < 6) vlay_roots(ly, p, name, depth + 1, packs); }
        else if (!vpack_is_mode(p)) vlay_put(ly, p, name, 0);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static void vlay_split(VLayers *ly, const WCHAR *dir, const WCHAR *name)
{
    const int here = any_on() ? vroot_here(dir) : 2;
    if (here != 2) {
        const VLook k = vlook(dir);
        if (!here || !vlook_mod(&k, 0)) {
            vlay_roots(ly, dir, name, 0, 0);
            if (k.known || k.movies) vlay_put(ly, dir, name, 1);
            return;
        }
    }
    vlay_put(ly, dir, name, 0);
}
static int vlayers(const WCHAR *src, VLayers *ly, DcModeLayers *ml)
{
    memset(ly, 0, sizeof *ly);
    ly->mode_at = -1;
    VPacks pk;
    const int np = vpack_order_r(src, &pk);
    ly->noff = pk.noff;
    ly->nlong = pk.nlong;
    dc_modes_layers_get(ml);
    WCHAR d[VP];
    int tp = 0;
    for (int i = 0; i < np; i++) {
        _snwprintf(d, VP, L"%ls\\%ls", src, pk.on[i]); d[VP - 1] = 0;
        if (vpack_is_mode(d)) continue;
        vlay_split(ly, d, pk.on[i]);
        if (any_on() && vtp_dir(pk.on[i])) { vlay_roots(ly, d, pk.on[i], 0, 1); tp = 1; }      /* 28.12.2026: a mod put into the folder of the texture packs is a mod */
    }
    for (int i = 0; i < pk.nall && !tp; i++) tp = vtp_dir(pk.all[i]);      /* it is switched off */
    if (any_on() && !tp) { _snwprintf(d, VP, L"%ls\\Third-Party Texture Packs", src); d[VP - 1] = 0; vlay_roots(ly, d, L"Third-Party Texture Packs", 0, 1); }
    vpacks_free(&pk);
    if (ml->on) {
        for (int u = 0; u < ml->nuses; u++) {
            WCHAR w[96];
            if (MultiByteToWideChar(CP_UTF8, 0, ml->uses[u], -1, w, 96) <= 0) continue;
            int have = 0;
            for (int k = 0; k < ly->n && !have; k++) have = !_wcsicmp(ly->name[k], w);
            if (have) continue;
            _snwprintf(d, VP, L"%ls\\%ls", src, w); d[VP - 1] = 0;
            if (is_pack_dir(d)) vlay_split(ly, d, w);
        }
        if (MultiByteToWideChar(CP_UTF8, 0, ml->dir, -1, d, VP) > 0) {
            WCHAR w[96];
            w[0] = 0;
            if (ml->pack[0]) MultiByteToWideChar(CP_UTF8, 0, ml->pack, -1, w, 96);
            else {                                 /* his mode: «modes\<folder>» */
                const WCHAR *b = wcsrchr(d, L'\\'), *b2 = wcsrchr(d, L'/');
                if (!b || (b2 && b2 > b)) b = b2;
                _snwprintf(w, 96, L"modes\\%ls", b ? b + 1 : d);
            }
            w[95] = 0;
            if (vlay_put(ly, d, w, 0)) ly->mode_at = ly->n - 1;
        }
    }
    return ly->n;
}

static int  s_view_on;                            /* загрузчики читают вид */
static char s_view_dir[MAX_PATH];                 /* <папка игры>\data\mods_view\ */
static void mods_src(char *out, size_t cap);

/* собрать (или оставить прежним) вид из mods и пакетов; 1 - вид включён */
static int view_prepare(void)
{
    s_nvexe = 0;
    if (!env_on("DC_MODS", 1) || !env_on("DC_MODS_PACKS", 1)) { s_view_on = 0; return 0; }
    char srcA[MAX_PATH];
    mods_src(srcA, sizeof srcA);
    WCHAR src[VP];
    if (!MultiByteToWideChar(CP_ACP, 0, srcA, -1, src, VP)) { s_view_on = 0; return 0; }
    size_t sl = wcslen(src);
    if (sl && (src[sl - 1] == L'\\' || src[sl - 1] == L'/')) src[--sl] = 0;
    /* 13.12.2026: the layers - switched-on packages but mode packages, the active mode's "uses" and its folder (vlayers);
     * 22.12.2026: as many as there are (VLayers and s_vlay grow) */
    DcModeLayers ml;
    VLayers ly;
    const int nl = vlayers(src, &ly, &ml);
    s_npack_off = ly.noff;
    if (ly.nlong != s_vpack_long) {               /* 22.12.2026: no package is left out without a word */
        if (ly.nlong) fprintf(stderr, "mods: %d package folder(s) not taken - a folder name of 95 characters or more\n", ly.nlong);
        s_vpack_long = ly.nlong;
    }
    /* слои и их файлы; a mode's layer that adds no game file (only its settings and start) is no layer: the view stays */
    vf_free();
    s_nvlay = 0;
    s_vmode_layer = -1;
    for (int i = 0; i < s_nvmo; i++) free(s_vmo[i].abs);
    s_nvmo = 0;
    if ((nl || env_on("DC_MODS_PNG_BY_NAME", 1)) && vlay_reserve(nl + 1)) {      /* 25.12.2026: with no package - for the pictures put into mods by hand (vauto_build) */
        wcscpy(s_vlay[s_nvlay++], L"mods");
        vwalk(src, L"", 0, 1);
        for (int i = 0; i < nl; i++) {
            if (i == ly.mode_at) {
                s_vmode_layer = s_nvlay;
                wcscpy(s_vmode_skip[0], L"mode.cfg");
                wcscpy(s_vmode_skip[1], L"start.json");
                if (MultiByteToWideChar(CP_UTF8, 0, ml.skip[0], -1, s_vmode_skip[2], 64) <= 0) s_vmode_skip[2][0] = 0;
                if (MultiByteToWideChar(CP_UTF8, 0, ml.skip[1], -1, s_vmode_skip[3], 64) <= 0) s_vmode_skip[3][0] = 0;
            }
            const int before = s_nvf;
            wcscpy(s_vlay[s_nvlay], ly.name[i]);
            if (ly.loose[i]) vloose(ly.dir[i], s_nvlay, 0, 0);
            else vwalk(ly.dir[i], L"", s_nvlay, 1);
            s_vmode_layer = -1;
            if (i == ly.mode_at && s_nvf == before) continue;
            s_nvlay++;
        }
    }
    vlayers_free(&ly);
    const int np = s_nvlay - 1;                   /* layers past «mods» */
    vmovies_put();                                /* 28.12.2026 */
    vauto_build();
    if (np <= 0 && !s_vput && !s_vmo_moved) {
        vf_free();
        s_nvlay = 0;
        if (s_view_on) fprintf(stderr, "mods: no packages on - the mods folder itself again\n");
        s_view_on = 0;
        return 0;
    }
    root_dir();
    snprintf(s_view_dir, sizeof s_view_dir, "%sdata\\mods_view\\", s_root);
    WCHAR view[VP];
    MultiByteToWideChar(CP_ACP, 0, s_view_dir, -1, view, VP);
    size_t vl = wcslen(view);
    if (vl && view[vl - 1] == L'\\') view[--vl] = 0;
    qsort(s_vf, (size_t)s_nvf, sizeof *s_vf, vf_cmp);
    /* программа игры: файлы слоёв по порядку - их правки накладывает slus_apply */
    for (int i = 0; i < s_nvf; i++)
        if (s_vf[i].kind == VK_EXE && vexe_reserve(s_nvexe + 1)) wcscpy(s_vexe[s_nvexe++], s_vf[i].abs);
    /* отпечаток: слои, пути, размеры, время */
    uint64_t h = 0xCBF29CE484222325ull;
    { const int put[3] = { K_TEXNAMES, K_TEXNAME_LINES, s_vputl }; h = vfnv(h, put, sizeof put); }      /* 25.12.2026: the lines the game makes itself */
    for (int i = 0; i < s_nvlay; i++) h = vfnv(h, s_vlay[i], wcslen(s_vlay[i]) * sizeof(WCHAR) + sizeof(WCHAR));
    for (int i = 0; i < s_nvf; i++) {
        h = vfnv(h, s_vf[i].rel, wcslen(s_vf[i].rel) * sizeof(WCHAR));
        h = vfnv(h, &s_vf[i].layer, sizeof s_vf[i].layer);
        h = vfnv(h, &s_vf[i].size, sizeof s_vf[i].size);
        h = vfnv(h, &s_vf[i].mt, sizeof s_vf[i].mt);
    }
    char stamp[32];
    snprintf(stamp, sizeof stamp, "%016llX", (unsigned long long)h);
    WCHAR sp[VP];
    _snwprintf(sp, VP, L"%ls\\.stamp", view); sp[VP - 1] = 0;
    {
        char *old = vread_all(sp, NULL);
        const int same = old && !strcmp(old, stamp);
        free(old);
        if (same) {
            if (!s_view_on) fprintf(stderr, "mods: packages - %d on, %d off; the view %s is up to date (%d files)\n",
                                    np, s_npack_off, s_view_dir, s_nvf);
            s_view_on = 1;
            return 1;                              /* как был */
        }
    }
    /* заново: прежний вид удаляется целиком (это ссылки и копии - сами файлы модов не трогаются) */
    const ULONGLONG t0 = GetTickCount64();
    if (vl < 12 || _wcsicmp(view + vl - 10, L"\\mods_view") != 0) { s_view_on = 0; return 0; }   /* защита: удаляем только вид */
    vdel_tree(view);
    vmkdirs(view);
    int linked = 0, copied = 0, failed = 0, lists = 0, conflicts = 0, put_done = 0;
    FILE *rep = NULL;
    {
        WCHAR rp[VP];
        _snwprintf(rp, VP, L"%ls\\view.txt", view); rp[VP - 1] = 0;
        rep = _wfopen(rp, L"wb");
        if (rep) {
            fprintf(rep, "\xEF\xBB\xBF# Dino Crisis ME - mods as the game reads them (the game builds this folder, do not edit it)\r\n# layers, later wins:");
            for (int i = 0; i < s_nvlay; i++) {
                char u[300];
                WideCharToMultiByte(CP_UTF8, 0, s_vlay[i], -1, u, sizeof u, NULL, NULL);
                fprintf(rep, " %s%s", i ? "> " : "", u);
            }
            fprintf(rep, "\r\n");
        }
    }
    for (int i = 0; i < s_nvf; ) {
        int j = i + 1;
        while (j < s_nvf && !_wcsicmp(s_vf[j].rel, s_vf[i].rel)) j++;
        const VFile *w = &s_vf[j - 1];            /* последний слой */
        WCHAR dst[VP];
        _snwprintf(dst, VP, L"%ls\\%ls", view, w->rel); dst[VP - 1] = 0;
        vparent_dirs(dst);
        const int put = s_vput && w->kind == VK_LIST && vtex_index(w->rel);
        if (put) put_done = 1;
        if (w->kind == VK_LIST && (j - i > 1 || put)) {
            if (vlist_write(&s_vf[i], j - i, dst, vlist_fields(w->rel), put)) lists++; else failed++;
        } else {
            if (CreateHardLinkW(dst, w->abs, NULL)) linked++;
            else if (CopyFileW(w->abs, dst, FALSE)) copied++;
            else failed++;
            if (j - i > 1 && w->kind == VK_PLAIN) {
                conflicts++;
                if (rep) {
                    char u[VP * 3];
                    WideCharToMultiByte(CP_UTF8, 0, w->rel, -1, u, sizeof u, NULL, NULL);
                    fprintf(rep, "%s:", u);
                    for (int k = i; k < j; k++) {
                        char n8[300];
                        WideCharToMultiByte(CP_UTF8, 0, s_vlay[s_vf[k].layer], -1, n8, sizeof n8, NULL, NULL);
                        fprintf(rep, " %s%s", k > i ? "> " : "", n8);
                    }
                    fprintf(rep, "\r\n");
                }
            }
        }
        i = j;
    }
    if (s_vput && !put_done) {                    /* 25.12.2026: no layer has a list of its own */
        WCHAR dst[VP];
        _snwprintf(dst, VP, L"%ls\\textures\\index.txt", view); dst[VP - 1] = 0;
        vparent_dirs(dst);
        if (vlist_write(NULL, 0, dst, 8, 1)) lists++; else failed++;
    }
    if (s_vput) {
        if (rep) fprintf(rep, "# %d picture(s) put into the folders by hand, in no list: taken by the name (%d line(s) of textures\\index.txt made for them)\r\n", s_vput, s_vputl);
        fprintf(stderr, "mods: %d picture(s) put into the folders by hand, in no list of textures: taken by the names the game's own pictures have, %d line(s) made for them (DC_MODS_PNG_BY_NAME=0 - not taken)\n", s_vput, s_vputl);
    }
    if (rep) fclose(rep);
    {
        FILE *fp = _wfopen(sp, L"wb");
        if (fp) { fputs(stamp, fp); fclose(fp); }
        SetFileAttributesW(sp, FILE_ATTRIBUTE_HIDDEN);
    }
    s_view_on = 1;
    fprintf(stderr, "mods: packages - %d on, %d off; the view %s rebuilt: %d linked, %d copied, %d lists merged, %d files "
            "taken from a later layer, %d failed, %u ms\n", np, s_npack_off, s_view_dir, linked, copied, lists, conflicts, failed,
            (unsigned)(GetTickCount64() - t0));
    return 2;                                      /* пересобран */
}

/* папка, которую читают загрузчики: mods, а с включёнными пакетами (10.10) - их вид data\mods_view */
static void mods_base(char *out, size_t cap)
{
    if (s_view_on) snprintf(out, cap, "%s", s_view_dir);
    else mods_src(out, cap);
}

/* 05.10.2026: папка mods с '\' в конце для растра (текстуры PNG, gpu_vk_raster.cpp); NULL — моды выключены (DC_MODS=0).
 * 10.10: каждый раз заново - вид пакетов появляется и пропадает на ходу */
const char *dc_mods_dir(void)
{
    static char base[MAX_PATH];
    if (!env_on("DC_MODS", 1)) return NULL;
    mods_base(base, sizeof base);
    return base;
}

/* ⭐ 10.12.2026 (студия S118, правки комнат модов): файл rel (путь внутри слоя, например rooms\ST30A\edit_mesh.json) каждого
 * слоя модов по порядку вида: сама папка mods, потом включённые пакеты по load_order.txt (DC_MODS_PACKS=0 - только папка mods).
 * Вид data\mods_view берёт файл одного, последнего слоя, а правки комнаты ложатся слой за слоем (pt_renderer.c, bkov_mods) -
 * поэтому файл каждого слоя читается из его папки. На каждый найденный - cb(текст, длина, имя слоя в UTF-8, ud); текст после
 * вызова освобождается. Возврат - сколько файлов найдено; моды выключены (DC_MODS=0) - 0. */
#ifdef _WIN32
/* 25.12.2026 (dc_store.h: the data of the rooms is read once, when the game starts): the edits of the rooms of every layer, rooms\STxxx\edit_mesh.json - read at the start and with every reload of the mods;
 * on entering a room they are taken from here (it was: the folder of the packages listed, load_order.txt and every mod.json read, a file of each layer opened) */
typedef struct { char rel[40]; char *text; size_t n; char lay[300]; } LayFile;
static volatile LONG s_reload_gen;                 /* below: grows with every reload */
static LayFile *s_lyf; static int s_lyf_n, s_lyf_cap, s_lyf_ok; static unsigned s_lyf_gen;
static int lyf_is(const char *rel) { const size_t n = rel ? strlen(rel) : 0; return n == 26 && !_strnicmp(rel, "rooms\\", 6) && !_stricmp(rel + 11, "\\edit_mesh.json"); }
static void lyf_dir(const WCHAR *dir, const char *lay)
{
    WCHAR p[VP]; WIN32_FIND_DATAW fd;
    _snwprintf(p, VP, L"%ls\\rooms\\ST*", dir); p[VP - 1] = 0;
    HANDLE h = FindFirstFileW(p, &fd); if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || wcslen(fd.cFileName) != 5) continue;
        _snwprintf(p, VP, L"%ls\\rooms\\%ls\\edit_mesh.json", dir, fd.cFileName); p[VP - 1] = 0;
        size_t n = 0; char *t = vread_all(p, &n); if (!t) continue;
        if (s_lyf_n == s_lyf_cap) {
            const int nc = s_lyf_cap ? s_lyf_cap * 2 : 64; LayFile *q = (LayFile *)realloc(s_lyf, (size_t)nc * sizeof *q);
            if (!q) { free(t); break; }
            s_lyf = q; s_lyf_cap = nc;
        }
        LayFile *q = &s_lyf[s_lyf_n++]; char rm[8] = ""; for (int i = 0; i < 5; i++) rm[i] = (char)fd.cFileName[i];
        snprintf(q->rel, sizeof q->rel, "rooms\\%s\\edit_mesh.json", rm); q->text = t; q->n = n; snprintf(q->lay, sizeof q->lay, "%s", lay);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static void lyf_sync(void)
{
    if (s_lyf_ok && s_lyf_gen == (unsigned)s_reload_gen) return;
    for (int i = 0; i < s_lyf_n; i++) free(s_lyf[i].text);
    s_lyf_n = 0; s_lyf_ok = 1; s_lyf_gen = (unsigned)s_reload_gen;
    if (!env_on("DC_MODS", 1)) return;
    char srcA[MAX_PATH]; mods_src(srcA, sizeof srcA); WCHAR src[VP]; if (!MultiByteToWideChar(CP_ACP, 0, srcA, -1, src, VP)) return;
    size_t sl = wcslen(src); if (sl && (src[sl - 1] == L'\\' || src[sl - 1] == L'/')) src[--sl] = 0;
    DcModeLayers ml; VLayers ly; memset(&ly, 0, sizeof ly); const int np = env_on("DC_MODS_PACKS", 1) ? vlayers(src, &ly, &ml) : 0;
    lyf_dir(src, "mods");
    for (int i = 0; i < np; i++) {
        char lay[300]; if (!WideCharToMultiByte(CP_UTF8, 0, ly.name[i], -1, lay, sizeof lay, NULL, NULL)) snprintf(lay, sizeof lay, "?");
        lyf_dir(ly.dir[i], lay);
    }
    vlayers_free(&ly);
    static int said = 0; if (said++ < 8) fprintf(stderr, "mods: the edits of the rooms - %d file(s) in %d layer(s), read once at the start and when the mods change (DC_STORE=0 - on entering a room)\n", s_lyf_n, np + 1);
}
#endif
void dc_mods_layers_preload(void)
{
#ifdef _WIN32
    if (dc_store_on()) lyf_sync();
#endif
}
int dc_mods_layer_files(const char *rel, void (*cb)(const char *text, size_t len, const char *layer, void *ud), void *ud)
{
#ifdef _WIN32
    if (!rel || !*rel || !cb || !env_on("DC_MODS", 1)) return 0;
    if (dc_store_on() && lyf_is(rel)) {            /* 25.12.2026 */
        lyf_sync(); int k = 0; for (int i = 0; i < s_lyf_n; i++) if (!_stricmp(s_lyf[i].rel, rel)) { cb(s_lyf[i].text, s_lyf[i].n, s_lyf[i].lay, ud); k++; }
        return k;
    }
    char srcA[MAX_PATH];
    mods_src(srcA, sizeof srcA);
    WCHAR src[VP], relw[VP];
    if (!MultiByteToWideChar(CP_ACP, 0, srcA, -1, src, VP) || !MultiByteToWideChar(CP_UTF8, 0, rel, -1, relw, VP)) return 0;
    size_t sl = wcslen(src);
    if (sl && (src[sl - 1] == L'\\' || src[sl - 1] == L'/')) src[--sl] = 0;
    /* 13.12.2026: the layers of vlayers (with the active mode); 22.12.2026: as many as there are */
    DcModeLayers ml;
    VLayers ly;
    memset(&ly, 0, sizeof ly);
    int np = 0, found = 0;
    if (env_on("DC_MODS_PACKS", 1)) np = vlayers(src, &ly, &ml);
    for (int i = -1; i < np; i++) {
        WCHAR p[VP];
        if (i < 0) _snwprintf(p, VP, L"%ls\\%ls", src, relw);
        else _snwprintf(p, VP, L"%ls\\%ls", ly.dir[i], relw);
        p[VP - 1] = 0;
        size_t n = 0;
        char *t = vread_all(p, &n);
        if (!t) continue;
        char lay[300] = "mods";
        if (i >= 0 && !WideCharToMultiByte(CP_UTF8, 0, ly.name[i], -1, lay, sizeof lay, NULL, NULL)) snprintf(lay, sizeof lay, "?");
        cb(t, n, lay, ud);
        free(t);
        found++;
    }
    vlayers_free(&ly);
    return found;
#else
    (void)rel; (void)cb; (void)ud;
    return 0;
#endif
}

/* ⭐ 22.12.2026, MAP SCREEN COLORS. The studio passed on the player's words: «Цвета карты нужно, чтобы игра читала этот файл.
 * То есть, я так понимаю, это цвет UI карты игры, да? Я бы хотел, чтобы игроки могли настраивать, менять цвет карты, элементов
 * карты всех элементов карты.» textures\ui\map\colors.txt of the mods, its ids are the studio's (iface_map.cpp, kCol):
 * «id = #RRGGBB»; an element that pulses - «id = #RRGGBB #RRGGBB», the two ends of its pulse (one color - it stays); «#» at the
 * start of a line - a note; no file or no line - the game's color. Every layer of mods is read in its order (the mods folder,
 * then the switched-on packages, dc_mods_layer_files): a later layer's line of the same id wins. Read at the start and again
 * when something under textures\ changes (the mods watcher, dc_mods_reload). The game's code takes a color where it sets it
 * (hooks in dc_hooks_ops.json: dc_mapcol(id, end, value) - the low 24 bits of the value are the color 0xBBGGRR, the top byte,
 * a GPU command, stays). A pulse is the game's own func_80071C50(a, b, 4): it blends a and b channel by channel, so the hook
 * gives it the two ends from the file. DC_MAP_COLORS=0 - the game's colors. */
enum { MC_N = 16 };
static const char *const s_mc_id[MC_N] = {
    "room_unseen", "room_seen", "here", "target", "room_lines", "room_blocks", "room_hatch", "door_locked",
    "door_key", "door_open", "floor_name", "floor_arrows", "compass_needle_back", "compass_needle_tip", "tab_picked",
    "mark_save_tint",
};
static const uint8_t s_mc_pulse[MC_N] = {0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0};
static uint32_t s_mc_col[MC_N][2];        /* 0xBBGGRR: [0] - the color (a pulse: its first end), [1] - a pulse's second end */
static uint8_t  s_mc_has[MC_N];
static uint32_t s_mc_sum;                 /* what was taken: a log line only when it changes */
static int      s_mc_seen;

/* six hex digits (the studio's rule), 0xRRGGBB -> 0xBBGGRR */
static int mc_hex6(const char *q, uint32_t *out)
{
    uint32_t x = 0;
    for (int i = 0; i < 6; i++) {
        const int c = (unsigned char)q[i];
        const int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
        if (d < 0) return 0;
        x = x << 4 | (uint32_t)d;
    }
    if (q[6] && q[6] != ' ' && q[6] != '\t' && q[6] != '\r') return 0;
    *out = ((x & 0xFFu) << 16) | (x & 0xFF00u) | ((x >> 16) & 0xFFu);
    return 1;
}

/* dc_mods_layer_files: one layer's colors.txt */
static void mc_layer(const char *text, size_t len, const char *layer, void *ud)
{
    (void)layer;
    int *bad = (int *)ud;
    size_t i = (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) ? 3 : 0;
    while (i < len) {
        size_t e = i;
        while (e < len && text[e] != '\n') e++;
        char ln[256];
        const size_t n = e - i < sizeof ln - 1 ? e - i : sizeof ln - 1;
        memcpy(ln, text + i, n);
        ln[n] = 0;
        i = e + 1;
        char *s = ln;
        while (*s == ' ' || *s == '\t') s++;
        if (!*s || *s == '#' || *s == '\r') continue;
        char *eq = strchr(s, '=');
        if (!eq) continue;
        char *ie = eq;
        while (ie > s && (ie[-1] == ' ' || ie[-1] == '\t')) ie--;
        *ie = 0;
        int id = -1;
        for (int k = 0; k < MC_N && id < 0; k++) if (!_stricmp(s, s_mc_id[k])) id = k;
        uint32_t v[2] = {0, 0};
        int nv = 0;
        const char *q = eq + 1;
        while (nv < 2) {
            while (*q == ' ' || *q == '\t') q++;
            if (*q == '#') q++;
            else if (q[0] == '0' && (q[1] == 'x' || q[1] == 'X')) q += 2;
            if (!mc_hex6(q, &v[nv])) break;
            nv++;
            q += 6;
        }
        if (id < 0 || !nv) { (*bad)++; continue; }
        s_mc_col[id][0] = v[0];
        s_mc_col[id][1] = (s_mc_pulse[id] && nv > 1) ? v[1] : v[0];
        s_mc_has[id] = 1;
    }
}

static void mapcol_load(void)
{
    memset(s_mc_has, 0, sizeof s_mc_has);
    int bad = 0, files = 0;
    if (env_on("DC_MAP_COLORS", 1)) files = dc_mods_layer_files("textures\\ui\\map\\colors.txt", mc_layer, &bad);
    uint32_t sum = 0x811C9DC5u ^ (uint32_t)bad;
    int n = 0;
    for (int k = 0; k < MC_N; k++) {
        if (!s_mc_has[k]) continue;
        n++;
        sum = (sum ^ (uint32_t)k) * 16777619u;
        sum = (sum ^ s_mc_col[k][0]) * 16777619u;
        sum = (sum ^ s_mc_col[k][1]) * 16777619u;
    }
    const int first = !s_mc_seen;
    if (!first && sum == s_mc_sum) return;
    s_mc_seen = 1;
    s_mc_sum = sum;
    if (!n && !bad) {
        if (!first) fprintf(stderr, "map colors: the game's own again\n");
        return;
    }
    fprintf(stderr, "map colors: %d of %d from textures\\ui\\map\\colors.txt (%d file(s)); %d line(s) not known or not #RRGGBB "
            "(DC_MAP_COLORS=0 - the game's own)\n", n, MC_N, files, bad);
}

/* the hooks in the map screen's code (dc_hooks_ops.json): v - the value the game puts there, its top byte stays */
uint32_t dc_mapcol(int id, int end, uint32_t v)
{
    if ((unsigned)id >= MC_N || !s_mc_has[id]) return v;
    return (v & 0xFF000000u) | s_mc_col[id][end & 1];
}

static void vjson_find(const WCHAR *dir, int depth, VLayers *out)      /* 28.12.2026: the first folder with mod.json inside */
{
    WCHAR p[VP];
    WIN32_FIND_DATAW fd;
    _snwprintf(p, VP, L"%ls\\*", dir); p[VP - 1] = 0;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || vskip_name(fd.cFileName) || vcat_dir(fd.cFileName)) continue;
        _snwprintf(p, VP, L"%ls\\%ls", dir, fd.cFileName); p[VP - 1] = 0;
        if (vroot_here(p) == 2) vlay_put(out, p, fd.cFileName, 0);
        else if (depth < 6) vjson_find(p, depth + 1, out);
    } while (!out->n && FindNextFileW(h, &fd));
    FindClose(h);
}
/* 13.12.2026 (modes, dc_modes.c): every package of mods - the switched-on ones in their order, then the switched-off ones;
 * cb(its folder name, its folder, its mod.json, length, on, ud), names and folders in UTF-8. Returns how many; DC_MODS=0 or
 * DC_MODS_PACKS=0 - 0 (no packages then). */
int dc_mods_each_pack(void (*cb)(const char *folder, const char *path, const char *json, size_t n, int on, void *ud), void *ud)
{
    if (!cb || !env_on("DC_MODS", 1) || !env_on("DC_MODS_PACKS", 1)) return 0;
    char srcA[MAX_PATH];
    mods_src(srcA, sizeof srcA);
    WCHAR src[VP];
    if (!MultiByteToWideChar(CP_ACP, 0, srcA, -1, src, VP)) return 0;
    size_t sl = wcslen(src);
    if (sl && (src[sl - 1] == L'\\' || src[sl - 1] == L'/')) src[--sl] = 0;
    VPacks pk;                                    /* 22.12.2026: every package on the disc, as many as there are */
    int done = 0;
    const int np = vpack_order_r(src, &pk);
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < (pass ? pk.nall : np); i++) {
            const WCHAR *f = pass ? pk.all[i] : pk.on[i];
            if (pass) {
                int on = 0;
                for (int k = 0; k < np && !on; k++) on = !_wcsicmp(pk.on[k], f);
                if (on) continue;
            }
            WCHAR d[VP], p[VP];
            _snwprintf(d, VP, L"%ls\\%ls", src, f); d[VP - 1] = 0;
            _snwprintf(p, VP, L"%ls\\mod.json", d); p[VP - 1] = 0;
            size_t n = 0;
            char *t = vread_all(p, &n);
            if (!t && any_on()) {                 /* 28.12.2026: a mod in a folder of its own inside */
                VLayers in;
                memset(&in, 0, sizeof in);
                vjson_find(d, 0, &in);
                if (in.n) { wcscpy(d, in.dir[0]); _snwprintf(p, VP, L"%ls\\mod.json", d); p[VP - 1] = 0; t = vread_all(p, &n); }
                vlayers_free(&in);
            }
            if (!t) continue;
            char f8[300], d8[VP * 3];
            if (WideCharToMultiByte(CP_UTF8, 0, f, -1, f8, sizeof f8, NULL, NULL) > 0 &&
                WideCharToMultiByte(CP_UTF8, 0, d, -1, d8, sizeof d8, NULL, NULL) > 0) {
                cb(f8, d8, t, n, !pass, ud);
                done++;
            }
            free(t);
        }
    vpacks_free(&pk);
    return done;
}

/* подпапки mods с файлами игры (cat_of, old_cat_of) */
static const char *const cats[] = { "rooms", "doors", "characters", "items", "screens", "movie", "sound\\bgm",
                                    "sound\\se", "sound\\voice", "other",
                                    /* папки V3 */ "sounds\\effects", "sounds\\stage", "sounds\\speech", "videos" };

/* файлы в подпапках mods, которых нет среди файлов игры (наши комнаты и коллизию разбирает dc_pak.c) — в журнал */
static void report_strangers(const char *base)
{
    for (size_t c = 0; c < sizeof cats / sizeof cats[0]; c++) {
        char pat[MAX_PATH];
        snprintf(pat, sizeof pat, "%s%s\\*", base, cats[c]);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            const char *nm = fd.cFileName;
            const char *dot = strrchr(nm, '.');
            if (dot && (!_stricmp(dot, ".dcroom") || !_stricmp(dot, ".obj") || !_stricmp(nm, "manifest.txt") ||
                        !_stricmp(nm, "rooms_lba.txt"))) continue;
            if (!_stricmp(nm, "SLUS_009.22")) continue;   /* данные программы — dc_mods_exe_patch */
            if (!_stricmp(nm, "index.txt")) continue;     /* 05.10: список картинок экранов из PNG (растр) */
            int found = 0;
            for (int i = 0; i < s_n && !found; i++)
                if ((!strcmp(s_f[i].cat, cats[c]) || (s_f[i].old_cat && !strcmp(s_f[i].old_cat, cats[c]))) &&
                    !_stricmp(s_f[i].name, nm)) found = 1;
            if (!found) fprintf(stderr, "mods: %s\\%s - no game file of that name in this folder, ignored\n", cats[c], nm);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
}

static void audio_movie_load(const char *base);   /* звуки WAV и ролики MP4 — ниже */
static void live_start(const char *base);         /* 06.10.2026: подхват на лету — в конце файла */

/* мод файла игры (06.10.2026: и снова, при подхвате на лету): открыт, как читать, виртуальные сектора большой комнаты;
 * 1 — подменяет файл игры */
static int mod_open(DiscFile *f, const char *base)
{
    if (f->fp) { fclose(f->fp); f->fp = NULL; }
#ifdef DCME_RELEASE
    f->mem = NULL;                               /* ME 1.08 room edits: forgotten with the file */
#endif
    f->mode = M_NONE; f->msize = 0; f->vnsec = 0; f->stamp = 0;   /* vlba и vcap остаются: новая версия комнаты берёт их же */
    f->cat = f->cat0;
    char p[MAX_PATH + 64];
    snprintf(p, sizeof p, "%s%s\\%s", base, f->cat, f->name);
    FILE *fp = open_shared(p);
    if (!fp && f->old_cat) {                     /* папка V3 */
        snprintf(p, sizeof p, "%s%s\\%s", base, f->old_cat, f->name);
        fp = open_shared(p);
        if (fp) f->cat = f->old_cat;             /* в журнале — где нашёлся */
    }
#ifdef DCME_RELEASE
    /* ME 1.08 room edits: no file of this room in the mods folder - the room of the player's disc with the mod's
     * own edits, which setup made and packed into the program (roomedit/rooms/STxxx.DAT, mod/tools/room_edits.py).
     * A file in mods goes first, as before. The stamp stays 0, as for "no file": the watcher of the mods folder
     * compares it with the folder's listing. */
    size_t bi_n = 0;
    const unsigned char *bi = NULL;
    if (!fp && !f->stream && !strcmp(f->cat0, "rooms")) {
        char key[96];
        snprintf(key, sizeof key, "roomedit/rooms/%s", f->name);
        bi = dc_pak_find(key, &bi_n);
    }
    if (!fp && !bi) return 0;
    long n = -1;
    if (fp) {
        f->stamp = file_stamp(p);
        if (fseek(fp, 0, SEEK_END) == 0) n = ftell(fp);
        if (n < 0) { fclose(fp); return 0; }
    } else {
        n = (long)bi_n;
    }
#else
    if (!fp) return 0;
    f->stamp = file_stamp(p);
    long n = -1;
    if (fseek(fp, 0, SEEK_END) == 0) n = ftell(fp);
    if (n < 0) { fclose(fp); return 0; }
#endif
    const uint32_t ms = (uint32_t)n;
    uint8_t mode = M_NONE;
    if (!f->stream) mode = (ms > 0 && ms <= f->nsec * 2048u) ? M_DATA : M_NONE;
    /* ⭐ 06.10.2026 (player: "any enemy in any room"): a room file that grew - another kind's model and motions added by
     * the Studio - is read from virtual sectors past the end of the disc; the game's file table entry is pointed there
     * when the EXE loads (dc_mods_exe_patch). DC_MODS_BIG=0 - such a file is ignored, as before. The sectors are kept for
     * the file with 16 to spare: a later save of the same room reuses them. */
    const uint32_t need = (ms + 2047u) / 2048u;
    if (!f->stream && mode == M_NONE && ms > 0 && !strcmp(f->cat, "rooms") && env_on("DC_MODS_BIG", 1) &&
        (need <= f->vcap || s_vnext + need + 16u < 449000u)) {
        if (need > f->vcap) { f->vlba = s_vnext; f->vcap = need + 16u; s_vnext += f->vcap; }
        f->vnsec = need;
        mode = M_DATA;
        fprintf(stderr, "mods: %s\\%s is %u bytes, more than its %u sectors on the disc - read from sectors %u..%u past the end "
                        "of the disc\n", f->cat, f->name, ms, f->nsec, f->vlba, f->vlba + f->vnsec - 1);
    }
    else if (ms == f->nsec * 2352u) mode = M_RAW2352;
    else if (ms == f->nsec * 2336u) mode = M_RAW2336;
    if (mode == M_NONE) {
        if (!f->stream)
            fprintf(stderr, "mods: %s\\%s is %u bytes, the game has room for %u (%u sectors) - ignored\n",
                    f->cat, f->name, ms, f->nsec * 2048u, f->nsec);
        else
            fprintf(stderr, "mods: %s\\%s is %u bytes - a stream must be %u raw sectors: %u bytes (2352 each) or %u (2336) - ignored\n",
                    f->cat, f->name, ms, f->nsec, f->nsec * 2352u, f->nsec * 2336u);
        if (fp) fclose(fp);
        return 0;
    }
    f->fp = fp; f->msize = ms; f->mode = mode;
#ifdef DCME_RELEASE
    f->mem = fp ? NULL : bi;                     /* ME 1.08 room edits: read from memory */
#endif
    fprintf(stderr, "mods: %s\\%s replaces the game's file (%u bytes, %s)\n", f->cat, f->name, ms,
            mode == M_DATA ? "data" : mode == M_RAW2352 ? "raw sectors 2352" : "raw sectors 2336");
    return 1;
}

/* ======================================================================================================================
 * HD TEXTURE PACKS (07.12.2026, 1.08 - the player: "Now, in 1.08"). A pack - a folder of pictures - put into mods\Texture
 * Packs is taken at the next start of the game (the player: "put the pack ... into the folder in mods ... and that is all,
 * and the game picked it up"; "the game itself must not check the data needlessly ... not every 2 seconds ... only when the
 * player changed something"). Once at the start, before the view of the packages is built, the game imports the new packs
 * itself: the studio's import is built into the program (runtime\texpacks, DC ME Studio S109, its C entry dcme_texpacks;
 * 07.12 night, the player: put it "into the exe, so that it just works natively, not as some separate program" - antivirus
 * checks; "the folder must be pictures", an archive the player unpacks himself). It runs on a worker thread; this one waits
 * and keeps the windows of its thread answered.
 * A new pack becomes the game's textures in the package Texture Packs (first in load_order.txt: every package of the player
 * wins over it) and moves into Texture Packs\.packs; an archive is left as it is, with one line ("unpack it into a folder"),
 * once (Texture Packs\.packs\skip.txt); with nothing new the image is not even opened. The textures are files of the
 * package, so a quick load shows them too. The import's lines and its result go to the log, the player's folders written as
 * <image>, <mods>, <game>, <temp>, <home> (the log carries no paths of his); while it works longer than half a second a small
 * window says so, in English (the player: "the notices like the import - in English, of course"). Nothing is looked at by a
 * timer: a pack put in while the game runs is taken at the next start. No folder Texture Packs - one line in the log.
 * DC_TEXPACKS=0 - not run (as before 07.12). Until 07.12 night the game started the studio's CLI (DinoCrisisME_Studio_cli.exe
 * next to it) - gone: no separate program. 07.12 night (2): the window has a bar and the picture being worked on
 * (dcme_texpacks2 of the module after S109); DC_TEXPACKS_BAR=0 - the window as before.
 * 08.12.2026 (S111): the folder is mods\Third-Party Texture Packs (the player: "rename texture packs to ... something like
 * third-party texture packs"; the names - DCME_TEXPACKS_DIR and DCME_TEXPACKS_OLD_DIR of the module's dcme_texpacks.h); an
 * old mods\Texture Packs alone the import moves into it whole at the next start, its line in load_order.txt in its place.
 * 08.12.2026 (S112): the module reads the disc on every core too, once for all the packs of a start (S111 read it again for
 * each pack, on one core: ~5 s of a small pack); the bar moves while it is read.
 * ====================================================================================================================== */
static char s_image[MAX_PATH * 2];   /* the disc image (cdrom.c cdrom_init -> dc_mods_image) */

void dc_mods_image(const char *path)
{
    snprintf(s_image, sizeof s_image, "%s", path ? path : "");
}

#ifdef _WIN32
#include <wchar.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

/* 07.12.2026: the window's line - English only (the player: "the notices like the import - in English, of course") */
static const wchar_t k_tp_text[] = L"Importing texture packs...";

/* 07.12.2026 night (2): the import's progress in the window - a bar, and under it the picture being worked on (the player:
 * "a progress bar and a small line at the bottom, which picture is processed, so the file names change and it is clear what
 * is going on"). The module calls tp_progress from its threads, one call at a time; the window reads it on the game's
 * thread. DC_TEXPACKS_BAR=0 - the window as before (its line and the time; the module without progress). */
static struct { ULONGLONG t0; HFONT big, small; int dpi, bar; } s_tpw;
static struct {
    CRITICAL_SECTION cs;
    int stage, done, total;
    wchar_t name[MAX_PATH];
    volatile LONG seq;                             /* one more at each call: the window is drawn again */
} s_tpp;

static void tp_progress(int stage, int done, int total, const char *name_utf8, void *ud)
{
    (void)ud;
    EnterCriticalSection(&s_tpp.cs);
    s_tpp.stage = stage;
    s_tpp.done = done;
    s_tpp.total = total;
    if (!name_utf8 || !*name_utf8 || MultiByteToWideChar(CP_UTF8, 0, name_utf8, -1, s_tpp.name, MAX_PATH) <= 0)
        s_tpp.name[0] = 0;
    LeaveCriticalSection(&s_tpp.cs);
    InterlockedIncrement(&s_tpp.seq);
}

/* where the bar stands: each stage of the import its share of the bar (0 the disc read, 1 the pictures placed, 2 the
 * textures written, 3 the lists), as of the time it took on the player's pack (661 pictures). 08.12.2026 (S112, stage 0
 * moves too): its times on it - 1.3 / 17.9 / 16.0 / 2.1 s on all 32 processors, 2.1 / 53.3 / 77.4 / 2.1 s on 4, 3.8 / 99.6 /
 * 146.8 / 2.0 s on 2 (until 08.12 { 0, 0.02, 0.60, 0.98, 1 } - S109's times on one core, stage 0 standing still) */
static const double k_tp_from[5] = { 0.0, 0.03, 0.45, 0.97, 1.0 };

static double tp_fraction(int stage, int done, int total)
{
    double f = (total > 0 && done > 0) ? (double)done / (double)total : 0.0;
    if (stage < 0) return 0.0;
    if (stage > 3) return 1.0;
    if (f > 1.0) f = 1.0;
    return k_tp_from[stage] + (k_tp_from[stage + 1] - k_tp_from[stage]) * f;
}

static int tp_px(int v) { return MulDiv(v, s_tpw.dpi > 0 ? s_tpw.dpi : 96, 96); }

static void tp_paint(HWND h, HDC dc)
{
    RECT r, a, b, bar, fill, tm;
    SIZE ts;
    wchar_t t[32], nm[MAX_PATH], rd[MAX_PATH + 40];
    const wchar_t *what;
    int stage, done, total;
    const unsigned s = (unsigned)((GetTickCount64() - s_tpw.t0) / 1000u);
    HBRUSH br = CreateSolidBrush(RGB(18, 18, 18));
    GetClientRect(h, &r);
    FillRect(dc, &r, br);
    DeleteObject(br);
    SetBkMode(dc, TRANSPARENT);
    swprintf(t, 32, L"%u:%02u", s / 60u, s % 60u);
    if (!s_tpw.bar) {                              /* as before 07.12 night: the line and the time under it */
        a = r;
        a.bottom = r.top + (r.bottom - r.top) * 11 / 20;
        b = r;
        b.top = a.bottom + (r.bottom - r.top) / 16;
        SelectObject(dc, s_tpw.big);
        SetTextColor(dc, RGB(236, 236, 236));
        DrawTextW(dc, k_tp_text, -1, &a, DT_CENTER | DT_BOTTOM | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, s_tpw.small);
        SetTextColor(dc, RGB(150, 150, 150));
        DrawTextW(dc, t, -1, &b, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        return;
    }
    EnterCriticalSection(&s_tpp.cs);
    stage = s_tpp.stage;
    done = s_tpp.done;
    total = s_tpp.total;
    memcpy(nm, s_tpp.name, sizeof nm);
    LeaveCriticalSection(&s_tpp.cs);
    nm[MAX_PATH - 1] = 0;
    what = nm[0] ? nm : stage <= 0 ? L"Checking the packs..." : stage >= 3 ? L"Writing the texture list..." : L"";
    if (stage <= 0 && nm[0]) {                     /* 08.12.2026 (S112): stage 0 - the disc read for the pack */
        swprintf(rd, MAX_PATH + 40, L"Reading the game disc for %ls...", nm);
        what = rd;
    }
    /* the line on top, the bar under it, under the bar the picture (left) and the time (right) */
    a.left = r.left + tp_px(22);
    a.right = r.right - tp_px(22);
    a.top = r.top + tp_px(12);
    a.bottom = r.top + tp_px(50);
    bar.left = a.left;
    bar.right = a.right;
    bar.top = r.top + tp_px(58);
    bar.bottom = bar.top + tp_px(8);
    b.left = a.left;
    b.right = a.right;
    b.top = bar.bottom + tp_px(9);
    b.bottom = r.bottom - tp_px(6);
    SelectObject(dc, s_tpw.big);
    SetTextColor(dc, RGB(236, 236, 236));
    DrawTextW(dc, k_tp_text, -1, &a, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    br = CreateSolidBrush(RGB(54, 54, 54));
    FillRect(dc, &bar, br);
    DeleteObject(br);
    fill = bar;
    fill.right = bar.left + (int)((double)(bar.right - bar.left) * tp_fraction(stage, done, total) + 0.5);
    if (fill.right > fill.left) {
        br = CreateSolidBrush(RGB(204, 204, 204));
        FillRect(dc, &fill, br);
        DeleteObject(br);
    }
    SelectObject(dc, s_tpw.small);
    SetTextColor(dc, RGB(150, 150, 150));
    ts.cx = 0;
    GetTextExtentPoint32W(dc, t, (int)wcslen(t), &ts);
    tm = b;
    tm.left = b.right - ts.cx;
    DrawTextW(dc, t, -1, &tm, DT_RIGHT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    b.right = tm.left - tp_px(16);
    if (what[0] && b.right > b.left)
        DrawTextW(dc, what, -1, &b, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_PATH_ELLIPSIS);
}

static LRESULT CALLBACK tp_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_CLOSE) return 0;                   /* only the end of the import closes it */
    if (m == WM_PAINT) {                           /* drawn off screen first: the bar moves without flicker */
        PAINTSTRUCT ps;
        RECT r;
        HDC dc = BeginPaint(h, &ps);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bm = NULL;
        GetClientRect(h, &r);
        if (mem) bm = CreateCompatibleBitmap(dc, r.right - r.left, r.bottom - r.top);
        if (bm) {
            HGDIOBJ was = SelectObject(mem, bm);
            tp_paint(h, mem);
            BitBlt(dc, 0, 0, r.right - r.left, r.bottom - r.top, mem, 0, 0, SRCCOPY);
            SelectObject(mem, was);
            DeleteObject(bm);
        } else tp_paint(h, dc);
        if (mem) DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static BOOL CALLBACK tp_second(HMONITOR mon, HDC dc, LPRECT rc, LPARAM out)
{
    MONITORINFO mi;
    (void)dc; (void)rc;
    mi.cbSize = sizeof mi;
    if (GetMonitorInfoW(mon, &mi) && !(mi.dwFlags & MONITORINFOF_PRIMARY)) { *(RECT *)out = mi.rcWork; return FALSE; }
    return TRUE;
}

/* the window "Importing texture packs..." with the time it has taken: in the middle of the main monitor, on top, never
 * taking the focus (the dev's tests - DC_WINDOW_DISPLAY=second - on the second one, as the game's window) */
static HWND tp_window(ULONGLONG t0)
{
    WNDCLASSW wc;
    RECT work;
    SIZE ts = { 0, 0 };
    HDC sdc = GetDC(NULL);
    const int dpi = sdc ? GetDeviceCaps(sdc, LOGPIXELSY) : 96;
    const wchar_t *face = L"Segoe UI";
    const char *e = getenv("DC_WINDOW_DISPLAY");
    int W, H;
    HWND h;
    s_tpw.t0 = t0;
    s_tpw.dpi = dpi;
    s_tpw.big = CreateFontW(-MulDiv(13, dpi, 72), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
    s_tpw.small = CreateFontW(-MulDiv(10, dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
    if (sdc) {
        HGDIOBJ was = SelectObject(sdc, s_tpw.big);
        GetTextExtentPoint32W(sdc, k_tp_text, (int)wcslen(k_tp_text), &ts);
        SelectObject(sdc, was);
        ReleaseDC(NULL, sdc);
    }
    W = ts.cx + MulDiv(96, dpi, 96);
    if (W < MulDiv(360, dpi, 96)) W = MulDiv(360, dpi, 96);
    H = MulDiv(92, dpi, 96);
    if (s_tpw.bar) {                               /* 07.12 night (2): room for the bar and the names of the pictures */
        if (W < MulDiv(520, dpi, 96)) W = MulDiv(520, dpi, 96);
        H = MulDiv(104, dpi, 96);
    }
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = tp_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));   /* IDC_ARROW */
    wc.lpszClassName = L"DCME_TexturePacks";
    RegisterClassW(&wc);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    if (e && !strcmp(e, "second")) EnumDisplayMonitors(NULL, NULL, tp_second, (LPARAM)&work);
    h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"Dino Crisis ME",
                        WS_POPUP | WS_BORDER, work.left + (work.right - work.left - W) / 2,
                        work.top + (work.bottom - work.top - H) / 2, W, H, NULL, NULL, wc.hInstance, NULL);
    if (h) { ShowWindow(h, SW_SHOWNOACTIVATE); UpdateWindow(h); }
    return h;
}

/* a folder of the player and the name it has in the log */
typedef struct { char from[MAX_PATH * 6]; size_t n; const char *as; } TpPath;

static void tp_path(TpPath *p, int *np, const wchar_t *w, const char *as)
{
    TpPath *t = &p[*np];
    if (!w || !*w || WideCharToMultiByte(CP_UTF8, 0, w, -1, t->from, (int)sizeof t->from, NULL, NULL) <= 1) return;
    t->n = strlen(t->from);
    while (t->n > 3 && (t->from[t->n - 1] == '\\' || t->from[t->n - 1] == '/')) t->from[--t->n] = 0;
    t->as = as;
    (*np)++;
}

/* a line of the CLI into the log, its folders as names (the longest first: <mods> before <game>, <game> before <home>) */
static void tp_put(const char *line, const TpPath *p, int np)
{
    char out[2048];
    size_t o = 0;
    const char *s = line;
    while (*s && o + 1 < sizeof out) {
        int i;
        for (i = 0; i < np; i++)
            if (!_strnicmp(s, p[i].from, p[i].n)) break;
        if (i < np) {
            const size_t k = strlen(p[i].as);
            if (o + k + 1 >= sizeof out) break;
            memcpy(out + o, p[i].as, k);
            o += k;
            s += p[i].n;
        } else out[o++] = *s++;
    }
    out[o] = 0;
    if (o) fprintf(stderr, "texpacks: %s\n", out);
}

/* the import built into the game (runtime\texpacks, the studio's module): its C entries - dcme_texpacks (once a run, on a
 * worker thread; each line of its report, UTF-8, English, through the callback, the last one "texture packs: ..."; 0 - done
 * or nothing new, 1 - a pack not taken (an archive too) or an error; nothing is thrown out of it, on return it keeps no
 * thread) and dcme_texpacks2 (07.12 night (2): the same with its progress for the window - stage 0 the image and the packs
 * looked at, 1 the pictures placed, 2 the textures written, 3 the lists; one call at a time, from any of its threads); since
 * 08.12.2026 (S111) also the names of its folder in mods, DCME_TEXPACKS_DIR and DCME_TEXPACKS_OLD_DIR (the name before). */
#include "../texpacks/src/dcme_texpacks.h"

/* 28.12.2026: the folders of pictures for the import (dcme_texpacks4), UTF-8, a line each: of Third-Party Texture Packs - all but the mods in it; of mods itself - every folder of pictures that is no mod (it stays where it is).
 * A pack of DuckStation unpacked as it is (textures\SLUS-00922\...) falls into the folder textures of the game's own layout: its folders there are looked at too. Pictures with no folder are put into one, Third-Party Texture Packs\Pictures */
typedef struct { char *t; size_t n, cap; } TpList;
static void tpl_add(TpList *l, const WCHAR *p)
{
    char u[VP * 3];
    const int k = WideCharToMultiByte(CP_UTF8, 0, p, -1, u, sizeof u - 1, NULL, NULL);
    if (k <= 1) return;
    u[k - 1] = '\n';
    if (l->n + (size_t)k + 1 > l->cap) { const size_t nc = l->cap * 2 + (size_t)k + 4096; char *q = (char *)realloc(l->t, nc); if (!q) return; l->t = q; l->cap = nc; }
    memcpy(l->t + l->n, u, (size_t)k); l->n += (size_t)k; l->t[l->n] = 0;
}
static void tpl_find(TpList *l, const WCHAR *dir, int depth, int packs)
{
    WCHAR p[VP];
    WIN32_FIND_DATAW fd;
    _snwprintf(p, VP, L"%ls\\*", dir); p[VP - 1] = 0;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const WCHAR *nm = fd.cFileName;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || vskip_name(nm) || (!depth && (vtp_dir(nm) || !_wcsicmp(nm, L"modes")))) continue;
        _snwprintf(p, VP, L"%ls\\%ls", dir, nm); p[VP - 1] = 0;
        if (!depth && vcat_dir(nm)) {              /* the game's own folder: a stranger's folders in its textures */
            if (_wcsicmp(nm, L"textures")) continue;
            WCHAR s[VP];
            WIN32_FIND_DATAW f2;
            _snwprintf(s, VP, L"%ls\\*", p); s[VP - 1] = 0;
            HANDLE h2 = FindFirstFileW(s, &f2);
            if (h2 == INVALID_HANDLE_VALUE) continue;
            do {
                if (!(f2.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || vskip_name(f2.cFileName)) continue;
                _snwprintf(s, VP, L"%ls\\%ls", p, f2.cFileName); s[VP - 1] = 0;
                VLook k;
                memset(&k, 0, sizeof k);
                vlook_walk(s, 0, L"textures", &k);
                if (k.pics && !k.named && !k.data) tpl_add(l, s);
            } while (FindNextFileW(h2, &f2));
            FindClose(h2);
            continue;
        }
        if (vroot_here(p) == 2) continue;
        const VLook k = vlook(p);
        if (vlook_pics(&k, packs)) tpl_add(l, p);
        else if (k.pics && !vroot_here(p) && depth < 6) tpl_find(l, p, depth + 1, packs);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static void tpl_sweep(const WCHAR *from, const WCHAR *tp)          /* pictures with no folder */
{
    WCHAR p[VP], to[VP];
    WIN32_FIND_DATAW fd;
    int n = 0;
    _snwprintf(p, VP, L"%ls\\*", from); p[VP - 1] = 0;
    HANDLE h = FindFirstFileW(p, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.' || !vext_in(fd.cFileName, k_vx_pic) || !_wcsicmp(fd.cFileName, L"preview.png")) continue;
        if (!n) { CreateDirectoryW(tp, NULL); _snwprintf(to, VP, L"%ls\\Pictures", tp); to[VP - 1] = 0; CreateDirectoryW(to, NULL); }
        _snwprintf(p, VP, L"%ls\\%ls", from, fd.cFileName); p[VP - 1] = 0;
        _snwprintf(to, VP, L"%ls\\Pictures\\%ls", tp, fd.cFileName); to[VP - 1] = 0;
        if (MoveFileExW(p, to, 0)) n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (n) fprintf(stderr, "texpacks: %d picture(s) with no folder put into " DCME_TEXPACKS_DIR "\\Pictures\n", n);
}

typedef struct {
    char *folders;                                 /* 28.12.2026: the packs of pictures (tpl_find), NULL - the import looks for them itself */
    char img[MAX_PATH * 6], mods[MAX_PATH * 6];    /* UTF-8 */
    const TpPath *p;
    int np, rc;
    char *files;                                   /* 16.12.2026: the game's list of its disc's files (dcme_texpacks3), NULL - none */
} TpJob;

/* a line of the import into the log, on its thread (fprintf locks the stream) */
static void tp_line(const char *utf8, void *ud)
{
    const TpJob *j = (const TpJob *)ud;
    if (utf8) tp_put(utf8, j->p, j->np);
}

static DWORD WINAPI tp_thread(LPVOID ud)
{
    TpJob *j = (TpJob *)ud;
    /* 16.12.2026: dcme_texpacks3 - with the game's own list of its disc (files NULL: as dcme_texpacks2) */
    j->rc = dcme_texpacks4(j->img, j->mods, j->files, j->folders, tp_line, s_tpw.bar ? tp_progress : NULL, j);      /* 28.12.2026: with the folders */
    return 0;
}

static void texpacks_run(void)
{
    static int done;
    static TpPath paths[6];
    static TpJob job;
    wchar_t mods[MAX_PATH * 2], img[MAX_PATH * 2], game[MAX_PATH * 2], tmp[MAX_PATH * 2], dir[MAX_PATH * 2];
    char m[MAX_PATH];
    int np = 0, i, j;
    size_t k;
    DWORD a;
    HANDLE th;
    ULONGLONG t0;
    HWND win = NULL;
    unsigned shown = ~0u;
    LONG seen = -1;
    wchar_t *sl;

    if (done) return;                              /* once a run (cdrom_init is called once - a guard all the same) */
    done = 1;
    if (!env_on("DC_TEXPACKS", 1)) { fprintf(stderr, "texpacks: off (DC_TEXPACKS=0)\n"); return; }
    if (!s_image[0]) return;
    a = GetModuleFileNameW(NULL, game, MAX_PATH * 2);
    sl = (a && a < MAX_PATH * 2) ? wcsrchr(game, L'\\') : NULL;
    if (!sl) { fprintf(stderr, "texpacks: the game's folder is unknown - HD texture packs are not imported\n"); return; }
    *sl = 0;                                       /* the game's folder, no '\' at the end */
    mods_src(m, sizeof m);
    k = strlen(m);
    while (k && (m[k - 1] == '\\' || m[k - 1] == '/')) m[--k] = 0;
    MultiByteToWideChar(CP_ACP, 0, m, -1, mods, MAX_PATH * 2);
    MultiByteToWideChar(CP_ACP, 0, s_image, -1, img, MAX_PATH * 2);
    /* 08.12.2026 (S111): the folder Third-Party Texture Packs, or an old Texture Packs alone - the import moves it into the
     * new one (the names - dcme_texpacks.h) */
    swprintf(dir, MAX_PATH * 2, L"%ls\\%hs", mods, DCME_TEXPACKS_DIR);
    a = GetFileAttributesW(dir);
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
        swprintf(dir, MAX_PATH * 2, L"%ls\\%hs", mods, DCME_TEXPACKS_OLD_DIR);
        a = GetFileAttributesW(dir);
    }
    if (any_on()) {                                /* 28.12.2026 */
        TpList l;
        WCHAR tpd[VP];
        memset(&l, 0, sizeof l);
        _snwprintf(tpd, VP, L"%ls\\%hs", mods, a != INVALID_FILE_ATTRIBUTES && wcsstr(dir, L"\\Third-Party ") == NULL ? DCME_TEXPACKS_OLD_DIR : DCME_TEXPACKS_DIR); tpd[VP - 1] = 0;
        tpl_sweep(tpd, tpd);
        tpl_sweep(mods, tpd);
        tpl_find(&l, tpd, 0, 1);
        tpl_find(&l, mods, 0, 0);
        if (!l.t) l.t = _strdup("");
        if (l.n && (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY))) { CreateDirectoryW(tpd, NULL); a = GetFileAttributesW(tpd); }
        job.folders = l.t;
    }
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
        fprintf(stderr, "texpacks: no folder " DCME_TEXPACKS_DIR " in mods - nothing to import\n");
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, img, -1, job.img, (int)sizeof job.img, NULL, NULL) <= 1 ||
        WideCharToMultiByte(CP_UTF8, 0, mods, -1, job.mods, (int)sizeof job.mods, NULL, NULL) <= 1) {
        fprintf(stderr, "texpacks: no name for the image or the mods folder - HD texture packs are not imported\n");
        return;
    }
    tp_path(paths, &np, img, "<image>");
    swprintf(dir, MAX_PATH * 2, L"%ls", img);
    if ((sl = wcsrchr(dir, L'\\')) != NULL) { *sl = 0; tp_path(paths, &np, dir, "<image folder>"); }
    tp_path(paths, &np, mods, "<mods>");
    tp_path(paths, &np, game, "<game>");
    a = GetTempPathW(MAX_PATH * 2, tmp);
    if (a && a < MAX_PATH * 2) tp_path(paths, &np, tmp, "<temp>");
    tp_path(paths, &np, _wgetenv(L"USERPROFILE"), "<home>");
    for (i = 0; i < np; i++)
        for (j = i + 1; j < np; j++)
            if (paths[j].n > paths[i].n) { TpPath t = paths[i]; paths[i] = paths[j]; paths[j] = t; }

    job.p = paths;
    job.np = np;
    job.rc = 1;
    /* ⭐ 16.12.2026 (the player: «Надо сделать так, чтобы сторонние моды... поддерживались всеми версиями дисков... при установке
     * уже указываем образ... и он уже распознан... в игре на самом деле все текстуры одинаковые»): the import read the disc
     * by itself - the files from the ISO9660 directory, and Dino Crisis only with the boot exe SLUS_009.22. Every PAL disc, the
     * Japanese ones and Enterity were "not Dino Crisis", a translation that hides its directory (PT-BR) had no rooms, and the
     * pack was left at once with no window, at every start. Now it gets the files the game itself reads (s_f: from the
     * directory, or the version's list setup put into the program), "path<TAB>first sector<TAB>bytes", and takes the disc as
     * the game's. DC_TEXPACKS_GAME_DISC=0 - as before (the import's own reading). */
    job.files = NULL;
    if (env_on("DC_TEXPACKS_GAME_DISC", 1) && s_n > 0) {
        const size_t cap = (size_t)s_n * 80u + 1u;
        size_t at = 0;
        char *fl = (char *)malloc(cap);
        if (fl) {
            fl[0] = 0;
            for (i = 0; i < s_n; i++) {
                const int w = snprintf(fl + at, cap - at, "%s%s\t%u\t%u\n", s_f[i].dir, s_f[i].name, (unsigned)s_f[i].lba,
                                       (unsigned)s_f[i].size);
                if (w < 0 || (size_t)w >= cap - at) break;
                at += (size_t)w;
            }
            job.files = fl;
        }
    }
    s_tpw.bar = env_on("DC_TEXPACKS_BAR", 1);      /* 07.12 night (2): the bar and the picture in the window */
    InitializeCriticalSection(&s_tpp.cs);
    s_tpp.stage = s_tpp.done = s_tpp.total = 0;
    s_tpp.name[0] = 0;
    s_tpp.seq = 0;
    t0 = GetTickCount64();
    th = CreateThread(NULL, 0, tp_thread, &job, 0, NULL);
    if (!th) {
        fprintf(stderr, "texpacks: no thread for the import (error %lu) - HD texture packs are not imported\n", GetLastError());
        DeleteCriticalSection(&s_tpp.cs);
        free(job.files); job.files = NULL;
        return;
    }
    for (;;) {
        MSG msg;
        const DWORD w = MsgWaitForMultipleObjects(1, &th, FALSE, 40, QS_ALLINPUT);
        if (w == WAIT_OBJECT_0) break;
        if (w == WAIT_FAILED) { WaitForSingleObject(th, INFINITE); break; }
        if (!win && GetTickCount64() - t0 >= 500) win = tp_window(t0);
        if (win) {
            const unsigned s = (unsigned)((GetTickCount64() - t0) / 1000u);
            const LONG q = s_tpp.seq;
            if (s != shown || q != seen) { shown = s; seen = q; InvalidateRect(win, NULL, FALSE); }
        }
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    CloseHandle(th);
    free(job.files); job.files = NULL;                /* 16.12.2026: the game's list - the thread is gone */
    if (win) DestroyWindow(win);
    if (s_tpw.big) DeleteObject(s_tpw.big);
    if (s_tpw.small) DeleteObject(s_tpw.small);
    s_tpw.big = s_tpw.small = NULL;
    DeleteCriticalSection(&s_tpp.cs);              /* the thread is gone, the window too: no more calls */
    fprintf(stderr, "texpacks: the import returned %d after %.2f s%s\n", job.rc, (double)(GetTickCount64() - t0) / 1000.0,
            win ? ", the window was shown" : "");
}
#else
static void texpacks_run(void) {}
#endif

void dc_mods_init(void *iso_handle)
{
    s_iso = iso_handle;
    for (int i = 0; i < s_n; i++) if (s_f[i].fp) fclose(s_f[i].fp);
    s_n = 0; s_active = 0;
    if (!s_iso) return;
    uint8_t pvd[2048];
    if (!iso_read_sector(s_iso, 16, pvd, 2048) || memcmp(pvd + 1, "CD001", 5) != 0) {
        fprintf(stderr, "mods: no ISO9660 volume on the disc image\n");
        return;
    }
    walk(le32(pvd + 156 + 2), le32(pvd + 156 + 10), "/", 0);
#ifdef DCME_RELEASE
    if (s_n == 0) {
        /* ME 1.08 room edits: a disc whose ISO9660 directory does not list the game's files (a fan translation that
         * hides them; the game itself reads them by its own table of sectors) - the list of this game version, which
         * setup put into the program (disc_files.tsv of the version's folder: path, first sector, bytes). Without it no
         * file of such a disc could be replaced: neither by a mod in the mods folder nor by the rooms with the mod's
         * own edits. */
        size_t ln = 0;
        const unsigned char *lt = dc_pak_find("disc_files.tsv", &ln);
        size_t i = 0;
        while (lt && i < ln) {
            char row[200];
            size_t k = 0;
            while (i < ln && lt[i] != '\n') { if (k + 1 < sizeof row && lt[i] != '\r') row[k++] = (char)lt[i]; i++; }
            row[k] = 0;
            if (i < ln) i++;
            char path[100];
            unsigned long lba = 0, size = 0;
            if (row[0] == '#' || sscanf(row, "%99[^\t]\t%lu\t%lu", path, &lba, &size) != 3) continue;
            char *sl = strrchr(path, '/');
            if (!sl || !sl[1] || lba == 0 || size == 0) continue;
            char dir[104];
            const size_t dn = (size_t)(sl - path) + 1u;          /* the folder with its last '/' */
            dir[0] = '/';
            memcpy(dir + 1, path, dn);
            dir[1 + dn] = 0;
            add_file(dir, sl + 1, (uint32_t)lba, (uint32_t)size);
        }
        if (s_n)
            fprintf(stderr, "mods: game files - the disc's directory lists none of them, %d taken from the list of this "
                            "game version\n", s_n);
    }
#endif
    qsort(s_f, (size_t)s_n, sizeof *s_f, cmp_lba);
    if (!env_on("DC_MODS", 1)) {
        fprintf(stderr, "mods: game files %d, replacing is off (DC_MODS=0)\n", s_n);
        return;
    }
    char base[MAX_PATH];
    texpacks_run();                               /* new HD texture packs (Third-Party Texture Packs) - before the view */
    view_prepare();                               /* 10.10: пакеты модов - вид data\mods_view */
    mapcol_load();                                /* 22.12.2026: map screen colors (textures\ui\map\colors.txt) */
    mods_base(base, sizeof base);
    for (int i = 0; i < s_n; i++) s_active += mod_open(&s_f[i], base);
    report_strangers(base);
#ifdef DCME_RELEASE
    {   /* ME 1.08 room edits: how many of them are the mod's own, for the release log */
        int nbi = 0;
        for (int i = 0; i < s_n; i++) if (s_f[i].mem) nbi++;
        fprintf(stderr, "mods: game files %d, replaced by mods %d (%d of them - rooms with the mod's own edits, from the program)\n",
                s_n, s_active, nbi);
    }
#else
    fprintf(stderr, "mods: game files %d, replaced by mods %d\n", s_n, s_active);
#endif   /* 23.10.2026: no folder - the log must not carry the player's paths */
    audio_movie_load(base);
    { extern void dc_meshrep_boot(const char *mods); dc_meshrep_boot(base); }   /* 05.10 ночь (2): меши из glTF (dc_meshrep.cpp) */
    { char src[MAX_PATH]; mods_src(src, sizeof src); live_start(src); }      /* 10.10: сторож - на настоящей папке mods */
}

/* ======================================================================================================================
 * ДАННЫЕ ПРОГРАММЫ ИГРЫ (05.10.2026): mods\other\SLUS_009.22 — копия EXE с правленными таблицами (сцены дверей, предметы,
 * тексты EXE), её собирает «Сконвертировать всё» приложения. Код игры перекомпилирован, поэтому файл целиком не нужен:
 * при загрузке EXE в RAM (bios_hle.c) берутся байты, которыми мод отличается от EXE игрока, и пишутся поверх; те же байты
 * пишутся снова после быстрой загрузки (savestate.c) — сейв мог быть сделан без мода. DC_MODS=0 — без правок.
 * 06.10.2026 (подхват на лету): тело EXE с диска хранится; правки собираются от него заново (мод, затем записи таблицы
 * файлов больших комнат — прежде мод возвращал их назад), в RAM пишутся только байты, которые поменялись; для быстрой
 * загрузки — каждый байт, тронутый модами за сеанс, с его нынешним значением (сейв мог быть сделан до правки).
 * ====================================================================================================================== */
typedef struct { uint32_t addr, n; uint8_t *b; } ExeRun;
static ExeRun *s_exe;
static int     s_nexe, s_capexe;
static uint8_t *s_exe_orig, *s_exe_cur, *s_exe_touch;   /* тело EXE: с диска, как сейчас в RAM, байты, тронутые модами */
static uint32_t s_exe_taddr, s_exe_size;

/* 06.10.2026: a room read from virtual sectors - its entry in the game's file table ({u32 lba, u32 size, u32 ...} in the
 * EXE data) is pointed there with the new size */
static void big_table_patch(uint8_t *body)
{
    for (int i = 0; i < s_n; i++) {
        DiscFile *f = &s_f[i];
#ifdef DCME_RELEASE
        if (!f->vnsec || (!f->fp && !f->mem)) continue;   /* ME 1.08 room edits: a room built into the program is a mod too */
#else
        if (!f->vnsec || !f->fp) continue;
#endif
        int hits = 0;
        uint32_t at = 0;
        for (uint32_t k = 0; k + 8 <= s_exe_size; k += 4)
            if (le32(body + k) == f->lba) {
                const uint32_t sz = le32(body + k + 4);
                if (sz + 2048u > f->nsec * 2048u && sz <= f->nsec * 2048u) { hits++; at = k; }
            }
        if (hits != 1) {
            fprintf(stderr, "mods: rooms\\%s - its entry in the game's file table not found (%d), the bigger file is not read\n", f->name, hits);
            continue;
        }
        uint8_t nb[8];
        nb[0] = (uint8_t)f->vlba; nb[1] = (uint8_t)(f->vlba >> 8); nb[2] = (uint8_t)(f->vlba >> 16); nb[3] = (uint8_t)(f->vlba >> 24);
        nb[4] = (uint8_t)f->msize; nb[5] = (uint8_t)(f->msize >> 8); nb[6] = (uint8_t)(f->msize >> 16); nb[7] = (uint8_t)(f->msize >> 24);
        memcpy(body + at, nb, 8);
        fprintf(stderr, "mods: rooms\\%s - the game's file table entry at %08X points to sector %u, %u bytes\n", f->name,
                (unsigned)(s_exe_taddr + at), f->vlba, f->msize);
    }
}

/* mods\other\SLUS_009.22 поверх тела: байты, которыми мод отличается от EXE с диска */
static int slus_apply_fp(uint8_t *body, FILE *fp);
static int slus_apply(uint8_t *body)
{
    if (s_view_on && s_nvexe > 0) {               /* 10.10: пакеты - правки каждого слоя по порядку (позже - главнее) */
        int ch = 0;
        for (int k = 0; k < s_nvexe; k++) {
            FILE *fk = _wfopen(s_vexe[k], L"rb");
            if (fk) ch += slus_apply_fp(body, fk);
        }
        return ch;
    }
    char base[MAX_PATH], p[MAX_PATH + 64];
    mods_base(base, sizeof base);
    snprintf(p, sizeof p, "%sother\\SLUS_009.22", base);
    FILE *fp = dc_fopen(p, "rb");
    if (!fp) return 0;
    return slus_apply_fp(body, fp);
}
static int slus_apply_fp(uint8_t *body, FILE *fp)
{
    fseek(fp, 0, SEEK_END);
    long n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *m = (n > 0x800) ? (uint8_t *)malloc((size_t)n) : NULL;
    size_t got = m ? fread(m, 1, (size_t)n, fp) : 0;
    fclose(fp);
    if (!m || got != (size_t)n || memcmp(m, "PS-X EXE", 8) != 0 || le32(m + 0x18) != s_exe_taddr || (uint32_t)n - 0x800u != s_exe_size) {
        fprintf(stderr, "mods: other\\SLUS_009.22 is not this game's program (another size or address) - ignored\n");
        free(m);
        return 0;
    }
    int changed = 0;
    for (uint32_t i = 0; i < s_exe_size; i++)
        if (m[0x800 + i] != s_exe_orig[i]) { body[i] = m[0x800 + i]; changed++; }
    free(m);
    return changed;
}

/* тело с модами (от тела с диска): мод, затем записи больших комнат; куски для быстрой загрузки — все тронутые байты */
static int exe_build(uint8_t *body)
{
    memcpy(body, s_exe_orig, s_exe_size);
    const int changed = slus_apply(body);
    big_table_patch(body);
    for (uint32_t i = 0; i < s_exe_size; i++) if (body[i] != s_exe_orig[i]) s_exe_touch[i] = 1;
    for (int i = 0; i < s_nexe; i++) free(s_exe[i].b);
    s_nexe = 0;
    for (uint32_t i = 0; i < s_exe_size; ) {
        if (!s_exe_touch[i]) { i++; continue; }
        uint32_t j = i;
        while (j < s_exe_size && s_exe_touch[j]) j++;
        if (s_nexe == s_capexe) {
            const int nc = s_capexe ? s_capexe * 2 : 64;
            ExeRun *nr = (ExeRun *)realloc(s_exe, (size_t)nc * sizeof *nr);
            if (!nr) break;
            s_exe = nr; s_capexe = nc;
        }
        ExeRun *r = &s_exe[s_nexe++];
        r->addr = s_exe_taddr + i; r->n = j - i;
        r->b = (uint8_t *)malloc(r->n);
        if (r->b) memcpy(r->b, body + i, r->n);
        i = j;
    }
    return changed;
}

int dc_mods_exe_patch(uint32_t t_addr, uint8_t *body, uint32_t size)
{
    for (int i = 0; i < s_nexe; i++) free(s_exe[i].b);
    s_nexe = 0;
    free(s_exe_orig); free(s_exe_cur); free(s_exe_touch);
    s_exe_orig = s_exe_cur = s_exe_touch = NULL;
    if (!env_on("DC_MODS", 1) || !body || !size) return 0;
    s_exe_orig = (uint8_t *)malloc(size);
    s_exe_cur = (uint8_t *)malloc(size);
    s_exe_touch = (uint8_t *)calloc(size, 1);
    if (!s_exe_orig || !s_exe_cur || !s_exe_touch) {
        free(s_exe_orig); free(s_exe_cur); free(s_exe_touch);
        s_exe_orig = s_exe_cur = s_exe_touch = NULL;
        return 0;
    }
    memcpy(s_exe_orig, body, size);
    s_exe_taddr = t_addr; s_exe_size = size;
    const int changed = exe_build(s_exe_cur);
    memcpy(body, s_exe_cur, size);
    if (changed) fprintf(stderr, "mods: other\\SLUS_009.22 - %d bytes of the game's data replaced (%d places)\n", changed, s_nexe);
    return changed;
}

/* 06.10.2026: подхват на лету — тело собрано заново, в RAM — только поменявшиеся байты */
static void exe_reapply(void)
{
    if (!s_exe_orig) return;                     /* EXE ещё не загружен: при загрузке возьмётся всё */
    uint8_t *nb = (uint8_t *)malloc(s_exe_size);
    if (!nb) return;
    exe_build(nb);
    uint8_t *ram = memory_get_ram_ptr();
    int n = 0;
    for (uint32_t i = 0; i < s_exe_size; i++)
        if (nb[i] != s_exe_cur[i]) { if (ram) ram[(s_exe_taddr + i) & 0x1FFFFFu] = nb[i]; n++; }
    free(s_exe_cur);
    s_exe_cur = nb;
    if (n) fprintf(stderr, "mods: the game's program data - %d bytes changed in memory\n", n);
}

int dc_mods_exe_run(int i, uint32_t *addr, const uint8_t **b, uint32_t *n)
{
    if (i < 0 || i >= s_nexe || !s_exe[i].b) return 0;
    *addr = s_exe[i].addr; *b = s_exe[i].b; *n = s_exe[i].n;
    return 1;
}

/* ======================================================================================================================
 * ЗВУКИ WAV (05.10.2026, игрок: «доделай всё»; решение 04.10: «звуки WAV (эффекты, речь, музыка)» подменяются на нашей
 * стороне, игра о них не знает). Раскладка — та же, что выгружает приложение Dino Crisis ME Studio в source:
 *   sound\se\{room,door,weapon,common}\<ФАЙЛ>\NNN.wav (bankK_NNN.wav)   эффекты из звуковых банков <ФАЙЛ>.DAT
 *   sound\bgm\<ФАЙЛ>\instruments\NNN.wav                                  инструменты музыки
 *   sound\voice\STAGE0N\chNN.wav, sound\se\STAGE00\chNN.wav               каналы XA (речь, шумы)
 * Эффект и инструмент узнаются по СОДЕРЖИМОМУ: на старте банки файла читаются с диска (или из его мода) тем же разбором,
 * что в приложении (уникальные адреса тонов по возрастанию), и для каждого сэмпла с WAV берётся хеш ADPCM от начала до
 * блока конца; на KEYON голоса (spu.c) хеш данных в SPU RAM с его адреса сравнивается — совпал, голос играет WAV: высота —
 * от регистра pitch голоса (как играл бы сэмпл игры на своей «родной» частоте), огибающая — его ADSR. Петля — из чанка
 * smpl WAV, иначе с начала, если петлял сэмпл игры. Канал XA узнаётся по сектору: номер сектора канала в файле → место
 * в WAV (выгрузка кладёт сектора канала подряд). DC_MODS_AUDIO=0 — выключить.
 * ====================================================================================================================== */
extern int iso_read_raw_sector(void *handle, uint32_t lba, uint8_t *buffer, int size);
static DiscFile *find(uint32_t lba);

typedef struct {
    uint64_t hash; uint32_t nbytes;          /* ADPCM сэмпла игры: от начала до блока с флагом конца включительно */
    int16_t *pcm; uint32_t n;                /* WAV, моно */
    int rate, orig_rate;                     /* частота WAV и «родная» частота сэмпла (как в выгрузке) */
    int32_t loop;                            /* начало петли в WAV, −1 — без */
    uint64_t pkey, stamp; int32_t wloop;     /* 06.10.2026: путь и отметка WAV, петля из smpl — для подхвата на лету */
} DcSnd;
static DcSnd *s_snd;
static int    s_nsnd, s_capsnd;

typedef struct {
    uint32_t flba, fnsec;                    /* файл XA на диске */
    uint8_t  chan;
    uint32_t *lba; int nlba;                 /* сектора канала по порядку */
    int16_t  *pcm; uint32_t frames; int rate;  /* WAV: стерео (L,R), частота XA канала */
    uint64_t pkey, stamp;                    /* 06.10.2026: путь и отметка WAV / MP4 */
} DcXa;
static DcXa *s_xa;
static int   s_nxa;

typedef struct { uint64_t key; int16_t *pcm; uint32_t frames; int32_t loop_start, loop_end; uint64_t pkey, stamp; } DcSong;   /* мелодии (ниже) */
static DcSong *s_song;
static int     s_nsong;
static int song_scan_file(DiscFile *f, const char *dir);

static uint64_t fnv64(const uint8_t *p, size_t n, uint64_t h)
{
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
    return h;
}

/* 06.10.2026 (подхват на лету): звуки, декодированные до перечитывания; WAV / MP4 с той же отметкой (размер и время) забирает
 * свой звук назад — ничего не декодируется дважды; остальное освобождается, а то, что ещё играет голос или мелодия
 * (spu.c), — при следующем перечитывании */
typedef struct { uint64_t key, stamp; int16_t *pcm; uint32_t frames; int rate; int32_t loop; uint8_t taken; } KeepPcm;
static KeepPcm  *s_keep;
static int       s_nkeep, s_capkeep;
static int16_t **s_grave;
static int       s_ngrave, s_capgrave;
extern int  spu_mods_pcm_busy(const int16_t *p);
extern void spu_mods_changed(void);

static uint64_t path_key(const char *p) { return fnv64((const uint8_t *)p, strlen(p), 0xCBF29CE484222325ull); }

static void keep_put(uint64_t key, uint64_t stamp, int16_t *pcm, uint32_t frames, int rate, int32_t loop)
{
    if (!pcm) return;
    if (s_nkeep == s_capkeep) {
        const int nc = s_capkeep ? s_capkeep * 2 : 64;
        KeepPcm *nk = (KeepPcm *)realloc(s_keep, (size_t)nc * sizeof *nk);
        if (!nk) { if (spu_mods_pcm_busy(pcm)) return; free(pcm); return; }
        s_keep = nk; s_capkeep = nc;
    }
    KeepPcm *k = &s_keep[s_nkeep++];
    k->key = key; k->stamp = stamp; k->pcm = pcm; k->frames = frames; k->rate = rate; k->loop = loop; k->taken = 0;
}

static int16_t *keep_take(uint64_t key, uint64_t stamp, uint32_t *frames, int *rate, int32_t *loop)
{
    if (!stamp) return NULL;
    for (int i = 0; i < s_nkeep; i++) {
        KeepPcm *k = &s_keep[i];
        if (k->taken || k->key != key || k->stamp != stamp) continue;
        k->taken = 1;
        *frames = k->frames; *rate = k->rate; *loop = k->loop;
        return k->pcm;
    }
    return NULL;
}

static void keep_retire(void)
{
    int kept = 0, freed = 0, busy = 0;
    for (int i = 0; i < s_nkeep; i++) {
        KeepPcm *k = &s_keep[i];
        if (k->taken) kept++;
        if (k->taken || !k->pcm) continue;
        if (!spu_mods_pcm_busy(k->pcm)) { free(k->pcm); freed++; continue; }
        busy++;
        if (s_ngrave == s_capgrave) {
            const int nc = s_capgrave ? s_capgrave * 2 : 16;
            int16_t **ng = (int16_t **)realloc(s_grave, (size_t)nc * sizeof *ng);
            if (!ng) continue;                   /* не освободить — лучше, чем освободить играющее */
            s_grave = ng; s_capgrave = nc;
        }
        s_grave[s_ngrave++] = k->pcm;
    }
    if (s_nkeep) fprintf(stderr, "mods: sounds picked up - %d kept, %d freed, %d still playing (freed later)\n", kept, freed, busy);
    s_nkeep = 0;
    int n = 0;
    for (int i = 0; i < s_ngrave; i++) {
        if (spu_mods_pcm_busy(s_grave[i])) s_grave[n++] = s_grave[i];
        else free(s_grave[i]);
    }
    s_ngrave = n;
}

static uint16_t le16m(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

/* WAV → int16 с чередованием каналов; 8/16/24 бит PCM и 32 бит float; петля из smpl */
static int wav_load(const char *path, int16_t **out, uint32_t *frames, int *ch, int *rate, int32_t *loop)
{
    FILE *fp = dc_fopen(path, "rb");
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END);
    long n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (n < 44 || n > (256l << 20)) { fclose(fp); return 0; }
    uint8_t *b = (uint8_t *)malloc((size_t)n);
    if (!b) { fclose(fp); return 0; }
    size_t got = fread(b, 1, (size_t)n, fp);
    fclose(fp);
    int ok = 0, fmt = 0, nch = 0, bits = 0, sr = 0;
    const uint8_t *data = NULL;
    uint32_t dlen = 0;
    *loop = -1;
    if (got == (size_t)n && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4)) {
        size_t o = 12;
        while (o + 8 <= (size_t)n) {
            uint32_t cl = le32(b + o + 4);
            const uint8_t *c = b + o + 8;
            if (o + 8 + cl > (size_t)n) cl = (uint32_t)((size_t)n - o - 8);
            if (!memcmp(b + o, "fmt ", 4) && cl >= 16) {
                fmt = le16m(c); nch = le16m(c + 2); sr = (int)le32(c + 4); bits = le16m(c + 14);
                if (fmt == 0xFFFE && cl >= 26) fmt = le16m(c + 24);   /* WAVE_FORMAT_EXTENSIBLE: подформат */
            } else if (!memcmp(b + o, "data", 4)) {
                data = c; dlen = cl;
            } else if (!memcmp(b + o, "smpl", 4) && cl >= 36 + 24 && le32(c + 28) > 0) {
                *loop = (int32_t)le32(c + 36 + 8);
            }
            o += 8 + cl + (cl & 1);
        }
        if (data && nch >= 1 && nch <= 8 && sr > 0 && ((fmt == 1 && (bits == 8 || bits == 16 || bits == 24)) || (fmt == 3 && bits == 32))) {
            const uint32_t bps = (uint32_t)bits / 8u, fr = dlen / (bps * (uint32_t)nch);
            int16_t *o16 = (int16_t *)malloc((size_t)fr * (size_t)nch * 2 + 2);
            if (o16) {
                for (uint32_t i = 0; i < fr * (uint32_t)nch; i++) {
                    const uint8_t *q = data + (size_t)i * bps;
                    int v;
                    if (fmt == 3) { float f; memcpy(&f, q, 4); f = f < -1 ? -1 : f > 1 ? 1 : f; v = (int)(f * 32767.0f); }
                    else if (bits == 8) v = ((int)q[0] - 128) << 8;
                    else if (bits == 16) v = (int16_t)le16m(q);
                    else v = (int)((int32_t)((uint32_t)q[0] << 8 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 24) >> 16);
                    o16[i] = (int16_t)v;
                }
                *out = o16; *frames = fr; *ch = nch; *rate = sr;
                ok = 1;
            }
        }
    }
    free(b);
    return ok;
}

/* каналы и частота: в ch_out каналов на частоте to (линейно) */
static int16_t *pcm_convert(const int16_t *in, uint32_t frames, int ch, int from, int ch_out, int to, uint32_t *out_frames)
{
    if (ch == ch_out && from == to) {            /* 06.10.2026: менять нечего — копия (песня 44.1 кГц стерео) */
        int16_t *o = (int16_t *)malloc((size_t)frames * (size_t)ch * 2 + 4);
        if (!o) return NULL;
        memcpy(o, in, (size_t)frames * (size_t)ch * 2);
        *out_frames = frames;
        return o;
    }
    uint32_t on = (uint32_t)((double)frames * to / from);
    int16_t *o = (int16_t *)malloc((size_t)on * (size_t)ch_out * 2 + 4);
    if (!o) return NULL;
    const double step = (double)from / to;
    for (uint32_t i = 0; i < on; i++) {
        double s = i * step;
        uint32_t a = (uint32_t)s, b = a + 1 < frames ? a + 1 : a;
        double f = s - a;
        for (int c = 0; c < ch_out; c++) {
            double va = 0, vb = 0;
            if (ch_out == 1 && ch > 1) {        /* в моно: среднее */
                for (int k = 0; k < ch; k++) { va += in[(size_t)a * ch + k]; vb += in[(size_t)b * ch + k]; }
                va /= ch; vb /= ch;
            } else {
                int cc = c < ch ? c : ch - 1;
                va = in[(size_t)a * ch + cc]; vb = in[(size_t)b * ch + cc];
            }
            double v = va + (vb - va) * f;
            o[(size_t)i * ch_out + c] = (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
        }
    }
    *out_frames = on;
    return o;
}

/* файл игры так, как его прочтёт игра (с подменой из mods) */
static uint8_t *read_game_file(DiscFile *f)
{
    uint8_t *d = (uint8_t *)malloc((size_t)f->nsec * 2048u);
    if (!d) return NULL;
    for (uint32_t i = 0; i < f->nsec; i++) {
        if (!iso_read_sector(s_iso, f->lba + i, d + (size_t)i * 2048u, 2048)) memset(d + (size_t)i * 2048u, 0, 2048);
        dc_mods_cooked(f->lba + i, d + (size_t)i * 2048u);
    }
    return d;
}

static int same_name(const char *a, const char *b)
{
    while (*a && *b && toupper((unsigned char)*a) == toupper((unsigned char)*b)) { a++; b++; }
    return *a == 0 && *b == 0;
}

static DiscFile *find_stem(const char *stem, const char *ext)
{
    char nm[48];
    snprintf(nm, sizeof nm, "%s%s", stem, ext);
    for (int i = 0; i < s_n; i++) if (same_name(s_f[i].name, nm)) return &s_f[i];
    return NULL;
}


/* сэмплы банков файла — как parse_vab приложения; для каждого с WAV в dir — запись в таблицу */
static int snd_scan_file(DiscFile *f, const char *dir, int sfx)
{
    uint8_t *d = read_game_file(f);
    if (!d) return 0;
    const uint32_t size = f->nsec * 2048u;
    uint32_t et[128], es[128], ed[128], eo[128];
    int ne = 0;
    for (uint32_t off = 0; off + 16 <= 0x800 && ne < 128; off += 16) {
        uint32_t t = le32(d + off), sz = le32(d + off + 4);
        if (t > 20 || sz == 0 || sz > size) break;
        et[ne] = t; es[ne] = sz; ed[ne] = le32(d + off + 8); ne++;
    }
    uint32_t pos = 0x800;
    for (int i = 0; i < ne; i++) {
        if (pos + es[i] > size) { ne = i; break; }
        eo[i] = pos;
        pos = (pos + es[i] + 2047u) & ~2047u;
    }
    int hb[32], bb[32], nb = 0;
    for (int i = 0; i < ne && nb < 32; i++) {
        if (et[i] != 3) continue;
        for (int k = i + 1; k < ne; k++)
            if (et[k] == 4 && ed[k] == ed[i]) {
                const uint8_t *h = d + eo[i];
                const uint32_t np = es[i] >= 0x90 ? le16m(h + 6) : 0;
                if (es[i] >= 0x90 && !memcmp(h, "Gian", 4) && np <= 128 && 0x90u + np * 384u <= es[i]) { hb[nb] = i; bb[nb] = k; nb++; }
                break;
            }
    }
    int added = 0;
    for (int bi = 0; bi < nb; bi++) {
        const uint8_t *h = d + eo[hb[bi]], *body = d + eo[bb[bi]];
        const uint32_t bn = es[bb[bi]], dest = ed[bb[bi]], np = le16m(h + 6);
        /* сэмплы — уникальные адреса тонов (тон < числа тонов программы) по возрастанию; центр, нота min и shift — у ПЕРВОГО
         * тона с этим сэмплом (как в приложении: по нему частота выгрузки) */
        uint16_t addr[2048]; uint8_t ctr[2048], mn[2048], shf[2048];
        int na = 0;
        for (uint32_t p = 0; p < np; p++) {
            const int ntones = p < 16 ? h[0x10 + p * 8] : 16;
            for (int t = 0; t < 16 && t < ntones; t++) {
                const uint8_t *q = h + 0x90 + p * 384 + t * 24;
                const uint16_t a = le16m(q + 22);
                if (!a) continue;
                int k = 0;
                while (k < na && addr[k] != a) k++;
                if (k == na && na < 2048) { addr[na] = a; ctr[na] = q[4]; mn[na] = q[6]; shf[na] = q[5]; na++; }
            }
        }
        for (int i = 1; i < na; i++)                          /* по возрастанию адреса */
            for (int j = i; j > 0 && addr[j - 1] > addr[j]; j--) {
                uint16_t ta = addr[j]; addr[j] = addr[j - 1]; addr[j - 1] = ta;
                uint8_t tc = ctr[j]; ctr[j] = ctr[j - 1]; ctr[j - 1] = tc;
                tc = mn[j]; mn[j] = mn[j - 1]; mn[j - 1] = tc;
                tc = shf[j]; shf[j] = shf[j - 1]; shf[j - 1] = tc;
            }
        int idx = 0;
        for (int i = 0; i < na; i++) {
            const int64_t off = (int64_t)addr[i] * 8 - (int64_t)dest;
            if (off < 0 || (uint64_t)off >= bn) continue;
            char wp[MAX_PATH + 96];
            if (nb > 1) snprintf(wp, sizeof wp, "%s\\bank%d_%03d.wav", dir, bi, idx);
            else snprintf(wp, sizeof wp, "%s\\%03d.wav", dir, idx);
            idx++;
            const uint64_t st = file_stamp(wp);
            if (!st) continue;
            uint32_t nbytes = 0;
            for (uint32_t b = (uint32_t)off; b + 16 <= bn; b += 16) {
                nbytes += 16;
                if (body[b + 1] & 1) break;
            }
            int16_t *pcm = NULL; uint32_t fr = 0; int ch = 1, rate = 0; int32_t loop = -1;
            const uint64_t pk = path_key(wp);
            pcm = keep_take(pk, st, &fr, &rate, &loop);           /* 06.10.2026: тот же файл — его звук, без декода */
            if (!pcm) {
                if (!wav_load(wp, &pcm, &fr, &ch, &rate, &loop)) { fprintf(stderr, "mods: %s - not a WAV I can read, ignored\n", wp); continue; }
                if (ch != 1) {                                     /* голос SPU — моно */
                    uint32_t mf = 0;
                    int16_t *m = pcm_convert(pcm, fr, ch, rate, 1, rate, &mf);
                    free(pcm);
                    if (!m) continue;
                    pcm = m; fr = mf;
                }
            }
            /* частота, на которой сэмпл выгружен: эффект — нота min тона (44100·2^((min + shift/128 − center)/12), разбор
             * драйвера 05.10), инструмент — 44.1 кГц */
            const int c = ctr[i];
            double semis = mn[i] + shf[i] / 128.0 - c;
            if (semis > 24) semis = 24;
            const int orig_rate = (sfx && c >= 24 && c <= 120) ? (int)(44100.0 * pow(2.0, semis / 12.0) + 0.5) : 44100;
            if (s_nsnd == s_capsnd) {
                int nc = s_capsnd ? s_capsnd * 2 : 64;
                DcSnd *ns = (DcSnd *)realloc(s_snd, (size_t)nc * sizeof *ns);
                if (!ns) { keep_put(pk, st, pcm, fr, rate, loop); continue; }
                s_snd = ns; s_capsnd = nc;
            }
            DcSnd *s = &s_snd[s_nsnd++];
            s->pkey = pk; s->stamp = st; s->wloop = loop;
            s->hash = fnv64(body + off, nbytes, 0xCBF29CE484222325ull);
            if (env_on("DC_MODS_AUDIO_LOG", 0))
                fprintf(stderr, "modsnd: %s sample %d at SPU %05X bytes %u hash %016llX\n", f->name, idx - 1,
                        (unsigned)(addr[i] * 8u), (unsigned)nbytes, (unsigned long long)s->hash);
            s->nbytes = nbytes;
            s->pcm = pcm; s->n = fr; s->rate = rate; s->orig_rate = orig_rate;
            s->loop = (loop >= 0 && (uint32_t)loop < fr) ? loop : -1;
            if (s->loop < 0) {                                     /* петлял ли сэмпл игры — с начала */
                for (uint32_t b = (uint32_t)off; b + 16 <= (uint32_t)off + nbytes; b += 16)
                    if ((body[b + 1] & 3) == 3) { s->loop = 0; break; }
            }
            added++;
        }
    }
    free(d);
    return added;
}

/* каналы XA: сектора канала по порядку и WAV на частоте канала */
static int xa_scan_file(DiscFile *f, const char *dir)
{
    int want[32] = {0}, any = 0;
    uint64_t wst[32] = {0};
    for (int c = 0; c < 32; c++) {
        char wp[MAX_PATH + 64];
        snprintf(wp, sizeof wp, "%s\\ch%02d.wav", dir, c);
        wst[c] = file_stamp(wp);
        if (wst[c]) { want[c] = 1; any = 1; }
    }
    if (!any) return 0;
    uint32_t *lbas[32] = {0}; int nl[32] = {0}, rate[32] = {0};
    uint8_t raw[2352];
    for (uint32_t i = 0; i < f->nsec; i++) {
        if (!iso_read_raw_sector(s_iso, f->lba + i, raw, 2352)) continue;
        const uint8_t ch = raw[17], sub = raw[18], cod = raw[19];
        if (!(sub & 0x04) || ch >= 32 || !want[ch]) continue;
        uint32_t *nl2 = (uint32_t *)realloc(lbas[ch], (size_t)(nl[ch] + 1) * 4u);
        if (!nl2) continue;
        lbas[ch] = nl2;
        lbas[ch][nl[ch]++] = f->lba + i;
        rate[ch] = ((cod >> 2) & 3) == 1 ? 18900 : 37800;
    }
    int added = 0;
    for (int c = 0; c < 32; c++) {
        if (!want[c]) continue;
        char wp[MAX_PATH + 64];
        snprintf(wp, sizeof wp, "%s\\ch%02d.wav", dir, c);
        if (!nl[c]) { free(lbas[c]); continue; }
        const uint64_t pk = path_key(wp) ^ (uint64_t)rate[c];
        uint32_t of = 0; int r0 = 0; int32_t l0 = 0;
        int16_t *st = keep_take(pk, wst[c], &of, &r0, &l0);   /* 06.10.2026: тот же файл — его звук, без декода */
        if (!st) {
            int16_t *pcm = NULL; uint32_t fr = 0; int ch = 0, sr = 0; int32_t loop;
            if (!wav_load(wp, &pcm, &fr, &ch, &sr, &loop)) { free(lbas[c]); continue; }
            st = pcm_convert(pcm, fr, ch, sr, 2, rate[c], &of);
            free(pcm);
        }
        if (!st) { free(lbas[c]); continue; }
        DcXa *nx = (DcXa *)realloc(s_xa, (size_t)(s_nxa + 1) * sizeof *nx);
        if (!nx) { keep_put(pk, wst[c], st, of, rate[c], 0); free(lbas[c]); continue; }
        s_xa = nx;
        DcXa *x = &s_xa[s_nxa++];
        x->flba = f->lba; x->fnsec = f->nsec; x->chan = (uint8_t)c;
        x->lba = lbas[c]; x->nlba = nl[c];
        x->pcm = st; x->frames = of; x->rate = rate[c];
        x->pkey = pk; x->stamp = wst[c];
        added++;
    }
    return added;
}

/* ======================================================================================================================
 * РОЛИКИ MP4 (05.10.2026): mods\movie\<ИМЯ>\<ИМЯ>.mp4 (как выгружает приложение, любое разрешение) — вместо ролика игры.
 * Игра читает свой STR как всегда; по номеру кадра из заголовка видеосектора (магия 0x0160) задаётся время MP4
 * (dc_movie.cpp: (кадр − первый) / 30 с — как выгрузка), показ рисует его кадр. Звук MP4 — на канал XA ролика (первый канал
 * звука в файле), как речь из WAV. DC_MODS_MOVIE=0 — без роликов из mods.
 * ====================================================================================================================== */
extern int  dc_movie_audio(const wchar_t *path, int16_t **pcm, uint32_t *frames, int *ch, int *rate);
extern void dc_movie_at(int id, const wchar_t *path, double t);
typedef struct { DiscFile *f; wchar_t path[MAX_PATH]; uint32_t first; double off; } DcMovie;      /* 28.12.2026: off - where the game's movie starts in the file, s (a title before it) */
static DcMovie *s_mov;
static int      s_nmov;
static int      s_mov_gen;                /* 06.10.2026: растёт на каждом перечитывании — dc_movie.cpp открывает ролик заново */

static void movie_init(const char *base)
{
    free(s_mov); s_mov = NULL; s_nmov = 0;
    s_mov_gen++;
    if (!env_on("DC_MODS", 1) || !env_on("DC_MODS_MOVIE", 1)) return;
    for (int i = 0; i < s_n; i++) {
        DiscFile *f = &s_f[i];
        if (strcmp(f->cat0, "movie") != 0) continue;
        char stem[32];
        snprintf(stem, sizeof stem, "%s", f->name);
        char *dot = strrchr(stem, '.');
        if (dot) *dot = 0;
        char p[MAX_PATH + 96];
        snprintf(p, sizeof p, "%smovie\\%s\\%s.mp4", base, stem, stem);
        uint64_t stp = file_stamp(p);
        for (int x = 1; !stp && any_on() && k_vx_movie[x]; x++) { snprintf(p, sizeof p, "%smovie\\%s\\%s.%ls", base, stem, stem, k_vx_movie[x]); stp = file_stamp(p); }      /* 28.12.2026: other kinds of video files */
        if (!stp) continue;
        uint32_t first = 0xFFFFFFFFu;                      /* номер первого кадра: заголовок первого видеосектора */
        uint8_t u[2048];
        for (uint32_t k = 0; k < f->nsec && k < 64 && first == 0xFFFFFFFFu; k++)
            if (iso_read_sector(s_iso, f->lba + k, u, 2048) && u[0] == 0x60 && u[1] == 0x01 && u[2] == 0x01 && u[3] == 0x80)
                first = (uint32_t)(u[8] | (u[9] << 8) | (u[10] << 16) | ((uint32_t)u[11] << 24));
        if (first == 0xFFFFFFFFu) { fprintf(stderr, "mods: movie\\%s - no video in the game's %s, ignored\n", stem, f->name); continue; }
        DcMovie *nm = (DcMovie *)realloc(s_mov, (size_t)(s_nmov + 1) * sizeof *nm);
        if (!nm) break;
        s_mov = nm;
        DcMovie *m = &s_mov[s_nmov++];
        m->f = f; m->first = first;
        /* 18.10.2026: путь целиком из корня mods (GetModuleFileNameA - кодировка ANSI) и имени файла диска (латиница):
         * переводится как ANSI. Как UTF-8 он ломался на русских буквах в пути к игре - ролик молча не находился. */
        MultiByteToWideChar(CP_ACP, 0, p, -1, m->path, MAX_PATH);
        m->off = 0;
        if (any_on()) {                           /* 28.12.2026: known since the view was made (vmovies_put) */
            const wchar_t *one = m->path; int mv = -1; double off = 0; float df = 0;
            dc_movie_tell(vmovies_kept(), &one, 1, &mv, &off, &df);
            if (mv >= 0 && !_stricmp(dc_movie_stem(mv), stem)) m->off = off;
        }
        /* звук: дорожка MP4 на первый канал XA ролика */
        int nxa_before = s_nxa;
        if (env_on("DC_MODS_AUDIO", 1)) {
            uint8_t raw[2352];
            int chan = -1, rate = 37800, nl = 0;
            uint32_t *lbas = NULL;
            for (uint32_t k = 0; k < f->nsec; k++) {
                if (!iso_read_raw_sector(s_iso, f->lba + k, raw, 2352)) continue;
                const uint8_t c = raw[17], sub = raw[18], cod = raw[19];
                if (!(sub & 0x04) || c >= 32) continue;
                if (chan < 0) { chan = c; rate = ((cod >> 2) & 3) == 1 ? 18900 : 37800; }
                if (c != chan) continue;
                uint32_t *n2 = (uint32_t *)realloc(lbas, (size_t)(nl + 1) * 4u);
                if (!n2) break;
                lbas = n2; lbas[nl++] = f->lba + k;
            }
            if (chan >= 0 && nl) {
                const uint64_t pk = path_key(p) ^ (uint64_t)rate;
                uint32_t of = 0; int r0 = 0; int32_t l0 = 0;
                int16_t *st = keep_take(pk, stp, &of, &r0, &l0);   /* 06.10.2026: тот же ролик — его звук, без декода */
                if (!st) {
                    int16_t *pcm = NULL; uint32_t fr = 0; int ch = 0, sr = 0;
                    if (dc_movie_audio(m->path, &pcm, &fr, &ch, &sr) && fr) st = pcm_convert(pcm, fr, ch, sr, 2, rate, &of);
                    free(pcm);
                    if (st && m->off > 0) {        /* 28.12.2026: the title before the movie is left out of the sound too */
                        const uint32_t cut = (uint32_t)(m->off * rate);
                        if (cut < of) { memmove(st, st + (size_t)cut * 2u, (size_t)(of - cut) * 2u * sizeof *st); of -= cut; }
                    }
                }
                DcXa *nx = st ? (DcXa *)realloc(s_xa, (size_t)(s_nxa + 1) * sizeof *nx) : NULL;
                if (nx) {
                    s_xa = nx;
                    DcXa *x = &s_xa[s_nxa++];
                    x->flba = f->lba; x->fnsec = f->nsec; x->chan = (uint8_t)chan;
                    x->lba = lbas; x->nlba = nl;
                    x->pcm = st; x->frames = of; x->rate = rate;
                    x->pkey = pk; x->stamp = stp;
                    lbas = NULL;
                } else if (st) keep_put(pk, stp, st, of, rate, 0);
            }
            free(lbas);
        }
        fprintf(stderr, "mods: movie\\%s\\%s.mp4 - instead of %s (first frame %u, sound %s)\n", stem, stem, f->name, first,
                s_nxa > nxa_before ? "from the MP4" : "the game's");
    }
}

/* сектор данных прочитан приводом (cdrom.c): видеосектор подменённого ролика — время его кадра в dc_movie.cpp */
void dc_mods_movie_sector(uint32_t lba, const uint8_t *u)
{
    if (!s_nmov || !u || u[0] != 0x60 || u[1] != 0x01 || u[2] != 0x01 || u[3] != 0x80) return;
    for (int i = 0; i < s_nmov; i++) {
        const DcMovie *m = &s_mov[i];
        if (lba < m->f->lba || lba >= m->f->lba + m->f->nsec) continue;
        const uint32_t fr = (uint32_t)(u[8] | (u[9] << 8) | (u[10] << 16) | ((uint32_t)u[11] << 24));
        dc_movie_at(i + s_mov_gen * 4096, m->path, (fr >= m->first ? (double)(fr - m->first) / 30.0 : 0.0) + m->off);
        return;
    }
}

/* таблицы звуков пусты (audio_movie_load отдала прежние в список keep) */
static void audio_init(const char *base)
{
    if (!env_on("DC_MODS", 1) || !env_on("DC_MODS_AUDIO", 1)) return;
    static const char *const se_groups[] = {"sound\\se\\room", "sound\\se\\door", "sound\\se\\weapon", "sound\\se\\common", "sound\\bgm"};
    int nsmp = 0, nxa = 0, nsong = 0;
    for (size_t g = 0; g < sizeof se_groups / sizeof se_groups[0]; g++) {
        char pat[MAX_PATH];
        snprintf(pat, sizeof pat, "%s%s\\*", base, se_groups[g]);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
            const int bgm = g == 4;
            DiscFile *f = find_stem(fd.cFileName, ".DAT");
            if (!f) continue;
            char dir[MAX_PATH + 64];
            snprintf(dir, sizeof dir, "%s%s\\%s%s", base, se_groups[g], fd.cFileName, bgm ? "\\instruments" : "");
            nsmp += snd_scan_file(f, dir, !bgm);
            if (bgm) {
                snprintf(dir, sizeof dir, "%s%s\\%s", base, se_groups[g], fd.cFileName);
                nsong += song_scan_file(f, dir);
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    /* XA: речь — sound\voice\STAGE0N, шумы — sound\se\STAGE00 */
    static const char *const xa_dirs[] = {"sound\\voice", "sound\\se"};
    for (size_t g = 0; g < 2; g++) {
        char pat[MAX_PATH];
        snprintf(pat, sizeof pat, "%s%s\\*", base, xa_dirs[g]);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
            DiscFile *f = find_stem(fd.cFileName, ".XAS");
            if (!f) continue;
            char dir[MAX_PATH + 64];
            snprintf(dir, sizeof dir, "%s%s\\%s", base, xa_dirs[g], fd.cFileName);
            nxa += xa_scan_file(f, dir);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    if (nsmp || nxa || nsong) fprintf(stderr, "mods: sounds from WAV - %d samples, %d XA channels, %d songs\n", nsmp, nxa, nsong);
}

/* звуки WAV и ролики MP4 (06.10.2026: и снова, при подхвате на лету): декодированное прежде — в список keep, таблицы — заново
 * (файл с той же отметкой забирает свой звук), голоса и мелодии spu.c — на новые номера, остальное освобождается */
static void audio_movie_load(const char *base)
{
    for (int i = 0; i < s_nsnd; i++) keep_put(s_snd[i].pkey, s_snd[i].stamp, s_snd[i].pcm, s_snd[i].n, s_snd[i].rate, s_snd[i].wloop);
    s_nsnd = 0;
    for (int i = 0; i < s_nxa; i++) { keep_put(s_xa[i].pkey, s_xa[i].stamp, s_xa[i].pcm, s_xa[i].frames, s_xa[i].rate, 0); free(s_xa[i].lba); }
    s_nxa = 0;
    for (int i = 0; i < s_nsong; i++) keep_put(s_song[i].pkey, s_song[i].stamp, s_song[i].pcm, s_song[i].frames, 44100, s_song[i].loop_start);
    s_nsong = 0;
    audio_init(base);
    movie_init(base);
    spu_mods_changed();
    keep_retire();
}

int dc_mods_snd_count(void) { return s_nsnd; }

/* ---- мелодии: sound\bgm\<ФАЙЛ>\song_N.wav (N — номер записи секвенции в файле). Мелодия узнаётся по содержимому
 * (одна и та же лежит во многих файлах): ключ — FNV-1a 64 байтов записи до FF 2F 00 включительно (как song_key приложения).
 * Формат секвенции (re/sound.md): 8 Б заголовка, события «статус, данные, [delta, если бит 7]». */
static uint64_t song_key_c(const uint8_t *d, uint32_t n)
{
    uint32_t pc = 8, end = n;
    for (int g = 0; g < 1000000 && pc < n; g++) {
        const uint8_t st = d[pc];
        const int type = (st >> 4) & 7;
        uint32_t len = 1;
        int last = 0;
        if (type == 0 || type == 1 || type == 3 || type == 6) len += 2;
        else if (type == 4) len += 1;
        else if (type == 7) {
            if (pc + 1 >= n) break;
            if (d[pc + 1] == 0x51) len += 4;
            else { len += 1; last = d[pc + 1] == 0x2F; }
        }
        if (st & 0x80) len += 1;
        if (pc + len > n) break;
        pc += len;
        if (last) { end = pc; break; }
    }
    return fnv64(d, end < n ? end : n, 0xCBF29CE484222325ull);
}

static int song_scan_file(DiscFile *f, const char *dir)
{
    uint8_t *d = read_game_file(f);
    if (!d) return 0;
    const uint32_t size = f->nsec * 2048u;
    int added = 0, seq = 0;
    uint32_t pos = 0x800;
    for (uint32_t off = 0; off + 16 <= 0x800; off += 16) {
        uint32_t t = le32(d + off), sz = le32(d + off + 4);
        if (t > 20 || sz == 0 || sz > size || pos + sz > size) break;
        if (t == 5) {
            char wp[MAX_PATH + 64];
            snprintf(wp, sizeof wp, "%s\\song_%d.wav", dir, seq);
            const uint64_t stp = file_stamp(wp), pk = path_key(wp);
            uint32_t of = 0; int r0 = 0; int32_t ls = 0;
            int16_t *st = stp ? keep_take(pk, stp, &of, &r0, &ls) : NULL;   /* 06.10.2026: тот же файл — его звук, без декода */
            if (!st && stp) {
                int16_t *pcm = NULL; uint32_t fr = 0; int ch = 0, rate = 0; int32_t loop = -1;
                if (wav_load(wp, &pcm, &fr, &ch, &rate, &loop)) {
                    st = pcm_convert(pcm, fr, ch, rate, 2, 44100, &of);
                    free(pcm);
                    /* петля из smpl; без неё — с начала (одноразовую мелодию останавливает сам драйвер) */
                    ls = (loop >= 0 && rate > 0) ? (int32_t)((double)loop * 44100 / rate) : 0;
                }
            }
            if (st) {
                DcSong *ns = (DcSong *)realloc(s_song, (size_t)(s_nsong + 1) * sizeof *ns);
                if (ns) {
                    s_song = ns;
                    DcSong *s = &s_song[s_nsong++];
                    s->key = song_key_c(d + pos, sz);
                    s->pcm = st; s->frames = of;
                    s->loop_start = ls;
                    s->loop_end = (int32_t)of;
                    s->pkey = pk; s->stamp = stp;
                    added++;
                } else keep_put(pk, stp, st, of, 44100, ls);
            }
            seq++;
        }
        pos = (pos + sz + 2047u) & ~2047u;
    }
    free(d);
    return added;
}

int dc_mods_song_count(void) { return s_nsong; }

int dc_mods_song_find(const uint8_t *seq, uint32_t maxlen)
{
    if (!s_nsong || !seq) return -1;
    const uint64_t k = song_key_c(seq, maxlen);
    for (int i = 0; i < s_nsong; i++) if (s_song[i].key == k) return i;
    return -1;
}

const int16_t *dc_mods_song(int id, uint32_t *frames, int32_t *loop_start)
{
    if (id < 0 || id >= s_nsong) return NULL;
    *frames = s_song[id].frames;
    *loop_start = s_song[id].loop_start;
    return s_song[id].pcm;
}

/* KEYON: сэмпл в SPU RAM с адреса addr — подменён ли WAV; −1 нет */
int dc_mods_snd_match(const uint8_t *ram, uint32_t ram_size, uint32_t addr)
{
    if (!s_nsnd) return -1;
    uint64_t h = 0xCBF29CE484222325ull;
    uint32_t nbytes = 0, a = addr & (ram_size - 1u);
    for (uint32_t k = 0; k < ram_size / 16u; k++) {
        h = fnv64(ram + a, 16, h);
        nbytes += 16;
        if (ram[a + 1u] & 1u) break;
        a = (a + 16u) & (ram_size - 1u);
    }
    int found = -1;
    for (int i = 0; i < s_nsnd && found < 0; i++)
        if (s_snd[i].hash == h && s_snd[i].nbytes == nbytes) found = i;
    {   /* DC_MODS_AUDIO_LOG=1 — каждый узнаваемый KEYON в журнал (первые 300) */
        static int lg = -1; static int nlog = 0;
        if (lg < 0) lg = env_on("DC_MODS_AUDIO_LOG", 0);
        if (lg && nlog < 300) {
            nlog++;
            fprintf(stderr, "modsnd: keyon %05X bytes %u hash %016llX -> %d\n", (unsigned)addr, (unsigned)nbytes,
                    (unsigned long long)h, found);
        }
    }
    return found;
}

const int16_t *dc_mods_snd(int id, uint32_t *n, double *ratio, int32_t *loop)
{
    if (id < 0 || id >= s_nsnd) return NULL;
    const DcSnd *s = &s_snd[id];
    *n = s->n;
    *ratio = (double)s->rate / (double)s->orig_rate;
    *loop = s->loop;
    return s->pcm;
}

/* сектор XA декодирован (native — стерео L,R, frames кадров): если канал подменён WAV — переписать */
int dc_mods_xa(int lba, int channel, int16_t *native, int frames)
{
    {   /* DC_MODS_AUDIO_LOG=1 — смена канала XA в журнал: какой файл и канал звучит (имя WAV для мода) */
        static int lg = -1, last_ch = -1; static const DiscFile *last_f = NULL;
        if (lg < 0) lg = env_on("DC_MODS_AUDIO_LOG", 0);
        if (lg) {
            const DiscFile *f = find((uint32_t)lba);
            if (f != last_f || channel != last_ch)
                fprintf(stderr, "modxa: %s ch%02d (lba %d)\n", f ? f->name : "?", channel, lba);
            last_f = f; last_ch = channel;
        }
    }
    for (int i = 0; i < s_nxa; i++) {
        const DcXa *x = &s_xa[i];
        if (x->chan != channel || (uint32_t)lba < x->flba || (uint32_t)lba >= x->flba + x->fnsec) continue;
        int lo = 0, hi = x->nlba - 1, k = -1;
        while (lo <= hi) {
            int mid = (lo + hi) / 2;
            if (x->lba[mid] == (uint32_t)lba) { k = mid; break; }
            if (x->lba[mid] < (uint32_t)lba) lo = mid + 1; else hi = mid - 1;
        }
        if (k < 0) return 0;
        const uint64_t start = (uint64_t)k * (uint64_t)frames;
        for (int f = 0; f < frames; f++) {
            const uint64_t s = start + (uint64_t)f;
            native[f * 2] = s < x->frames ? x->pcm[s * 2] : 0;
            native[f * 2 + 1] = s < x->frames ? x->pcm[s * 2 + 1] : 0;
        }
        return 1;
    }
    return 0;
}

static DiscFile *find(uint32_t lba)
{
    int lo = 0, hi = s_n - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        DiscFile *f = &s_f[mid];
        if (lba < f->lba) hi = mid - 1;
        else if (lba >= f->lba + f->nsec) lo = mid + 1;
        else return f;
    }
    return NULL;
}

static void read_at(DiscFile *f, uint32_t off, uint8_t *dst, uint32_t n)
{
    size_t got = 0;
#ifdef DCME_RELEASE
    if (f->mem) {                                 /* ME 1.08 room edits: the bytes from the program */
        if (off < f->msize) { got = f->msize - off; if (got > n) got = n; memcpy(dst, f->mem + off, got); }
    } else
#endif
    if (off < f->msize && fseek(f->fp, (long)off, SEEK_SET) == 0) got = fread(dst, 1, n, f->fp);
    if (got < n) memset(dst + got, 0, n - got);
}

void dc_mods_raw(uint32_t lba, uint8_t *raw)
{
    if (!s_active || !raw) return;
    DiscFile *f = find(lba);
    if (!f || f->mode == M_NONE) return;
    const uint32_t k = lba - f->lba;
    if (f->mode == M_DATA) {
        read_at(f, k * 2048u, raw + 24, 2048u);
    } else if (f->mode == M_RAW2352) {
        uint8_t t[2352];
        read_at(f, k * 2352u, t, 2352u);
        memcpy(raw + 16, t + 16, 2336u);       /* синхронизация и адрес — родные */
    } else {
        read_at(f, k * 2336u, raw + 16, 2336u);
    }
}

/* 06.10.2026: a virtual sector of a bigger room - a data sector made from the file's first sector on the disc (sync, mode 2,
 * data sub-header) with its own address and the mod's bytes; 1 - it was one */
static uint8_t bcd8(uint32_t v) { return (uint8_t)(((v / 10u) << 4) | (v % 10u)); }
int dc_mods_virtual_raw(uint32_t lba, uint8_t *raw)
{
    if (!s_active || !raw || lba < 300000u) return 0;
    for (int i = 0; i < s_n; i++) {
        DiscFile *f = &s_f[i];
        if (!f->vnsec || lba < f->vlba || lba >= f->vlba + f->vnsec) continue;
        if (!s_iso || !iso_read_raw_sector(s_iso, f->lba, raw, 2352)) memset(raw, 0, 2352);
        const uint32_t a = lba + 150u;
        raw[12] = bcd8(a / 4500u); raw[13] = bcd8((a / 75u) % 60u); raw[14] = bcd8(a % 75u);
        read_at(f, (lba - f->vlba) * 2048u, raw + 24, 2048u);
        return 1;
    }
    return 0;
}

/* a virtual sector -> the same sector of the file's own place on the disc (the room the player is in is known by it) */
uint32_t dc_mods_virtual_home(uint32_t lba)
{
    if (lba < 300000u) return lba;
    for (int i = 0; i < s_n; i++) {
        const DiscFile *f = &s_f[i];
        if (f->vnsec && lba >= f->vlba && lba < f->vlba + f->vnsec) {
            const uint32_t k = lba - f->vlba;
            return f->lba + (k < f->nsec ? k : f->nsec - 1u);
        }
    }
    return lba;
}

void dc_mods_cooked(uint32_t lba, uint8_t *buf)
{
    if (!s_active || !buf) return;
    DiscFile *f = find(lba);
    if (!f || f->mode == M_NONE) return;
    const uint32_t k = lba - f->lba;
    if (f->mode == M_DATA) read_at(f, k * 2048u, buf, 2048u);
    else if (f->mode == M_RAW2352) read_at(f, k * 2352u + 24u, buf, 2048u);
    else read_at(f, k * 2336u + 8u, buf, 2048u);
}

/* ======================================================================================================================
 * ПОДХВАТ НА ЛЕТУ (06.10.2026) — шапка файла. Поток-сторож спит в ReadDirectoryChangesW; что перечитать — по первой папке
 * пути изменённого файла; через 0.7 с после последнего изменения — маска для потока эмуляции.
 * ====================================================================================================================== */
enum { RL_FILES = 1, RL_EXE = 2, RL_MESH = 4, RL_TEX = 8, RL_SND = 16, RL_MOV = 32, RL_VIEW = 64 };
#define RL_ALL (RL_FILES | RL_EXE | RL_MESH | RL_TEX | RL_SND | RL_MOV | RL_VIEW)
static volatile LONG     s_live_mask;          /* изменения ждут простоя привода */
static volatile LONG     s_live_force;         /* 13.12.2026: the view is asked for at once (a mode on or off, main.cpp) */
static volatile LONG     s_reload_gen;         /* 13.12.2026: reloads done (the title waits for the view of a mode) */
static volatile LONGLONG s_data_tick;          /* когда привод последний раз читал файл данных (не XA / STR) */
static int               s_live;               /* сторож запущен */
static char              s_live_base[MAX_PATH];

/* путь изменённого файла от папки mods -> что перечитать */
/* 10.10: что перечитать по папке категории (без RL_VIEW); -1 - не категория */
static LONG live_cat(const WCHAR *top)
{
    if (!_wcsicmp(top, L"rooms") || !_wcsicmp(top, L"doors") || !_wcsicmp(top, L"characters") || !_wcsicmp(top, L"items"))
        return RL_FILES | RL_MESH;                 /* файлы игры и модели (index.txt, папки под names.txt) */
    if (!_wcsicmp(top, L"weapons")) return RL_MESH;
    if (!_wcsicmp(top, L"screens")) return RL_FILES | RL_TEX;
    if (!_wcsicmp(top, L"textures")) return RL_TEX;
    if (!_wcsicmp(top, L"other")) return RL_FILES | RL_EXE;
    if (!_wcsicmp(top, L"movie") || !_wcsicmp(top, L"videos")) return RL_FILES | RL_MOV;
    if (!_wcsicmp(top, L"sound") || !_wcsicmp(top, L"sounds")) return RL_FILES | RL_SND;
    if (!_wcsicmp(top, L"collision") || !_wcsicmp(top, L"source")) return 0;   /* на ходу не читаются */
    return -1;
}

/* ⭐ 15.12.2026 (студия S146; игрок на её вопрос «передать главной сессии правку игры, чтобы PNG из characters\ и
 * rooms\ подхватывались сразу?» - «Да, передай»): картинка (.png) в rooms, doors, characters, items, weapons (и в них же внутри
 * пакета), поправленная на месте в другой программе, будила только файлы и модели. Перечитать PNG со сменившейся меткой умеет
 * только dcvk_mods_reload (RL_TEX: textures\index.txt и screens\index.txt заново, декодируются только изменившиеся картинки) -
 * и до новой записи index.txt игра показывала прежнюю картинку. Теперь такой PNG будит и текстуры. Сторож Linux глубже второго
 * уровня отдаёт поддерево одной строкой «...\*» - у этих категорий тоже. DC_MODS_LIVE_PNG=0 - как было */
static int live_png_tex(const WCHAR *n, int len)
{
    static int on = -1;                            /* один поток-сторож */
    if (on < 0) { const char *e = getenv("DC_MODS_LIVE_PNG"); on = (e && *e == '0') ? 0 : 1; }
    if (!on) return 0;
    if (len >= 2 && n[len - 1] == L'*' && n[len - 2] == L'\\') return 1;   /* Linux: всё поддерево папки */
    if (len >= 4 && !_wcsnicmp(n + len - 4, L".png", 4)) return 1;
    /* 25.12.2026 (GitHub #43): face_<id>.json - a mod's contours of a face, read with the pictures (gpu_vk_facehd.inl) */
    int k = len;
    while (k > 0 && n[k - 1] != L'\\') k--;
    return len - k >= 11 && !_wcsnicmp(n + k, L"face_", 5) && !_wcsnicmp(n + len - 5, L".json", 5);
}

/* путь изменённого файла от папки mods -> что перечитать. 10.10: RL_VIEW - с пакетами вид собран из ссылок на файлы mods
 * (новый или удалённый файл - пересобрать вид); путь внутри пакета (mods\<пакет>\<категория>\...) будит свою категорию */
static LONG live_bits(const WCHAR *n, int len)
{
    int k = 0;
    if (any_on() && len > 0 && len < VP) {         /* 28.12.2026: a movie anywhere; a mod inside other folders */
        WCHAR w[VP];
        memcpy(w, n, (size_t)len * sizeof(WCHAR)); w[len] = 0;
        if (vext_in(w, k_vx_movie) && !wcschr(wcsrchr(w, L'.'), L'\\')) return RL_VIEW | RL_FILES | RL_MOV;
        int at = 0, lev = 0;
        for (int i = 0; i <= len; i++) {
            if (i < len && w[i] != L'\\') continue;
            if (i < len) w[i] = 0;
            if (lev >= 2 && i < len) { const LONG c = live_cat(w + at); if (c >= 0) return c | RL_VIEW | (((c & RL_MESH) && live_png_tex(n, len)) ? RL_TEX : 0); }
            else if (lev < 2 && i < len && live_cat(w + at) >= 0) break;      /* the game's own folder at the top of mods or of a mod: below, as before */
            at = i + 1; lev++;
        }
    }
    while (k < len && n[k] != L'\\') k++;
    if (k == len) {                                /* файл в самой папке mods */
        if (len == 9 && !_wcsnicmp(n, L"names.txt", 9)) return RL_MESH | RL_VIEW;
        if (len == 14 && !_wcsnicmp(n, L"load_order.txt", 14)) return RL_ALL;   /* 10.10: порядок пакетов (студия) */
        return 0;
    }
    WCHAR top[96];
    if (k >= 96) return RL_ALL;
    memcpy(top, n, (size_t)k * sizeof(WCHAR));
    top[k] = 0;
    const LONG c = live_cat(top);
    if (c >= 0) return c | RL_VIEW | (((c & RL_MESH) && live_png_tex(n, len)) ? RL_TEX : 0);   /* 15.12.2026: live_png_tex */
    /* 10.10: пакет: сама папка (появилась, пропала) - всё; mod.json и прочее о пакете - ничего; категория внутри - её */
    const WCHAR *r = n + k + 1;
    const int rl = len - k - 1;
    if (rl <= 0) return RL_ALL;
    int k2 = 0;
    while (k2 < rl && r[k2] != L'\\') k2++;
    if (k2 == rl) {
        if ((rl == 8 && !_wcsnicmp(r, L"mod.json", 8)) || (rl == 11 && !_wcsnicmp(r, L"preview.png", 11)) ||
            (rl == 10 && !_wcsnicmp(r, L"readme.txt", 10)) ||
            (rl == 10 && !_wcsnicmp(r, L"flags.json", 10)) || (rl == 14 && !_wcsnicmp(r, L"flags.json.tmp", 14)))
            return 0;                              /* 02.11: имена флагов студии - не для игры */
        return RL_VIEW;                            /* файл в корне пакета (names.txt и т. п.) */
    }
    WCHAR cat[32];
    if (k2 >= 32) return RL_VIEW;
    memcpy(cat, r, (size_t)k2 * sizeof(WCHAR));
    cat[k2] = 0;
    const LONG c2 = live_cat(cat);
    return (c2 >= 0 ? (c2 | (((c2 & RL_MESH) && live_png_tex(n, len)) ? RL_TEX : 0)) : 0) | RL_VIEW;   /* 15.12.2026: live_png_tex */
}

#ifdef _WIN32
/* 25.12.2026: a whole folder dragged into mods or out of it on the same disk is ONE notice with the name of the folder and not a word of what is inside: it was not seen until the next change. A folder of the
 * game's own (characters ...) - everything is read again; any other entry - the list of the packages is looked over, and if it is not the same, everything */
static LONG live_moved(const WCHAR *n, int len)
{
    WCHAR top[96];
    if (len <= 0 || len >= 96 || n[0] == L'.') return 0;
    for (int i = 0; i < len; i++) if (n[i] == L'\\') return 0;
    memcpy(top, n, (size_t)len * sizeof(WCHAR));
    top[len] = 0;
    const LONG c = live_cat(top);
    return c > 0 ? RL_ALL : c < 0 ? RL_VIEW : 0;
}

static DWORD WINAPI live_thread(LPVOID unused)
{
    (void)unused;
    WCHAR wb[MAX_PATH];
    if (!MultiByteToWideChar(CP_ACP, 0, s_live_base, -1, wb, MAX_PATH)) return 0;
    HANDLE dir = CreateFileW(wb, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    if (dir == INVALID_HANDLE_VALUE) { fprintf(stderr, "mods: cannot watch %s - changes are read at the next start\n", s_live_base); return 0; }
    OVERLAPPED ov;
    memset(&ov, 0, sizeof ov);
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    static DWORD buf[16384];                       /* 64 КБ, выровнено по DWORD */
    LONG pend = 0;
    ULONGLONG last = 0;
    int armed = 0;
    while (ov.hEvent) {
        if (!armed) {
            ResetEvent(ov.hEvent);
            if (!ReadDirectoryChangesW(dir, buf, sizeof buf, TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                       FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE, NULL, &ov, NULL)) {
                fprintf(stderr, "mods: Windows does not report changes in %s - they are read at the next start\n", s_live_base);
                break;
            }
            armed = 1;
        }
        DWORD wait = INFINITE;                     /* тихо — спим, пока Windows не скажет */
        if (pend) {
            const ULONGLONG el = GetTickCount64() - last;
            if (el >= 700) { InterlockedOr(&s_live_mask, pend); pend = 0; continue; }   /* 0.7 с без изменений — отдать */
            wait = (DWORD)(700 - el);
        }
        const DWORD w = WaitForSingleObject(ov.hEvent, wait);
        if (w == WAIT_TIMEOUT) continue;
        if (w != WAIT_OBJECT_0) break;
        armed = 0;
        DWORD got = 0;
        if (!GetOverlappedResult(dir, &ov, &got, FALSE)) break;
        if (got == 0) { pend |= RL_ALL; last = GetTickCount64(); continue; }   /* не влезло — всё */
        const uint8_t *p = (const uint8_t *)buf;
        for (;;) {
            const FILE_NOTIFY_INFORMATION *fi = (const FILE_NOTIFY_INFORMATION *)p;
            LONG b = live_bits(fi->FileName, (int)(fi->FileNameLength / sizeof(WCHAR)));
            if (!b && fi->Action != FILE_ACTION_MODIFIED) b = live_moved(fi->FileName, (int)(fi->FileNameLength / sizeof(WCHAR)));
            if (b) { pend |= b; last = GetTickCount64(); }
            if (!fi->NextEntryOffset) break;
            p += fi->NextEntryOffset;
        }
    }
    if (ov.hEvent) CloseHandle(ov.hEvent);
    CloseHandle(dir);
    return 0;
}

#else
/* 17.11.2026: Linux - no ReadDirectoryChangesW. The watcher takes a fingerprint (names, sizes, times) of every entry of the
 * first two levels of mods (a deeper folder counts as one entry: its whole subtree) once a second; what differs goes
 * through live_bits like a Windows notice, and 0.7 s without new changes hands the mask over, as above. */
typedef struct { char rel[320]; uint64_t fp; } LiveFp;

static uint64_t live_fnv(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001B3ull; }
    return h;
}

static uint64_t stat_fp(const struct stat *st)
{
    uint64_t v[3] = { (uint64_t)st->st_size, (uint64_t)st->st_mtime, (uint64_t)st->st_mode };
    return live_fnv(0xCBF29CE484222325ull, v, sizeof v);
}

static uint64_t tree_fp(const char *dir, int depth)
{
    uint64_t h = 0xCBF29CE484222325ull;
    DIR *d = opendir(dir);
    if (!d) return h;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.' && (!de->d_name[1] || (de->d_name[1] == '.' && !de->d_name[2]))) continue;
        char p[MAX_PATH];
        snprintf(p, sizeof p, "%s/%s", dir, de->d_name);
        struct stat st;
        if (stat(p, &st) != 0) continue;
        const uint64_t e = S_ISDIR(st.st_mode) && depth < 16 ? tree_fp(p, depth + 1) : stat_fp(&st);
        h ^= live_fnv(e, de->d_name, strlen(de->d_name));   /* xor: the order readdir gives does not matter */
    }
    closedir(d);
    return h;
}

static void fp_add(LiveFp **v, int *n, int *cap, const char *rel, uint64_t fp)
{
    if (*n == *cap) {
        const int nc = *cap ? *cap * 2 : 256;
        LiveFp *nv = (LiveFp *)realloc(*v, (size_t)nc * sizeof *nv);
        if (!nv) return;
        *v = nv; *cap = nc;
    }
    snprintf((*v)[*n].rel, sizeof (*v)[*n].rel, "%s", rel);
    (*v)[*n].fp = fp;
    (*n)++;
}

/* rel as live_bits wants it: "T" a file in mods, "T\\C" a file in a folder, "T\\C\\*" something inside folder C */
static int live_snapshot(const char *root, LiveFp **out, int *cap)
{
    int n = 0;
    DIR *d = opendir(root);
    if (!d) return 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.' && (!de->d_name[1] || (de->d_name[1] == '.' && !de->d_name[2]))) continue;
        char p[MAX_PATH], rel[320];
        snprintf(p, sizeof p, "%s/%s", root, de->d_name);
        struct stat st;
        if (stat(p, &st) != 0) continue;
        if (!S_ISDIR(st.st_mode)) { fp_add(out, &n, cap, de->d_name, stat_fp(&st)); continue; }
        DIR *d2 = opendir(p);
        if (!d2) continue;
        struct dirent *e2;
        while ((e2 = readdir(d2)) != NULL) {
            if (e2->d_name[0] == '.' && (!e2->d_name[1] || (e2->d_name[1] == '.' && !e2->d_name[2]))) continue;
            char p2[MAX_PATH];
            snprintf(p2, sizeof p2, "%s/%s", p, e2->d_name);
            struct stat s2;
            if (stat(p2, &s2) != 0) continue;
            if (S_ISDIR(s2.st_mode)) {
                snprintf(rel, sizeof rel, "%s\\%s\\*", de->d_name, e2->d_name);
                fp_add(out, &n, cap, rel, tree_fp(p2, 0));
            } else {
                snprintf(rel, sizeof rel, "%s\\%s", de->d_name, e2->d_name);
                fp_add(out, &n, cap, rel, stat_fp(&s2));
            }
        }
        closedir(d2);
    }
    closedir(d);
    return n;
}

static LONG live_rel_bits(const char *rel)
{
    WCHAR w[340];
    const int n = MultiByteToWideChar(CP_UTF8, 0, rel, -1, w, 340);
    return n > 1 ? live_bits(w, n - 1) : 0;
}

static LONG live_diff(const LiveFp *a, int na, const LiveFp *b, int nb)
{
    LONG bits = 0;
    for (int i = 0; i < nb; i++) {                 /* new or changed */
        int k = 0;
        while (k < na && strcmp(a[k].rel, b[i].rel)) k++;
        if (k == na || a[k].fp != b[i].fp) bits |= live_rel_bits(b[i].rel);
    }
    for (int k = 0; k < na; k++) {                 /* gone */
        int i = 0;
        while (i < nb && strcmp(a[k].rel, b[i].rel)) i++;
        if (i == nb) bits |= live_rel_bits(a[k].rel);
    }
    return bits;
}

static void *live_thread(void *unused)
{
    (void)unused;
    char root[MAX_PATH];
    dc_posix_path(s_live_base, root, sizeof root);
    LiveFp *was = NULL, *now = NULL;
    int cw = 0, cn = 0;
    int nw = live_snapshot(root, &was, &cw);
    LONG pend = 0;
    ULONGLONG last = 0;
    for (;;) {
        Sleep(pend ? 250 : 1000);
        const int nn = live_snapshot(root, &now, &cn);
        const LONG b = live_diff(was, nw, now, nn);
        LiveFp *t = was; was = now; now = t;
        int tc = cw; cw = cn; cn = tc;
        nw = nn;
        if (b) { pend |= b; last = GetTickCount64(); continue; }
        if (pend && GetTickCount64() - last >= 700) { InterlockedOr(&s_live_mask, pend); pend = 0; }
    }
    return NULL;
}
#endif

static void live_start(const char *base)
{
    if (s_live || !env_on("DC_MODS_LIVE", 1)) return;
    snprintf(s_live_base, sizeof s_live_base, "%s", base);
    const size_t n = strlen(s_live_base);
    if (n > 3 && (s_live_base[n - 1] == '\\' || s_live_base[n - 1] == '/')) s_live_base[n - 1] = 0;
    const DWORD a = GetFileAttributesA(s_live_base);
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
        fprintf(stderr, "mods: no folder %s - nothing to watch\n", s_live_base);
        return;
    }
#ifdef _WIN32
    HANDLE t = CreateThread(NULL, 0, live_thread, NULL, 0, NULL);
    if (!t) return;
    SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL);
    CloseHandle(t);
#else
    pthread_t t;
    if (pthread_create(&t, NULL, live_thread, NULL) != 0) return;
    pthread_detach(t);
#endif
    s_live = 1;
    fprintf(stderr, "mods: changes in the mods folder are picked up while the game runs (DC_MODS_LIVE=0 - off)\n");
}

/* сектор прочитан приводом (cdrom.c): файл данных — подхват подождёт, пока игра не дочитает его (поток XA / STR — не ждёт) */
void dc_mods_note_read(uint32_t lba)
{
    if (!s_live) return;
    const DiscFile *f = find(dc_mods_virtual_home(lba));
    if (f && f->stream) return;
    s_data_tick = (LONGLONG)GetTickCount64();
}

int dc_mods_changed(void)
{
    if (!s_live_mask) return 0;                    /* обычный случай: одно чтение */
    if (s_live_force) return 1;                    /* 13.12.2026: a mode on or off - not waiting for the drive's quiet */
    return GetTickCount64() - (ULONGLONG)s_data_tick >= 500u;
}

/* 13.12.2026 (modes): build the view again at the drive's next idle moment (cdrom.c) - a mode went on or off; 0 - mods are off
 * (DC_MODS=0), nothing to wait for. dc_mods_reload_gen() grows by one with every reload done. */
int dc_mods_request_view(void)
{
    if (!env_on("DC_MODS", 1)) return 0;
    InterlockedOr(&s_live_mask, RL_VIEW);
    InterlockedExchange(&s_live_force, 1);
    return 1;
}

unsigned dc_mods_reload_gen(void) { return (unsigned)s_reload_gen; }

/* файлы игры, чей мод изменился (размер или время), появился или исчез, открываются заново; остальные не трогаются.
 * *big — у большой комнаты поменялись сектора или размер (запись таблицы файлов в RAM) */
static int files_rescan(const char *base, int *big)
{
    *big = 0;
    typedef struct { const char *cat; char name[32]; uint64_t stamp; } Seen;
    Seen *sv = NULL;
    int ns = 0, cs = 0;
    for (size_t c = 0; c < sizeof cats / sizeof cats[0]; c++) {
        char pat[MAX_PATH];
        snprintf(pat, sizeof pat, "%s%s\\*", base, cats[c]);
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || strlen(fd.cFileName) >= 32) continue;
            if (ns == cs) {
                const int nc = cs ? cs * 2 : 256;
                Seen *nv = (Seen *)realloc(sv, (size_t)nc * sizeof *nv);
                if (!nv) break;
                sv = nv; cs = nc;
            }
            sv[ns].cat = cats[c];
            snprintf(sv[ns].name, sizeof sv[ns].name, "%s", fd.cFileName);
            sv[ns].stamp = fd_stamp(&fd);
            ns++;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    int changed = 0;
    for (int i = 0; i < s_n; i++) {
        DiscFile *f = &s_f[i];
        uint64_t st = 0;
        for (int k = 0; k < ns && !st; k++)
            if (!strcmp(sv[k].cat, f->cat0) && !_stricmp(sv[k].name, f->name)) st = sv[k].stamp;
        for (int k = 0; k < ns && !st && f->old_cat; k++)
            if (!strcmp(sv[k].cat, f->old_cat) && !_stricmp(sv[k].name, f->name)) st = sv[k].stamp;
        if (st == f->stamp) continue;
        changed++;
        const int was = f->mode != M_NONE;
        const uint32_t ov = f->vnsec ? f->vlba : 0, osz = f->vnsec ? f->msize : 0;
        mod_open(f, base);
        if ((f->vnsec ? f->vlba : 0) != ov || (f->vnsec ? f->msize : 0) != osz) *big = 1;
        if (was && f->mode == M_NONE && !f->stamp) fprintf(stderr, "mods: %s\\%s is gone - the game's own file again\n", f->cat0, f->name);
    }
    free(sv);
    s_active = 0;
    for (int i = 0; i < s_n; i++) if (s_f[i].mode != M_NONE) s_active++;
    return changed;
}

void dc_mods_reload(void)
{
    InterlockedExchange(&s_live_force, 0);
    LONG m = InterlockedExchange(&s_live_mask, 0);
    if (!m) return;
    const ULONGLONG t0 = GetTickCount64();
    if (m & RL_VIEW) {                             /* 10.10: пакеты - сначала вид, потом загрузчики читают его */
        char was[MAX_PATH];
        mods_base(was, sizeof was);
        const int vr = view_prepare();
        char now[MAX_PATH];
        mods_base(now, sizeof now);
        if (strcmp(was, now) != 0 || vr == 2) m |= RL_ALL;   /* вид появился, пропал или пересобран: перечитать всё */
    }
    char base[MAX_PATH];
    mods_base(base, sizeof base);
    int nf = 0, big = 0;
    if (m & RL_FILES) nf = files_rescan(base, &big);
    if ((m & RL_EXE) || big) exe_reapply();      /* other\SLUS_009.22; запись таблицы файлов большой комнаты */
    if (m & (RL_SND | RL_MOV)) audio_movie_load(base);
    if (m & RL_MESH) { extern void dc_meshrep_reload(const char *mods); dc_meshrep_reload(base); }
    if (m & RL_FILES) { extern void dc_poly_opaque_dirty(void); dc_poly_opaque_dirty(); }   /* 13.11: пометки Opaque студии - заново (pt_renderer.c) */
    if (m & RL_TEX) { extern void dcvk_mods_reload(void); dcvk_mods_reload(); }
    if (m & RL_TEX) mapcol_load();               /* 22.12.2026: map screen colors */
    fprintf(stderr, "mods: picked up on the fly:%s%s%s%s%s%s%s - %d game file(s) changed, %u ms\n",
            (s_view_on && (m & RL_VIEW)) ? " packages" : "",
            (m & RL_FILES) ? " files" : "", (m & RL_EXE) ? " program" : "", (m & RL_MESH) ? " meshes" : "",
            (m & RL_TEX) ? " textures" : "", (m & RL_SND) ? " sounds" : "", (m & RL_MOV) ? " movies" : "", nf,
            (unsigned)(GetTickCount64() - t0));
    if (m & (RL_VIEW | RL_FILES | RL_MESH)) dc_store_mods_changed();      /* 25.12.2026: before the generation grows - whoever waits for it finds the new files */
    InterlockedIncrement(&s_reload_gen);
    dc_mods_layers_preload();
}

/* ======================================================================================================================
 * SOUNDS OF AN ENEMY OF ANOTHER STAGE (06.10.2026). Player: "the dinosaurs I added sound like other dinosaurs"; "make the sound
 * memory bigger". A sound effect is func_8005C9A4(actor, id): the entry 0x801FE900 + id*4 (b0: bank slot in bits 0-5, kind
 * in 6-7; b1 program; b2 priority / first tone; b3 voice / extra tones) and the header of that slot's bank from
 * 0x8009E538[slot] (tones of 24 bytes from +144, the sample's SPU address /8 at +22). Ids 0x30..0x8F are filled by the files
 * of the stage (bank slot 2, samples from 0x4D190), 0x90..0xDF by the room's (slot 3, from 0x65830). An enemy of another
 * stage calls the ids of ITS stage and room, and here they name ours. For a call from it - its code runs from a bank in the
 * memory for mods (the return address), or the actor is of a kind whose code does - the entry of its own place and its
 * bank's header go into the tables for the length of the call: the game picks the voice, pitch, envelope, volume and the
 * position itself; the voices whose start address is set meanwhile read their samples from an extended sound page (spu.c),
 * where its stage's and room's banks lie at their own addresses. The header copies live past the end of the bank's code
 * (bank + 0x18000.., the window is 0x18000). Where it came from: the Studio's note at bank + 0x1FF00 ("DCFKSND1", kind ->
 * room), else the room's kinds folders (mods\rooms\<ROOM>\kinds\<actor>_<SRCROOM>). A room without a bank of slot 2 (ST407)
 * takes its stage's from the nearest room of the stage before it that has one. DC_FK_SOUND=0 - off. */
#include "cpu_state.h"
extern void func_8005C9A4(CPUState *cpu);
extern const uint8_t *memory_mod_ptr(uint32_t phys, uint32_t len);
extern uint8_t *spu_xpage(int page);
extern void spu_xpage_capture(int page);
extern int dc_room_current(void);
extern const char *dc_room_name(int room);

#define FKS_BANK0   0x02E00000u           /* phys of bank 0; 128 KB each */
#define FKS_BANKSZ  0x20000u
#define FKS_NBANK   8
#define FKS_TAIL    0x18000u              /* past the window: the header copies */
#define FKS_NOTE    0x1FF00u              /* the Studio's note */
#define FKS_ROOMS   8                     /* source rooms at once = extended sound pages */

typedef struct {
    char     room[8];                     /* "ST603" */
    uint8_t  ent[256][4], have[256];      /* its entries 0x30..0xDF */
    uint32_t hdr[8];                      /* the game's address of its bank headers by slot (0 - none) */
} FkRoom;
static FkRoom s_fkr[FKS_ROOMS];           /* index + 1 = its extended sound page */
static int    s_nfkr;
static int    s_fkr_room = -1;            /* the room these were read for */

typedef struct {
    uint8_t sig[32];                      /* the bank's first bytes when it was read */
    int     state;                        /* 0 to read, 1 ready, -1 nothing usable */
    int     room_at;                      /* the room it was read in */
    int     nk;
    uint8_t kind[16];
    int8_t  ridx[16];                     /* kind -> s_fkr */
    int8_t  ridx0;                        /* any other caller of this bank */
} FkBank;
static FkBank s_fkb[FKS_NBANK];

typedef struct { uint32_t type, size, dest, param, off; } FkRec;
static int fks_records(const uint8_t *d, uint32_t n, FkRec *out, int cap)
{
    int k = 0;
    uint32_t pos = 0x800;
    for (uint32_t o = 0; o + 16u <= 0x800u && o + 16u <= n && k < cap; o += 16) {
        const uint32_t t = le32(d + o), sz = le32(d + o + 4), dest = le32(d + o + 8), par = le32(d + o + 12);
        if (t > 20 || sz == 0 || sz > n || pos + sz > n) break;
        out[k].type = t; out[k].size = sz; out[k].dest = dest; out[k].param = par; out[k].off = pos;
        k++;
        pos = (pos + sz + 2047u) & ~2047u;
    }
    return k;
}

/* a room file as the game reads it (with its mod); NULL - none */
static uint8_t *fks_file(const char *stem, uint32_t *n)
{
    DiscFile *f = find_stem(stem, ".DAT");
    if (!f) return NULL;
    uint8_t *d = read_game_file(f);
    if (d) *n = f->nsec * 2048u;
    return d;
}

/* ⭐ 21.11.2026: a game file whole, as the game reads it - with its mod; a room that grew past its place on the disc is read
 * from its own file, all of it (the game reads it from the sectors past the end of the disc). malloc'd, *n bytes; NULL - none.
 * For the Studio's room body (pt_renderer.c md_nm_scan): the room's script as it is in its file, not as the game has it in RAM
 * at the moment (it brings the room block in over several frames and rewrites its zones while it plays). */
uint8_t *dc_mods_game_file(const char *stem, const char *ext, uint32_t *n)
{
    DiscFile *f = (stem && ext && n && s_iso) ? find_stem(stem, ext) : NULL;
    if (!f) return NULL;
#ifdef DCME_RELEASE   /* ME 1.09 room edits: a room of the program is read like a file of the mods */
    const int big = s_active && f->mode == M_DATA && f->vnsec && (f->fp || f->mem);
#else
    const int big = s_active && f->mode == M_DATA && f->vnsec && f->fp;
#endif
    const uint32_t ns = big ? f->vnsec : f->nsec;
    uint8_t *d = ns ? (uint8_t *)malloc((size_t)ns * 2048u) : NULL;
    if (!d) return NULL;
    for (uint32_t i = 0; i < ns; i++) {
        uint8_t *s = d + (size_t)i * 2048u;
        if (big) { read_at(f, i * 2048u, s, 2048u); continue; }
        if (!iso_read_sector(s_iso, f->lba + i, s, 2048)) memset(s, 0, 2048);
        dc_mods_cooked(f->lba + i, s);
    }
    *n = ns * 2048u;
    return d;
}

/* ⭐ 28.11.2026, the player (slot 57, ST30B): «в студии для билда дверь в слоте 57. Я поправил зону.» His quicksave of the
 * room was made 27.11, before the edit. A quicksave keeps the room block (0x80100000: the script with the zones, the collision)
 * as the game read it then, so the door zone stayed the old one in RAM (x 4416..5200, z 512..1232 against 4180..5200,
 * 190..1232 in the file) and the door did not open from that slot: a new room file reaches RAM only when the game reads the
 * room again. Like the program data of the mods (05.10, savestate.c), the Studio's edits of the room block are written again
 * after a quick load: every byte of the block where the room's file (with its mod) differs from the disc's file and the save
 * holds something else. The bytes the game itself rewrites while it plays (zone flags; ST30B: 3 of 109452) are the disc's
 * in the file too, so they stay the save's. Only when the save's block is laid out as the file's (the same header: the Studio
 * moves a grown script or section to the end of the block and points the header there) and is that room (9 of 10 bytes the
 * same); only the part of the block the disc has (a section moved to the end: the game's own writes into it cannot be told
 * from the Studio's edits - left as the save has it, the log says how many bytes). Every room, every pack, no lists.
 * DC_QS_ROOM_EDITS=0 - as before (the save's block as it is). */
static uint32_t rq_lzss(const uint8_t *in, uint32_t nin, uint8_t *out, uint32_t cap)   /* LZSS of the game's loader (type 7) */
{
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

/* the room block of a room file - the block the game puts at 0x80100000 (type 7 - LZSS, type 0 - as is); malloc'd, *bn bytes */
static uint8_t *rq_block(const uint8_t *d, uint32_t n, uint32_t *bn)
{
    uint32_t pos = 0x800u;
    for (uint32_t o = 0; o + 16u <= 0x800u && o + 16u <= n; o += 16u) {
        const uint32_t t = le32(d + o), sz = le32(d + o + 4u), dest = le32(d + o + 8u);
        if (t > 20u || !sz || sz > n || pos + sz > n) break;
        if ((t == 7u || t == 0u) && dest == 0x80100000u) {
            uint8_t *b = (uint8_t *)malloc(0x100000u);
            if (!b) return NULL;
            uint32_t got = t == 7u ? rq_lzss(d + pos, sz, b, 0x100000u) : (sz < 0x100000u ? sz : 0x100000u);
            if (t == 0u) memcpy(b, d + pos, got);
            if (got <= 0x28u || le32(b + 0x1Cu) != 0x80100028u) { free(b); return NULL; }
            *bn = got;
            return b;
        }
        pos = (pos + sz + 2047u) & ~2047u;
    }
    return NULL;
}

/* 25.12.2026 (gpu_vk_lampride.inl): the room blocks at the start of the game, for a thread of its own - by handles of its own (the image opened once more, the mod's file opened here): the disc of the
 * game that runs is not touched. The rooms of the disc; which file of a room is in use (0 - the disc's, else the mod's: its time and size); its block into out (1 MB), how many bytes */
int dc_mods_room_codes(int *out, int cap)
{
    int n = 0;
    for (int i = 0; i < s_n && n < cap; i++) {
        const char *q = s_f[i].name; char *e = NULL;
        if (strlen(q) != 9 || q[0] != 'S' || q[1] != 'T' || _stricmp(q + 5, ".DAT")) continue;
        const long c = strtol(q + 2, &e, 16); if (e == q + 5 && c > 0) out[n++] = (int)c;
    }
    return n;
}
unsigned long long dc_mods_room_stamp(int room)
{
    char stem[16]; snprintf(stem, sizeof stem, "ST%03X", (unsigned)room);
    const DiscFile *f = find_stem(stem, ".DAT"); return f && s_active && f->mode == M_DATA ? (unsigned long long)f->stamp : 0ull;
}
void *dc_mods_iso_own(void)
{
    extern void *iso_open(const char *path); return s_image[0] ? iso_open(s_image) : NULL;
}
uint32_t dc_mods_room_block(void *iso, int room, uint8_t *out)
{
    char stem[16]; snprintf(stem, sizeof stem, "ST%03X", (unsigned)room);
    const DiscFile *f = find_stem(stem, ".DAT"); if (!f || !out) return 0;
    uint8_t *d = NULL; uint32_t n = 0, bn = 0;
#ifdef DCME_RELEASE   /* ME 1.09 room edits: its block at the start of the game (the lamps that ride with a lift, a boat) */
    if (s_active && f->mode == M_DATA && f->mem) {
        if ((d = (uint8_t *)malloc(f->msize)) != NULL) { memcpy(d, f->mem, f->msize); n = (uint32_t)f->msize; }
    } else
#endif
    if (s_active && f->mode == M_DATA) {
        char base[MAX_PATH], p[MAX_PATH + 64]; mods_base(base, sizeof base); snprintf(p, sizeof p, "%s%s\\%s", base, f->cat, f->name);
        FILE *fp = open_shared(p); long k = -1;
        if (fp && fseek(fp, 0, SEEK_END) == 0) k = ftell(fp);
        if (fp && k > 0 && fseek(fp, 0, SEEK_SET) == 0 && (d = (uint8_t *)malloc((size_t)k)) != NULL) n = (uint32_t)fread(d, 1, (size_t)k, fp);
        if (fp) fclose(fp);
    } else if (iso && f->nsec && (d = (uint8_t *)malloc((size_t)f->nsec * 2048u)) != NULL) {
        n = f->nsec * 2048u;
        for (uint32_t i = 0; i < f->nsec; i++) if (!iso_read_sector(iso, f->lba + i, d + (size_t)i * 2048u, 2048)) memset(d + (size_t)i * 2048u, 0, 2048);
    }
    uint8_t *b = d && n ? rq_block(d, n, &bn) : NULL;
    if (b) { if (bn > 0x100000u) bn = 0x100000u; memcpy(out, b, bn); } else bn = 0;
    free(b); free(d); return bn;
}

uint32_t dc_mods_room_edits_qs(void)
{
    static int on = -1;
    if (on < 0) {
        on = env_on("DC_QS_ROOM_EDITS", 1);
        fprintf(stderr, "mods: a quick load takes the Studio's edits of the room block (zones, script, collision) the save was made "
                        "before - the bytes where the room's file differs from the disc's: %s (DC_QS_ROOM_EDITS=0 off)\n", on ? "on" : "off");
    }
    uint8_t *ram = memory_get_ram_ptr();
    if (!on || !ram || !s_iso || !s_active) return 0;
    char stem[16];
    snprintf(stem, sizeof stem, "ST%03X", ((unsigned)ram[0xC12F1] << 8) | ram[0xC12F0]);
    DiscFile *f = find_stem(stem, ".DAT");
    if (!f || f->mode == M_NONE) return 0;                   /* no mod of this room: the save's block is the disc's */
    uint32_t nm = 0, np = 0, nd = 0, w = 0, tail = 0;
    uint8_t *m = dc_mods_game_file(stem, ".DAT", &nm);
    uint8_t *o = (uint8_t *)malloc((size_t)f->nsec * 2048u);
    if (o)
        for (uint32_t i = 0; i < f->nsec; i++)
            if (!iso_read_sector(s_iso, f->lba + i, o + (size_t)i * 2048u, 2048)) memset(o + (size_t)i * 2048u, 0, 2048);
    uint8_t *P = m ? rq_block(m, nm, &np) : NULL, *D = o ? rq_block(o, f->nsec * 2048u, &nd) : NULL;
    uint8_t *R = ram + 0x100000u;
    const char *why = NULL;
    if (!P || !D) why = "no room block in the file";
    else if (memcmp(R, P, 0x28u) != 0) why = "the save's block is laid out otherwise (its header is not the file's)";
    else {
        const uint32_t n = np < nd ? np : nd;
        uint32_t same = 0;
        for (uint32_t i = 0; i < n; i++) same += R[i] == P[i];
        if (same < n - n / 10u) why = "the save's block is not this room's";
        else {
            for (uint32_t i = 0; i < n; i++)
                if (P[i] != D[i] && R[i] != P[i]) { R[i] = P[i]; w++; }
            for (uint32_t i = n; i < np; i++) tail += R[i] != P[i];
        }
    }
    if (why) fprintf(stderr, "mods: quick load %s - the Studio's edits of the room block not taken: %s\n", stem, why);
    else {
        if (w) fprintf(stderr, "mods: quick load %s - %u bytes of the Studio's edits of the room block written over the save (made "
                               "before them)\n", stem, w);
        else fprintf(stderr, "mods: quick load %s - the save's room block already has the Studio's edits\n", stem);
        if (tail) fprintf(stderr, "mods: quick load %s - %u bytes past the disc's part of the block differ from the file, left as "
                                  "the save has them\n", stem, tail);
    }
    free(P); free(D); free(m); free(o);
    return w;
}

/* ⭐ 14.12.2026 - ORIGINAL LIGHT WITH THE DISC'S LAMPS (the player: «будет опция оригинальный свет... по сути, оригинальный свет
 * в игре»; GRAPHICS -> Lighting, gpu_vk_raster.cpp dc_light_mode). The game lights Regina and the creatures from the lamp table
 * of the room block: block header word 0 points at it, the game copies the pointer into ctx+348 when it reads the room and
 * reads the table through ctx+348 every frame (14.12, ST10D: a pointer written there is taken at once and kept). The Studio's
 * lamps of a room are that table in the room's file: a grown table is moved to the end of the block (header word 0 points
 * there, its old place is zeroed), a small edit is made in place. With Lighting: Original the game reads the disc's table:
 * moved - the disc's table goes back into its old place (zeros in the file there) and ctx+348 points at it; in place - the
 * disc's bytes over the table. With the other values the file's table again. Only in a room whose file has a mod and whose
 * table differs from the disc's, only while RAM holds the block of that file (its header) and ctx+348 points at one of the
 * two tables. Every room, every pack, no lists; a quick load or a door is the same check. DC_LIGHT_ORIG_TABLE=0 - off */
#define LT_MAXB (36u + 20u * 64u)
typedef struct {
    char stem[8];
    uint32_t key;                                  /* FNV of the RAM block header it was read for */
    int ok;                                        /* 1 - the file's table differs from the disc's and the disc's has a place */
    uint32_t da, ma, dn, mn;                       /* offsets in the block (header word 0 of the disc's / the file's), sizes */
    uint8_t hdr[0x28];                             /* the file's block header */
    uint8_t dt[LT_MAXB], mt[LT_MAXB], mz[LT_MAXB]; /* the disc's table, the file's table, the file's bytes at the disc's place */
} LtRoom;
static LtRoom s_lt;
static int s_lt_inplace = 0;                       /* the disc's bytes are written over the table in place (room s_lt.stem) */

static uint32_t lt_tsize(const uint8_t *t, uint32_t left)
{
    if (left < 36u) return 0;
    const uint32_t n = (uint32_t)(t[0] | (t[1] << 8)) + (uint32_t)(t[2] | (t[3] << 8));
    const uint32_t sz = 36u + 20u * n;
    return (n <= 64u && sz <= left) ? sz : 0;
}

static void lt_read(const char *stem, uint32_t key)
{
    memset(&s_lt, 0, sizeof s_lt);
    snprintf(s_lt.stem, sizeof s_lt.stem, "%s", stem);
    s_lt.key = key;
    s_lt_inplace = 0;
    DiscFile *f = find_stem(stem, ".DAT");
    if (!f || f->mode == M_NONE) return;                     /* no mod of this room: the disc's table */
    uint32_t nm = 0, np = 0, nd = 0;
    uint8_t *m = dc_mods_game_file(stem, ".DAT", &nm);
    uint8_t *o = (uint8_t *)malloc((size_t)f->nsec * 2048u);
    if (o)
        for (uint32_t i = 0; i < f->nsec; i++)
            if (!iso_read_sector(s_iso, f->lba + i, o + (size_t)i * 2048u, 2048)) memset(o + (size_t)i * 2048u, 0, 2048);
    uint8_t *P = m ? rq_block(m, nm, &np) : NULL, *D = o ? rq_block(o, f->nsec * 2048u, &nd) : NULL;
    if (P && D) {
        const uint32_t da = le32(D) - 0x80100000u, ma = le32(P) - 0x80100000u;
        const uint32_t dn = da < nd ? lt_tsize(D + da, nd - da) : 0u, mn = ma < np ? lt_tsize(P + ma, np - ma) : 0u;
        if (dn && mn && da + dn <= np && (dn != mn || memcmp(D + da, P + ma, dn) != 0)) {
            int place = 1;
            if (da != ma) {                                  /* moved: its old place is free in the file, apart from the new one */
                for (uint32_t i = 0; i < dn && place; i++) if (P[da + i]) place = 0;
                if (da < ma + mn && ma < da + dn) place = 0;
            } else if (dn > mn) place = 0;                   /* in place: the disc's table fits into the file's */
            if (place) {
                s_lt.ok = 1; s_lt.da = da; s_lt.ma = ma; s_lt.dn = dn; s_lt.mn = mn;
                memcpy(s_lt.hdr, P, 0x28u);
                memcpy(s_lt.dt, D + da, dn); memcpy(s_lt.mt, P + ma, mn); memcpy(s_lt.mz, P + da, dn);
            } else fprintf(stderr, "light: %s - the disc's lamp table has no free place in the block of the room's file, "
                                   "Original keeps the file's lamps\n", stem);
        }
    }
    free(P); free(D); free(m); free(o);
}

/* 29.12.2026 (Lighting: Shadows Only): the lamps of the room's file while the game reads the disc's (the tick below with 0) - pt_renderer.c glamp_read. at - where the game's pointer stands; NULL - one table for both. What the game has
 * changed in its table since it was read (a lamp put out, another colour, the common light) goes over to the same lamp of the file: by its set and its number in the set */
const uint8_t *dc_light_table_file(uint32_t at)
{
    static uint8_t t[LT_MAXB];
    const uint8_t *ram = memory_get_ram_ptr();
    if (!s_lt.ok || !ram || at != 0x100000u + s_lt.da || (s_lt.da == s_lt.ma && !s_lt_inplace)) return NULL;
    const uint8_t *now = ram + at, *d = s_lt.dt;
    if (memcmp(ram + 0x100000u, s_lt.hdr, 0x28u) || memcmp(now, d, 4)) return NULL;
    const uint32_t d1 = d[0] | (d[1] << 8), d2 = d[2] | (d[3] << 8), m1 = s_lt.mt[0] | (s_lt.mt[1] << 8), m2 = s_lt.mt[2] | (s_lt.mt[3] << 8);
    memcpy(t, s_lt.mt, s_lt.mn);
    for (uint32_t q = 4; q < 36u; q++) if (now[q] != d[q]) t[q] = now[q];
    for (uint32_t i = 0; i < d1 + d2; i++) {
        const uint32_t k = i < d1 ? i : i - d1, o = 36u + 20u * i, m = 36u + 20u * (i < d1 ? k : m1 + k);
        if (k < (i < d1 ? m1 : m2) && memcmp(now + o, d + o, 4)) memcpy(t + m, now + o, 4);
    }
    return t;
}

/* 29.12.2026. His words (the bot's run of the Original type, the boat ST612): "the weapon cases on the boat turn wrongly: they turn, but with the transform of the modern mode". The case there is a piece of the room its script spins by itself, and the room's file
 * of the Studio lays it flat on its place for the Modern view (another place, another height, turned on its side): in the Original view the same turn of the script made it tumble. A piece the script spins inside a zone of an item stands by the file in use with
 * Item View Modern and by the disc's file with Original: the place and the turn of its CREATE in the script, and of the piece itself if it stands already. Read once for a room; every room, no lists. DC_ITEM_ORIG_DISC=0 - by the file in use always, as before */
typedef struct { uint32_t gp, pc; int16_t at[3]; uint8_t slot, cam; } DcRoomMade;      /* pt_renderer.c */
int dc_room_script_made(const uint8_t *m, int room, DcRoomMade *out, int cap, uint8_t *moved);
int dc_room_script_spun(const uint8_t *m, uint8_t *how);
int dc_room_script_item_at(const uint8_t *m, int x, int z);
typedef struct { uint32_t pc, gp; uint8_t slot, how; int16_t d[6], m[6]; } ItPiece;      /* where its CREATE is in the block, whose; the axes it is spun about; place and turn: the disc's, the file's */
static struct { char stem[8]; uint32_t key; int n, now; uint8_t hdr[0x28]; ItPiece p[24]; } s_itd;
static void it_read(const char *stem, uint32_t key, int room)
{
    memset(&s_itd, 0, sizeof s_itd); snprintf(s_itd.stem, sizeof s_itd.stem, "%s", stem); s_itd.key = key; s_itd.now = -1;
    DiscFile *f = find_stem(stem, ".DAT");
    if (!f || f->mode == M_NONE) return;                     /* no mod of this room: the disc's pieces */
    uint32_t nm = 0, np = 0, nd = 0;
    uint8_t *m = dc_mods_game_file(stem, ".DAT", &nm), *o = (uint8_t *)malloc((size_t)f->nsec * 2048u);
    if (o) for (uint32_t i = 0; i < f->nsec; i++) if (!iso_read_sector(s_iso, f->lba + i, o + (size_t)i * 2048u, 2048)) memset(o + (size_t)i * 2048u, 0, 2048);
    uint8_t *P = m ? rq_block(m, nm, &np) : NULL, *D = o ? rq_block(o, f->nsec * 2048u, &nd) : NULL;
    uint8_t *mp = P ? (uint8_t *)calloc(1, 0x200000u) : NULL, *md = D ? (uint8_t *)calloc(1, 0x200000u) : NULL;
    if (mp && md) {
        memcpy(mp + 0x100000u, P, np < 0x100000u ? np : 0x100000u); memcpy(md + 0x100000u, D, nd < 0x100000u ? nd : 0x100000u); memcpy(s_itd.hdr, P, 0x28u);
        static DcRoomMade A[512], B[512]; uint8_t mv[64], how[64];
        const int na = dc_room_script_spun(md, how) ? dc_room_script_made(md, room, A, 512, mv) : 0, nb = na ? dc_room_script_made(mp, room, B, 512, mv) : 0;
        for (int i = 0; i < nb && s_itd.n < 24; i++) {
            if (B[i].slot >= 36 || !how[B[i].slot]) continue;
            int k = 0, j = 0; for (int q = 0; q < i; q++) k += B[q].slot == B[i].slot && B[q].gp == B[i].gp;      /* the same command of the disc's: the k-th of this slot and group */
            for (; j < na; j++) if (A[j].slot == B[i].slot && A[j].gp == B[i].gp && !k--) break;
            if (j >= na || !memcmp(mp + B[i].pc + 12u, md + A[j].pc + 12u, 12) || !dc_room_script_item_at(md, A[j].at[0], A[j].at[2])) continue;
            ItPiece *t = &s_itd.p[s_itd.n++]; t->pc = B[i].pc - 0x100000u; t->gp = B[i].gp; t->slot = B[i].slot; t->how = how[B[i].slot];
            memcpy(t->d, md + A[j].pc + 12u, 12); memcpy(t->m, mp + B[i].pc + 12u, 12);
            fprintf(stderr, "item view: %s slot %d grp %06X, spun by the script in the zone of an item: the disc has it at %d %d %d turned %d %d %d, the mod's file at %d %d %d turned %d %d %d - Original goes by the disc's (DC_ITEM_ORIG_DISC=0 - as before)\n",
                    stem, t->slot, t->gp, t->d[0], t->d[1], t->d[2], t->d[3], t->d[4], t->d[5], t->m[0], t->m[1], t->m[2], t->m[3], t->m[4], t->m[5]);
        }
    }
    free(mp); free(md); free(P); free(D); free(m); free(o);
}
void dc_items_disc_tick(int orig)      /* main.cpp dc_items_tick, once a frame, before the items of the Modern view are laid */
{
    static int on = -1; if (on < 0) on = env_on("DC_ITEM_ORIG_DISC", 1);
    uint8_t *ram = memory_get_ram_ptr(); const uint8_t *sp = memory_get_scratchpad_ptr();
    if (!on || !ram || !sp || !s_iso || !s_active || ram[0xB7878] != 3) return;
    const uint32_t ctx = le32(sp) & 0x1FFFFFu; if (ctx < 0x10000u || ctx + 0x9000u > 0x200000u) return;
    uint8_t *R = ram + 0x100000u; const int room = ((int)ram[0xC12F1] << 8) | ram[0xC12F0]; char stem[16];
    uint32_t key = 0x811C9DC5u; for (uint32_t i = 0; i < 0x28u; i++) key = (key ^ R[i]) * 16777619u;
    snprintf(stem, sizeof stem, "ST%03X", (unsigned)room);
    if (key != s_itd.key || strcmp(stem, s_itd.stem)) it_read(stem, key, room);
    if (!s_itd.n || memcmp(R, s_itd.hdr, 0x28u)) return;
    int put = 0;
    for (int i = 0; i < s_itd.n; i++) {
        const ItPiece *t = &s_itd.p[i]; const int16_t *want = orig ? t->d : t->m, *other = orig ? t->m : t->d;
        uint8_t *q = R + t->pc + 12u; if (!memcmp(q, other, 12)) { memcpy(q, want, 12); put++; } else if (memcmp(q, want, 12)) continue;      /* neither: somebody else's */
        uint8_t *e = ram + ctx + 0x7CDCu + 136u * t->slot; if (!(e[48] & 1) || (le32(e + 60) & 0x1FFFFFu) != t->gp) continue;
        int16_t p[3], r[3]; memcpy(p, e + 32, 6); memcpy(r, e + 40, 6);
        int so = !memcmp(p, other, 6), sw = !memcmp(p, want, 6);      /* the piece that stands: by its place and by the turn about the axes the script does not spin it about */
        for (int k = 0; k < 3; k++) if (!(t->how & (1 << k))) { so &= ((r[k] - other[3 + k]) & 4095) == 0; sw &= ((r[k] - want[3 + k]) & 4095) == 0; }
        if (!so || sw) continue;
        for (int k = 0; k < 3; k++) r[k] = (int16_t)(r[k] + want[3 + k] - other[3 + k]);
        memcpy(e + 32, want, 6); memcpy(e + 40, r, 6); put++;
    }
    if (put && s_itd.now != orig) { s_itd.now = orig; static long n = 0; if (++n <= 40) fprintf(stderr, "item view: %s - the pieces of the items stand by %s\n", stem, orig ? "the disc's file (Original)" : "the mod's file (Modern)"); }
}

void dc_light_table_tick(int mode)
{
    static int on = -1;
    if (on < 0) {
        on = env_on("DC_LIGHT_ORIG_TABLE", 1);
        fprintf(stderr, "light: Lighting Original - Regina and the creatures lit by the lamps of the disc's room, not of its "
                        "mod: %s (DC_LIGHT_ORIG_TABLE=0 off)\n", on ? "on" : "off");
    }
    uint8_t *ram = memory_get_ram_ptr();
    const uint8_t *sp = memory_get_scratchpad_ptr();
    if (!on || !ram || !sp || !s_iso || !s_active) return;
    if (ram[0xB7878] != 3) return;                           /* the world (not a door, a load, a menu) */
    const uint32_t ctx = le32(sp) & 0x1FFFFFu;
    if (ctx < 0x10000u || ctx + 352u > 0x200000u) return;
    uint8_t *R = ram + 0x100000u;
    const uint32_t p = le32(ram + ctx + 348u);
    if (mode != 0 && p == le32(R) && !s_lt_inplace) return;  /* the game's own table and nothing written: nothing to do */
    char stem[16];
    snprintf(stem, sizeof stem, "ST%03X", ((unsigned)ram[0xC12F1] << 8) | ram[0xC12F0]);
    uint32_t key = 0x811C9DC5u;
    for (uint32_t i = 0; i < 0x28u; i++) key = (key ^ R[i]) * 16777619u;
    if (strcmp(stem, s_lt.stem) || key != s_lt.key) lt_read(stem, key);
    if (!s_lt.ok || memcmp(R, s_lt.hdr, 0x28u)) return;
    const uint32_t DA = 0x80100000u + s_lt.da, MA = 0x80100000u + s_lt.ma;
    uint8_t *rd = R + s_lt.da;
    int now = -1;                                            /* 0 - the disc's lamps now, 1 - the file's */
    if (s_lt.da != s_lt.ma) {
        if (mode == 0) {
            if (p != MA && p != DA) return;                  /* the pointer is somebody else's */
            if (memcmp(rd, s_lt.dt, s_lt.dn)) {
                if (memcmp(rd, s_lt.mz, s_lt.dn)) return;    /* the place holds other bytes now: leave it */
                memcpy(rd, s_lt.dt, s_lt.dn);
            }
            if (p != DA) { volatile uint32_t *w = (volatile uint32_t *)(ram + ctx + 348u); *w = DA; }
            now = 0;
        } else {
            if (p != DA) return;
            { volatile uint32_t *w = (volatile uint32_t *)(ram + ctx + 348u); *w = MA; }
            if (!memcmp(rd, s_lt.dt, s_lt.dn)) memcpy(rd, s_lt.mz, s_lt.dn);
            now = 1;
        }
    } else {
        if (p != MA) return;
        if (mode == 0) {
            if (memcmp(rd, s_lt.dt, s_lt.dn)) {
                if (memcmp(rd, s_lt.mt, s_lt.mn)) return;    /* neither table: the game changed it, leave it */
                memcpy(rd, s_lt.dt, s_lt.dn);
            }
            s_lt_inplace = 1;
            now = 0;
        } else {
            if (!memcmp(rd, s_lt.dt, s_lt.dn) && memcmp(rd, s_lt.mt, s_lt.mn)) memcpy(rd, s_lt.mt, s_lt.mn);
            s_lt_inplace = 0;
            now = 1;
        }
    }
    static char said[16] = "";
    static int said_now = -1;
    if (now >= 0 && (now != said_now || strcmp(said, stem))) {
        said_now = now; snprintf(said, sizeof said, "%s", stem);
        const unsigned dl = (unsigned)((s_lt.dt[0] | (s_lt.dt[1] << 8)) + (s_lt.dt[2] | (s_lt.dt[3] << 8)));
        const unsigned ml = (unsigned)((s_lt.mt[0] | (s_lt.mt[1] << 8)) + (s_lt.mt[2] | (s_lt.mt[3] << 8)));
        if (now == 0) fprintf(stderr, "light: %s - Lighting Original: the disc's lamp table (%u lamps) at %08X %s, not the mod's "
                                      "(%u lamps)\n", stem, dl, DA, s_lt.da != s_lt.ma ? "in its old place" : "in place", ml);
        else fprintf(stderr, "light: %s - the mod's lamp table again (%u lamps at %08X)\n", stem, ml, MA);
    }
}

/* the sound records of one file into R: what = 1 the room's own (every slot 2/3 and every entry), 2 only the stage's part
 * (slot 2 bank and the entries 0x30..0x8F); 1 - it had a slot 2 bank */
static int fks_take(FkRoom *R, int page, const uint8_t *d, uint32_t n, uint32_t tail_phys, int what)
{
    FkRec rec[64];
    const int nr = fks_records(d, n, rec, 64);
    uint8_t *pg = spu_xpage(page);
    uint8_t *tail = (uint8_t *)memory_mod_ptr(tail_phys, 0x1C00u);
    int had2 = 0;
    for (int i = 0; i < nr; i++) {
        const FkRec *r = &rec[i];
        const uint32_t slot = (r->param >> 16) & 0xFFu;
        if (r->type == 0 && r->dest >= 0x801FE9C0u && r->dest < 0x801FEC80u) {
            const uint32_t id0 = (r->dest - 0x801FE900u) / 4u;
            for (uint32_t k = 0; k < r->size / 4u; k++) {
                const uint32_t id = id0 + k;
                if (id < 0x30u || id > 0xDFu || (what == 2 && id > 0x8Fu)) continue;
                memcpy(R->ent[id], d + r->off + k * 4u, 4);
                R->have[id] = 1;
            }
        } else if (r->type == 3 && (slot == 2 || (slot == 3 && what == 1)) && r->size <= 0xE00u && tail) {
            memcpy(tail + (slot == 2 ? 0u : 0xE00u), d + r->off, r->size);
            R->hdr[slot] = 0x80000000u | (tail_phys + (slot == 2 ? 0u : 0xE00u));
            if (slot == 2) had2 = 1;
        } else if (r->type == 4 && (slot == 2 || (slot == 3 && what == 1)) && pg && r->dest + r->size <= 0x80000u) {
            memcpy(pg + r->dest, d + r->off, r->size);
        }
    }
    return had2;
}

/* s_fkr index of a source room (read now if new); -1 - cannot */
static int fks_room(const char *room, uint32_t tail_phys)
{
    for (int i = 0; i < s_nfkr; i++) if (same_name(s_fkr[i].room, room)) return i;
    if (s_nfkr >= FKS_ROOMS || strlen(room) != 5) return -1;
    uint32_t n = 0;
    uint8_t *d = fks_file(room, &n);
    if (!d) { fprintf(stderr, "fksound: %s is not on the disc\n", room); return -1; }
    FkRoom *R = &s_fkr[s_nfkr];
    memset(R, 0, sizeof *R);
    snprintf(R->room, sizeof R->room, "%s", room);
    uint8_t *pg = spu_xpage(s_nfkr + 1);
    if (pg) memset(pg, 0, 0x80000u);
    int had2 = fks_take(R, s_nfkr + 1, d, n, tail_phys, 1);
    free(d);
    char from[8] = "";
    if (!had2) {                                  /* its stage's bank is loaded by another room of the stage */
        const int me = (int)strtol(room + 3, NULL, 16);
        for (int step = 1; step < 0x40 && !had2; step++)
            for (int dir = -1; dir <= 1 && !had2; dir += 2) {
                const int o = me + dir * step;
                if (o < 0 || o > 0xFF) continue;
                char cand[8];
                snprintf(cand, sizeof cand, "ST%c%02X", room[2], o);
                uint32_t m = 0;
                uint8_t *e = fks_file(cand, &m);
                if (!e) continue;
                FkRec rec[64];
                const int nr = fks_records(e, m, rec, 64);
                int has = 0;
                for (int i = 0; i < nr; i++) if (rec[i].type == 3 && ((rec[i].param >> 16) & 0xFFu) == 2u) has = 1;
                if (has) { had2 = fks_take(R, s_nfkr + 1, e, m, tail_phys, 2); snprintf(from, sizeof from, "%s", cand); }
                free(e);
            }
    }
    int ne = 0;
    for (int id = 0x30; id <= 0xDF; id++) ne += R->have[id];
    fprintf(stderr, "fksound: sounds of %s - %d entries, banks: stage %s, room %s; extended sound page %d\n", room, ne,
            R->hdr[2] ? (from[0] ? from : "its own") : "none", R->hdr[3] ? "its own" : "none", s_nfkr + 1);
    return s_nfkr++;
}

/* the stage of a bank: its first bytes are STn.BIN's */
static int fks_bank_stage(const uint8_t *bank)
{
    for (int s = 1; s <= 9; s++) {
        char nm[8];
        snprintf(nm, sizeof nm, "ST%d", s);
        DiscFile *f = find_stem(nm, ".BIN");
        if (!f) continue;
        uint8_t *d = read_game_file(f);
        if (!d) continue;
        const int same = f->size >= 0x800u && !memcmp(d, bank, 0x800);
        free(d);
        if (same) return s;
    }
    return 0;
}

/* read the sounds of bank k for this room */
static void fks_bank_read(int k)
{
    FkBank *B = &s_fkb[k];
    const uint32_t bphys = FKS_BANK0 + (uint32_t)k * FKS_BANKSZ;
    const uint8_t *bank = memory_mod_ptr(bphys, FKS_BANKSZ);
    B->state = -1; B->nk = 0; B->ridx0 = -1;
    if (!bank) return;
    const int cur = dc_room_current();
    if (cur != s_fkr_room) { s_nfkr = 0; s_fkr_room = cur; }
    B->room_at = cur;
    int local = 0;                                /* header copies of this bank: 0x1C00 each past its window */
    const uint8_t *note = bank + FKS_NOTE;
    if (!memcmp(note, "DCFKSND1", 8)) {
        const int n = note[8] > 15 ? 15 : note[8];
        for (int i = 0; i < n && local < 4; i++) {
            const uint8_t *e = note + 16 + i * 16;
            char room[16];
            memcpy(room, e + 2, 14); room[14] = 0;
            int ri = -1;
            for (int j = 0; j < B->nk; j++) if (B->ridx[j] >= 0 && same_name(s_fkr[B->ridx[j]].room, room)) ri = B->ridx[j];
            if (ri < 0) ri = fks_room(room, bphys + FKS_TAIL + (uint32_t)(local++) * 0x1C00u);
            if (ri < 0) continue;
            B->kind[B->nk] = e[0]; B->ridx[B->nk] = (int8_t)ri; B->nk++;
            if (B->ridx0 < 0) B->ridx0 = (int8_t)ri;
        }
    } else {                                      /* built before the note: the room's kinds folders say where from */
        const char *mods = dc_mods_dir();
        const int st = fks_bank_stage(bank);
        if (mods && st) {
            char pat[MAX_PATH];
            snprintf(pat, sizeof pat, "%srooms\\%s\\kinds\\*", mods, dc_room_name(cur));
            WIN32_FIND_DATAA fd;
            HANDLE h = FindFirstFileA(pat, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
                    const char *u = strrchr(fd.cFileName, '_');
                    if (!u || strlen(u + 1) != 5 || toupper((unsigned char)u[1]) != 'S' || u[3] != '0' + st) continue;
                    B->ridx0 = (int8_t)fks_room(u + 1, bphys + FKS_TAIL);
                } while (B->ridx0 < 0 && FindNextFileA(h, &fd));
                FindClose(h);
            }
        }
        if (B->ridx0 < 0) fprintf(stderr, "fksound: bank %d (stage %d) - no note and no kinds folder, its sounds stay the room's\n", k, st);
    }
    if (B->ridx0 >= 0) B->state = 1;
}

static int fks_on(void) { static int on = -1; if (on < 0) on = env_on("DC_FK_SOUND", 1); return on; }

/* does the room's stage table run a kind from bank k */
static int fks_bank_used(const uint8_t *ram, int k)
{
    const uint32_t tab = le32(ram + 0xB56F0u) & 0x1FFFFFu;
    if (tab < 0x10000u || tab + 128u > 0x200000u) return 0;
    const uint32_t lo = FKS_BANK0 + (uint32_t)k * FKS_BANKSZ;
    for (int i = 0; i < 32; i++) {
        const uint32_t fn = le32(ram + tab + (uint32_t)i * 4u) & 0x1FFFFFFFu;
        if (fn >= lo && fn < lo + FKS_BANKSZ) return 1;
    }
    return 0;
}

/* ===== ENEMIES STAND DOWN IN A SCENE OF A ROOM OF MODS (07.10.2026) ===================================================
 * Player: "in my room the skip of the scene skips one shot and stops; without the dinosaurs it works". A sequence puts its
 * own bits into GS+64 (func_8001E2D4 / E558 / F860, the mask of the sequence): the Gail scene of ST10D puts 0x804 - no bit
 * 1 ("the enemies stand down", tested by the raptor func_8002FAAC, func_80022688 and the kinds of the stages), as that room
 * had no enemies. The pteranodon the player added dived at her mid-dialogue (measured: her mode 4 -> 2 by its code), the
 * sequence broke off (0x800 gone) and the skip ended on it. In a room read from mods, while the script leads her (her mode
 * 4) the enemies read bit 1 as set - only what they read (dirty_ram_interp.c LW, hooks at 0x8002269C and
 * 0x8002FAEC), RAM keeps the game's value, so a quick save in the middle keeps nothing of it. DC_SCENE_STANDDOWN=0 - off. */
volatile int g_dc_standdown = 0;
static void standdown_tick(void)
{
    static int on = -1, room = -2, modded = 0;
    if (on < 0) on = env_on("DC_SCENE_STANDDOWN", 0);   /* 07.10: off - not the game's own rule (player: only the game's logic) */
    const uint8_t *ram = memory_get_ram_ptr();
    if (!on || !ram) { g_dc_standdown = 0; return; }
    const int cur = dc_room_current();
    if (cur != room) {
        room = cur;
        DiscFile *f = cur >= 0 ? find_stem(dc_room_name(cur), ".DAT") : NULL;
        modded = f && f->mode != M_NONE;
    }
    const uint32_t gs64 = le32(ram + 0xB7890u);
    /* her mode 4 - the script leads her (the Gail scene: 0x804 and mode 4). Not GS+64 0x800: the game puts it for every
     * hit reaction too (mode 2), and the enemies froze after each hit */
    const int seq = ram[0xB92C8] == 4;
    const int was = g_dc_standdown;
    g_dc_standdown = modded && seq && !(gs64 & 2u);
    if (g_dc_standdown != was) {
        static int n = 0;
        if (++n <= 40)
            fprintf(stderr, "standdown: %s - the enemies %s (room of mods, GS+64 %08X, her mode %d)\n", g_dc_standdown ? "a sequence runs" :
                    "the sequence is over", g_dc_standdown ? "stand down" : "are free again", (unsigned)gs64, ram[0xB92C8]);
    }
}

void dc_fk_sound_tick(void)
{
    standdown_tick();
    {   /* 07.10.2026: the handler slots of Regina's special modes - their per-family copies are of one room */
        extern void dc_fk_gsv_reset(void);
        static int gs_room = -2;
        const int rm = dc_room_current();
        if (rm != gs_room) { gs_room = rm; dc_fk_gsv_reset(); }
    }
    if (!fks_on()) return;
    const uint8_t *ram = memory_get_ram_ptr();
    if (!ram) return;
    static int quiet[FKS_NBANK];
    const int cur = dc_room_current();
    for (int k = 0; k < FKS_NBANK; k++) {
        FkBank *B = &s_fkb[k];
        const uint8_t *p = memory_mod_ptr(FKS_BANK0 + (uint32_t)k * FKS_BANKSZ, 32);
        if (!p) return;
        if (memcmp(p, B->sig, 32) || (B->state != 0 && B->room_at != cur)) {
            memcpy(B->sig, p, 32);
            B->state = 0;
            quiet[k] = 0;
            continue;
        }
        /* read while the room settles: the bank and the table are written by the room's load */
        if (B->state == 0 && ++quiet[k] >= 30 && fks_bank_used(ram, k)) fks_bank_read(k);
    }
}

/* ⭐ 21.11.2026 вечер (r) (игрок: «При входе и выходе из карты 2 раза проигрываются звуки, типа входа и выхода»). Кнопка карты
 * (main.cpp dc_map_button) ведёт игру через инвентарь двумя нажатиями в каждую сторону (○ и Cross на MAP; △ и △), и каждое игра
 * озвучивает. Пока кнопка ведёт, main.cpp держит g_dc_se_gate: 1 - звучит первый звук интерфейса (объект 0) открытия или выбора
 * (не 1 «назад»), 2 - первый «назад / закрыть» (1); после него (3) и все остальные звуки интерфейса этих шагов молчат. 0 - как
 * было. DC_MAP_ONE_SOUND=0 (main.cpp) - ворота не ставятся. */
volatile int g_dc_se_gate = 0;
int dc_fk_sound(CPUState *cpu)
{
    static int in = 0;
    if (in) return 0;
    if (g_dc_se_gate && cpu->gpr[4] == 0) {            /* звук интерфейса, пока кнопка карты ведёт игру */
        const uint32_t sid = cpu->gpr[5] & 0xFFFFu;
        static int nl = 0;
        if ((g_dc_se_gate == 1 && sid != 1u) || (g_dc_se_gate == 2 && sid == 1u)) {
            g_dc_se_gate = 3;
            if (nl < 60) { nl++; fprintf(stderr, "map button: the game's interface sound %u plays (the one of this transition)\n", (unsigned)sid); }
        } else {
            if (nl < 60) { nl++; fprintf(stderr, "map button: the game's interface sound %u of a step through the inventory - silent\n", (unsigned)sid); }
            return 1;
        }
    }
#ifndef DCME_RELEASE
    /* 19.11.2026 (слот 6, звуки инвентаря): DC_SE_LOG=1 - каждый вызов звука игры func_8005C9A4 (номер, объект, кто зовёт) в
     * журнал, первые 3000 */
    { static int lg = -1, n = 0;
      if (lg < 0) { const char *e = getenv("DC_SE_LOG"); lg = (e && *e == '1') ? 1 : 0; }
      if (lg && n < 3000) {
          extern uint64_t s_frame_count;
          n++;
          fprintf(stderr, "se: id %u obj %08X ra %08X f=%llu\n", (unsigned)(cpu->gpr[5] & 0xFFFFu), (unsigned)cpu->gpr[4],
                  (unsigned)cpu->gpr[31], (unsigned long long)s_frame_count);
      } }
#endif
    if (!fks_on()) return 0;
    const uint32_t id = cpu->gpr[5] & 0xFFu;
    if (id < 0x30u || id > 0xDFu) return 0;
    uint8_t *ram = memory_get_ram_ptr();
    if (!ram) return 0;
    int k = -1, kind = -1;
    const uint32_t a0 = cpu->gpr[4] & 0x1FFFFFFFu;
    if (a0 >= 0xB7ACCu && a0 < 0xB7ACCu + 10u * 608u && (a0 - 0xB7ACCu) % 608u == 0u) {
        kind = ram[a0 + 39];
        const uint32_t tab = le32(ram + 0xB56F0u) & 0x1FFFFFu;
        if (tab >= 0x10000u && tab + 128u <= 0x200000u && kind < 32) {
            const uint32_t fn = le32(ram + tab + (uint32_t)kind * 4u) & 0x1FFFFFFFu;
            if (fn >= FKS_BANK0 && fn < FKS_BANK0 + FKS_NBANK * FKS_BANKSZ) k = (int)((fn - FKS_BANK0) / FKS_BANKSZ);
        }
    }
    if (k < 0) {
        const uint32_t ra = cpu->gpr[31] & 0x1FFFFFFFu;
        if (ra >= FKS_BANK0 && ra < FKS_BANK0 + FKS_NBANK * FKS_BANKSZ) k = (int)((ra - FKS_BANK0) / FKS_BANKSZ);
    }
    if (k < 0) return 0;
    FkBank *B = &s_fkb[k];
    if (B->state == 0 || B->room_at != dc_room_current()) {
        const uint8_t *p = memory_mod_ptr(FKS_BANK0 + (uint32_t)k * FKS_BANKSZ, 32);
        if (p) memcpy(B->sig, p, 32);
        fks_bank_read(k);
    }
    if (B->state != 1) return 0;
    int ri = B->ridx0;
    for (int i = 0; i < B->nk; i++) if (B->kind[i] == kind) ri = B->ridx[i];
    if (ri < 0 || ri >= s_nfkr) return 0;
    const FkRoom *R = &s_fkr[ri];
    if (!R->have[id]) return 0;                   /* its place has no such sound: as the room has it */
    const uint8_t *e = R->ent[id];
    const uint32_t slot = e[0] & 0x3Fu;
    if ((e[0] >> 6) == 2u && (slot >= 8u || !R->hdr[slot])) return 0;
    uint8_t keep_e[4], keep_t[4];
    const uint32_t ea = 0x1FE900u + id * 4u, ta = 0x9E538u + (slot & 7u) * 4u;
    memcpy(keep_e, ram + ea, 4);
    memcpy(keep_t, ram + ta, 4);
    memcpy(ram + ea, e, 4);
    if (slot < 8u && R->hdr[slot]) { const uint32_t h = R->hdr[slot]; memcpy(ram + ta, &h, 4); }
    {   static int lg = -1; static int nlog = 0;
        if (lg < 0) lg = env_on("DC_FK_SOUND_LOG", 0);
        if (lg && nlog < 400) { nlog++;
            fprintf(stderr, "fksound: actor %05X kind %d bank %d id %02X -> %s entry %02X%02X%02X%02X\n", (unsigned)a0, kind, k,
                    (unsigned)id, R->room, e[0], e[1], e[2], e[3]); } }
    spu_xpage_capture(ri + 1);
    in = 1;
    func_8005C9A4(cpu);
    in = 0;
    spu_xpage_capture(0);
    memcpy(ram + ea, keep_e, 4);
    memcpy(ram + ta, keep_t, 4);
    return 1;
}
