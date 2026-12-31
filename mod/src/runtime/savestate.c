/* ============================================================================
 * savestate.c — emulator-style quicksave/quickload (see savestate.h).
 * ----------------------------------------------------------------------------
 * Why the capture point is a dispatch boundary: the recompiled code never
 * materializes the guest PC mid-function (host call stack mirrors the MIPS
 * call stack), but at psx_dispatch the target IS the guest PC of a function
 * entry about to run. Saving there means restore can re-enter that function
 * natively; everything above it on the MIPS stack resumes by following $ra
 * through the interpreter, which calls back into compiled code at every
 * JAL/JALR — so steady-state speed returns within a frame.
 *
 * File layout (little-endian, fixed order, version-gated):
 *   SsHeader, cpu block, then each module's own field list.
 * ========================================================================== */
#include "savestate.h"
#include <string.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#include <sys/stat.h>
#endif

extern int  psx_get_in_exception(void);
extern void sw_batch_flush(void);
extern uint64_t psx_cycle_count;
extern int g_psx_dispatch_depth;
extern void dc_osd(const char* fmt, ...);   /* main.cpp: on-screen debug toast */

volatile int g_savestate_pending = 0;
jmp_buf g_savestate_jmpbuf;
int     g_savestate_anchor_armed = 0;
int  g_ss_delivlog = 0;   /* interrupts.c: log next N exception deliveries */
char g_ss_delivtag = '?';
int  g_ss_walkprobe = 0;  /* dirty_ram_interp.c: probe kernel IRQ-chain walk */
/* 17.09.2026 вечер (поиск мусора, тормозящего игру): пробы клина сейва писали в журнал 4000 строк istatrd/walk и
 * 400 строк exc на КАЖДУЮ загрузку и сохранение — около 0.1 с записи подряд сразу после Del. Клин давно починен,
 * пробы выключены. DC_SS_WALKPROBE=4000 / DC_SS_DELIVLOG=400 — как было. */
static int ss_probe_env(const char *name) { const char *e = getenv(name); return e ? atoi(e) : 0; }

#define SS_MAGIC   0x53534344u   /* 'DCSS' */
#define SS_VERSION 1u

/* Post-save / post-load dispatch-stream tracing (DC_SS_TRACE=n). */
#define SS_REQ_TRACE 4
static int  s_dtrace_n = 0;
static char s_dtrace_tag = '?';

typedef struct SsHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t resume_pc;      /* dispatch target captured at save time */
    uint32_t reserved;
} SsHeader;

void ss_bytes(PsxSaveCtx* c, void* p, size_t n) {
    if (c->error) return;
    if (c->loading) {
        if (fread(p, 1, n, c->f) != n) c->error = 1;
    } else {
        if (fwrite(p, 1, n, c->f) != n) c->error = 1;
    }
}

/* 18.10.2026 (разбор кода): безопасная запись файлов игрока - квиксейвов, карты памяти (memcard.c), dc_user.cfg
 * (dc_settings.c). Прежде квиксейв удалял старый файл и только потом переименовывал новый (выход или сбой между ними -
 * слот пуст), не проверял закрытие файла (полный диск всплывает именно там - писалось «Saved», а слот битый), а карта и
 * настройки открывались "w" прямо поверх старого файла и стирали его ещё до записи. Теперь: новый файл рядом, данные
 * доводятся до диска, подмена одной операцией - до неё на месте старый целый файл. */
int dc_file_finish(FILE* f) {
    int ok = !ferror(f) && fflush(f) == 0;
#ifdef _WIN32
    if (ok && _commit(_fileno(f)) != 0) ok = 0;
#endif
    if (fclose(f) != 0) ok = 0;
    return ok;
}
int dc_replace_file(const char* tmp, const char* dst) {
#ifdef _WIN32
    /* только что закрытый файл антивирус или индексатор держат доли секунды - несколько попыток */
    for (int i = 0; i < 25; i++) {
        if (MoveFileExA(tmp, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 1;
        Sleep(20);
    }
    return 0;
#else
    return rename(tmp, dst) == 0;
#endif
}

/* QUICKSAVE SLOTS (2026-08-23 night, player: "скажи как переключать все
 * квиксейвы"). Slot 0 keeps the original name so every existing file and the
 * DC_AUTOLOAD harness still work; slots 1..49 are quicksave1.dcss ... The
 * current slot is switched in game with PageUp / PageDown (see main.cpp) and
 * can be preset with DC_SS_SLOT. DC_SS_FILE still overrides everything. */
static int s_ss_slot = -1;
/* 22.09.2026 (игрок): «увеличь количество ячеек для квик сейва до 20» — слоты 0..19 (quicksave10..19.dcss — новые
 * файлы, старые имена те же). DC_SS_SLOTS=10 — как было.
 * 01.10.2026 вечер (игрок): «расширь количество квик сейвов до 50 (в сборке мода будет лимит в 10, пока что для себя
 * столько)» — дев: слоты 0..49 (quicksave20..49.dcss — новые файлы); DC_SS_SLOTS=20 — как было до сегодня. Релиз мода
 * (DCME_RELEASE) — ровно 10 слотов (0..9), переменная там не читается.
 * 13.10.2026 вечер (игрок): «количество квиксейвов сделай 50 штук, в релизной версии тоже» — релиз: 50 (0..49).
 * 14.11.2026 (игрок): «расширь слоты квиксейвов до 100 штук вместо 50» - 100 (0..99), дев и релиз; DC_SS_SLOTS=50 - как было.
 * 01.12.2026 вечер (игрок): «Расширь до 150 слоты быстрого сохранения. Это для билда игры. А то мне не хватает сейчас на полное
 * прохождение» - 150 (0..149, quicksave100..149.dcss - новые файлы), дев и релиз; DC_SS_SLOTS=100 - как было.
 * 02.12.2026 ночь (игрок: «Слотов нужно 100. То есть в Дэве 150 пусть остается, в релизе пусть будет 100 слотов») -
 * релиз 100 (0..99), дев 150 как был. */
static int ss_slots(void) {
#ifdef DCME_RELEASE
    return 100;
#else
    static int n = 0;
    if (n <= 0) { const char* e = getenv("DC_SS_SLOTS"); n = e ? atoi(e) : 150; if (n < 1) n = 150; if (n > 150) n = 150; }
    return n;
#endif
}
int savestate_slot(void) {
    if (s_ss_slot < 0) { const char* e = getenv("DC_SS_SLOT"); s_ss_slot = e ? atoi(e) : 0;
                         if (s_ss_slot < 0 || s_ss_slot >= ss_slots()) s_ss_slot = 0; }
    return s_ss_slot;
}
void savestate_slot_set(int n) {
    if (n < 0) n = ss_slots() - 1; if (n >= ss_slots()) n = 0;
    (void)savestate_slot();
    s_ss_slot = n;
}
#ifdef DCME_RELEASE
/* 13.10.2026 вечер (игрок: «сами квиксейвы куда сохраняешь? нужна отдельная папка или всё в один файл»): 50 слотов по ~5 МБ
 * лежали прямо в data\ рядом с настройками. Релиз хранит их в data\quicksaves\ (рабочая папка игры - data, dc_boot.c) - по
 * файлу на слот, как раньше: запись идёт во временный файл и подменяет старый, испорченная запись не задевает другие слоты
 * (в одном общем файле задела бы все). Прежние data\quicksave*.dcss и их .story переезжают туда при первом обращении; уже
 * лежащий в папке файл не перезаписывается. */
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define DC_SS_MKDIR(path) _mkdir(path)
#define DC_SS_ACCESS(path) _access(path, 0)
#define DC_SS_SEP "\\"
#else
#define DC_SS_MKDIR(path) mkdir(path, 0755)
#define DC_SS_ACCESS(path) access(path, F_OK)
#define DC_SS_SEP "/"
#endif
static void ss_dir_ready(void) {
    static int done = 0;
    if (done) return;
    done = 1;
    DC_SS_MKDIR("quicksaves");
    for (int s = 0; s < 100; s++) {
        char a[48], b[80];
        for (int st = 0; st < 2; st++) {
            if (s == 0) snprintf(a, sizeof(a), st ? "quicksave.dcss.story" : "quicksave.dcss");
            else        snprintf(a, sizeof(a), st ? "quicksave%d.dcss.story" : "quicksave%d.dcss", s);
            snprintf(b, sizeof(b), "quicksaves%s%s", DC_SS_SEP, a);
            if (DC_SS_ACCESS(a) == 0 && DC_SS_ACCESS(b) != 0) rename(a, b);
        }
    }
}
#endif
/* ⭐ 14.12.2026 - QUICKSAVES OF A GAME MODE (MODES_SPEC.md 7, stage 3; main.cpp dc_mode_saves_switch). While a mode is on, its
 * quicksaves are its own: the slots are files in its folder saves\<id>\ (next to dc_user.cfg, as its cards and mode.txt), the
 * same numbers as the normal ones; every quicksave made in it carries the chunk 'DCMO' (last in the tail: "id=..", "version=..",
 * "title=.." lines) - loading such a file turns its mode on (main.cpp dc_qs_load_request), a mode that is not installed refuses
 * it. The lines on the screen begin with the mode's title. DC_SS_FILE still overrides the path. Off with DC_MODES_SAVES=0
 * (main.cpp never calls savestate_set_mode). */
#ifdef _WIN32
#define SS_MSEP "\\"
#else
#define SS_MSEP "/"
#endif
static char s_ss_mdir[256], s_ss_mpre[64], s_ss_mtag[320];
static char s_ss_once[512];             /* the next load reads this file (a quicksave of a mode from another folder) */
void savestate_set_mode(const char* dir, const char* label, const char* tag) {
    snprintf(s_ss_mdir, sizeof(s_ss_mdir), "%s", dir ? dir : "");
    if (label && label[0]) snprintf(s_ss_mpre, sizeof(s_ss_mpre), "%s: ", label);
    else s_ss_mpre[0] = 0;
    snprintf(s_ss_mtag, sizeof(s_ss_mtag), "%s", tag ? tag : "");
}
const char* savestate_mode_prefix(void) { return s_ss_mpre; }
void savestate_load_once(const char* path) { snprintf(s_ss_once, sizeof(s_ss_once), "%s", path ? path : ""); }
const char* savestate_path(void) {
    static char path[512];
    const char* e = getenv("DC_SS_FILE");
    if (e && e[0]) { snprintf(path, sizeof(path), "%s", e); return path; }
    if (s_ss_mdir[0]) {                 /* 14.12: the slots of the active mode - in its folder */
        if (savestate_slot() == 0) snprintf(path, sizeof(path), "%s%squicksave.dcss", s_ss_mdir, SS_MSEP);
        else                       snprintf(path, sizeof(path), "%s%squicksave%d.dcss", s_ss_mdir, SS_MSEP, savestate_slot());
        return path;
    }
#ifdef DCME_RELEASE
    ss_dir_ready();
    if (savestate_slot() == 0) snprintf(path, sizeof(path), "quicksaves%squicksave.dcss", DC_SS_SEP);
    else                       snprintf(path, sizeof(path), "quicksaves%squicksave%d.dcss", DC_SS_SEP, savestate_slot());
#else
    if (savestate_slot() == 0) snprintf(path, sizeof(path), "quicksave.dcss");
    else                       snprintf(path, sizeof(path), "quicksave%d.dcss", savestate_slot());
#endif
    return path;
}

void savestate_request(int op) {
    g_savestate_pending |= op;
}

/* ---- CPU block (explicit fields: CPUState carries host fn pointers) ------ */
static void cpu_savestate(PsxSaveCtx* c, CPUState* cpu) {
    ss_bytes(c, cpu->gpr,      sizeof(cpu->gpr));
    SS_VAR(c, cpu->pc);
    SS_VAR(c, cpu->hi);
    SS_VAR(c, cpu->lo);
    ss_bytes(c, cpu->cop0,     sizeof(cpu->cop0));
    ss_bytes(c, cpu->gte_data, sizeof(cpu->gte_data));
    ss_bytes(c, cpu->gte_ctrl, sizeof(cpu->gte_ctrl));
}

extern void dc_jaw_savestate(int after);   /* gpu.c (dc_faces2.inc): 27.09 — в сейв исходные вершины челюсти */
static void all_modules_savestate(PsxSaveCtx* c, CPUState* cpu) {
    cpu_savestate(c, cpu);
    SS_VAR(c, psx_cycle_count);
    if (!c->loading) dc_jaw_savestate(0);
    memory_savestate(c);
    if (!c->loading) dc_jaw_savestate(1);
    gpu_savestate(c);
    spu_savestate(c);
    cdrom_savestate(c);
    sio_savestate(c);
    mdec_savestate(c);
    dma_savestate(c);
    timers_savestate(c);
    interrupts_savestate(c);
    memcard_savestate(c);
}

/* ⭐ 15.11.2026 (проверка кода, находка E2; игрок: «пункт 3 добавь») - ОБРЕЗАННЫЙ КВИКСЕЙВ НЕ ГРУЗИТСЯ, ИГРА ИДЁТ ДАЛЬШЕ.
 * Проверка до загрузки смотрела только заголовок (16 байт), а модули читают файл прямо в живую машину: файл кончился
 * посреди чтения - машина уже наполовину заменена, вернуться некуда, окно «Quicksave N is damaged» и выход из игры
 * (main.cpp, якорь загрузки). Запись с 18.10 атомарная, так что обрезанный файл приходит извне: копия между ПК, облако,
 * сбой диска. Теперь до загрузки сверяется длина. Первое: файл не короче постоянной части - заголовка и всех модулей;
 * она 5 351 842 байта у всех сейвов дева с 23.08 и у сейвов релиза v1.07 (новое состояние с 06.10 идёт хвостовыми
 * кусками, иначе прежние сейвы перестали бы грузиться); если у сборки она другая, число поправляется по первой же
 * записи или загрузке сеанса, со строкой в журнал. Второе: хвостовые куски после неё целы ('DCMP', 'DCMX', 'DCXA',
 * 'DCNS' - заявленная длина не выходит за конец файла); обрезанный хвост раньше грузился молча - память модов и арена
 * пакетов наполовину пустые. Кусок, которого эта сборка не знает, не судится. Не сошлось - строка в журнал и на экран,
 * машина не тронута. DC_SS_SIZE_CHECK=0 - как было. */
#define SS_FIXED_V1 5351842L
static long s_ss_fixed = SS_FIXED_V1;
static void ss_fixed_note(long n, const char* at) {
    if (n <= 0 || n == s_ss_fixed) return;
    fprintf(stderr, "savestate: the fixed part of a state is %ld bytes in this build (seen at a %s), the size check "
                    "expected %ld - it goes by %ld from now on\n", n, at, s_ss_fixed, n);
    s_ss_fixed = n;
}
static int ss_size_check_on(void) {
    static int v = -1;
    if (v < 0) { const char* e = getenv("DC_SS_SIZE_CHECK"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int ss_seek(FILE* f, long long pos) {
#ifdef _WIN32
    return _fseeki64(f, pos, SEEK_SET) == 0;
#else
    return fseek(f, (long)pos, SEEK_SET) == 0;
#endif
}
/* ⭐ 15.11.2026 (проверка кода, находка E3; игрок: «Е3 делай») - КВИКСЕЙВ ДРУГОЙ ВЕРСИИ ДИСКА НЕ ГРУЗИТСЯ. В файле не было
 * признака образа: сейв одной версии игры (в установщике их 19), положенный в папку другой, проходил проверку заголовка
 * и заменял память данными чужой программы - дальше сбой или мусор без понятной причины. Теперь запись кладёт самым
 * последним хвостовым куском метку 'DCVR' (16 байт: хеш программы игры с диска, её размер и адрес - bios_hle.c
 * hle_game_id), а проверка до загрузки сверяет её со своей: не совпала - строка в журнал и на экран, машина не тронута.
 * Сейв без метки (все прежние) грузится как раньше. Кусок стоит после 'DCNS': прежние сборки хвост дальше не читают.
 * DC_SS_VERSION_CHECK=0 - метка не пишется и не сверяется, как было. */
#define SS_VER_MAGIC 0x52564344u   /* 'DCVR' */
/* ⭐ 01.12.2026 (слот 91, игрок: «Перезаход в комнату не должен все это сбрасывать, весь этот прогресс.»): метки «событие открыло
 * предмет, предмет не взят» (pt_renderer.c, DC_PICKUP_KEEP_OPENED) - кусок 'DCPK' после 'DCVR'. Прежние сборки на нём
 * останавливаются (неизвестный кусок - конец хвоста), так что сейв с ним они грузят как раньше. Загрузка ищет его обходом хвоста
 * (ss_tail_find); нет куска - меток нет. */
#define SS_PK_MAGIC 0x4B504344u    /* 'DCPK' */
#define SS_MO_MAGIC 0x4F4D4344u    /* 'DCMO' - 14.12.2026: the game mode of the quicksave (after 'DCPK', last) */
#define SS_IT_MAGIC 0x54494344u    /* 'DCIT' - 25.12.2026: the poses the game gave the items (memory.c ItGame), after 'DCMO': the builds before read up to it */
static int ss_version_check_on(void) {
    static int v = -1;
    if (v < 0) { const char* e = getenv("DC_SS_VERSION_CHECK"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
/* 0 - файл целый (или судить нечем); 1 - короче постоянной части; 2 - обрезан хвостовой кусок.
 * size_out - сколько байт в файле, need_out - сколько нужно самое меньшее */
static int ss_file_cut(FILE* f, long long* size_out, long long* need_out, uint32_t ver[4], int* ver_ok) {
    long long size, pos;
#ifdef _WIN32
    size = _filelengthi64(_fileno(f));
#else
    if (fseek(f, 0, SEEK_END) != 0) return 0;
    size = ftell(f);
#endif
    *size_out = size; *need_out = s_ss_fixed;
    if (size < 0) return 0;
    if (size < (long long)s_ss_fixed) return 1;
    pos = s_ss_fixed;
    for (int k = 0; k < 16 && pos < size; k++) {
        uint32_t hdr[2];
        if (size - pos < 8) { *need_out = pos + 8; return 2; }
        if (!ss_seek(f, pos) || fread(hdr, sizeof hdr, 1, f) != 1) return 0;
        pos += 8;
        if (hdr[1] == 0) break;                              /* как загрузчик хвостов: пустой кусок - конец */
        if (hdr[0] == 0x504D4344u) {                         /* 'DCMP': {u32 страница, 4096 байт}..., ~0 */
            const uint32_t np = (hdr[1] + 4095u) / 4096u;
            for (;;) {
                uint32_t pg;
                if (size - pos < 4) { *need_out = pos + 4; return 2; }
                if (!ss_seek(f, pos) || fread(&pg, 4, 1, f) != 1) return 0;
                pos += 4;
                if (pg == 0xFFFFFFFFu) break;
                if (pg >= np) return 0;                      /* не тот вид куска, что пишет эта сборка: не судим */
                if (size - pos < 4096) { *need_out = pos + 4096; return 2; }
                pos += 4096;
            }
        } else if (hdr[0] == 0x584D4344u || hdr[0] == 0x41584344u || hdr[0] == 0x534E4344u || hdr[0] == SS_VER_MAGIC ||
                   hdr[0] == SS_PK_MAGIC || hdr[0] == SS_MO_MAGIC || hdr[0] == SS_IT_MAGIC) {
            /* 'DCMX', 'DCXA', 'DCNS', 'DCVR', 'DCPK' (01.12), 'DCMO' (14.12) */
            if (size - pos < (long long)hdr[1]) { *need_out = pos + (long long)hdr[1]; return 2; }
            if (hdr[0] == SS_VER_MAGIC && hdr[1] == 16u && ver && ver_ok) {   /* 15.11 (E3): метка версии диска */
                if (!ss_seek(f, pos) || fread(ver, 16, 1, f) != 1) return 0;
                *ver_ok = 1;
            }
            pos += (long long)hdr[1];
        } else break;                                        /* кусок, которого эта сборка не знает */
    }
    return 0;
}
/* ⭐ 01.12.2026 (слот 91): кусок magic хвоста квиксейва (обход с pos - конца постоянной части - как у ss_file_cut: 'DCMP' постранично,
 * остальные известные куски - по длине; неизвестный кусок или длина 0 - конец). 1 - нашёлся и прочитан в buf (не длиннее cap). */
static int ss_tail_find(FILE* f, long long pos, uint32_t magic, uint8_t* buf, uint32_t cap, uint32_t* n) {
    *n = 0;
    for (int k = 0; k < 16; k++) {
        uint32_t hdr[2];
        if (!ss_seek(f, pos) || fread(hdr, sizeof hdr, 1, f) != 1) return 0;
        pos += 8;
        if (hdr[1] == 0) return 0;
        if (hdr[0] == magic) {
            if (hdr[1] > cap || fread(buf, 1, hdr[1], f) != hdr[1]) return 0;
            *n = hdr[1];
            return 1;
        }
        if (hdr[0] == 0x504D4344u) {                         /* 'DCMP': {u32 страница, 4096 байт}..., ~0 */
            const uint32_t np = (hdr[1] + 4095u) / 4096u;
            for (;;) {
                uint32_t pg;
                if (!ss_seek(f, pos) || fread(&pg, 4, 1, f) != 1) return 0;
                pos += 4;
                if (pg == 0xFFFFFFFFu) break;
                if (pg >= np) return 0;
                pos += 4096;
            }
        } else if (hdr[0] == 0x584D4344u || hdr[0] == 0x41584344u || hdr[0] == 0x534E4344u || hdr[0] == SS_VER_MAGIC ||
                   hdr[0] == SS_PK_MAGIC || hdr[0] == SS_MO_MAGIC || hdr[0] == SS_IT_MAGIC) {
            pos += (long long)hdr[1];
        } else return 0;
    }
    return 0;
}

/* ---- save ---------------------------------------------------------------- */
static void savestate_do_save(CPUState* cpu, uint32_t target) {
    /* Deferred prims must land in VRAM before the VRAM snapshot. */
    sw_batch_flush();

    const char* path = savestate_path();
    char tmp[560];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE* f = fopen(tmp, "wb");
    if (!f) {
        fprintf(stderr, "savestate: cannot open %s for write\n", tmp);
        return;
    }
    /* 14.09 вечер: номер комнаты — в заголовке самого сейва (room + 1, 0 = неизвестно) */
    uint32_t room_tag = 0;
    { extern int dc_room_current(void); int r = dc_room_current(); if (r >= 0) room_tag = (uint32_t)r + 1u; }
    SsHeader h = { SS_MAGIC, SS_VERSION, target, room_tag };
    PsxSaveCtx c = { f, 0, 0 };
    ss_bytes(&c, &h, sizeof(h));
    all_modules_savestate(&c, cpu);
    if (!c.error) ss_fixed_note(ftell(f), "save");   /* 15.11: постоянная часть этой сборки - для проверки длины */
    { extern void memory_modram_save(FILE *f); if (!c.error) memory_modram_save(f); }   /* 06.10.2026: память модов — хвостом */
    { extern void dc_steer_diag_save(FILE *f); if (!c.error) dc_steer_diag_save(f); }   /* 06.10.2026: наше руление — последним ('DCNS') */
    if (!c.error && ss_version_check_on()) {   /* 15.11.2026 (E3): метка версии диска - самым последним куском ('DCVR') */
        extern void hle_game_id(uint32_t out[4]);
        uint32_t v[6] = { SS_VER_MAGIC, 16u, 0, 0, 0, 0 };
        hle_game_id(v + 2);
        if (v[4] && fwrite(v, sizeof v, 1, f) != 1) c.error = 1;
    }
    { extern void dc_pickup_marks_save(FILE *f); if (!c.error) dc_pickup_marks_save(f); }   /* ⭐ 01.12.2026 (слот 91): 'DCPK' - после 'DCVR' */
    if (!c.error && s_ss_mtag[0]) {   /* 14.12.2026: the game mode of this quicksave - 'DCMO', last */
        const uint32_t hd[2] = { SS_MO_MAGIC, (uint32_t)strlen(s_ss_mtag) };
        if (fwrite(hd, sizeof hd, 1, f) != 1 || fwrite(s_ss_mtag, 1, hd[1], f) != hd[1]) c.error = 1;
    }
    { extern void dc_items_pose_save(FILE *f); if (!c.error) dc_items_pose_save(f); }   /* 25.12.2026: 'DCIT' */
    if (!dc_file_finish(f)) c.error = 1;   /* 18.10: ошибки записи хвоста и закрытия (полный диск) - тоже ошибка */
    if (c.error) {
        fprintf(stderr, "savestate: WRITE ERROR, state not saved\n");
        dc_osd("%sQuicksave %d: save failed", s_ss_mpre, savestate_slot());   /* 13.10 ночь: коротким статусом */
        remove(tmp);
        return;
    }
    if (!dc_replace_file(tmp, path)) {   /* 18.10: старый слот цел, пока новый не встал на его место */
        /* 15.11 (Q3): со словом failed - иначе фильтр журнала релиза строку не пропускал */
        fprintf(stderr, "savestate: save failed - could not replace %s, the old state is kept\n", path);
        dc_osd("%sQuicksave %d: save failed", s_ss_mpre, savestate_slot());
        remove(tmp);
        return;
    }
    fprintf(stderr, "savestate: SAVED -> %s (resume pc=0x%08X)\n", path, target);
    { extern void dc_room_story_save(const char *savepath); dc_room_story_save(path); }   /* 20.09: сюжетные подмены комнаты - рядом с сейвом */
    /* 13.10.2026 вечер (игрок): номер слота и что случилось, без пути к файлу; ночь (игрок: «статус типа saved to
     * такой-то квиксейв, такой-то квиксейв loaded, или empty») - одной короткой строкой, и в деве */
    dc_osd("%sSaved to quicksave %d", s_ss_mpre, savestate_slot());
}

/* ---- load ---------------------------------------------------------------- */
/* 14.12: the checks before a load, for any file (main.cpp dc_qs_load_request checks a quicksave of a mode before it turns
 * the mode on); the reason - in the log and on the screen */
static int ss_validate(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "savestate: no file %s\n", path);
        dc_osd("%sQuicksave %d is empty", s_ss_mpre, savestate_slot());
        return 0;
    }
    SsHeader h;
    int ok = fread(&h, sizeof(h), 1, f) == 1 &&
             h.magic == SS_MAGIC && h.version == SS_VERSION &&
             h.resume_pc != 0;
    long long size = 0, need = 0;
    uint32_t ver[4] = { 0, 0, 0, 0 }, mine[4] = { 0, 0, 0, 0 };
    int ver_ok = 0;
    int cut = ok ? ss_file_cut(f, &size, &need, ver, &ver_ok) : 0;   /* 15.11 (E2); заодно метка версии диска (E3) */
    if (!ss_size_check_on()) cut = 0;
    fclose(f);
    { extern void hle_game_id(uint32_t out[4]); hle_game_id(mine); }
    const int alien = ok && !cut && ver_ok && mine[2] && ss_version_check_on() && memcmp(ver, mine, sizeof mine) != 0;
    if (!ok) {
        /* 15.11 (Q3): со словом failed - иначе фильтр журнала релиза строку не пропускал */
        fprintf(stderr, "savestate: load failed - %s is not a valid v%u state\n",
                        path, (unsigned)SS_VERSION);
        dc_osd("%sQuicksave %d can't be loaded", s_ss_mpre, savestate_slot());
    } else if (cut) {
        fprintf(stderr, "savestate: load failed - %s is cut short: %lld bytes, %s needs at least %lld; nothing was "
                        "loaded, the game goes on (DC_SS_SIZE_CHECK=0 - no check, as before)\n",
                        path, size, cut == 1 ? "a whole state" : "its last part", need);
        dc_osd("%sQuicksave %d is damaged (the file is cut short) - not loaded", s_ss_mpre, savestate_slot());
        ok = 0;
    } else if (alien) {
        fprintf(stderr, "savestate: load failed - %s is from another version of the game disc (its program %08X%08X, %u "
                        "bytes; this game's %08X%08X, %u bytes); nothing was loaded, the game goes on "
                        "(DC_SS_VERSION_CHECK=0 - no check, as before)\n",
                        path, (unsigned)ver[1], (unsigned)ver[0], (unsigned)ver[2],
                        (unsigned)mine[1], (unsigned)mine[0], (unsigned)mine[2]);
        dc_osd("%sQuicksave %d is from another game version - not loaded", s_ss_mpre, savestate_slot());
        ok = 0;
    }
    return ok;
}
int savestate_check(const char* path) { return ss_validate(path); }
static const char* ss_load_path(void) { return s_ss_once[0] ? s_ss_once : savestate_path(); }
static int savestate_validate_file(void) {
    const int ok = ss_validate(ss_load_path());
    if (!ok) s_ss_once[0] = 0;
    return ok;
}
/* 14.12: the game mode of a quicksave - the text of its 'DCMO' ("id=..\nversion=..\ntitle=..\n") in tag; 1 - the chunk is there */
int savestate_peek_mode(const char* path, char* tag, int cap) {
    if (!tag || cap < 2) return 0;
    tag[0] = 0;
    FILE* f = path ? fopen(path, "rb") : NULL;
    if (!f) return 0;
    SsHeader h;
    uint32_t n = 0;
    int got = fread(&h, sizeof(h), 1, f) == 1 && h.magic == SS_MAGIC && h.version == SS_VERSION &&
              ss_tail_find(f, s_ss_fixed, SS_MO_MAGIC, (uint8_t*)tag, (uint32_t)cap - 1u, &n);
    fclose(f);
    if (!got) { tag[0] = 0; return 0; }
    tag[n] = 0;
    return 1;
}

/* Сколько раз грузили савстейт (2026-09-02): загрузка кладёт в машину
 * состояние ИГРЫ, минуя точку входа, — признак «игра запущена» в gpu.c
 * (dc_game_loaded) иначе не встаёт, и атлас шрифта / MODERN OPTIONS / широкий
 * кадр не включаются после Del во время BIOS. */
int g_savestate_loads = 0;
/* 08.12.2026 (слот 17): развёртка (s_frame_count) и комната последней загрузки снимка - окнам «сразу после загрузки», которые
 * должны мерить игровое время, а не проходы своего цикла (цикл может стоять, пока идёт сцена) */
uint64_t g_savestate_load_vb = 0;
int g_savestate_load_room = -1;

uint32_t savestate_do_load(CPUState* cpu) {
    char lp[512];                                   /* 14.12: the file of this load (a quicksave of a mode - once from its own) */
    snprintf(lp, sizeof(lp), "%s", ss_load_path());
    s_ss_once[0] = 0;
    FILE* f = fopen(lp, "rb");
    if (!f) return 0;
    SsHeader h;
    if (fread(&h, sizeof(h), 1, f) != 1 ||
        h.magic != SS_MAGIC || h.version != SS_VERSION) {
        fclose(f);
        return 0;
    }
    g_savestate_loads++;
    { extern uint64_t s_frame_count; g_savestate_load_vb = s_frame_count; }
    PsxSaveCtx c = { f, 1, 0 };
    all_modules_savestate(&c, cpu);
    const long long tail0 = (long long)ftell(f);      /* 01.12: начало хвоста - для поиска 'DCPK' */
    if (!c.error) ss_fixed_note(ftell(f), "load");   /* 15.11: постоянная часть этой сборки - для проверки длины */
    { extern void memory_modram_load(FILE *f); if (!c.error) memory_modram_load(f); }   /* 06.10.2026: память модов, если есть */
    if (!c.error) {   /* ⭐ 01.12.2026 (слот 91): метки открытых предметов - из куска 'DCPK' (нет куска - меток нет) */
        extern void dc_pickup_marks_load(const uint8_t *b, uint32_t n);
        uint8_t pb[1024]; uint32_t pn = 0;
        const int got = tail0 > 0 && ss_tail_find(f, tail0, SS_PK_MAGIC, pb, sizeof pb, &pn);
        dc_pickup_marks_load(got ? pb : NULL, pn);
        extern void dc_items_pose_load(const uint8_t *b, uint32_t n);
        const int gi = tail0 > 0 && ss_tail_find(f, tail0, SS_IT_MAGIC, pb, sizeof pb, &pn);     /* 25.12.2026: 'DCIT' */
        dc_items_pose_load(gi ? pb : NULL, pn);
    }
    fclose(f);
    if (c.error) {
        fprintf(stderr, "savestate: READ ERROR mid-load - state is torn, aborting\n");
        dc_osd("%sQuicksave %d: load failed", s_ss_mpre, savestate_slot());
        return 0;
    }

    /* 14.09 вечер: комната из заголовка этого сейва (старые сейвы: 0 → неизвестно) */
    { extern void dc_room_set_id(int id); dc_room_set_id(h.reserved ? (int)h.reserved - 1 : -1); }
    { extern int dc_room_current(void); g_savestate_load_room = dc_room_current(); }   /* 08.12: комната снимка (-1 - неизвестна) */
    { extern void dc_room_story_load(const char *savepath); dc_room_story_load(lp); }   /* 20.09: сюжетные подмены комнаты */
    {   /* 05.10: данные программы из mods (сейв мог быть сделан без мода) — снова поверх */
        extern int dc_mods_exe_run(int i, uint32_t *addr, const uint8_t **b, uint32_t *n);
        uint32_t a, n; const uint8_t *b;
        for (int i = 0; dc_mods_exe_run(i, &a, &b, &n); i++)
            for (uint32_t k = 0; k < n; k++) cpu->write_byte(a + k, b[k]);
    }
    /* 28.11.2026: правки студии в блоке комнаты (зоны, скрипт, коллизия), сделанные после этого сейва, - тоже поверх
     * (игрок: «Я поправил зону» - дверь ST30B из его слота 57; dc_mods.c dc_mods_room_edits_qs, DC_QS_ROOM_EDITS=0 - как было) */
    { extern uint32_t dc_mods_room_edits_qs(void); dc_mods_room_edits_qs(); }
    /* Host-side teardown/fixups the module loaders can't do themselves. */
    psx_threads_reset();        /* stale BIOS-thread fibers are gone */
    pgxp_addr_reset();          /* float shadows from the pre-load timeline */
    {   /* value cache too (DS clears equivalent state on state load) */
        extern void pgxp_clear_c(void);
        pgxp_clear_c();
    }
    g_interp_anywhere = 1;      /* the restored call chain resumes via interp */
    {   extern uint64_t s_frame_count;          /* debug_server.c vblank count */
        extern uint64_t g_interp_anywhere_until;
        g_interp_anywhere_until = s_frame_count + 120;   /* ~2 s resume window */
    }
    g_psx_dispatch_depth = 0;
    {   /* DC_SS_TRACE=n: log the first n resume-climb transfers and the
         * post-load dispatch stream (compare against the post-save one). */
        extern int g_ss_trace;
        const char* e = getenv("DC_SS_TRACE");
        g_ss_trace = e ? atoi(e) : 0;
        if (g_ss_trace > 0) {
            s_dtrace_n = g_ss_trace; s_dtrace_tag = 'L';
            g_savestate_pending |= SS_REQ_TRACE;
        }
    }

    {   /* Bisect experiment: DC_SS_RESET_SIO=1 forces a clean idle SIO bus
         * after load (cards/DualShock config kept). */
        const char* e = getenv("DC_SS_RESET_SIO");
        if (e && *e == '1') {
            extern void sio_savestate_bus_reset(void);
            sio_savestate_bus_reset();
            fprintf(stderr, "savestate: SIO bus reset to idle (DC_SS_RESET_SIO)\n");
        }
    }
    {   /* DC_SS_PAD_MUTE=n: present the pad as unplugged for n frames after
         * load. Default OFF — the mute itself wedged DC: 60 frames of libpad
         * -2 timeouts made the game kill its scene tasks (a state it never
         * leaves), while the SIO ACK-storm the mute once guarded against no
         * longer reproduces with the SELECT-quiescence capture gate and the
         * thread-fiber resume climb (traps.c) in place. */
        const char* e = getenv("DC_SS_PAD_MUTE");
        int frames = e ? atoi(e) : 0;
        if (frames > 0) {
            extern void sio_savestate_pad_mute(int frames);
            sio_savestate_pad_mute(frames);
        }
    }
    g_ss_delivlog = ss_probe_env("DC_SS_DELIVLOG"); g_ss_delivtag = 'L';
    g_ss_walkprobe = ss_probe_env("DC_SS_WALKPROBE");
    fprintf(stderr, "savestate: LOADED <- %s, resuming at 0x%08X\n",
            lp, h.resume_pc);
    {   extern int memcard_ss_rewind(void);        /* 22.09: карта при загрузке не откатывается (memcard.c) */
        fprintf(stderr, "savestate: memory cards %s\n", memcard_ss_rewind()
                ? "REWOUND to the image inside the quicksave (DC_SS_CARD_REWIND=1)"
                : "kept as they are on disk - the card image inside the quicksave is skipped (DC_SS_CARD_REWIND=1 - rewind as before)");
    }
    dc_osd("%sQuicksave %d loaded", s_ss_mpre, savestate_slot());
    return h.resume_pc;
}

/* ⭐ 06.11.2026: DC_ROOM_CALC (main.cpp, pt_renderer.c dc_room_calc_run) - сейв для расчёта показа комнаты без экрана:
 * только процессор, память и видеопамять (то, что читает обход комнаты); звук, привод, карты памяти и прочие модули не
 * трогаются, файл только читается. 1 - загружен. */
int savestate_load_calc(const char* path, CPUState* cpu) {
    FILE* f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "room calc: cannot open the base save %s\n", path); return 0; }
    SsHeader h;
    if (fread(&h, sizeof(h), 1, f) != 1 || h.magic != SS_MAGIC || h.version != SS_VERSION) {
        fclose(f);
        fprintf(stderr, "room calc: %s is not a quicksave of this version\n", path);
        return 0;
    }
    g_savestate_loads++;
    PsxSaveCtx c = { f, 1, 0 };
    PsxSaveCtx* cp = &c;
    cpu_savestate(cp, cpu);
    SS_VAR(cp, psx_cycle_count);
    memory_savestate(cp);
    gpu_savestate(cp);
    fclose(f);
    if (c.error) { fprintf(stderr, "room calc: read error in %s\n", path); return 0; }
    { extern void dc_room_set_id(int id); dc_room_set_id(h.reserved ? (int)h.reserved - 1 : -1); }
    { extern void dc_room_story_load(const char *savepath); dc_room_story_load(path); }
    fprintf(stderr, "room calc: base save %s loaded (room %d)\n", path, h.reserved ? (int)h.reserved - 1 : -1);
    return 1;
}

/* ---- frame-boundary save trigger (debug_server_log_call_entry) ----------
 * Fires at every recompiled function ENTRY while a save is pending; accepts
 * only the VSync-wait entry (frame fully submitted, GPU/DMA drained) with
 * every peripheral quiescent. DC-specific anchor, DC_SS_ANCHOR overrides. */
void savestate_entry_hook(CPUState* cpu, uint32_t func_addr) {
    static uint32_t s_anchor = 0;
    if (!s_anchor) {
        const char* e = getenv("DC_SS_ANCHOR");
        s_anchor = e ? (uint32_t)strtoul(e, NULL, 0) : 0x8008786Cu;
    }
    if (func_addr != s_anchor) return;
    if (!(g_savestate_pending & SS_REQ_SAVE)) return;
    if (psx_get_in_exception()) return;

    extern int sio_savestate_quiescent(void);
    extern int dma_savestate_quiescent(void);
    static unsigned long s_defer = 0;
    if ((!sio_savestate_quiescent() || !dma_savestate_quiescent()) &&
        ++s_defer < 4000ul) {
        return;   /* try again at a later frame boundary */
    }
    if (s_defer >= 4000ul)
        fprintf(stderr, "savestate: bus never went idle - saving anyway (state may be torn)\n");
    s_defer = 0;
    g_savestate_pending &= ~SS_REQ_SAVE;
    savestate_do_save(cpu, func_addr);
    /* Remember which room this state belongs to: a quickload does not stream
     * the disc, so the sector-based room identity would be lost across it. */
    { extern void dc_room_save_id(void); dc_room_save_id(); }
    g_ss_delivlog = ss_probe_env("DC_SS_DELIVLOG"); g_ss_delivtag = 'S';
    {   const char* e = getenv("DC_SS_TRACE");
        if (e && atoi(e) > 0) {
            s_dtrace_n = atoi(e); s_dtrace_tag = 'S';
            g_savestate_pending |= SS_REQ_TRACE;
        }
    }
}

/* ---- dispatch-level trigger ---------------------------------------------- */
void savestate_dispatch_hook(CPUState* cpu, uint32_t target) {
    int op = g_savestate_pending;
    if (!op) return;

    if (op & SS_REQ_TRACE) {
        /* Post-save / post-load dispatch-stream logging: the two streams must
         * match instruction-for-instruction if the restore is faithful. */
        fprintf(stderr, "ssd%c %08X ra=%08X sp=%08X a0=%08X\n",
                s_dtrace_tag, target, cpu->gpr[31], cpu->gpr[29], cpu->gpr[4]);
        if (--s_dtrace_n <= 0) g_savestate_pending &= ~SS_REQ_TRACE;
    }

    /* Only at a clean boundary: no exception handler frames on the host
     * stack, guest state fully in RAM/devices. */
    if (psx_get_in_exception()) return;

    if (g_savestate_pending & SS_REQ_LOAD) {
        if (!g_savestate_anchor_armed) { g_savestate_pending &= ~SS_REQ_LOAD; return; }
        /* ⭐ 13.09.2026: ядро-HLE держит цепочки SysEnqIntRP и хук HookEntryInt
         * у себя (bios_hle.c), в savestate их нет. Del на экране запуска —
         * игра ещё не стартовала и ничего не зарегистрировала; грузить сейв в
         * таком процессе = пад никто не опрашивает («Регина не может ходить»).
         * Ждём, пока игра стартует и зарегистрирует обработчики (не дольше
         * DC_SS_WAIT_KERNEL vblank, 300), и только потом грузим. */
        {
            extern int hle_bios_enabled(void);
            extern int hle_kernel_ready(void);
            extern uint64_t s_frame_count;
            static uint64_t wait0 = 0; static int said = 0; static int lim = -1;
            if (lim < 0) { const char* e = getenv("DC_SS_WAIT_KERNEL"); lim = e ? atoi(e) : 300; if (lim < 0) lim = 0; }
            if (lim > 0 && hle_bios_enabled() && !hle_kernel_ready()) {
                if (!wait0) wait0 = s_frame_count ? s_frame_count : 1;
                if (s_frame_count - wait0 < (uint64_t)lim) {
                    if (!said) { said = 1;
                        fprintf(stderr, "savestate: the kernel has no game handlers yet (SysEnqIntRP/HookEntryInt) - waiting for the game to start, then loading\n");
                        dc_osd("%sQuicksave %d loads once the game starts", s_ss_mpre, savestate_slot()); }
                    return;
                }
                fprintf(stderr, "savestate: handlers not registered within %d frames - loading as is\n", lim);
            } else if (said) {
                fprintf(stderr, "savestate: the kernel is ready (the game's handlers are in place) - loading\n");
            }
            wait0 = 0; said = 0;
        }
        if (!psx_on_main_fiber()) return;   /* defer until a main-fiber dispatch */
        g_savestate_pending &= ~SS_REQ_LOAD;
        if (!savestate_validate_file()) return;
        /* Unwind the whole guest host-stack; main()'s anchor reloads. */
        longjmp(g_savestate_jmpbuf, 1);
    }
}
