/* ===== ЗАПИСЬ СКОРОСТИ У ИГРОКОВ (02.11.2026) ==================================================================================
 * Игрок: «Начинай последовательно. Со скорости записи игроков» - аудит порта Black, задача 1
 * (WORK_2026-10-29_PERF\black_audit\black_audit_1102.md). Жалобы «еле 480p», «все меню трещат» приходили без данных: строка perf:
 * журнала - только мир, раз в 5 минут, без горячих мест и потоков. Теперь игра сама пишет отчёт DinoCrisisME_perf.txt рядом со
 * своим exe (в деве - рядом с psx-runtime-hle.exe). Игрок 02.11: «сделай запись скорости у игроков на кнопку. На кнопку F1»,
 * «Нажимаешь F1. Включается, еще раз нажимаешь, выключается»: F1 начинает запись (новая заменяет файл), второе нажатие
 * останавливает и пишет отчёт; пока запись идёт, отчёт переписывается раз в DC_PERFREC_EVERY_S (30) секунд и при выходе. F1 -
 * только в README и в списке изменений версии («В описании кнопок... F1 не вноси»): в Controls и подсказках её нет. Игроку
 * остаётся прислать файл вместе с журналом. В отчёте (английский ASCII, без путей и имён):
 *  - машина: процессор (ядра, потоки, P/E), память, Windows или Wine, видеокарта, экран, настройки scr.* и gfx.*;
 *  - по экранам (мир, предметы, OPTION, двери, титул, сцены, наше меню, экраны запуска, прочие, подготовка при запуске): время,
 *    скорость игры (развёрток в секунду против 59.94), картинок в секунду, работа развёртки (интервал минус сон главного потока):
 *    средняя, 50/95/99 %, самые медленные 5 %, опоздания показа, пропуски догона, сдвиги сетки, дыры звука, видеокарта, мс;
 *  - потоки: процессорное время каждого (такты QueryThreadCycleTime в секунды по частоте TSC; имя - описание потока, иначе модуль
 *    и функция его начала), процесс целиком, загрузка всех ядер машины;
 *  - горячие места главного потока: сэмплер DC_PERFREC_HZ (200) раз в секунду останавливает его (SuspendThread), берёт регистры
 *    и копию верха стека и отпускает (в остановке - только GetThreadContext, VirtualQuery и memcpy: ни кучи, ни замков - как у
 *    freeze_heartbeat.c); стек раскручивается потом, по копии, своим разбором .pdata/.xdata модулей (модуль, где побывал главный
 *    поток, держится загруженным - GetModuleHandleExW); статьи - правила tools\perf\cat_prof.py; имена - таблица символов COFF
 *    нашего exe (релиз, Clang), без неё - DbgHelp по PDB (дев, MSVC), функции DLL - по их экспорту;
 *  - лента: строка на каждую секунду (последний час).
 * Цена: до F1 - одна проверка на развёртку, потоков нет; в записи на развёртку - несколько отсчётов и замок без соперника;
 * сэмплер живёт на своём ядре, главный поток стоит несколько микросекунд на снимок (в отчёте - замер). DC_PERFREC=1 - запись с
 * запуска (замеры, подготовка при запуске), DC_PERFREC=0 - F1 ничего не делает и файла нет; DC_PERFREC_HZ=0 - без сэмплера.
 * 02.11 вечер, сверка с записью порта Black (WORK_2026-10-29_PERF\black_audit\black_perf_recorder_spec.md, раздел 6), игрок: «Да,
 * бери. Пункты 1, 2, 4. И 5. Из пункта 3 только шейдеры вулкана и время показа»:
 *  1. столбцы «slow 5%» и «late» - что растёт в плохих развёртках. Главный поток кладёт итог каждой развёртки в кольцо (s_vbr),
 *     снимок несёт номер своей развёртки (он читается, пока главный поток стоит, - точно); поток записи раз в секунду разбирает
 *     законченные развёртки и их снимки. Медленные - 5 % развёрток с наибольшей работой на своём экране (как у Black: работа не
 *     меньше 95-го процентиля; корзины по 0.1 мс, пограничная - долей), опоздавшие - показ опоздал, картинка пропущена догоном
 *     или сдвинулась сетка. Средняя развёртка экрана в трёх столбцах - таблица «average vblank»;
 *  2. снимок «running» или нет: такты главного потока (QueryThreadCycleTime) за 20 мкс прямо перед SuspendThread не меньше
 *     половины тактов TSC за то же время - шёл; иначе он был готов, но без ядра (вытеснен), или стоял в ядре. Такой снимок вне
 *     ожидания - статья «not running (preempted)», а не работа функции, где его прервали. Окно - до остановки: сама остановка
 *     съедает половину тактов окна (проба WORK_2026-11-02_PERFREC\runtest: поток, что всё время крутится, по окну через
 *     остановку «не шёл» в 49 % снимков, по окну перед ней - в 2-4 %; с соперником на своём ядре - в 60 %). Цена - 20 мкс
 *     сэмплера на снимок. Под Wine не мерится;
 *  3. вызов показа (SDL_RenderPresent: главный поток и потоки показа - отдельно) и новые конвейеры Vulkan (число и мс) - на
 *     каждую развёртку, в таблицу п. 1 и в худшие развёртки;
 *  4. 30 самых долгих развёрток поштучно: миг от начала записи, экран, интервал, работа, эмуляция, видеокарта, показ, сон,
 *     конвейеры, флаги и где в ней был главный поток (по её снимкам);
 *  5. горячие места вместе с вызванными (включительно), топ 30, только снимки running и не ожидания.
 * Откаты: DC_PERFREC_SPLIT=0 - без п. 1, 4 и таблицы средней развёртки; DC_PERFREC_RUN=0 - без п. 2; DC_PERFREC_PRESENT=0 - без
 * замеров п. 3; DC_PERFREC_INCL=0 - без п. 5. */
#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>            /* только SYMBOL_INFO: сама DbgHelp - через GetProcAddress, и только в деве */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <math.h>
#include <time.h>
#include <atomic>
#include <string>
#include <vector>
#include <algorithm>
#include <array>
#include <unordered_map>
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif
#include "dc_perfrec.h"
#include "dc_threads.h"
#if __has_include("dc_version.h")
#include "dc_version.h"
#endif
#ifndef DCME_VERSION
#define DCME_VERSION "Dino Crisis ME (development build)"
#endif

#ifndef _WIN32
extern "C" void dcpr_init(void) {}
extern "C" int dcpr_on(void) { return 0; }
extern "C" int dcpr_recording(void) { return 0; }
extern "C" int dcpr_toggle(void) { return -2; }
extern "C" int dcpr_note(void) { return 0; }
extern "C" void dcpr_vblank(const DcprVblank *v) { (void)v; }
extern "C" void dcpr_thread_name(const wchar_t *name) { (void)name; }
extern "C" void dcpr_settings(const char *text) { (void)text; }
extern "C" void dcpr_present_note(double ms) { (void)ms; }
extern "C" void dcpr_pipeline_note(double ms) { (void)ms; }
#else

extern "C" const char* ptvk_device_name(void);     /* pt_vulkan.cpp */
extern "C" int ptvk_device_integrated(void);
extern "C" unsigned ptvk_device_vendor(void);
extern "C" void dc_dbghelp_lock(int on);              /* freeze_heartbeat.c: DbgHelp однопоточный - общий замок */

static const char *const kModeName[DCPR_MODES] = {
    "world", "items menu", "game options", "doors", "title and logos", "scenes", "PC menu", "start screens", "other screens",
    "starting up" };

static int s_on = -1;                           /* 1 - запись есть (ждёт F1 или идёт), 0 - нет */
static int s_hz = 200, s_every = 30;
static int s_split = 1, s_run_on = 1, s_pres_on = 1, s_incl = 1;   /* п. 1 и 4, 2, 3, 5 сверки с Black (шапка) */
static int s_wine = 0;                          /* под Wine такты потоков - не в единицах TSC: время - по GetThreadTimes */
static LONGLONG s_qpf = 1, s_t0 = 0, s_tq0 = 0; /* s_t0 - начало записи; s_tq0 и s_tsc0 - запуск (частота TSC через все записи) */
static uint64_t s_tsc0 = 0;
static ULONGLONG s_start_ft = 0;                /* начало записи, FILETIME UTC (как время рождения потоков) */
static HANDLE s_main_h = NULL, s_rec_h = NULL, s_smp_h = NULL, s_stop_ev = NULL;
/* s_rec - запись идёт (пишет главный поток); s_stop: 1 - остановил F1, 2 - выход игры; s_note - итог последнего отчёта
 * остановленной записи для подсказки на экране: 1 - записан, 2 - не записать */
static std::atomic<int> s_stop(0), s_mode(DCPR_START), s_coff_ready(0), s_rec(0), s_note(0);
static wchar_t s_exe_path[MAX_PATH], s_out[MAX_PATH + 32], s_tmp[MAX_PATH + 40];

static inline uint64_t pr_tsc(void) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_ia32_rdtsc();
#else
    return __rdtsc();
#endif
}
static inline LONGLONG pr_qpc(void) { LARGE_INTEGER q; QueryPerformanceCounter(&q); return q.QuadPart; }
static double pr_now_s(void) { return (double)(pr_qpc() - s_t0) / (double)s_qpf; }
static FARPROC pr_proc(const wchar_t *mod, const char *name) {
    HMODULE h = GetModuleHandleW(mod);
    return h ? GetProcAddress(h, name) : NULL;
}
static double pr_ms_since(LONGLONG q0) { return (double)(pr_qpc() - q0) * 1000.0 / (double)s_qpf; }
/* цена самой записи (поток записи): строка recorder: в отчёте */
static double s_c_tick_ms = 0.0, s_c_tick_max = 0.0, s_c_rep_ms = 0.0, s_c_rep_max = 0.0, s_c_sym_ms = 0.0, s_c_coff_ms = 0.0;
static long s_c_tick_n = 0, s_c_rep_n = 0, s_c_sym_n = 0;

extern "C" int dcpr_on(void) { return s_on > 0; }
extern "C" int dcpr_recording(void) { return s_rec.load(std::memory_order_relaxed); }
extern "C" int dcpr_note(void) { return s_note.load(std::memory_order_relaxed) ? s_note.exchange(0) : 0; }

extern "C" void dcpr_thread_name(const wchar_t *name) {
    if (s_on == 0) return;
    typedef HRESULT (WINAPI *Fn)(HANDLE, PCWSTR);
    Fn f = (Fn)(void (*)(void))pr_proc(L"kernel32.dll", "SetThreadDescription");
    if (!f) f = (Fn)(void (*)(void))pr_proc(L"kernelbase.dll", "SetThreadDescription");
    if (f && name) f(GetCurrentThread(), name);
}

/* ---------- счёт развёрток (главный поток пишет, поток записи читает под s_lk) ---------- */
enum { PR_HB = 1000 };                          /* корзины по 0.1 мс до 100 мс, последняя - дольше */
struct PrMode {
    double wall_ms, busy_ms, sleep_ms, emu_ms, gpu_ms, max_int, max_busy, over_ms;   /* over_ms - работа в последней корзине */
    double pm_ms, po_ms, pipe_ms;               /* вызов показа: главный поток, другие потоки; конвейеры Vulkan (и в паузах) */
    long   vbl, gpu_n, pic_new, pic_btw, presents, late, skips, moved, dry, over25, over50, pauses;
    long   pm_n, po_n, pipes;
    int    pres_known;
    uint32_t h_busy[PR_HB + 1];
};
struct PrSec {                                  /* текущая секунда ленты */
    long   vb[DCPR_MODES];
    long   vbl, pic_new, pic_btw, presents, late, skips, moved, dry, gpu_n;
    double wall_ms, busy_ms, gpu_ms, max_int;
    int    pres_known;
};
static PrMode s_m[DCPR_MODES];
static PrSec  s_sec;
static SRWLOCK s_lk = SRWLOCK_INIT;
static uint32_t s_cpu_at[256];                  /* под s_lk: на каком логическом процессоре главный поток на развёртке (группа * 64 + номер) */

/* ---------- развёртки поштучно (п. 1, 3, 4 сверки с Black): главный поток кладёт итог в кольцо, поток записи разбирает ---------- */
enum { PRF_LATE = 1, PRF_SKIP = 2, PRF_MOVED = 4, PRF_DRY = 8, PRF_PAUSE = 16, PRF_GPU = 32, PRF_BAD = PRF_LATE | PRF_SKIP | PRF_MOVED };
struct PrVbRec {
    float t, iv, busy, emu, sleep, gpu, pm_ms, po_ms, pipe_ms;   /* t - конец развёртки от начала записи, с; pm, po - показ главным и другими потоками */
    uint16_t pm_n, po_n, pipes, shown, bucket;                   /* shown 0xFFFF - не известно; bucket - корзина работы, как в h_busy */
    int16_t screen;
    uint8_t mode, flags;                                         /* PRF_* */
};
enum { PR_VBR = 8192 };                         /* ~2 минуты при 60 развёртках в секунду: поток записи разбирает раз в секунду */
static PrVbRec s_vbr[PR_VBR];
static std::atomic<uint32_t> s_vb_seq(0);       /* развёрток в кольце за эту запись = номер идущей развёртки */
/* вызов показа и конвейеры Vulkan: суммы за запись, мкс (пишут потоки показа и сборки конвейеров); у главного потока - суммы на
 * прошлой его развёртке (разность - этой развёртке) */
static std::atomic<uint64_t> s_pm_us(0), s_po_us(0), s_pipe_us(0);
static std::atomic<uint32_t> s_pm_n(0), s_po_n(0), s_pipe_n(0), s_pipe_max_us(0);
static DWORD s_main_tid = 0;
static uint64_t s_pm_us0 = 0, s_po_us0 = 0, s_pipe_us0 = 0;
static uint32_t s_pm_n0 = 0, s_po_n0 = 0, s_pipe_n0 = 0;
static inline uint16_t pr_u16(int64_t v) { return (uint16_t)(v < 0 ? 0 : v > 65534 ? 65534 : v); }
extern "C" void dcpr_present_note(double ms) {
    if (!s_pres_on || !s_rec.load(std::memory_order_relaxed) || ms < 0.0) return;
    const uint64_t us = (uint64_t)(ms * 1000.0 + 0.5);
    if (GetCurrentThreadId() == s_main_tid) { s_pm_us.fetch_add(us, std::memory_order_relaxed); s_pm_n.fetch_add(1, std::memory_order_relaxed); }
    else { s_po_us.fetch_add(us, std::memory_order_relaxed); s_po_n.fetch_add(1, std::memory_order_relaxed); }
}
extern "C" void dcpr_pipeline_note(double ms) {
    if (!s_pres_on || !s_rec.load(std::memory_order_relaxed) || ms < 0.0) return;
    const uint64_t us = (uint64_t)(ms * 1000.0 + 0.5);
    s_pipe_us.fetch_add(us, std::memory_order_relaxed);
    s_pipe_n.fetch_add(1, std::memory_order_relaxed);
    const uint32_t u = us > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)us;
    uint32_t mx = s_pipe_max_us.load(std::memory_order_relaxed);
    while (u > mx && !s_pipe_max_us.compare_exchange_weak(mx, u, std::memory_order_relaxed)) {}
}

extern "C" void dcpr_vblank(const DcprVblank *v) {
    if (s_on <= 0 || !v) return;
    int m = v->mode;
    if (m < 0 || m >= DCPR_MODES) m = DCPR_OTHER;
    s_mode.store(m, std::memory_order_relaxed);
    if (!s_rec.load(std::memory_order_relaxed)) return;   /* до F1 и после - не в счёт */
    PROCESSOR_NUMBER pn;
    GetCurrentProcessorNumberEx(&pn);
    const unsigned cl = (unsigned)pn.Group * 64u + pn.Number;
    const double iv = v->interval_ms;
    if (iv <= 0.0) return;
    double busy = iv - v->sleep_ms;
    if (busy < 0.0) busy = 0.0;
    int b = (int)(busy * 10.0);
    b = b < 0 ? 0 : b > PR_HB ? PR_HB : b;
    PrVbRec q;
    memset(&q, 0, sizeof q);
    if (s_pres_on) {
        const uint64_t pm = s_pm_us.load(std::memory_order_relaxed), po = s_po_us.load(std::memory_order_relaxed), pp = s_pipe_us.load(std::memory_order_relaxed);
        const uint32_t pmn = s_pm_n.load(std::memory_order_relaxed), pon = s_po_n.load(std::memory_order_relaxed), ppn = s_pipe_n.load(std::memory_order_relaxed);
        q.pm_ms = (float)((double)(pm - s_pm_us0) / 1000.0); q.po_ms = (float)((double)(po - s_po_us0) / 1000.0);
        q.pipe_ms = (float)((double)(pp - s_pipe_us0) / 1000.0);
        q.pm_n = pr_u16((int64_t)(pmn - s_pm_n0)); q.po_n = pr_u16((int64_t)(pon - s_po_n0)); q.pipes = pr_u16((int64_t)(ppn - s_pipe_n0));
        s_pm_us0 = pm; s_po_us0 = po; s_pipe_us0 = pp; s_pm_n0 = pmn; s_po_n0 = pon; s_pipe_n0 = ppn;
    }
    q.t = (float)pr_now_s(); q.iv = (float)iv; q.busy = (float)busy; q.emu = (float)v->emu_ms; q.sleep = (float)v->sleep_ms;
    q.gpu = (float)(v->gpu_ms > 0.0 ? v->gpu_ms : 0.0);
    q.shown = v->presents >= 0 ? pr_u16(v->presents) : (uint16_t)0xFFFF;
    q.bucket = (uint16_t)b;
    q.screen = (int16_t)(v->screen < -1 ? -1 : v->screen > 32767 ? 32767 : v->screen);
    q.mode = (uint8_t)m;
    q.flags = (uint8_t)((v->late > 0 ? PRF_LATE : 0) | (v->skips > 0 ? PRF_SKIP : 0) | (v->moved > 0 ? PRF_MOVED : 0) | (v->dry > 0 ? PRF_DRY : 0) |
                        (iv > 2000.0 ? PRF_PAUSE : 0) | (v->gpu_ms > 0.0 ? PRF_GPU : 0));
    if (s_split) {                              /* номер этой развёртки - у её снимков (сэмплер читает его, пока главный поток стоит) */
        const uint32_t sq = s_vb_seq.load(std::memory_order_relaxed);
        s_vbr[sq % PR_VBR] = q;
        s_vb_seq.store(sq + 1, std::memory_order_release);
    }
    AcquireSRWLockExclusive(&s_lk);
    PrMode &a = s_m[m];
    a.pm_ms += q.pm_ms; a.po_ms += q.po_ms; a.pipe_ms += q.pipe_ms; a.pm_n += q.pm_n; a.po_n += q.po_n; a.pipes += q.pipes;
    if (iv > 2000.0) { a.pauses++; ReleaseSRWLockExclusive(&s_lk); return; }   /* окно тащат, свёрнуто, долгая загрузка - не в счёт */
    a.vbl++; a.wall_ms += iv; a.busy_ms += busy; a.sleep_ms += v->sleep_ms; a.emu_ms += v->emu_ms;
    if (cl < 256) s_cpu_at[cl]++;
    if (v->gpu_ms > 0.0) { a.gpu_ms += v->gpu_ms; a.gpu_n++; }
    a.pic_new += v->pic_new; a.pic_btw += v->pic_btw;
    if (v->presents >= 0) { a.presents += v->presents; a.pres_known = 1; }
    a.late += v->late; a.skips += v->skips; a.moved += v->moved; a.dry += v->dry;
    if (iv > 25.0) a.over25++;
    if (iv > 50.0) a.over50++;
    if (iv > a.max_int) a.max_int = iv;
    if (busy > a.max_busy) a.max_busy = busy;
    a.h_busy[b]++;
    if (b >= PR_HB) a.over_ms += busy;
    PrSec &c = s_sec;
    c.vb[m]++; c.vbl++; c.pic_new += v->pic_new; c.pic_btw += v->pic_btw;
    if (v->presents >= 0) { c.presents += v->presents; c.pres_known = 1; }
    c.late += v->late; c.skips += v->skips; c.moved += v->moved; c.dry += v->dry;
    c.wall_ms += iv; c.busy_ms += busy;
    if (v->gpu_ms > 0.0) { c.gpu_ms += v->gpu_ms; c.gpu_n++; }
    if (iv > c.max_int) c.max_int = iv;
    ReleaseSRWLockExclusive(&s_lk);
}
static char s_settings[2048];                   /* под s_lk */
extern "C" void dcpr_settings(const char *text) {
    if (s_on <= 0 || !text) return;
    AcquireSRWLockExclusive(&s_lk);
    snprintf(s_settings, sizeof s_settings, "%s", text);
    ReleaseSRWLockExclusive(&s_lk);
}

/* ---------- модули: свои копии заголовков, модуль держится загруженным (под s_mlk) ---------- */
struct PrRf { DWORD b, e, u; };                 /* RUNTIME_FUNCTION */
struct PrMod {
    uintptr_t base, end;
    const PrRf *pd;
    DWORD npd;
    int exe;
    char name[48];                              /* имя файла без .dll, строчными; у нашего exe - как есть */
};
/* Контейнеры записи - в куче и не разрушаются: atexit ждёт потоки записи 0.5 и 5 с, деструкторы статиков идут после него, и
 * опоздавший поток работал бы с разрушенным. Потоки при выходе убивает ExitProcess. */
static std::vector<PrMod> &s_mod = *new std::vector<PrMod>;           /* по base */
static std::vector<uintptr_t> &s_nomod = *new std::vector<uintptr_t>; /* участки по 64 КБ без модуля (код на лету, заглушки перехватчиков) */
static SRWLOCK s_mlk = SRWLOCK_INIT;
static int mod_find_l(uintptr_t a) {
    int lo = 0, hi = (int)s_mod.size();
    while (lo < hi) { const int mid = (lo + hi) / 2; if (s_mod[mid].base <= a) lo = mid + 1; else hi = mid; }
    return (lo > 0 && a < s_mod[lo - 1].end) ? lo - 1 : -1;
}
static int mod_copy(uintptr_t a, PrMod *out) {
    AcquireSRWLockShared(&s_mlk);
    int i = mod_find_l(a);
    if (i >= 0) *out = s_mod[i];
    const int neg = i < 0 && std::find(s_nomod.begin(), s_nomod.end(), a & ~(uintptr_t)0xFFFF) != s_nomod.end();
    ReleaseSRWLockShared(&s_mlk);
    if (i >= 0) return 1;
    if (neg || a < 0x10000) return 0;
    HMODULE hm = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)a, &hm) || !hm) {
        AcquireSRWLockExclusive(&s_mlk);
        if (s_nomod.size() < 4096) s_nomod.push_back(a & ~(uintptr_t)0xFFFF);
        ReleaseSRWLockExclusive(&s_mlk);
        return 0;
    }
    PrMod m;
    memset(&m, 0, sizeof m);
    const uint8_t *b = (const uint8_t *)hm;
    const IMAGE_DOS_HEADER *dh = (const IMAGE_DOS_HEADER *)b;
    const IMAGE_NT_HEADERS64 *nh = (dh->e_magic == IMAGE_DOS_SIGNATURE && dh->e_lfanew > 0 &&
                                    (size_t)dh->e_lfanew + sizeof(IMAGE_NT_HEADERS64) <= 0x1000) ? (const IMAGE_NT_HEADERS64 *)(b + dh->e_lfanew) : NULL;
    m.base = (uintptr_t)b;
    if (nh && nh->Signature == IMAGE_NT_SIGNATURE && nh->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        m.end = m.base + nh->OptionalHeader.SizeOfImage;
        const IMAGE_DATA_DIRECTORY &d = nh->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
        if (d.VirtualAddress && d.Size >= sizeof(PrRf) && (uintptr_t)d.VirtualAddress + d.Size <= m.end - m.base) {
            m.pd = (const PrRf *)(b + d.VirtualAddress);
            m.npd = d.Size / sizeof(PrRf);
        }
    } else m.end = m.base + 0x1000;
    if (a < m.base || a >= m.end) {             /* адрес вне образа (заголовок не разобран): ссылку вернуть, участок - без модуля */
        FreeLibrary(hm);
        AcquireSRWLockExclusive(&s_mlk);
        if (s_nomod.size() < 4096) s_nomod.push_back(a & ~(uintptr_t)0xFFFF);
        ReleaseSRWLockExclusive(&s_mlk);
        return 0;
    }
    m.exe = hm == GetModuleHandleW(NULL);
    wchar_t w[MAX_PATH];
    const DWORD n = GetModuleFileNameW(hm, w, MAX_PATH);
    const wchar_t *fn = w;
    for (DWORD i2 = 0; i2 < n && i2 < MAX_PATH; i2++) if (w[i2] == L'\\' || w[i2] == L'/') fn = w + i2 + 1;
    size_t k = 0;
    for (const wchar_t *p = fn; *p && p < w + n && k + 1 < sizeof m.name; p++) {
        wchar_t c = *p;
        if (!m.exe && c == L'.' && (!_wcsicmp(p, L".dll") || !_wcsicmp(p, L".drv"))) break;
        if (!m.exe && c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
        m.name[k++] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    m.name[k] = 0;
    if (!m.name[0]) strcpy(m.name, "?");
    AcquireSRWLockExclusive(&s_mlk);
    if (mod_find_l(a) < 0) {
        auto it = std::upper_bound(s_mod.begin(), s_mod.end(), m.base, [](uintptr_t v, const PrMod &x) { return v < x.base; });
        s_mod.insert(it, m);
        hm = NULL;                              /* ссылка остаётся: модуль не выгрузится, пока идёт запись */
    }
    const int i3 = mod_find_l(a);
    if (i3 >= 0) *out = s_mod[i3];
    ReleaseSRWLockExclusive(&s_mlk);
    if (hm) FreeLibrary(hm);
    return i3 >= 0;
}

/* ---------- таблица символов COFF нашего exe (релиз собирает Clang: она остаётся в файле) ---------- */
struct PrSym { uint32_t rva, name; };
static std::vector<PrSym> &s_sym = *new std::vector<PrSym>;           /* функции .text по rva */
static std::string &s_symstr = *new std::string;
static void coff_load(void) {
    HANDLE f = CreateFileW(s_exe_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    auto rd = [&](uint64_t off, void *buf, DWORD n) {
        LARGE_INTEGER li; li.QuadPart = (LONGLONG)off;
        DWORD got = 0;
        return SetFilePointerEx(f, li, NULL, FILE_BEGIN) && ReadFile(f, buf, n, &got, NULL) && got == n;
    };
    IMAGE_DOS_HEADER dh;
    IMAGE_FILE_HEADER fh;
    DWORD sig = 0;
    if (rd(0, &dh, sizeof dh) && dh.e_magic == IMAGE_DOS_SIGNATURE && rd((uint64_t)dh.e_lfanew, &sig, 4) && sig == IMAGE_NT_SIGNATURE &&
        rd((uint64_t)dh.e_lfanew + 4, &fh, sizeof fh) && fh.PointerToSymbolTable && fh.NumberOfSymbols && fh.NumberOfSymbols < 4000000 &&
        fh.NumberOfSections < 128) {
        std::vector<IMAGE_SECTION_HEADER> sec(fh.NumberOfSections);
        const uint64_t so = (uint64_t)dh.e_lfanew + 4 + sizeof fh + fh.SizeOfOptionalHeader;
        std::vector<uint8_t> st((size_t)fh.NumberOfSymbols * 18);
        DWORD strsz = 0;
        const uint64_t stoff = (uint64_t)fh.PointerToSymbolTable + st.size();
        if (rd(so, sec.data(), (DWORD)(sec.size() * sizeof(IMAGE_SECTION_HEADER))) && rd(fh.PointerToSymbolTable, st.data(), (DWORD)st.size()) &&
            rd(stoff, &strsz, 4) && strsz >= 4 && strsz < (64u << 20)) {
            std::vector<char> strs(strsz + 1, 0);
            if (rd(stoff, strs.data(), strsz)) {
                std::vector<std::pair<uint32_t, std::string>> v;
                for (DWORD i = 0; i < fh.NumberOfSymbols; ) {
                    const uint8_t *e = &st[(size_t)i * 18];
                    uint32_t val; int16_t secn; uint16_t type;
                    memcpy(&val, e + 8, 4); memcpy(&secn, e + 12, 2); memcpy(&type, e + 14, 2);
                    const int naux = e[17];
                    if (type == 0x20 && secn >= 1 && secn <= (int)sec.size() && (sec[secn - 1].Characteristics & IMAGE_SCN_CNT_CODE)) {
                        std::string nm;
                        uint32_t z; memcpy(&z, e, 4);
                        if (z == 0) { uint32_t off; memcpy(&off, e + 4, 4); if (off < strsz) nm = &strs[off]; }
                        else { char b8[9]; memcpy(b8, e, 8); b8[8] = 0; nm = b8; }
                        if (!nm.empty()) v.emplace_back(sec[secn - 1].VirtualAddress + val, nm);
                    }
                    i += 1 + naux;
                }
                std::stable_sort(v.begin(), v.end(), [](const std::pair<uint32_t, std::string> &x, const std::pair<uint32_t, std::string> &y) { return x.first < y.first; });
                for (auto &p : v) {
                    if (!s_sym.empty() && s_sym.back().rva == p.first) continue;
                    s_sym.push_back(PrSym{ p.first, (uint32_t)s_symstr.size() });
                    s_symstr += p.second; s_symstr.push_back(0);
                }
            }
        }
    }
    CloseHandle(f);
}
static int sym_find(uint32_t rva) {            /* последняя функция с началом <= rva, -1 - нет */
    int lo = 0, hi = (int)s_sym.size();
    while (lo < hi) { const int mid = (lo + hi) / 2; if (s_sym[mid].rva <= rva) lo = mid + 1; else hi = mid; }
    return lo - 1;
}

/* ---------- раскрутка стека по копии (x64 .pdata/.xdata) ---------- */
struct PrStk { uintptr_t lo; size_t n; const uint8_t *buf; };
static int stk_rd(const PrStk &s, uint64_t a, uint64_t *v) {
    if (a < s.lo || a + 8 < a || a + 8 > s.lo + s.n) return 0;
    memcpy(v, s.buf + (size_t)(a - s.lo), 8);
    return 1;
}
static const PrRf *rf_find(const PrMod &m, DWORD rva) {
    if (!m.pd) return NULL;
    size_t lo = 0, hi = m.npd;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (rva < m.pd[mid].b) hi = mid;
        else if (rva >= m.pd[mid].e) lo = mid + 1;
        else return &m.pd[mid];
    }
    return NULL;
}
static int uw_slots(uint16_t c) {
    const int op = (c >> 8) & 15, info = c >> 12;
    switch (op) { case 1: return info ? 3 : 2; case 4: case 6: case 8: return 2; case 5: case 7: case 9: return 3; default: return 1; }
}
/* RIP в эпилоге (add rsp / pop / ret): коды раскрутки к нему не относятся - пройти его, как процессор */
static int uw_epilog(const PrStk &s, const PrMod &m, uint64_t *reg, uint64_t *rip) {
    const uint8_t *p = (const uint8_t *)(uintptr_t)*rip;
    if ((uintptr_t)p < m.base || (uintptr_t)p + 32 > m.end) return 0;
    uint64_t r[16];
    memcpy(r, reg, sizeof r);
    int i = 0;
    if (p[0] == 0x48 && p[1] == 0x83 && p[2] == 0xC4) { r[4] += (uint64_t)(int64_t)(int8_t)p[3]; i = 4; }
    else if (p[0] == 0x48 && p[1] == 0x81 && p[2] == 0xC4) { int32_t d; memcpy(&d, p + 3, 4); r[4] += (uint64_t)(int64_t)d; i = 7; }
    for (int k = 0; k < 10 && i < 28; k++) {
        uint64_t v;
        if (p[i] >= 0x58 && p[i] <= 0x5F && p[i] != 0x5C) { if (!stk_rd(s, r[4], &v)) return 0; r[p[i] - 0x58] = v; r[4] += 8; i++; }
        else if (p[i] == 0x41 && p[i + 1] >= 0x58 && p[i + 1] <= 0x5F) { if (!stk_rd(s, r[4], &v)) return 0; r[8 + p[i + 1] - 0x58] = v; r[4] += 8; i += 2; }
        else break;
    }
    if (p[i] == 0xC3 || (p[i] == 0xF3 && p[i + 1] == 0xC3) || p[i] == 0xC2) {
        uint64_t ra;
        if (!stk_rd(s, r[4], &ra)) return 0;
        r[4] += 8;
        if (p[i] == 0xC2) { uint16_t imm; memcpy(&imm, p + i + 1, 2); r[4] += imm; }
        memcpy(reg, r, sizeof r);
        *rip = ra;
        return 1;
    }
    return 0;
}
/* кадр вверх: reg[16] - целые регистры в порядке кодов раскрутки (RSP = reg[4]); 0 - дальше нельзя. Порядок - как у
 * RtlVirtualUnwind (по Wine): SET_FPREG ставит RSP на базу кадра, SAVE_NONVOL читает от неё */
static int uw_step(const PrStk &s, uint64_t *reg, uint64_t *rip, int leaf) {
    PrMod m;
    const uint64_t look = leaf ? *rip : *rip - 1;       /* адрес возврата может быть уже за концом вызвавшей (вызов noreturn) */
    if (!mod_copy((uintptr_t)look, &m)) return 0;
    if (leaf && uw_epilog(s, m, reg, rip)) return 1;
    const DWORD rva = (DWORD)(look - m.base);
    const PrRf *rf = rf_find(m, rva);
    if (rf) {
        const DWORD off = rva - rf->b;
        int pro = leaf;
        for (int chain = 0; chain < 8; chain++) {
            const DWORD u = rf->u;
            if (u & 1) {                                        /* RUNTIME_FUNCTION_INDIRECT */
                const uintptr_t q = m.base + (u & ~1u);
                if (q < m.base || q + sizeof(PrRf) > m.end) return 0;
                rf = (const PrRf *)q;
                continue;
            }
            const uint8_t *ui = (const uint8_t *)(m.base + u);
            if ((uintptr_t)ui < m.base || (uintptr_t)ui + 4 > m.end) return 0;
            const int flags = ui[0] >> 3, prolog = ui[1], nc = ui[2], freg = ui[3] & 15, foff = ui[3] >> 4;
            const uint16_t *code = (const uint16_t *)(ui + 4);
            const uintptr_t cend = (uintptr_t)(ui + 4 + 2 * (size_t)((nc + 1) & ~1));
            if (cend + ((flags & 4) ? sizeof(PrRf) : 0) > m.end) return 0;
            const int inpro = pro && off < (DWORD)prolog;
            uint64_t fb = reg[4];                               /* база кадра: RSP после пролога или регистр кадра минус смещение */
            if (freg) {
                int set = !inpro;
                for (int i = 0; inpro && i < nc; i += uw_slots(code[i]))
                    if (((code[i] >> 8) & 15) == 3 && (int)(code[i] & 0xFF) <= (int)off) set = 1;
                if (set) fb = reg[freg] - (uint64_t)foff * 16;
            }
            for (int i = 0; i < nc; ) {
                const int co = code[i] & 0xFF, op = (code[i] >> 8) & 15, info = code[i] >> 12, ns = uw_slots(code[i]);
                if (op > 10 || i + ns > nc) return 0;
                if (!inpro || co <= (int)off) {
                    uint64_t v;
                    switch (op) {
                    case 0: if (!stk_rd(s, reg[4], &v)) return 0; reg[info] = v; reg[4] += 8; break;            /* PUSH_NONVOL */
                    case 1: reg[4] += info ? ((uint64_t)code[i + 1] | ((uint64_t)code[i + 2] << 16)) : (uint64_t)code[i + 1] * 8; break;
                    case 2: reg[4] += (uint64_t)info * 8 + 8; break;                                             /* ALLOC_SMALL */
                    case 3: reg[4] = fb; break;                                                                  /* SET_FPREG */
                    case 4: if (!stk_rd(s, fb + (uint64_t)code[i + 1] * 8, &v)) return 0; reg[info] = v; break;  /* SAVE_NONVOL */
                    case 5: if (!stk_rd(s, fb + ((uint64_t)code[i + 1] | ((uint64_t)code[i + 2] << 16)), &v)) return 0; reg[info] = v; break;
                    case 10: {                                                                                    /* PUSH_MACHFRAME */
                        const uint64_t a = reg[4] + (info ? 8 : 0);
                        uint64_t r2, sp;
                        if (!stk_rd(s, a, &r2) || !stk_rd(s, a + 24, &sp)) return 0;
                        *rip = r2; reg[4] = sp;
                        return 1; }
                    default: break;                                                                               /* XMM, эпилог v2 */
                    }
                }
                i += ns;
            }
            if (flags & 4) { rf = (const PrRf *)cend; pro = 0; continue; }   /* UNW_FLAG_CHAININFO */
            break;
        }
    }
    uint64_t ra;
    if (!stk_rd(s, reg[4], &ra)) return 0;
    reg[4] += 8;
    *rip = ra;
    return 1;
}
/* адрес -> начало его функции (ключ счёта): COFF у нашего exe, .pdata у остальных; вне функций - с точностью 16 байт */
static uintptr_t fn_norm(uintptr_t a) {
    PrMod m;
    if (!mod_copy(a, &m)) return a & ~(uintptr_t)15;
    const DWORD rva = (DWORD)(a - m.base);
    if (m.exe && !s_sym.empty()) {
        const int i = sym_find(rva);
        if (i >= 0) return m.base + s_sym[i].rva;
    }
    const PrRf *rf = rf_find(m, rva);
    return rf ? m.base + rf->b : (a & ~(uintptr_t)15);
}

/* ---------- сэмплер главного потока ---------- */
enum { PR_DEPTH = 12, PR_TAB = 1 << 15 };
struct PrEnt { uint32_t count; uint8_t mode, n; uint16_t pad; uint32_t run, pad2; uintptr_t f[PR_DEPTH]; };   /* run - снимки, где поток шёл */
static PrEnt *s_tab = NULL;
static long s_tab_used = 0, s_lost = 0, s_smp_n[DCPR_MODES];
static double s_susp_us = 0.0, s_susp_max_us = 0.0, s_land_max_us = 0.0;   /* стоит: от регистров до пуска; доходит: от SuspendThread */
static long s_susp_n = 0, s_run_meas = 0;        /* s_run_meas - снимков, где мерилось, шёл ли поток */
static SRWLOCK s_tlk = SRWLOCK_INIT;
static int tab_put(int mode, const uintptr_t *f, int n, bool ins, int run) {   /* под s_tlk: ключ есть - счёт; нет - новый, если ins; -> ячейка, -1 - нет */
    uint32_t h = 2166136261u ^ (uint32_t)mode ^ ((uint32_t)n << 8);
    for (int i = 0; i < n; i++) { uint64_t x = f[i]; for (int k = 0; k < 8; k++) { h ^= (uint32_t)(x & 0xFF); h *= 16777619u; x >>= 8; } }
    for (uint32_t p = 0; p < 64; p++) {
        const int slot = (int)((h + p) & (PR_TAB - 1));
        PrEnt &e = s_tab[slot];
        if (!e.count) {
            if (!ins || s_tab_used >= (long)PR_TAB - 64) return -1;
            e.count = 1; e.run = (uint32_t)run; e.mode = (uint8_t)mode; e.n = (uint8_t)n;
            for (int i = 0; i < n; i++) e.f[i] = f[i];
            s_tab_used++;
            return slot;
        }
        if (e.mode == mode && e.n == n && !memcmp(e.f, f, sizeof(uintptr_t) * (size_t)n)) { e.count++; e.run += (uint32_t)run; return slot; }
    }
    return -1;
}
static int tab_add(int mode, const uintptr_t *f, int n, int run) {
    AcquireSRWLockExclusive(&s_tlk);
    s_smp_n[mode]++;
    /* таблица заполняется - НОВЫЕ ключи короче (лист и два вызова, почти полна - лист); уже известные считаются целиком */
    const int cut = s_tab_used * 10 >= (long)PR_TAB * 9 ? 1 : s_tab_used * 10 >= (long)PR_TAB * 7 ? 3 : PR_DEPTH;
    int slot = tab_put(mode, f, n, n <= cut, run);
    if (slot < 0 && n > cut) slot = tab_put(mode, f, cut, true, run);
    if (slot < 0) s_lost++;
    ReleaseSRWLockExclusive(&s_tlk);
    return slot;
}
/* снимки ждут конца своей развёртки (п. 1 сверки с Black): сэмплер кладёт, поток записи разбирает (по одному писателю и читателю) */
struct PrPend { uint32_t vb; float t; uint16_t slot; uint8_t run, pad; };
enum { PR_PEND = 8192 };
static PrPend s_pend[PR_PEND];
static std::atomic<uint32_t> s_pend_head(0), s_pend_tail(0);
static long s_pend_lost = 0;                     /* под s_tlk: очередь полна - снимок только в «all» */
static uint8_t s_stk[32768];
static DWORD WINAPI smp_main(void *) {
    dcpr_thread_name(L"dc_perfrec_sampler");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    while (!s_coff_ready.load() && !s_stop.load()) Sleep(10);   /* начала функций (COFF) готовит поток записи */
    /* п. 2 сверки с Black: шёл ли поток в миг снимка - его такты за 20 мкс прямо перед SuspendThread против тактов TSC (окно
     * через саму остановку врёт: она съедает половину тактов окна - шапка) */
    typedef BOOL (WINAPI *QcycFn2)(HANDLE, PULONG64);
    const QcycFn2 qt = (s_run_on && !s_wine) ? (QcycFn2)(void (*)(void))pr_proc(L"kernel32.dll", "QueryThreadCycleTime") : NULL;
    const LONGLONG run_win = s_qpf / 50000 > 0 ? s_qpf / 50000 : 1;   /* 20 мкс в отсчётах QPC */
    typedef HANDLE (WINAPI *CwtFn)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
    CwtFn cwt = (CwtFn)(void (*)(void))pr_proc(L"kernel32.dll", "CreateWaitableTimerExW");
    HANDLE tm = cwt ? cwt(NULL, NULL, 0x2 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS) : NULL;
    if (!tm && cwt) tm = cwt(NULL, NULL, 0, TIMER_ALL_ACCESS);
    const LONGLONG period = 10000000LL / s_hz;
    const double us = 1e6 / (double)s_qpf;
    while (!s_stop.load()) {
        if (tm) { LARGE_INTEGER due; due.QuadPart = -period; SetWaitableTimer(tm, &due, 0, NULL, NULL, FALSE); WaitForSingleObject(tm, 1000); }
        else Sleep((DWORD)(1000 / s_hz > 0 ? 1000 / s_hz : 1));
        if (s_stop.load()) break;
        const int mode = s_mode.load(std::memory_order_relaxed);
        CONTEXT c;
        memset(&c, 0, sizeof c);
        c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        ULONG64 ca = 0, cs = 0;
        uint64_t ta = 0, ts = 0;
        int meas = 0;
        if (qt && qt(s_main_h, &ca)) {
            ta = pr_tsc();
            const LONGLONG qw = pr_qpc();
            while (pr_qpc() - qw < run_win) YieldProcessor();
            if (qt(s_main_h, &cs)) { ts = pr_tsc(); meas = 1; }
        }
        const LONGLONG t0 = pr_qpc();
        if (SuspendThread(s_main_h) == (DWORD)-1) { Sleep(100); continue; }
        /* поток стоит: только регистры и копия стека (VirtualQuery и memcpy не берут замков пользовательского режима) */
        const BOOL ok = GetThreadContext(s_main_h, &c);
        const LONGLONG t1 = pr_qpc();   /* до сих пор он мог идти: в ядре остановка доходит на выходе из вызова */
        /* развёртка, которой принадлежит снимок: пока главный поток стоит, номер не сдвинется */
        const uint32_t vb = s_vb_seq.load(std::memory_order_acquire);
        size_t n = 0;
        if (ok) {
            MEMORY_BASIC_INFORMATION mb;
            if (VirtualQuery((LPCVOID)(uintptr_t)c.Rsp, &mb, sizeof mb) == sizeof mb && mb.State == MEM_COMMIT &&
                !(mb.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
                const uintptr_t end = (uintptr_t)mb.BaseAddress + mb.RegionSize;
                n = end > (uintptr_t)c.Rsp ? end - (uintptr_t)c.Rsp : 0;
                if (n > sizeof s_stk) n = sizeof s_stk;
                if (n) memcpy(s_stk, (const void *)(uintptr_t)c.Rsp, n);
            }
        }
        ResumeThread(s_main_h);
        const double su = (double)(pr_qpc() - t1) * us, sw = (double)(t1 - t0) * us;
        if (!ok) continue;
        const PrStk s = { (uintptr_t)c.Rsp, n, s_stk };
        uint64_t reg[16] = { c.Rax, c.Rcx, c.Rdx, c.Rbx, c.Rsp, c.Rbp, c.Rsi, c.Rdi,     /* номера регистров кодов раскрутки */
                             c.R8, c.R9, c.R10, c.R11, c.R12, c.R13, c.R14, c.R15 };
        uint64_t rip = c.Rip;
        uintptr_t f[PR_DEPTH];
        int k = 0;
        f[k++] = fn_norm((uintptr_t)rip);
        for (int d = 0; k < PR_DEPTH; d++) {
            const uint64_t sp0 = reg[4];
            if (!uw_step(s, reg, &rip, d == 0) || rip < 0x10000 || reg[4] <= sp0) break;
            const uintptr_t fnv = fn_norm((uintptr_t)rip - 1);   /* адрес возврата - внутри вызвавшей */
            if (fnv != f[k - 1]) f[k++] = fnv;
        }
        /* шёл: такты потока за окно не меньше половины тактов TSC (как у Black); иначе был готов без ядра (вытеснен) или стоял в ядре */
        const int mrun = meas && cs >= ca && ts > ta;
        const int run = mrun ? ((cs - ca) * 2 >= (ts - ta) ? 1 : 0) : 1;
        const int slot = tab_add(mode < 0 || mode >= DCPR_MODES ? DCPR_OTHER : mode, f, k, run);
        int plost = 0;
        if (s_split && slot >= 0) {
            const uint32_t hd = s_pend_head.load(std::memory_order_relaxed);
            if (hd - s_pend_tail.load(std::memory_order_acquire) < (uint32_t)PR_PEND) {
                PrPend &p = s_pend[hd % PR_PEND];
                p.vb = vb; p.t = (float)pr_now_s(); p.slot = (uint16_t)slot; p.run = (uint8_t)run; p.pad = 0;
                s_pend_head.store(hd + 1, std::memory_order_release);
            } else plost = 1;
        }
        AcquireSRWLockExclusive(&s_tlk);
        if (mrun) s_run_meas++;
        s_pend_lost += plost;
        s_susp_us += su; s_susp_n++;
        if (su > s_susp_max_us) s_susp_max_us = su;
        if (sw > s_land_max_us) s_land_max_us = sw;
        ReleaseSRWLockExclusive(&s_tlk);
    }
    if (tm) CloseHandle(tm);
    return 0;
}

/* ---------- потоки, процесс, машина (поток записи, раз в секунду) ---------- */
struct PrThr {
    DWORD tid; HANDLE h; int alive, named;
    uint64_t cyc; ULONGLONG ft, born;               /* born - время рождения: номер завершённого потока может взять новый */
    uintptr_t start;
    double cpu_s, last_s;
    char name[64];
};
static std::vector<PrThr> &s_thr = *new std::vector<PrThr>;
static int s_use_cyc = -1;
static double s_tsc_hz = 0.0;
typedef BOOL (WINAPI *QcycFn)(HANDLE, PULONG64);
static QcycFn p_qtct = NULL, p_qpct = NULL;
static void thr_name(PrThr &t) {
    typedef HRESULT (WINAPI *Fn)(HANDLE, PWSTR *);
    static Fn f = (Fn)(void (*)(void))pr_proc(L"kernel32.dll", "GetThreadDescription");
    if (!f || !t.h) return;
    PWSTR w = NULL;
    if (SUCCEEDED(f(t.h, &w)) && w) {
        size_t k = 0;
        for (const wchar_t *p = w; *p && k + 1 < sizeof t.name; p++) t.name[k++] = (*p >= 32 && *p < 127) ? (char)*p : '?';
        t.name[k] = 0;
        if (k) t.named = 1;
        LocalFree(w);
    }
}
static ULONGLONG ft_u64(const FILETIME &f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }
struct PrMachine { double proc_s, sys_busy; ULONGLONG idle, kern, user; uint64_t pcyc; ULONGLONG pft; double proc_last, sys_last; };
static PrMachine s_mach;
static int thr_known(DWORD tid, HANDLE h) {      /* живой с этим номером - известен; завершённый - если тот же (время рождения по h) */
    ULONGLONG born = ~0ull;
    for (const auto &t : s_thr) {
        if (t.tid != tid) continue;
        if (t.alive) return 1;
        if (born == ~0ull) { FILETIME a, b, k, u; born = (h && GetThreadTimes(h, &a, &b, &k, &u)) ? ft_u64(a) : 0; }
        if (born && t.born == born) return 1;      /* завершённый, но ещё не удалённый (держат чужие дескрипторы) - перебор отдаёт его снова */
    }
    return 0;
}
static void thr_add(DWORD tid, HANDLE h) {        /* новый поток процесса; h - его открытый дескриптор, теперь наш */
    PrThr t;
    memset(&t, 0, sizeof t);
    t.tid = tid;
    t.h = h;
    t.alive = 1;
    typedef LONG (WINAPI *NqitFn)(HANDLE, int, PVOID, ULONG, PULONG);
    static NqitFn nq = (NqitFn)(void (*)(void))pr_proc(L"ntdll.dll", "NtQueryInformationThread");
    PVOID sa = NULL;
    if (nq && nq(t.h, 9 /* ThreadQuerySetWin32StartAddress */, &sa, sizeof sa, NULL) == 0) t.start = (uintptr_t)sa;
    FILETIME a, b, k, u;
    const BOOL okt = GetThreadTimes(t.h, &a, &b, &k, &u);
    if (okt) t.born = ft_u64(a);
    if (!okt || ft_u64(a) < s_start_ft) {          /* был до начала записи - счёт с этой минуты; родившийся позже - с рождения */
        if (p_qtct) p_qtct(t.h, &t.cyc);
        if (okt) t.ft = ft_u64(k) + ft_u64(u);
    }
    thr_name(t);
    s_thr.push_back(t);
}
static int s_ngnt_bad = 0;
static double thr_tick(int tick) {               /* -> секунды процессора главного потока за этот такт */
    /* Новые потоки: перебор только своих (NtGetNextThread, ~0.01 мс). Снимок Toolhelp - на всю машину: на машине игрока
     * с 7500 потоками его обход стоил ~30 мс в секунду (3.7 % ядра) - он теперь только запасной, раз в 10 с. */
    const DWORD acc = THREAD_QUERY_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION;
    typedef LONG (WINAPI *NgntFn)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);
    static NgntFn ngnt = (NgntFn)(void (*)(void))pr_proc(L"ntdll.dll", "NtGetNextThread");
    if (ngnt && !s_ngnt_bad) {
        HANDLE cur = NULL;
        int keep = 0;
        for (int g = 0; g < 4096; g++) {
            HANDLE nx = NULL;
            const LONG st = ngnt(GetCurrentProcess(), cur, acc, 0, 0, &nx);
            if (cur && !keep) CloseHandle(cur);      /* прежний - курсор перебора, закрыть можно только теперь */
            cur = NULL; keep = 0;
            if (st != 0 || !nx) {
                if (g == 0 && st != (LONG)0x8000001A /* STATUS_NO_MORE_ENTRIES */) s_ngnt_bad = 1;
                break;
            }
            cur = nx;
            const DWORD tid = GetThreadId(nx);
            if (tid && s_thr.size() < 512 && !thr_known(tid, nx)) { thr_add(tid, nx); keep = 1; }
        }
        if (cur && !keep) CloseHandle(cur);
    }
    if ((!ngnt || s_ngnt_bad) && tick % 10 == 0) {
        const DWORD pid = GetCurrentProcessId();
        HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (sn != INVALID_HANDLE_VALUE) {
            THREADENTRY32 te;
            te.dwSize = sizeof te;
            if (Thread32First(sn, &te)) do {
                if (te.th32OwnerProcessID != pid || te.dwSize < 16) continue;
                if (s_thr.size() >= 512 || thr_known(te.th32ThreadID, NULL)) continue;
                HANDLE h = OpenThread(acc, FALSE, te.th32ThreadID);
                if (h && thr_known(te.th32ThreadID, h)) { CloseHandle(h); h = NULL; }
                if (h) thr_add(te.th32ThreadID, h);
            } while (Thread32Next(sn, &te));
            CloseHandle(sn);
        }
    }
    double main_s = 0.0;
    for (auto &t : s_thr) {
        if (!t.h) continue;
        uint64_t cyc = 0;
        ULONGLONG ft = 0;
        FILETIME a, b, k, u;
        const int okc = p_qtct && p_qtct(t.h, &cyc);
        if (GetThreadTimes(t.h, &a, &b, &k, &u)) ft = ft_u64(k) + ft_u64(u);
        double d = (s_use_cyc > 0 && okc && s_tsc_hz > 0.0) ? (double)(cyc - t.cyc) / s_tsc_hz : (double)(ft - t.ft) * 1e-7;
        if (d < 0.0) d = 0.0;
        t.cyc = cyc; t.ft = ft; t.cpu_s += d; t.last_s = d;
        if (t.tid == GetThreadId(s_main_h)) main_s = d;
        if (!t.named && tick % 5 == 0) thr_name(t);
        DWORD code = 0;
        if (GetExitCodeThread(t.h, &code) && code != STILL_ACTIVE) { t.alive = 0; CloseHandle(t.h); t.h = NULL; }
    }
    {   /* процесс и машина */
        uint64_t pc = 0;
        FILETIME a, b, k, u, fi, fk, fu;
        ULONGLONG pft = 0;
        const int okc = p_qpct && p_qpct(GetCurrentProcess(), &pc);
        if (GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u)) pft = ft_u64(k) + ft_u64(u);
        double d = (s_use_cyc > 0 && okc && s_tsc_hz > 0.0) ? (double)(pc - s_mach.pcyc) / s_tsc_hz : (double)(pft - s_mach.pft) * 1e-7;
        if (d < 0.0 || !s_mach.pft) d = 0.0;
        s_mach.pcyc = pc; s_mach.pft = pft; s_mach.proc_s += d; s_mach.proc_last = d;
        if (GetSystemTimes(&fi, &fk, &fu)) {
            const ULONGLONG i2 = ft_u64(fi), k2 = ft_u64(fk), u2 = ft_u64(fu);
            const double all = (double)((k2 - s_mach.kern) + (u2 - s_mach.user)), idle = (double)(i2 - s_mach.idle);
            s_mach.sys_last = (s_mach.kern && all > 0.0) ? 1.0 - idle / all : 0.0;
            if (s_mach.sys_last < 0.0) s_mach.sys_last = 0.0;
            s_mach.idle = i2; s_mach.kern = k2; s_mach.user = u2;
        }
    }
    return main_s;
}

/* ---------- лента ---------- */
struct PrLine {
    float t, max_int, busy, gpu, main_cpu, proc_cpu, sys_cpu;
    uint8_t mode, pres_known;
    uint16_t vbl, pres, pnew, pbtw, late, skips, moved, dry;
};
enum { PR_LINES = 3600 };
static PrLine s_line[PR_LINES];
static long s_line_n = 0;
struct PrModeRec { double secs, main_s, proc_s; };
static PrModeRec s_mr[DCPR_MODES];
static void sec_tick(double t, double dt, int tick) {
    const double el = (double)(pr_qpc() - s_tq0) / (double)s_qpf;
    if (el > 0.5) s_tsc_hz = (double)(pr_tsc() - s_tsc0) / el;
    if (s_use_cyc < 0) s_use_cyc = p_qtct && p_qpct && !s_wine ? 1 : 0;
    PrSec c;
    AcquireSRWLockExclusive(&s_lk);
    c = s_sec;
    memset(&s_sec, 0, sizeof s_sec);
    ReleaseSRWLockExclusive(&s_lk);
    int mode = -1;
    long best = 0;
    for (int i = 0; i < DCPR_MODES; i++) if (c.vb[i] > best) { best = c.vb[i]; mode = i; }
    if (mode < 0) mode = s_mode.load();
    double main_s = thr_tick(tick);
    if (s_use_cyc > 0 && dt > 0.2 && main_s > dt * 1.15) {   /* такты не похожи на время (Wine?) - дальше по GetThreadTimes */
        s_use_cyc = 0;
        main_s = dt;
    }
    s_mr[mode].secs += dt; s_mr[mode].main_s += main_s; s_mr[mode].proc_s += s_mach.proc_last;
    PrLine &l = s_line[s_line_n % PR_LINES];
    s_line_n++;
    memset(&l, 0, sizeof l);
    auto u16 = [](long v) { return (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v); };
    l.t = (float)t; l.mode = (uint8_t)mode; l.pres_known = (uint8_t)c.pres_known;
    l.vbl = u16((long)(c.vbl / (dt > 0.01 ? dt : 1.0) + 0.5));
    l.pres = u16((long)(c.presents / (dt > 0.01 ? dt : 1.0) + 0.5));
    l.pnew = u16(c.pic_new); l.pbtw = u16(c.pic_btw);
    l.late = u16(c.late); l.skips = u16(c.skips); l.moved = u16(c.moved); l.dry = u16(c.dry);
    l.max_int = (float)c.max_int;
    l.busy = (float)(c.wall_ms > 0.0 ? 100.0 * c.busy_ms / c.wall_ms : 0.0);
    l.gpu = (float)(c.gpu_n ? c.gpu_ms / (double)c.gpu_n : 0.0);
    l.main_cpu = (float)(dt > 0.01 ? 100.0 * main_s / dt : 0.0);
    l.proc_cpu = (float)(dt > 0.01 ? 100.0 * s_mach.proc_last / dt : 0.0);
    l.sys_cpu = (float)(100.0 * s_mach.sys_last);
}

/* ---------- разбор развёрток и их снимков (поток записи, раз в секунду; п. 1 и 4 сверки с Black) ---------- */
struct PrAcc { double n, iv, busy, emu, sleep, gpu, gpu_n, pm, pm_n, po, po_n, shown, shown_n, pipes, pipe_ms; };
static PrAcc *s_acc = NULL;                      /* [экран * (PR_HB + 1) + корзина работы]: развёртки без пауз */
static PrAcc s_accl[DCPR_MODES];                 /* опоздавшие (PRF_BAD) */
struct PrCls { uint32_t vb; uint16_t bucket; uint8_t mode, flags; };
static PrCls s_cls[PR_VBR];                      /* класс развёртки по её номеру - для её снимков */
static uint32_t s_vb_rd = 0;                     /* следующая развёртка кольца */
static long s_vb_lost = 0;
enum { PR_WORST = 30, PR_WSMP = 64 };
struct PrWorst { PrVbRec r; uint32_t vb; int ns; uint16_t smp[PR_WSMP]; };   /* smp: ячейка таблицы | 0x8000 - поток шёл */
static PrWorst s_worst[PR_WORST];
static int s_nworst = 0;
enum { PR_SLOG = 1 << 21 };                      /* ~3 часа при 200 снимках в секунду */
/* разобранные снимки: ячейка (15 бит) | шёл << 15 | корзина работы развёртки << 16 | развёртка опоздала << 26 | её экран << 27 */
static uint32_t *s_slog = NULL;
static long s_slog_n = 0, s_slog_drop = 0, s_unres = 0;
static void acc_add(PrAcc &a, const PrVbRec &r) {
    a.n += 1.0; a.iv += r.iv; a.busy += r.busy; a.emu += r.emu; a.sleep += r.sleep;
    if (r.flags & PRF_GPU) { a.gpu += r.gpu; a.gpu_n += 1.0; }
    a.pm += r.pm_ms; a.pm_n += r.pm_n; a.po += r.po_ms; a.po_n += r.po_n;
    if (r.shown != 0xFFFF) { a.shown += r.shown; a.shown_n += 1.0; }
    a.pipes += r.pipes; a.pipe_ms += r.pipe_ms;
}
static void acc_mix(PrAcc &a, const PrAcc &x, double w) {   /* a += x * w */
    a.n += x.n * w; a.iv += x.iv * w; a.busy += x.busy * w; a.emu += x.emu * w; a.sleep += x.sleep * w; a.gpu += x.gpu * w;
    a.gpu_n += x.gpu_n * w; a.pm += x.pm * w; a.pm_n += x.pm_n * w; a.po += x.po * w; a.po_n += x.po_n * w; a.shown += x.shown * w;
    a.shown_n += x.shown_n * w; a.pipes += x.pipes * w; a.pipe_ms += x.pipe_ms * w;
}
static void split_reset(void) {                  /* поток записи, в начале записи */
    if (!s_split) return;
    if (!s_acc) s_acc = (PrAcc *)VirtualAlloc(NULL, sizeof(PrAcc) * DCPR_MODES * (PR_HB + 1), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    else memset(s_acc, 0, sizeof(PrAcc) * DCPR_MODES * (PR_HB + 1));
    if (!s_slog) s_slog = (uint32_t *)VirtualAlloc(NULL, sizeof(uint32_t) * PR_SLOG, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    memset(s_accl, 0, sizeof s_accl);
    memset(s_cls, 0xFF, sizeof s_cls);
    s_vb_rd = 0; s_vb_lost = 0; s_nworst = 0; s_slog_n = 0; s_slog_drop = 0; s_unres = 0;
}
static void split_drain(double now) {
    if (!s_split || !s_acc) return;
    /* законченные развёртки: класс, средние по корзинам, самые долгие */
    const uint32_t hd = s_vb_seq.load(std::memory_order_acquire);
    if (hd - s_vb_rd > (uint32_t)PR_VBR - 256) { s_vb_lost += (long)(hd - s_vb_rd - ((uint32_t)PR_VBR - 256)); s_vb_rd = hd - ((uint32_t)PR_VBR - 256); }
    for (; s_vb_rd != hd; s_vb_rd++) {
        const PrVbRec r = s_vbr[s_vb_rd % PR_VBR];
        PrCls &c = s_cls[s_vb_rd % PR_VBR];
        c.vb = s_vb_rd; c.bucket = r.bucket; c.mode = r.mode; c.flags = r.flags;
        if (r.flags & PRF_PAUSE) continue;
        const int m = r.mode < DCPR_MODES ? r.mode : DCPR_OTHER;
        acc_add(s_acc[m * (PR_HB + 1) + (r.bucket <= PR_HB ? r.bucket : PR_HB)], r);
        if (r.flags & PRF_BAD) acc_add(s_accl[m], r);
        int w = -1;
        if (s_nworst < PR_WORST) w = s_nworst++;
        else {
            int mi = 0;
            for (int i = 1; i < PR_WORST; i++) if (s_worst[i].r.iv < s_worst[mi].r.iv) mi = i;
            if (r.iv > s_worst[mi].r.iv) w = mi;
        }
        if (w >= 0) { s_worst[w].r = r; s_worst[w].vb = s_vb_rd; s_worst[w].ns = 0; }
    }
    /* снимки законченных развёрток - с классом своей развёртки */
    uint32_t tl = s_pend_tail.load(std::memory_order_relaxed);
    const uint32_t ph = s_pend_head.load(std::memory_order_acquire);
    for (; tl != ph; tl++) {
        const PrPend p = s_pend[tl % PR_PEND];
        if ((int32_t)(p.vb - s_vb_rd) >= 0) {   /* её развёртка ещё идёт */
            if (now - (double)p.t < 2.2) break;
            s_unres++;                          /* не кончилась за 2.2 с - пауза (интервал больше 2 с): без класса */
            continue;
        }
        const PrCls &c = s_cls[p.vb % PR_VBR];
        if (c.vb != p.vb || (c.flags & PRF_PAUSE)) { s_unres++; continue; }
        if (s_slog && s_slog_n < (long)PR_SLOG)
            s_slog[s_slog_n++] = (uint32_t)p.slot | ((uint32_t)(p.run ? 1 : 0) << 15) | ((uint32_t)(c.bucket <= PR_HB ? c.bucket : PR_HB) << 16) |
                                 ((uint32_t)((c.flags & PRF_BAD) ? 1 : 0) << 26) | ((uint32_t)(c.mode < DCPR_MODES ? c.mode : DCPR_OTHER) << 27);
        else s_slog_drop++;
        for (int i = 0; i < s_nworst; i++) if (s_worst[i].vb == p.vb) {
            if (s_worst[i].ns < PR_WSMP) s_worst[i].smp[s_worst[i].ns] = (uint16_t)(p.slot | (p.run ? 0x8000 : 0));
            s_worst[i].ns++;
            break;
        }
    }
    s_pend_tail.store(tl, std::memory_order_release);
}

/* ---------- имена функций и статьи (поток записи) ---------- */
struct PrFn { std::string disp, match; int cat, waitleaf, owner, exe; };
static std::vector<PrFn> &s_fn = *new std::vector<PrFn>;
static std::unordered_map<uintptr_t, int> &s_fn_of = *new std::unordered_map<uintptr_t, int>;
struct PrExp { uint32_t rva; std::string name; };
static std::unordered_map<uintptr_t, std::vector<PrExp>> &s_exp = *new std::unordered_map<uintptr_t, std::vector<PrExp>>;   /* по базе модуля */
static int s_dbh = -1;
typedef DWORD (WINAPI *SymSetOptionsFn)(DWORD);
typedef DWORD (WINAPI *SymGetOptionsFn)(void);
typedef BOOL (WINAPI *SymInitializeFn)(HANDLE, PCSTR, BOOL);
typedef BOOL (WINAPI *SymFromAddrFn)(HANDLE, DWORD64, PDWORD64, void *);
static SymFromAddrFn p_sfa = NULL;
static std::string demangle(const char *s) {
    /* Itanium (Clang): _Z[L]<n><имя>..., _ZN<n><имя><n><имя>...E - только имена, без типов */
    if (s[0] != '_' || s[1] != 'Z') return s;
    const char *p = s + 2;
    std::string out;
    if (*p == 'L') p++;
    auto part = [&](void) -> bool {
        if (*p < '0' || *p > '9') return false;
        int n = 0;
        while (*p >= '0' && *p <= '9') n = n * 10 + (*p++ - '0');
        if (n <= 0 || (int)strlen(p) < n) return false;
        std::string id(p, (size_t)n);
        p += n;
        if (id.compare(0, 12, "_GLOBAL__N_1") == 0) id = "(anonymous)";
        if (!out.empty()) out += "::";
        out += id;
        return true;
    };
    if (*p == 'Z') {                            /* локальная сущность: _ZZ<функция>E<что>, вложенная - _ZZZ, статическая - _ZZL */
        while (*p == 'Z' || *p == 'L') p++;
        if (*p == 'N') { p++; while (*p == 'K' || *p == 'V' || *p == 'r') p++; while (*p && *p != 'E') if (!part()) break; }
        else part();
        if (out.empty()) return s;
        std::string tail;                       /* что внутри: лямбды Clang - $_N и безымянные Ul...E_ */
        for (const char *q = p; *q; q++) {
            if (q[0] == '$' && q[1] == '_' && q[2] >= '0' && q[2] <= '9') {
                const char *e = q + 2;
                while (*e >= '0' && *e <= '9') e++;
                tail += "::" + std::string(q, (size_t)(e - q));
                q = e - 1;
            } else if (q[0] == 'U' && q[1] == 'l') { tail += "::(lambda)"; break; }
        }
        return out + (tail.empty() ? "::(local)" : tail);
    }
    if (*p == 'N') {
        p++;
        while (*p == 'K' || *p == 'V' || *p == 'r' || *p == 'R' || *p == 'O') p++;
        while (*p && *p != 'E') if (!part()) break;
    } else part();
    return out.empty() ? std::string(s) : out;
}
static const std::vector<PrExp> &exports_of(const PrMod &m) {
    auto it = s_exp.find(m.base);
    if (it != s_exp.end()) return it->second;
    std::vector<PrExp> &v = s_exp[m.base];
    const uint8_t *b = (const uint8_t *)m.base;
    const size_t sz = m.end - m.base;
    const IMAGE_DOS_HEADER *dh = (const IMAGE_DOS_HEADER *)b;
    if (sz < 0x400 || dh->e_magic != IMAGE_DOS_SIGNATURE || (size_t)dh->e_lfanew + sizeof(IMAGE_NT_HEADERS64) > sz) return v;
    const IMAGE_NT_HEADERS64 *nh = (const IMAGE_NT_HEADERS64 *)(b + dh->e_lfanew);
    if (nh->Signature != IMAGE_NT_SIGNATURE || nh->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return v;
    const IMAGE_DATA_DIRECTORY &d = nh->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!d.VirtualAddress || (size_t)d.VirtualAddress + sizeof(IMAGE_EXPORT_DIRECTORY) > sz) return v;
    const IMAGE_EXPORT_DIRECTORY *ex = (const IMAGE_EXPORT_DIRECTORY *)(b + d.VirtualAddress);
    if ((size_t)ex->AddressOfFunctions + 4ull * ex->NumberOfFunctions > sz || (size_t)ex->AddressOfNames + 4ull * ex->NumberOfNames > sz ||
        (size_t)ex->AddressOfNameOrdinals + 2ull * ex->NumberOfNames > sz) return v;
    const DWORD *fns = (const DWORD *)(b + ex->AddressOfFunctions), *nms = (const DWORD *)(b + ex->AddressOfNames);
    const WORD *ords = (const WORD *)(b + ex->AddressOfNameOrdinals);
    for (DWORD i = 0; i < ex->NumberOfNames && i < 200000; i++) {
        const WORD o = ords[i];
        if (o >= ex->NumberOfFunctions || nms[i] >= sz) continue;
        const DWORD rva = fns[o];
        if (!rva || rva >= sz || (rva >= d.VirtualAddress && rva < d.VirtualAddress + d.Size)) continue;   /* пересылка */
        const char *nm = (const char *)(b + nms[i]);
        size_t L = 0;
        while (nms[i] + L < sz && nm[L] && L < 200) L++;
        v.push_back(PrExp{ rva, std::string(nm, L) });
    }
    std::sort(v.begin(), v.end(), [](const PrExp &x, const PrExp &y) { return x.rva < y.rva; });
    return v;
}
static std::string exe_name(uintptr_t a, const PrMod &m) {
    const DWORD rva = (DWORD)(a - m.base);
    char buf[64];
    if (!s_sym.empty()) {
        const int i = sym_find(rva);
        if (i >= 0 && rva - s_sym[i].rva < (1u << 20)) return demangle(&s_symstr[s_sym[i].name]);
    } else {
        if (s_dbh < 0) {                        /* дев (MSVC): имена из PDB */
            s_dbh = 0;
            HMODULE dh = LoadLibraryW(L"dbghelp.dll");
            if (dh) {
                SymSetOptionsFn so = (SymSetOptionsFn)(void (*)(void))GetProcAddress(dh, "SymSetOptions");
                SymGetOptionsFn go = (SymGetOptionsFn)(void (*)(void))GetProcAddress(dh, "SymGetOptions");
                SymInitializeFn si = (SymInitializeFn)(void (*)(void))GetProcAddress(dh, "SymInitialize");
                p_sfa = (SymFromAddrFn)(void (*)(void))GetProcAddress(dh, "SymFromAddr");
                if (so && go && si && p_sfa) {
                    dc_dbghelp_lock(1);
                    so(go() | 0x2 /* UNDNAME */ | 0x4 /* DEFERRED_LOADS */ | 0x10 /* LOAD_LINES */ | 0x200 /* FAIL_CRITICAL_ERRORS */ | 0x80000 /* NO_PROMPTS */);
                    si(GetCurrentProcess(), NULL, TRUE);   /* уже открыт (freeze_heartbeat, debug_server) - тот и работает */
                    dc_dbghelp_lock(0);
                    s_dbh = 1;
                }
            }
        }
        if (s_dbh > 0) {
            union { SYMBOL_INFO si; char b[sizeof(SYMBOL_INFO) + 256]; } u;
            memset(&u, 0, sizeof u);
            u.si.SizeOfStruct = sizeof(SYMBOL_INFO);
            u.si.MaxNameLen = 255;
            DWORD64 disp = 0;
            dc_dbghelp_lock(1);
            const BOOL ok = p_sfa(GetCurrentProcess(), (DWORD64)a, &disp, &u.si);
            dc_dbghelp_lock(0);
            if (ok && u.si.Name[0]) return std::string(u.si.Name);
        }
    }
    snprintf(buf, sizeof buf, "+0x%X", (unsigned)rva);
    return buf;
}
struct PrRule { const char *name, *pats; };
/* Как tools\perf\cat_prof.py: от листа к корню, первый кадр, совпавший хоть с одним правилом (в кадре - первое правило);
 * «!x» - имя начинается с x. 02.11 по цепочкам вызовов: всё под sdl_vblank_present лежит и под gpu_vblank_tick - темп, лица и
 * своя работа развёртки уходили в «GPU commands»; теперь у них свои статьи, ближе к листу. CRT - последнее правило (берётся,
 * только если выше по стеку своей статьи нет). */
static const PrRule kRules[] = {
    { "pacing (timers, spin)", "RtlQueryPerformanceCounter|QueryPerformanceCounter|!SDL_GetPerformanceCounter|!pace_|ZwSetTimer|NtSetTimer|SetWaitableTimer" },
    { "logs (stderr, files)", "NtWriteFile|ZwWriteFile|!fprintf|!fputs|!fwrite|!fflush|!vfprintf|stdio_common|!diag_log|!__stdio" },
    { "debug tools and panel", "!debug_server_|!function_trace_record|!ring_push|!dc_blackwatch|ImGui|ImFont|ImDraw" },
    { "Vulkan: frame render", "!dcvk_|!ptvk_|cmdSubmitWait|!cmdBegin|vulkan-1!|!pt_render|nvoglv64!|amdvlk64!|igvk64!|amdxc64!|nvgpucomp64!" },
    { "output: D3D11 and SDL", "sdl2!|d3d11!|dxgi!|nvwgf2umx!|!dsh_|!SDL_|win32u!|gdi32full!|aticfx64!|igd10iumd64!|amdxx64!|user32!" },
    { "our renderer (rooms, models)", "!rl_|!dc_room_|!dc_tex_|!lib_h|!mt_class|!pt_|!pps_|!pgeo_|!dc_variant|!dc_ots|!dc_zone|!zf_|!zc_" },
    { "PGXP", "!pgxp_|!px_" },
    { "GTE", "!gte_" },
    { "software raster 1x", "shadedtextri|!raster_|!rpool|flat_tri|!tri_|span_|!sw1x|!sw_|!draw_pixel|!texel_fetch|!ui_mark_pixel" },
    { "faces and lips", "!f2_|!dc_face|!face2_" },
    { "our vblank work (menus, overlays)", "!sdl_vblank_present|!dbg_present|!dc_menu|!dc_splash|!dc_reticle|!dc_cheats|!dc_frame_peak|!dc_items" },
    { "GPU commands (GP0, GP1, VRAM)", "!gp0_|!gp1_|!gpu_|execute_ch2_gpu|vram" },
    { "SPU (sound)", "!voice_|!adsr_|!spu_|sdl_audio_pump|!reverb" },
    { "timers, interrupts, own kernel", "timer_advance|psx_advance_cycles|sio_tick|advance_mdec|cdrom|psx_check_interrupts|!hle_|psx_syscall|irq" },
    { "memory access", "psx_read_|psx_write_|!psx_ww_|!psx_rw_|!psx_rb_|!psx_wb_|fastmem|!psx_mem" },
    { "game code (func_)", "!func_|psx_dispatch_game_compiled|exec_one|dirty_ram|dispatch_impl|try_execute" },
    { "CRT and Windows", "ucrtbase!|vcruntime|msvcrt!|ntdll!|kernelbase!|kernel32!|libc++|wintrust!|crypt32!|imagehlp!|bcrypt|combase!|ole32!|advapi32!|sechost!|rpcrt4!" },
};
/* Чего ждёт главный поток - первый кадр над листом ожидания, совпавший с правилом. Общих Sleep/SleepEx тут нет: спит и драйвер
 * D3D11 (nvwgf2umx!NVAPI_DirectMethods -> SleepEx), и SDL_Delay (sdl2!+0x... без экспорта) - решает тот, кто выше. */
static const PrRule kWait[] = {
    { "wait: pacing sleep", "!pace_|!SDL_Delay|!hz_hold|!sdl_vblank_present|!dbg_present|!dc_menu|!dc_splash" },
    { "wait: GPU", "!dcvk_|!ptvk_|cmdSubmitWait|vkWaitForFences|vkQueueSubmit|vulkan-1!|nvoglv64!|amdvlk64!|igvk64!" },
    { "wait: present thread or job", "!pt_main|!pj_|!out_take|!out_lock|!vk_lock" },
    { "wait: software raster thread", "!sw1x" },
    { "wait: output (D3D11, SDL)", "!dsh_|dxgi!|d3d11!|nvwgf2umx!|aticfx64!|amdxx64!|igd10iumd64!|win32u!|user32!" },
};
enum { PR_NRULE = (int)(sizeof kRules / sizeof kRules[0]), PR_NWAIT = (int)(sizeof kWait / sizeof kWait[0]) };
static int pat_hit(const char *pats, const std::string &fr) {
    const char *bang = strchr(fr.c_str(), '!');
    const char *nm = bang ? bang + 1 : fr.c_str();
    for (const char *p = pats; *p; ) {
        const char *e = strchr(p, '|');
        const size_t L = e ? (size_t)(e - p) : strlen(p);
        if (L > 1 && p[0] == '!') { if (!strncmp(nm, p + 1, L - 1)) return 1; }
        else if (L && fr.find(std::string(p, L)) != std::string::npos) return 1;
        p += L + (e ? 1 : 0);
    }
    return 0;
}
static int fn_info(uintptr_t a) {
    auto it = s_fn_of.find(a);
    if (it != s_fn_of.end()) return it->second;
    PrFn f;
    f.cat = -1; f.waitleaf = 0; f.owner = -1; f.exe = 0;
    const LONGLONG q0 = pr_qpc();
    PrMod m;
    if (mod_copy(a, &m)) {
        if (m.exe) { f.exe = 1; f.disp = exe_name(a, m); f.match = "!" + f.disp; }
        else {
            const std::vector<PrExp> &ex = exports_of(m);
            const DWORD rva = (DWORD)(a - m.base);
            auto e = std::upper_bound(ex.begin(), ex.end(), rva, [](DWORD v, const PrExp &x) { return v < x.rva; });
            std::string nm;
            if (e != ex.begin() && rva - (e - 1)->rva < 0x20000) nm = (e - 1)->name;
            else { char b[32]; snprintf(b, sizeof b, "+0x%X", (unsigned)rva); nm = b; }
            f.disp = std::string(m.name) + "!" + nm;
            f.match = f.disp;
        }
    } else { f.disp = "?"; f.match = "?!?"; }
    s_c_sym_ms += pr_ms_since(q0); s_c_sym_n++;
    for (int i = 0; i < PR_NRULE; i++) if (pat_hit(kRules[i].pats, f.match)) { f.cat = i; break; }
    for (int i = 0; i < PR_NWAIT; i++) if (pat_hit(kWait[i].pats, f.match)) { f.owner = i; break; }
    {
        const char *nm = strchr(f.match.c_str(), '!');
        nm = nm ? nm + 1 : f.match.c_str();
        /* и кручение на замке (SRW, критическая секция, WaitOnAddress) - тоже ожидание того, кто держит замок */
        static const char *const kWaitLeaf[] = { "NtDelayExecution", "ZwDelayExecution", "NtWaitFor", "ZwWaitFor", "NtYieldExecution",
            "ZwYieldExecution", "NtSignalAndWaitFor", "ZwSignalAndWaitFor", "NtRemoveIoCompletion", "ZwRemoveIoCompletion", "NtUserMsgWaitFor",
            "NtGdiDdDDIWaitFor", "NtAlertThreadByThreadId", "RtlSleepConditionVariableSRW", "RtlAcquireSRWLock", "RtlpWaitOnCriticalSection",
            "RtlEnterCriticalSection", "RtlpWaitOnAddress", "RtlWaitOnAddress" };
        if (!f.exe) for (const char *w : kWaitLeaf) if (!strncmp(nm, w, strlen(w))) { f.waitleaf = 1; break; }
    }
    const int id = (int)s_fn.size();
    s_fn.push_back(f);
    s_fn_of[a] = id;
    return id;
}

/* ---------- отчёт ---------- */
static void ap(std::string &s, const char *fmt, ...) {
    char b[1024];
    va_list v;
    va_start(v, fmt);
    const int n = vsnprintf(b, sizeof b, fmt, v);
    va_end(v);
    if (n > 0) s.append(b, (size_t)(n < (int)sizeof b ? n : (int)sizeof b - 1));
}
static double h_pct(const uint32_t *h, long n, double p) {
    if (n <= 0) return 0.0;
    const long need = (long)ceil(p * (double)n);
    long acc = 0;
    for (int b = 0; b <= PR_HB; b++) { acc += h[b]; if (acc >= need) return b == PR_HB ? 100.0 : (b + 0.5) * 0.1; }
    return 100.0;
}
static double h_slow5(const uint32_t *h, long n, double over_ms) {   /* последняя корзина (от 100 мс) - по её средней */
    long want = (long)ceil(0.05 * (double)n), got = 0;
    double sum = 0.0;
    for (int b = PR_HB; b >= 0 && got < want; b--) {
        long c = (long)h[b];
        if (got + c > want) c = want - got;
        sum += (double)c * (b == PR_HB ? (h[b] ? over_ms / (double)h[b] : 100.0) : (b + 0.5) * 0.1);
        got += c;
    }
    return got ? sum / (double)got : 0.0;
}
static std::string &s_cpu_name = *new std::string;
static int s_cores = 0, s_threads = 0, s_pcores = 0, s_ecores = 0;
static uint64_t s_elp0 = 0;                     /* логические ядер E в группе 0 */
static double s_ram_gb = 0.0;
static char s_os[96] = "";
static void machine_info(void) {
    HKEY k;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &k) == ERROR_SUCCESS) {
        char cpu[128] = "";
        DWORD sz = sizeof cpu - 1, type = 0;
        if (RegQueryValueExA(k, "ProcessorNameString", NULL, &type, (BYTE *)cpu, &sz) == ERROR_SUCCESS && type == REG_SZ) {
            cpu[sizeof cpu - 1] = 0;
            std::string c = cpu;
            while (!c.empty() && c.back() == ' ') c.pop_back();
            size_t i = 0;
            while (i < c.size() && c[i] == ' ') i++;
            for (char &ch : c) if ((unsigned char)ch < 32 || (unsigned char)ch > 126) ch = '?';
            s_cpu_name = c.substr(i);
        }
        RegCloseKey(k);
    }
    typedef BOOL (WINAPI *GlpiFn)(int, void *, PDWORD);
    GlpiFn gl = (GlpiFn)(void (*)(void))pr_proc(L"kernel32.dll", "GetLogicalProcessorInformationEx");
    DWORD len = 0;
    if (gl && !gl(0 /* RelationProcessorCore */, NULL, &len) && GetLastError() == ERROR_INSUFFICIENT_BUFFER && len && len < (1u << 20)) {
        std::vector<uint8_t> buf(len);
        if (gl(0, buf.data(), &len)) {
            int maxc = 0;
            std::vector<std::pair<int, uint64_t>> cls;      /* класс ядра и его логические в группе 0 */
            for (DWORD off = 0; off + 8 <= len; ) {
                DWORD sz2;
                memcpy(&sz2, &buf[off + 4], 4);
                if (sz2 < 8 || off + sz2 > len) break;
                const uint8_t *pr = &buf[off + 8];           /* PROCESSOR_RELATIONSHIP: Flags, EfficiencyClass, Reserved[20], GroupCount (+22), GroupMask (+24) */
                const int ec = pr[1];
                WORD gc;
                memcpy(&gc, pr + 22, 2);
                int lp = 0;
                uint64_t m0 = 0;
                for (int g = 0; g < gc && off + 8 + 24 + (DWORD)(g + 1) * 16 <= off + sz2; g++) {
                    uint64_t mask;
                    WORD grp;
                    memcpy(&mask, pr + 24 + g * 16, 8);      /* GROUP_AFFINITY: Mask, Group */
                    memcpy(&grp, pr + 24 + g * 16 + 8, 2);
                    if (grp == 0) m0 |= mask;
                    for (; mask; mask &= mask - 1) lp++;
                }
                s_cores++; s_threads += lp;
                cls.push_back(std::make_pair(ec, m0));
                if (ec > maxc) maxc = ec;
                off += sz2;
            }
            if (maxc > 0) for (const auto &c2 : cls) { if (c2.first == maxc) s_pcores++; else { s_ecores++; s_elp0 |= c2.second; } }
        }
    }
    if (!s_threads) { SYSTEM_INFO si; GetSystemInfo(&si); s_threads = (int)si.dwNumberOfProcessors; }
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof ms;
    if (GlobalMemoryStatusEx(&ms)) s_ram_gb = (double)ms.ullTotalPhys / (1024.0 * 1024.0 * 1024.0);
    typedef LONG (WINAPI *RgvFn)(OSVERSIONINFOW *);
    RgvFn rg = (RgvFn)(void (*)(void))pr_proc(L"ntdll.dll", "RtlGetVersion");
    OSVERSIONINFOW ov;
    memset(&ov, 0, sizeof ov);
    ov.dwOSVersionInfoSize = sizeof ov;
    if (rg && rg(&ov) == 0) snprintf(s_os, sizeof s_os, "Windows %lu.%lu.%lu", (unsigned long)ov.dwMajorVersion, (unsigned long)ov.dwMinorVersion, (unsigned long)ov.dwBuildNumber);
    typedef const char *(*WineFn)(void);
    WineFn wv = (WineFn)(void (*)(void))pr_proc(L"ntdll.dll", "wine_get_version");
    if (wv) { s_wine = 1; const char *w = wv(); size_t L = strlen(s_os); snprintf(s_os + L, sizeof s_os - L, "%sWine %s", L ? ", " : "", w ? w : "?"); }
    if (!s_os[0]) strcpy(s_os, "Windows ?");
}
static BOOL CALLBACK pr_win_cb(HWND w, LPARAM lp) {
    DWORD pid = 0;
    wchar_t cls[16];
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(w) && GetClassNameW(w, cls, 16) && !wcscmp(cls, L"SDL_app")) { *(HWND *)lp = w; return FALSE; }
    return TRUE;
}
static bool report_write(int why) {              /* why: 0 - по ходу записи, 1 - остановил F1, 2 - выход игры; -> файл записан */
    std::string r;
    r.reserve(1 << 18);
    const double el = pr_now_s();
    PrMode m[DCPR_MODES];
    AcquireSRWLockShared(&s_lk);
    memcpy(m, s_m, sizeof m);
    ReleaseSRWLockShared(&s_lk);
    SYSTEMTIME lt;
    GetLocalTime(&lt);
    ap(r, "Dino Crisis ME - performance recording\r\n");
    ap(r, "%s; recorded %.0f s; written %04u-%02u-%02u %02u:%02u:%02u%s\r\n", DCME_VERSION, el, (unsigned)lt.wYear, (unsigned)lt.wMonth,
       (unsigned)lt.wDay, (unsigned)lt.wHour, (unsigned)lt.wMinute, (unsigned)lt.wSecond,
       why == 2 ? " (the game closed)" : why == 1 ? " (recording stopped)" : " (rewritten while recording)");
    ap(r, "F1 starts and stops a recording; a new recording replaces this file. Please send it together with DinoCrisisME_log.txt.\r\n\r\n");
    ap(r, "processor: %s, %d cores, %d threads", s_cpu_name.empty() ? "?" : s_cpu_name.c_str(), s_cores, s_threads);
    if (s_pcores && s_ecores) ap(r, " (%d P-cores, %d E-cores)", s_pcores, s_ecores);
    ap(r, "; memory %.1f GB; %s\r\n", s_ram_gb, s_os);
    {   const char *g = ptvk_device_name();
        ap(r, "graphics: %s (%s), vendor 0x%04X\r\n", g && g[0] ? g : "? (Vulkan not up)", ptvk_device_integrated() ? "integrated" : "discrete or other",
           ptvk_device_vendor()); }
    if (s_pres_on) {
        const uint32_t pn = s_pipe_n.load(std::memory_order_relaxed);
        ap(r, "Vulkan pipelines built while recording: %u", pn);
        if (pn) ap(r, ", %.0f ms in all (on all threads), longest %.1f ms", (double)s_pipe_us.load(std::memory_order_relaxed) / 1000.0,
                   (double)s_pipe_max_us.load(std::memory_order_relaxed) / 1000.0);
        ap(r, "\r\n");
    }
    {   HWND gw = NULL;                         /* монитор окна игры (окно SDL), окна нет - главный */
        EnumWindows(pr_win_cb, (LPARAM)&gw);
        MONITORINFOEXW mi;
        memset(&mi, 0, sizeof mi);
        mi.cbSize = sizeof mi;
        const HMONITOR mon = gw ? MonitorFromWindow(gw, MONITOR_DEFAULTTONEAREST) : NULL;
        const BOOL okm = mon && GetMonitorInfoW(mon, &mi);
        DEVMODEW dm;
        memset(&dm, 0, sizeof dm);
        dm.dmSize = sizeof dm;
        if (EnumDisplaySettingsW(okm ? mi.szDevice : NULL, ENUM_CURRENT_SETTINGS, &dm)) {
            ap(r, "display: %s %lux%lu at %lu Hz", okm ? ((mi.dwFlags & MONITORINFOF_PRIMARY) ? "the game's monitor (main)" : "the game's monitor (not main)") : "main",
               (unsigned long)dm.dmPelsWidth, (unsigned long)dm.dmPelsHeight, (unsigned long)dm.dmDisplayFrequency);
            RECT cr;
            if (gw && GetClientRect(gw, &cr)) ap(r, ", window %ldx%ld", (long)(cr.right - cr.left), (long)(cr.bottom - cr.top));
            ap(r, ", %d monitor(s)\r\n", GetSystemMetrics(SM_CMONITORS));
        } }
    r += dc_threads_desc();                     /* размещение потоков (dc_threads.c) - пишется до потока записи */
    r += "\r\n";
    {   char st[sizeof s_settings];
        AcquireSRWLockShared(&s_lk);
        memcpy(st, s_settings, sizeof st);
        ReleaseSRWLockShared(&s_lk);
        st[sizeof st - 1] = 0;
        r += "settings: ";
        r += st[0] ? st : "?";
        r += "\r\n"; }
    /* экраны */
    ap(r, "\r\n== screens (work = the time between two vblanks minus the main thread's sleep; 16.7 ms is one vblank) ==\r\n");
    for (int i = 0; i < DCPR_MODES; i++) {
        const PrMode &a = m[i];
        const PrModeRec &q = s_mr[i];
        if (!a.vbl && q.secs < 0.5) continue;
        const double ws = a.wall_ms / 1000.0;
        ap(r, "%s: %.0f s", kModeName[i], ws > q.secs ? ws : q.secs);
        if (a.vbl && ws > 0.0) {
            if (i == DCPR_PCMENU || i == DCPR_SPLASH) ap(r, ", loops per s %.1f (the game stands)", (double)a.vbl / ws);
            else ap(r, ", game speed %.1f %% (vblanks per s %.2f, real time 59.94)", 100.0 * (double)a.vbl / ws / 59.94, (double)a.vbl / ws);
            ap(r, ", pictures per s: new %.1f, between %.1f", (double)a.pic_new / ws, (double)a.pic_btw / ws);
            if (a.pres_known) ap(r, ", shown %.1f", (double)a.presents / ws);
            if (a.gpu_n) ap(r, ", graphics card %.2f ms", a.gpu_ms / (double)a.gpu_n);
        }
        if (q.secs > 0.5) ap(r, ", main thread CPU %.0f %%, process %.0f %% of one thread", 100.0 * q.main_s / q.secs, 100.0 * q.proc_s / q.secs);
        ap(r, "\r\n");
        if (a.vbl) {
            ap(r, "    work ms: mean %.2f, half under %.1f, 95 %% under %.1f, 99 %% under %.1f, slowest 5 %% %.1f, max %.1f; emulation %.2f; sleep %.2f\r\n",
               a.busy_ms / (double)a.vbl, h_pct(a.h_busy, a.vbl, 0.5), h_pct(a.h_busy, a.vbl, 0.95), h_pct(a.h_busy, a.vbl, 0.99),
               h_slow5(a.h_busy, a.vbl, a.over_ms), a.max_busy, a.emu_ms / (double)a.vbl, a.sleep_ms / (double)a.vbl);
            ap(r, "    vblanks %ld: longer than 25 ms %ld, than 50 ms %ld, longest %.1f ms, pauses over 2 s %ld | shown late %ld, pictures skipped to catch up %ld, "
               "grid moved (game slowed) %ld, sound ran dry %ld\r\n", a.vbl, a.over25, a.over50, a.max_int, a.pauses, a.late, a.skips, a.moved, a.dry);
        }
        if (s_pres_on && (a.pm_n || a.po_n || a.pipes)) {
            const double nv = a.vbl > 0 ? (double)a.vbl : 1.0;
            ap(r, "    present calls: main thread %.2f ms each, %.2f per vblank; other threads %.2f ms each, %.1f per vblank",
               a.pm_n ? a.pm_ms / (double)a.pm_n : 0.0, (double)a.pm_n / nv, a.po_n ? a.po_ms / (double)a.po_n : 0.0, (double)a.po_n / nv);
            if (a.pipes) ap(r, " | Vulkan pipelines built %ld, %.0f ms", a.pipes, a.pipe_ms);
            ap(r, "\r\n");
        }
    }
    /* средняя развёртка экрана: все, медленные 5 %, опоздавшие (п. 1 и 3 сверки с Black). Медленные - по корзинам работы своего
     * экрана с конца, пока не наберётся 5 %; пограничная корзина - долей */
    int thr_b[DCPR_MODES];
    double thr_f[DCPR_MODES];
    for (int i = 0; i < DCPR_MODES; i++) { thr_b[i] = PR_HB + 1; thr_f[i] = 0.0; }
    if (s_split && s_acc) {
        ap(r, "\r\n== average vblank by screen: all / the slowest 5 %% / late (slowest: the vblanks with the most work on that screen; late: shown "
              "late, a picture skipped to catch up or the grid moved) ==\r\n");
        for (int i = 0; i < DCPR_MODES; i++) {
            const PrAcc *A = s_acc + (size_t)i * (PR_HB + 1);
            PrAcc all, slow, late = s_accl[i];
            memset(&all, 0, sizeof all);
            memset(&slow, 0, sizeof slow);
            for (int b = 0; b <= PR_HB; b++) acc_mix(all, A[b], 1.0);
            const double want = 0.05 * all.n;
            double above = 0.0;
            for (int b = PR_HB; b >= 0 && want > 0.0; b--) {
                const double c = A[b].n;
                if (c <= 0.0) continue;
                if (above + c >= want) { thr_b[i] = b; thr_f[i] = (want - above) / c; break; }
                above += c;
            }
            for (int b = thr_b[i]; b <= PR_HB; b++) acc_mix(slow, A[b], b == thr_b[i] ? thr_f[i] : 1.0);
            if (all.n < 30.0) continue;
            ap(r, "%s: %.0f vblanks; the slowest 5 %%: %.1f, work from %.1f ms; late: %.0f\r\n", kModeName[i], all.n, slow.n,
               thr_b[i] <= PR_HB ? thr_b[i] * 0.1 : 0.0, late.n);
            ap(r, "  %-32s %9s %9s %9s\r\n", "", "all", "slow 5%", "late");
            const PrAcc *col[3] = { &all, &slow, &late };
            for (int row = 0; row < 12; row++) {
                static const char *const kRow[12] = { "interval ms", "work ms", "emulation ms", "sleep ms", "graphics card ms",
                    "present, main thread ms", "presents, main thread", "presents, other threads ms", "presents, other threads", "pictures shown",
                    "Vulkan pipelines built", "Vulkan pipelines ms" };
                double v[3];
                bool any = false;
                for (int k = 0; k < 3; k++) {
                    const PrAcc &x = *col[k];
                    const double n = x.n > 0.0 ? x.n : 1.0;
                    switch (row) {
                    case 0: v[k] = x.iv / n; break;
                    case 1: v[k] = x.busy / n; break;
                    case 2: v[k] = x.emu / n; break;
                    case 3: v[k] = x.sleep / n; break;
                    case 4: v[k] = x.gpu_n > 0.0 ? x.gpu / x.gpu_n : 0.0; break;
                    case 5: v[k] = x.pm / n; break;
                    case 6: v[k] = x.pm_n / n; break;
                    case 7: v[k] = x.po / n; break;
                    case 8: v[k] = x.po_n / n; break;
                    case 9: v[k] = x.shown_n > 0.0 ? x.shown / x.shown_n : 0.0; break;
                    case 10: v[k] = x.pipes / n; break;
                    default: v[k] = x.pipe_ms / n; break;
                    }
                    if (x.n > 0.0 && v[k] >= 0.0005) any = true;
                }
                if (!any || (row >= 5 && row <= 8 && !s_pres_on) || (row >= 10 && !s_pres_on)) continue;
                ap(r, "  %-32s", kRow[row]);
                for (int k = 0; k < 3; k++) {
                    if (col[k]->n <= 0.0) ap(r, " %9s", "-");
                    else ap(r, row == 10 ? " %9.3f" : " %9.2f", v[k]);
                }
                ap(r, "\r\n");
            }
        }
    }
    /* потоки */
    {
        ap(r, "\r\n== threads (processor time; %% of one logical processor over the recording) ==\r\n");
        struct Row { std::string name; double s; int n; };
        std::vector<Row> rows;
        for (const auto &t : s_thr) {
            std::string nm;
            if (t.named) nm = t.name;
            else if (t.start) {
                PrMod mm;
                if (mod_copy(t.start, &mm)) nm = mm.exe ? std::string("thread at ") + s_fn[fn_info(fn_norm(t.start))].disp : std::string(mm.name) + " thread";
                else nm = "thread (no module)";
            } else nm = "thread";
            if (t.h && GetThreadId(s_main_h) == t.tid) nm += " (main)";
            bool merged = false;
            for (auto &rw : rows) if (rw.name == nm) { rw.s += t.cpu_s; rw.n++; merged = true; break; }
            if (!merged) rows.push_back(Row{ nm, t.cpu_s, 1 });
        }
        std::sort(rows.begin(), rows.end(), [](const Row &x, const Row &y) { return x.s > y.s; });
        double rest = 0.0;
        int rest_n = 0;
        for (const auto &rw : rows) {
            const double p = el > 1.0 ? 100.0 * rw.s / el : 0.0;
            if (p < 0.3) { rest += rw.s; rest_n += rw.n; continue; }
            if (rw.n > 1) ap(r, "  %6.1f %%  %s (x%d)\r\n", p, rw.name.c_str(), rw.n);
            else ap(r, "  %6.1f %%  %s\r\n", p, rw.name.c_str());
        }
        if (rest_n) ap(r, "  %6.1f %%  %d other threads\r\n", el > 1.0 ? 100.0 * rest / el : 0.0, rest_n);
        double sys = 0.0;
        long sn = 0;
        const long n0 = s_line_n > PR_LINES ? s_line_n - PR_LINES : 0;
        for (long i = n0; i < s_line_n; i++) { sys += s_line[i % PR_LINES].sys_cpu; sn++; }
        ap(r, "  process %.0f %% of one logical processor; the whole machine %.0f %% busy (of %d logical processors); time from %s\r\n",
           el > 1.0 ? 100.0 * s_mach.proc_s / el : 0.0, sn ? sys / (double)sn : 0.0, s_threads, s_use_cyc > 0 ? "cycle counters" : "thread times");
        {   /* где главный поток на развёртках: Windows его водит сама (или по dc_threads.c) - ядро E или CPU 0 видно сразу */
            uint32_t at[256];
            AcquireSRWLockShared(&s_lk);
            memcpy(at, s_cpu_at, sizeof at);
            ReleaseSRWLockShared(&s_lk);
            double tot = 0.0, e = 0.0;
            for (int i = 0; i < 256; i++) { tot += at[i]; if (i < 64 && (s_elp0 >> i & 1)) e += at[i]; }
            if (tot > 0.0) {
                const double on0 = at[0];
                ap(r, "  main thread at vblanks on CPU");
                double shown = 0.0;
                for (int k = 0; k < 4; k++) {
                    int b = -1;
                    for (int i = 0; i < 256; i++) if (at[i] && (b < 0 || at[i] > at[b])) b = i;
                    if (b < 0 || 100.0 * at[b] / tot < 1.0) break;
                    ap(r, "%s %d %.0f %%", k ? "," : "", b, 100.0 * at[b] / tot);
                    shown += at[b]; at[b] = 0;
                }
                if (tot - shown > 0.0) ap(r, ", others %.0f %%", 100.0 * (tot - shown) / tot);
                ap(r, " (CPU 0 %.0f %%", 100.0 * on0 / tot);
                if (s_ecores) ap(r, ", E-cores %.0f %%", 100.0 * e / tot);
                ap(r, ")\r\n");
            }
        }
        if (s_c_tick_n) {
            ap(r, "  the recorder itself: each second %.2f ms (longest %.1f), each report %.0f ms (longest %.0f, %ld written), function names %.0f ms for %ld",
               s_c_tick_ms / (double)s_c_tick_n, s_c_tick_max, s_c_rep_n ? s_c_rep_ms / (double)s_c_rep_n : 0.0, s_c_rep_max, s_c_rep_n, s_c_sym_ms, s_c_sym_n);
            if (s_c_coff_ms >= 0.5) ap(r, ", symbol table %.0f ms", s_c_coff_ms);
            ap(r, "\r\n");
        }
    }
    /* горячие места */
    std::vector<PrEnt> ents;
    std::vector<int> ent_of;                    /* ячейка таблицы -> номер в ents */
    long smp[DCPR_MODES], lost, run_meas, plost;
    double susp = 0.0, susp_max = 0.0, land_max = 0.0;
    long susp_n = 0;
    AcquireSRWLockShared(&s_tlk);
    if (s_tab) {
        ent_of.assign(PR_TAB, -1);
        for (long i = 0; i < PR_TAB; i++) if (s_tab[i].count) { ent_of[i] = (int)ents.size(); ents.push_back(s_tab[i]); }
    }
    memcpy(smp, s_smp_n, sizeof smp);
    lost = s_lost; run_meas = s_run_meas; plost = s_pend_lost; susp = s_susp_us; susp_max = s_susp_max_us; susp_n = s_susp_n; land_max = s_land_max_us;
    ReleaseSRWLockShared(&s_tlk);
    long total = 0;
    for (int i = 0; i < DCPR_MODES; i++) total += smp[i];
    const size_t NE = ents.size();
    /* снимки медленных и опоздавших развёрток - по разобранным (п. 1 сверки с Black): вес медленной - 1, у пограничной корзины - доля */
    std::vector<double> e_sl(NE, 0.0), e_slr(NE, 0.0), e_la(NE, 0.0), e_lar(NE, 0.0);
    for (long i = 0; s_slog && i < s_slog_n; i++) {
        const uint32_t x = s_slog[i];
        const int slot = (int)(x & 0x7FFF), ru = (int)(x >> 15) & 1, bk = (int)(x >> 16) & 0x3FF, lt = (int)(x >> 26) & 1;
        int md = (int)(x >> 27) & 15;
        if (md >= DCPR_MODES) md = DCPR_OTHER;
        const int ei = slot < (int)ent_of.size() ? ent_of[slot] : -1;
        if (ei < 0) continue;
        const double w = bk > thr_b[md] ? 1.0 : bk == thr_b[md] ? thr_f[md] : 0.0;
        e_sl[ei] += w;
        if (ru) e_slr[ei] += w;
        if (lt) { e_la[ei] += 1.0; if (ru) e_lar[ei] += 1.0; }
    }
    const int NC = PR_NRULE + PR_NWAIT + 3;     /* статьи, ожидания, «прочее ожидание», «прочая работа», «не шёл» */
    const int K_WAITO = PR_NRULE + PR_NWAIT, K_WORKO = K_WAITO + 1, K_NORUN = K_WAITO + 2;
    auto cat_name = [](int k) -> const char * {
        return k < PR_NRULE ? kRules[k].name : k < PR_NRULE + PR_NWAIT ? kWait[k - PR_NRULE].name :
               k == PR_NRULE + PR_NWAIT ? "wait: other" : k == PR_NRULE + PR_NWAIT + 1 ? "work: other" : "not running (preempted)"; };
    std::vector<int> e_kw(NE, -1), e_wait(NE, 0);   /* статья снимков записи (где поток шёл, или ожидание); ожидание по листу */
    std::vector<std::string> e_key(NE);             /* лист для «топа по своему времени» (не ожидание) */
    if (s_tab && total > 0) {
        /* столбцы: все, мир, меню (предметы, OPTION, наше), подготовка при запуске, медленные 5 %, опоздавшие */
        auto col_of = [](int mode) { return mode == DCPR_WORLD ? 1 : (mode == DCPR_ITEMS || mode == DCPR_OPTIONS || mode == DCPR_PCMENU) ? 2 : mode == DCPR_START ? 3 : -1; };
        std::vector<double> cat(6 * NC, 0.0);
        double colt[6] = { 0, 0, 0, 0, 0, 0 };
        typedef std::array<double, 3> D3;          /* все, медленные 5 %, опоздавшие */
        std::unordered_map<std::string, D3> top3, incl;
        std::unordered_map<std::string, double> topc[4];
        std::unordered_map<std::string, double> chains[2];   /* цепочки вызовов: работа, ожидания */
        double leaf_only = 0.0, depth_sum = 0.0;
        for (size_t ei = 0; ei < NE; ei++) {
            const PrEnt &e = ents[ei];
            const int c = col_of(e.mode);
            int fi[PR_DEPTH];
            for (int i = 0; i < e.n; i++) fi[i] = fn_info(e.f[i]);
            const double a = (double)e.count, ar = (double)(e.run <= e.count ? e.run : e.count);
            const double sl = e_sl[ei], slr = e_slr[ei], la = e_la[ei], lar = e_lar[ei];
            auto add = [&](int k2, double va, double vs, double vl) {
                cat[k2] += va;
                if (c > 0) cat[c * NC + k2] += va;
                cat[4 * NC + k2] += vs; cat[5 * NC + k2] += vl; };
            int k = -1;
            if (s_fn[fi[0]].waitleaf) {
                k = K_WAITO;
                for (int i = 1; i < e.n; i++) if (s_fn[fi[i]].owner >= 0) { k = PR_NRULE + s_fn[fi[i]].owner; break; }
                add(k, a, sl, la);
                e_wait[ei] = 1;
            } else {
                int crt = -1;                   /* CRT и Windows - только если выше нет своей статьи (memcpy растра - растр) */
                for (int i = 0; i < e.n; i++) {
                    const int c2 = s_fn[fi[i]].cat;
                    if (c2 < 0) continue;
                    if (c2 == PR_NRULE - 1) { if (crt < 0) crt = c2; continue; }
                    k = c2;
                    break;
                }
                if (k < 0) k = crt >= 0 ? crt : K_WORKO;
                add(k, ar, slr, lar);
                add(K_NORUN, a - ar, sl - slr, la - lar);   /* не шёл (вытеснен, стоял в ядре) - не работа той функции */
                std::string key = s_fn[fi[0]].disp;
                if (!s_fn[fi[0]].exe) for (int i = 1; i < e.n; i++) if (s_fn[fi[i]].exe) { key += "  (from " + s_fn[fi[i]].disp + ")"; break; }
                D3 &t3 = top3[key];
                t3[0] += ar; t3[1] += slr; t3[2] += lar;
                if (c > 0) topc[c][key] += ar;
                if (s_incl && ar > 0.0) {      /* вместе с вызванными (п. 5): каждая функция цепочки - один раз */
                    const std::string *seen[PR_DEPTH];
                    int nseen = 0;
                    for (int i = 0; i < e.n; i++) {
                        const std::string *d = &s_fn[fi[i]].disp;
                        bool dup = false;
                        for (int j = 0; j < nseen; j++) if (*seen[j] == *d) { dup = true; break; }
                        if (dup) continue;
                        seen[nseen++] = d;
                        D3 &t = incl[*d];
                        t[0] += ar; t[1] += slr; t[2] += lar;
                    }
                }
                e_key[ei] = key;
            }
            e_kw[ei] = k;
            colt[0] += a; if (c > 0) colt[c] += a;
            colt[4] += sl; colt[5] += la;
            if (e.n <= 1) leaf_only += a;
            depth_sum += a * (double)e.n;
            const double wch = e_wait[ei] ? a : ar;
            if (wch > 0.0) {
                std::string ch = std::string("[") + cat_name(k) + "] ";
                for (int i = 0; i < e.n && i < 8; i++) {
                    const std::string &d = s_fn[fi[i]].disp;
                    if (i) ch += " < ";
                    ch += d.size() > 60 ? d.substr(0, 57) + "..." : d;
                }
                chains[e_wait[ei] ? 1 : 0][ch] += wch;
            }
        }
        ap(r, "\r\n== main thread: where its time goes (%ld samples at %d per s", total, s_hz);
        if (colt[0] > 0) ap(r, "; only the leaf known in %.1f %%, %.1f calls on average", 100.0 * leaf_only / colt[0], depth_sum / colt[0]);
        if (susp_n) ap(r, "; the sampler stops it %.1f us per sample, longest %.0f us (until a stop lands, up to %.0f us, the thread runs on)",
                       susp / (double)susp_n, susp_max, land_max);
        if (lost) ap(r, "; %ld samples not counted, the table is full", lost);
        ap(r, ") ==\r\n");
        if (s_split) {
            const long unc = total - lost - plost - s_slog_n - s_slog_drop;   /* в паузах и в идущей развёртке */
            ap(r, "  slow 5%%: the samples in the 5 %% of vblanks with the most work on their screen (%.0f); late: in the vblanks shown late, with "
                  "a picture skipped or the grid moved (%.0f)", colt[4], colt[5]);
            if (unc > 0) ap(r, "; %ld samples in pauses or the last vblank are only in all", unc);
            if (plost || s_slog_drop || s_vb_lost) ap(r, "; lost: samples %ld, vblanks %ld", plost + s_slog_drop, s_vb_lost);
            ap(r, "\r\n");
        }
        if (run_meas > 0) ap(r, "  not running: in the 20 us just before the sample the thread ran under half of the time - ready but without a processor "
                              "(preempted) or held in the kernel; a thread that runs all the time lands here in about 3 %% of its samples\r\n");
        else ap(r, "  running or not: not measured%s\r\n", s_wine ? " under Wine" : !s_run_on ? " (DC_PERFREC_RUN=0)" : "");
        static const char *const kCol[6] = { "all", "world", "menus", "start", "slow 5%", "late" };
        ap(r, "  %-34s", "");
        for (int c = 0; c < 6; c++) if (colt[c] > 0) ap(r, " %8s", kCol[c]);
        ap(r, "\r\n");
        std::vector<int> order;
        for (int k = 0; k < NC; k++) order.push_back(k);
        std::sort(order.begin(), order.end(), [&](int x, int y) { return cat[x] > cat[y]; });
        for (int k : order) {
            if (cat[k] <= 0.0) continue;
            ap(r, "  %-34s", cat_name(k));
            for (int c = 0; c < 6; c++) if (colt[c] > 0) ap(r, " %7.1f%%", 100.0 * std::max(0.0, cat[c * NC + k]) / colt[c]);
            ap(r, "\r\n");
        }
        /* все экраны, три столбца; место - по наибольшей доле (медленные и опоздавшие - от 200 снимков, в короткой записи один
         * снимок там - шум): видно и то, что растёт только в плохих развёртках */
        typedef std::pair<double, const std::pair<const std::string, D3> *> TopRow;
        auto top3_out = [&](const char *title, const std::unordered_map<std::string, D3> &mp, int n) {
            const double t0 = colt[0], t1 = colt[4], t2 = colt[5];
            std::vector<TopRow> v;
            for (const auto &kv : mp) {
                double s = t0 > 0.0 ? kv.second[0] / t0 : 0.0;
                if (t1 >= 200.0) s = std::max(s, kv.second[1] / t1);
                if (t2 >= 200.0) s = std::max(s, kv.second[2] / t2);
                v.push_back(TopRow(s, &kv));
            }
            std::sort(v.begin(), v.end(), [](const TopRow &x, const TopRow &y) { return x.first > y.first; });
            const bool three = t1 > 0.0 || t2 > 0.0;   /* без разбора (DC_PERFREC_SPLIT=0) - один столбец */
            ap(r, "%s\r\n", title);
            if (three) ap(r, "  %6s  %6s  %6s\r\n", "all", "slow5%", "late");
            for (int i = 0; i < (int)v.size() && i < n; i++) {
                const D3 &d = v[i].second->second;
                ap(r, "  %6.2f", t0 > 0.0 ? 100.0 * d[0] / t0 : 0.0);
                if (three) {
                    if (t1 > 0.0) ap(r, "  %6.2f", 100.0 * std::max(0.0, d[1]) / t1); else ap(r, "  %6s", "-");
                    if (t2 > 0.0) ap(r, "  %6.2f", 100.0 * std::max(0.0, d[2]) / t2); else ap(r, "  %6s", "-");
                } else ap(r, " %%");
                ap(r, "  %s\r\n", v[i].second->first.c_str());
            }
        };
        static const char *const kTop[4] = { "all screens", "world", "menus (items, game options, PC menu)", "starting up" };
        static const int kTopN[4] = { 30, 20, 20, 12 };
        if (colt[0] >= 200.0) top3_out("top functions by own time, all screens (running, not waits; % of the samples there):", top3, kTopN[0]);
        for (int c = 1; c < 4; c++) {
            if (colt[c] < 200.0) continue;
            std::vector<std::pair<double, std::string>> v;
            for (auto &kv : topc[c]) v.emplace_back(kv.second, kv.first);
            std::sort(v.begin(), v.end(), [](const std::pair<double, std::string> &x, const std::pair<double, std::string> &y) { return x.first > y.first; });
            ap(r, "top functions by own time, %s (%% of the samples there):\r\n", kTop[c]);
            for (int i = 0; i < (int)v.size() && i < kTopN[c]; i++) ap(r, "  %6.2f %%  %s\r\n", 100.0 * v[i].first / colt[c], v[i].second.c_str());
        }
        if (s_incl && colt[0] >= 200.0 && !incl.empty())
            top3_out("top functions with all they call (inclusive; running, not waits; % of the samples there):", incl, 30);
        for (int w = 0; w < 2; w++) {
            std::vector<std::pair<double, std::string>> v;
            for (auto &kv : chains[w]) v.emplace_back(kv.second, kv.first);
            std::sort(v.begin(), v.end(), [](const std::pair<double, std::string> &x, const std::pair<double, std::string> &y) { return x.first > y.first; });
            ap(r, "top call chains, %s, all screens (the function first, then who called it, up to 8; %% of all samples):\r\n", w ? "waits" : "work");
            for (int i = 0; i < (int)v.size() && i < (w ? 6 : 15); i++) ap(r, "  %6.2f %%  %s\r\n", 100.0 * v[i].first / colt[0], v[i].second.c_str());
        }
    } else if (s_hz <= 0) ap(r, "\r\n(no sampler: DC_PERFREC_HZ=0)\r\n");
    /* самые долгие развёртки поштучно (п. 4 сверки с Black): с журналом и лентой сверяются по мигу t */
    if (s_split && s_nworst > 0) {
        std::vector<int> wo;
        for (int i = 0; i < s_nworst; i++) wo.push_back(i);
        std::sort(wo.begin(), wo.end(), [](int x, int y) { return s_worst[x].r.iv > s_worst[y].r.iv; });
        ap(r, "\r\n== the %d longest vblanks (t: seconds from the start of the recording; work = the interval minus sleep) ==\r\n", s_nworst);
        for (int wi : wo) {
            const PrWorst &w = s_worst[wi];
            const PrVbRec &q = w.r;
            ap(r, "  t %.1f s, %s", q.t, kModeName[q.mode < DCPR_MODES ? q.mode : DCPR_OTHER]);
            if (q.mode == DCPR_OTHER && q.screen >= 0) ap(r, " (screen byte %d)", (int)q.screen);
            ap(r, ": interval %.1f ms, work %.1f, emulation %.1f, sleep %.1f", q.iv, q.busy, q.emu, q.sleep);
            if (q.flags & PRF_GPU) ap(r, ", graphics card %.2f", q.gpu);
            if (s_pres_on) ap(r, ", presents: main thread %.2f ms (%u), other threads %.2f ms (%u)", q.pm_ms, (unsigned)q.pm_n, q.po_ms, (unsigned)q.po_n);
            if (q.shown != 0xFFFF) ap(r, ", shown %u", (unsigned)q.shown);
            if (q.pipes) ap(r, ", Vulkan pipelines %u (%.1f ms)", (unsigned)q.pipes, q.pipe_ms);
            if (q.flags & (PRF_BAD | PRF_DRY)) {
                ap(r, " |");
                if (q.flags & PRF_LATE) ap(r, " shown late");
                if (q.flags & PRF_SKIP) ap(r, " picture skipped");
                if (q.flags & PRF_MOVED) ap(r, " grid moved");
                if (q.flags & PRF_DRY) ap(r, " sound ran dry");
            }
            ap(r, "\r\n");
            const int ns = w.ns < PR_WSMP ? w.ns : PR_WSMP;
            int got = 0;
            std::unordered_map<int, int> kc;
            std::unordered_map<std::string, int> kk;
            for (int i = 0; i < ns; i++) {
                const int slot = w.smp[i] & 0x7FFF, ru = (w.smp[i] >> 15) & 1;
                const int ei = slot < (int)ent_of.size() ? ent_of[slot] : -1;
                if (ei < 0 || e_kw[ei] < 0) continue;
                int k = e_kw[ei];
                if (!e_wait[ei] && !ru) k = K_NORUN;
                kc[k]++;
                if (!e_wait[ei] && k != K_NORUN) kk[e_key[ei]]++;   /* функция, где он работал (ожидания - в статьях) */
                got++;
            }
            if (!got) continue;
            std::vector<std::pair<int, int>> kv(kc.begin(), kc.end());
            std::sort(kv.begin(), kv.end(), [](const std::pair<int, int> &x, const std::pair<int, int> &y) { return x.second > y.second; });
            ap(r, "      main thread (%d samples%s):", w.ns, w.ns > ns ? ", the first 64 here" : "");
            for (int i = 0; i < (int)kv.size() && i < 3; i++) ap(r, "%s %s %.0f %%", i ? "," : "", cat_name(kv[i].first), 100.0 * kv[i].second / got);
            const std::pair<const std::string, int> *best = NULL;
            for (const auto &x : kk) if (!best || x.second > best->second) best = &x;
            if (best) ap(r, "; busiest function: %s (%d of %d samples)", best->first.c_str(), best->second, got);
            ap(r, "\r\n");
        }
    }
    /* лента */
    ap(r, "\r\n== timeline: one line per second (the last hour) ==\r\n");
    ap(r, "      t  screen           vb/s shown  new  btw  longest ms  work%%  GPU ms  late skip moved dry  main%%  proc%%  machine%%\r\n");
    const long n0 = s_line_n > PR_LINES ? s_line_n - PR_LINES : 0;
    for (long i = n0; i < s_line_n; i++) {
        const PrLine &l = s_line[i % PR_LINES];
        char shown[8];
        if (l.pres_known) snprintf(shown, sizeof shown, "%5u", (unsigned)l.pres); else strcpy(shown, "    ?");
        ap(r, "%7.1f  %-15s %5u %s %4u %4u %10.1f %6.0f %7.2f %4u %4u %5u %3u %6.0f %6.0f %9.0f\r\n", l.t, kModeName[l.mode < DCPR_MODES ? l.mode : 0],
           (unsigned)l.vbl, shown, (unsigned)l.pnew, (unsigned)l.pbtw, l.max_int, l.busy, l.gpu, (unsigned)l.late, (unsigned)l.skips, (unsigned)l.moved,
           (unsigned)l.dry, l.main_cpu, l.proc_cpu, l.sys_cpu);
    }
    /* в файл: рядом, потом на место (читающий блокнот не мешает) */
    HANDLE f = CreateFileW(s_tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const BOOL ok = WriteFile(f, r.data(), (DWORD)r.size(), &put, NULL) && put == (DWORD)r.size();
    CloseHandle(f);
    if (ok && MoveFileExW(s_tmp, s_out, MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(s_tmp);
    return false;
}
static int s_once = 0;                               /* поток записи: разовое - у первой записи */
static DWORD WINAPI rec_main(void *) {
    dcpr_thread_name(L"dc_perfrec");
    if (!s_once) {
        const LONGLONG q0 = pr_qpc();
        coff_load();
        s_c_coff_ms = pr_ms_since(q0);
        machine_info();
        p_qtct = (QcycFn)(void (*)(void))pr_proc(L"kernel32.dll", "QueryThreadCycleTime");
        p_qpct = (QcycFn)(void (*)(void))pr_proc(L"kernel32.dll", "QueryProcessCycleTime");
        s_coff_ready.store(1);                       /* сэмплер ждёт начала функций и s_wine (machine_info) */
        s_once = 1;
    } else s_c_coff_ms = 0.0;
    /* счёт этой записи - с нуля: потоки, процесс и машина, лента, своя цена (хозяин - поток записи, прошлый уже закончил) */
    for (auto &t : s_thr) if (t.h) CloseHandle(t.h);
    s_thr.clear();
    memset(&s_mach, 0, sizeof s_mach);
    memset(s_mr, 0, sizeof s_mr);
    s_line_n = 0;
    s_c_tick_ms = s_c_tick_max = s_c_rep_ms = s_c_rep_max = s_c_sym_ms = 0.0;
    s_c_tick_n = s_c_rep_n = s_c_sym_n = 0;
    split_reset();
    thr_tick(0);                                     /* исходные отсчёты */
    double last = pr_now_s(), next_rep = (double)s_every;
    int tick = 0;
    for (;;) {
        const double now0 = pr_now_s();
        double wait = 1.0 - (now0 - last);
        if (wait < 0.05) wait = 0.05;
        if (WaitForSingleObject(s_stop_ev, (DWORD)(wait * 1000.0)) != WAIT_TIMEOUT) break;
        const double now = pr_now_s();
        LONGLONG q0 = pr_qpc();
        sec_tick(now, now - last, ++tick);
        split_drain(now);
        double d = pr_ms_since(q0);
        s_c_tick_ms += d; s_c_tick_n++;
        if (d > s_c_tick_max) s_c_tick_max = d;
        last = now;
        if (now >= next_rep) {
            q0 = pr_qpc();
            report_write(0);
            d = pr_ms_since(q0);
            s_c_rep_ms += d; s_c_rep_n++;
            if (d > s_c_rep_max) s_c_rep_max = d;
            next_rep = now + (double)s_every;
        }
    }
    const int why = s_stop.load() == 2 ? 2 : 1;
    const double now = pr_now_s();
    sec_tick(now, now - last, ++tick);
    split_drain(now);
    const bool ok = report_write(why);
    /* «perf: » - строки берёт и журнал релиза (dc_boot.c, s_keep) */
    fprintf(stderr, "perf: recording stopped after %.0f s (%s), DinoCrisisME_perf.txt %s\n", now, why == 2 ? "the game closed" : "F1",
            ok ? "written" : "can't be written");
    s_note.store(ok ? 1 : 2);
    return 0;
}
static void pr_atexit(void) {                        /* идущая запись пишет последний отчёт, остановленная - дописывает свой */
    if (s_on <= 0) return;
    s_rec.store(0);
    s_stop.store(2);
    if (s_stop_ev) SetEvent(s_stop_ev);
    if (s_smp_h) WaitForSingleObject(s_smp_h, 500);
    if (s_rec_h) WaitForSingleObject(s_rec_h, 5000);
}
/* новая запись (главный поток; прошлые потоки записи закончили): счёт развёрток и сэмплера - с нуля, остальное обнуляет
 * новый поток записи */
static int pr_start(void) {
    if (s_rec_h) { CloseHandle(s_rec_h); s_rec_h = NULL; }
    if (s_smp_h) { CloseHandle(s_smp_h); s_smp_h = NULL; }
    AcquireSRWLockExclusive(&s_lk);
    memset(s_m, 0, sizeof s_m);
    memset(&s_sec, 0, sizeof s_sec);
    memset(s_cpu_at, 0, sizeof s_cpu_at);
    s_settings[0] = 0;                               /* main.cpp присылает их в начале записи */
    ReleaseSRWLockExclusive(&s_lk);
    AcquireSRWLockExclusive(&s_tlk);
    if (s_tab) memset(s_tab, 0, sizeof(PrEnt) * PR_TAB);
    s_tab_used = 0; s_lost = 0;
    memset(s_smp_n, 0, sizeof s_smp_n);
    s_susp_us = s_susp_max_us = s_land_max_us = 0.0;
    s_susp_n = 0; s_run_meas = 0; s_pend_lost = 0;
    ReleaseSRWLockExclusive(&s_tlk);
    /* прошлые потоки записи закончили, развёртки и запись - этот поток; показ и конвейеры пишут только при s_rec */
    s_vb_seq.store(0); s_pend_head.store(0); s_pend_tail.store(0);
    s_pm_us.store(0); s_po_us.store(0); s_pipe_us.store(0); s_pm_n.store(0); s_po_n.store(0); s_pipe_n.store(0); s_pipe_max_us.store(0);
    s_pm_us0 = s_po_us0 = s_pipe_us0 = 0; s_pm_n0 = s_po_n0 = s_pipe_n0 = 0;
    s_t0 = pr_qpc();
    {   FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        s_start_ft = ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime; }
    s_stop.store(0);
    s_note.store(0);
    ResetEvent(s_stop_ev);
    s_rec_h = CreateThread(NULL, 0, rec_main, NULL, 0, NULL);
    if (!s_rec_h) return 0;
    if (s_hz > 0 && s_main_h) {
        if (!s_tab) s_tab = (PrEnt *)VirtualAlloc(NULL, sizeof(PrEnt) * PR_TAB, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (s_tab) s_smp_h = CreateThread(NULL, 0, smp_main, NULL, 0, NULL);
    }
    s_rec.store(1);
    return 1;
}
extern "C" int dcpr_toggle(void) {
    if (s_on <= 0) return -2;
    if (s_rec.load()) {                              /* стоп: последний отчёт пишет поток записи, главный поток не ждёт */
        s_rec.store(0);
        s_stop.store(1);
        SetEvent(s_stop_ev);
        return 0;
    }
    if ((s_rec_h && WaitForSingleObject(s_rec_h, 0) == WAIT_TIMEOUT) || (s_smp_h && WaitForSingleObject(s_smp_h, 0) == WAIT_TIMEOUT)) return -1;
    if (!pr_start()) { fprintf(stderr, "perf: the recording can't start\n"); return -3; }
    fprintf(stderr, "perf: recording started (F1; sampler %d per s, the report every %d s)\n", s_smp_h ? s_hz : 0, s_every);
    return 1;
}

extern "C" void dcpr_init(void) {
    if (s_on >= 0) return;
    const char *e = getenv("DC_PERFREC");
    s_on = (e && *e == '0') ? 0 : 1;
    if (!s_on) return;
    const int at_launch = e && *e == '1';
    if ((e = getenv("DC_PERFREC_HZ")) != NULL) { s_hz = atoi(e); if (s_hz < 0) s_hz = 0; if (s_hz > 2000) s_hz = 2000; }
    if ((e = getenv("DC_PERFREC_EVERY_S")) != NULL) { s_every = atoi(e); if (s_every < 5) s_every = 5; }
    if ((e = getenv("DC_PERFREC_SPLIT")) != NULL && *e == '0') s_split = 0;     /* п. 1 и 4 сверки с Black */
    if ((e = getenv("DC_PERFREC_RUN")) != NULL && *e == '0') s_run_on = 0;      /* п. 2 */
    if ((e = getenv("DC_PERFREC_PRESENT")) != NULL && *e == '0') s_pres_on = 0; /* п. 3: показ и конвейеры Vulkan */
    if ((e = getenv("DC_PERFREC_INCL")) != NULL && *e == '0') s_incl = 0;       /* п. 5 */
    LARGE_INTEGER q;
    QueryPerformanceFrequency(&q);
    s_qpf = q.QuadPart > 0 ? q.QuadPart : 1;
    s_tq0 = s_t0 = pr_qpc();
    s_tsc0 = pr_tsc();
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &s_main_h, 0, FALSE, DUPLICATE_SAME_ACCESS)) s_main_h = NULL;
    s_main_tid = GetCurrentThreadId();
    dcpr_thread_name(L"dc_main");
    const DWORD n = GetModuleFileNameW(NULL, s_exe_path, MAX_PATH);
    if (!n || n >= MAX_PATH) { s_on = 0; return; }
    wcscpy(s_out, s_exe_path);
    wchar_t *sl = wcsrchr(s_out, L'\\');
    if (sl) sl[1] = 0; else s_out[0] = 0;
    wcscat(s_out, L"DinoCrisisME_perf.txt");
    wcscpy(s_tmp, s_out);
    wcscat(s_tmp, L".tmp");
    s_stop_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!s_stop_ev) { s_on = 0; return; }
    atexit(pr_atexit);
    if (at_launch && !pr_start()) { s_on = 0; return; }
    /* «perf: » - строку берёт и журнал релиза (dc_boot.c, s_keep) */
    if (at_launch) fprintf(stderr, "perf: recording from launch (DC_PERFREC=1) to DinoCrisisME_perf.txt next to the exe (sampler %d per s, the report every %d s)\n",
                           s_smp_h ? s_hz : 0, s_every);
    else fprintf(stderr, "perf: F1 starts and stops a recording to DinoCrisisME_perf.txt next to the exe\n");
    if (!s_split || !s_run_on || !s_pres_on || !s_incl)
        fprintf(stderr, "perf: report parts off:%s%s%s%s\n", s_split ? "" : " slow and late vblanks (DC_PERFREC_SPLIT=0);",
                s_run_on ? "" : " running or not (DC_PERFREC_RUN=0);", s_pres_on ? "" : " presents and Vulkan pipelines (DC_PERFREC_PRESENT=0);",
                s_incl ? "" : " inclusive functions (DC_PERFREC_INCL=0);");
}
#endif
