/* dc_threads.c - 02.11.2026 (аудит порта Black, задача 2): мягкое размещение потоков через CPU Sets (Windows 10+).
 * Жёсткой привязки нет: CPU Sets совместимы с парковкой ядер, а маска процесса, если её задали, важнее их.
 *  - Главный поток - на ядрах P (на гибридных Intel у них EfficiencyClass выше), кроме ядра CPU 0 (там прерывания и первая
 *    работа Windows), в кэше последнего уровня ядра CPU 0 (Ryzen с двумя CCD; у X3D кэш 3D - на CCD0). Любимое ядро
 *    (SetThreadIdealProcessorEx) - самое предпочтительное по SchedulingClass (Turbo Boost Max 3.0, CPPC), при равенстве - последнее.
 *  - Показ, задание показа и растр 1x - на ядрах P того же кэша, кроме любимого ядра главного.
 *  - Прочие потоки (звук SDL, драйвер) - где решит Windows (на гибридных - Thread Director).
 * Ничего не делаем под Wine (свой планировщик), на одном ядре, на нескольких группах процессоров и без API.
 * По умолчанию включено (игрок 02.11: «Включи мягкое размещение по умолчанию сейчас»), DC_THREAD_PLACE=0 - выключить. Замер
 * 02.11 на масках 2/4, 4/8, 2 P + 4 E и на всей машине - в шуме.
 * Под маской процесса Windows поток в его наборе не держит, а без маски главный здесь и так не на CPU 0 и не на ядрах E; где
 * он у игрока - строка «main thread at vblanks on CPU» отчёта записи скорости. Ограда (все прочие потоки мимо любимого ядра
 * главного) была хуже на 2/4 и на 2 P + 4 E - убрана.
 * DC_CPU_MASK=<hex> - для замеров: процесс только на этих логических. */
#include "dc_threads.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>

typedef struct {                                 /* SYSTEM_CPU_SET_INFORMATION: своя копия - заголовки mingw бывают старые */
    DWORD Size, Type;
    DWORD Id;
    WORD  Group;
    BYTE  Lp, Core, Llc, Numa, Eff, Flags;       /* Flags: 1 Parked, 2 Allocated, 4 AllocatedToTargetProcess */
    DWORD Sched;                                 /* младший байт - SchedulingClass */
    DWORD64 Tag;
} TpCpuSet;
typedef BOOL (WINAPI *GscsiFn)(void *, ULONG, PULONG, HANDLE, ULONG);
typedef BOOL (WINAPI *SetsFn)(HANDLE, const ULONG *, ULONG);

#define TP_MAX 64                                /* одна группа - не больше 64 логических */
typedef struct { BYTE core, llc, eff, sched, n; BYTE lp[4]; ULONG id[4]; } TpCore;
static TpCore s_core[TP_MAX];
static int    s_ncore = 0;
static ULONG  s_hot[TP_MAX];                     /* показ, задание показа, растр 1x */
static int    s_nhot = 0;
static SetsFn s_stscs = NULL;
static char   s_desc[320] = "threads: placement not set up";

static void tp_off(const char *why) {
    snprintf(s_desc, sizeof s_desc, "threads: placement off - %s", why);
    fprintf(stderr, "%s\n", s_desc);
    s_stscs = NULL; s_nhot = 0;
}
/* логические из маски - диапазонами: 0-9,12-15 */
static void tp_ranges(unsigned long long m, char *out, size_t cap) {
    size_t k = 0;
    out[0] = 0;
    for (int i = 0; i < 64; i++) {
        if (!(m >> i & 1)) continue;
        int j = i;
        while (j + 1 < 64 && (m >> (j + 1) & 1)) j++;
        const int w = j > i ? snprintf(out + k, cap - k, "%s%d-%d", k ? "," : "", i, j) : snprintf(out + k, cap - k, "%s%d", k ? "," : "", i);
        if (w < 0 || (size_t)w >= cap - k) break;
        k += (size_t)w;
        i = j;
    }
}

void dc_threads_main_init(void) {
    static int done = 0;
    if (done) return;
    done = 1;
    const char *cm = getenv("DC_CPU_MASK");
    if (cm && *cm) {
        DWORD_PTR pm = 0, sm = 0;
        const DWORD_PTR want = (DWORD_PTR)_strtoui64(cm, NULL, 16);
        if (want && GetProcessAffinityMask(GetCurrentProcess(), &pm, &sm) && (want & sm) &&
            SetProcessAffinityMask(GetCurrentProcess(), want & sm))
            fprintf(stderr, "threads: test mask 0x%llX - the process runs only on these logical processors\n", (unsigned long long)(want & sm));
        else
            fprintf(stderr, "threads: test mask %s not applied\n", cm);
    }
    {   /* 15.11.2026 (the player: "what can you do with the one main thread?"): the main thread runs above normal, as our
         * present threads always did (main.cpp pt_thread_main, pj_thread_main) - it was the lowest of our hot threads. On
         * 2 and 4 cores it stood ready but not running 13-15 % of the time (any other thread of the system took the core
         * first), now 3 %; on a machine with spare cores nothing changes. It sleeps most of a frame, so it starves nobody.
         * DC_MAIN_PRIO=0 - normal, as before; 2 - highest (a test). */
        const char *pe = getenv("DC_MAIN_PRIO");
        const int pr = pe ? atoi(pe) : 1;
        if (pr > 0 && SetThreadPriority(GetCurrentThread(), pr >= 2 ? THREAD_PRIORITY_HIGHEST : THREAD_PRIORITY_ABOVE_NORMAL))
            fprintf(stderr, "threads: the main thread runs %s (DC_MAIN_PRIO=%d)\n", pr >= 2 ? "at the highest priority" : "above normal", pr);
    }
    const char *e = getenv("DC_THREAD_PLACE");
    if (e && *e == '0') { tp_off("DC_THREAD_PLACE=0"); return; }
    HMODULE nt = GetModuleHandleW(L"ntdll.dll"), k32 = GetModuleHandleW(L"kernel32.dll");
    if (nt && GetProcAddress(nt, "wine_get_version")) { tp_off("Wine schedules on its own"); return; }
    GscsiFn gscsi = k32 ? (GscsiFn)(void (*)(void))GetProcAddress(k32, "GetSystemCpuSetInformation") : NULL;
    s_stscs = k32 ? (SetsFn)(void (*)(void))GetProcAddress(k32, "SetThreadSelectedCpuSets") : NULL;
    if (!gscsi || !s_stscs) { tp_off("no CPU Sets (Windows 10 or newer)"); return; }
    GROUP_AFFINITY ga;
    DWORD_PTR pm = 0, sm = 0;
    if (!GetThreadGroupAffinity(GetCurrentThread(), &ga) || !GetProcessAffinityMask(GetCurrentProcess(), &pm, &sm) || !pm) {
        tp_off("several processor groups"); return;
    }
    ULONG len = 0;
    gscsi(NULL, 0, &len, GetCurrentProcess(), 0);
    unsigned char *buf = (len >= 8 && len < (1u << 20)) ? (unsigned char *)malloc(len) : NULL;
    if (!buf || !gscsi(buf, len, &len, GetCurrentProcess(), 0)) { free(buf); tp_off("no processor list"); return; }
    for (ULONG off = 0; off + 8 <= len;) {
        const TpCpuSet *c = (const TpCpuSet *)(buf + off);
        if (c->Size < 8 || c->Size > len - off) break;
        if (c->Type == 0 && c->Size >= 24 && c->Group == ga.Group && c->Lp < 64 && (pm >> c->Lp & 1) &&
            !((c->Flags & 2) && !(c->Flags & 4))) {             /* отданные другому процессу (резерв ядер) - мимо */
            int i = 0;
            while (i < s_ncore && s_core[i].core != c->Core) i++;
            if (i == s_ncore && s_ncore < TP_MAX) {
                memset(&s_core[i], 0, sizeof s_core[i]);
                s_core[i].core = c->Core; s_core[i].llc = c->Llc;
                s_ncore++;
            }
            if (i < s_ncore && s_core[i].n < 4) {
                TpCore *t = &s_core[i];
                t->lp[t->n] = c->Lp; t->id[t->n] = c->Id; t->n++;
                if (c->Eff > t->eff) t->eff = c->Eff;
                if ((BYTE)c->Sched > t->sched) t->sched = (BYTE)c->Sched;
            }
        }
        off += c->Size;
    }
    free(buf);
    if (s_ncore < 2) { tp_off("one core for the game"); return; }
    BYTE emax = 0;
    int c0 = -1;
    for (int i = 0; i < s_ncore; i++) {
        if (s_core[i].eff > emax) emax = s_core[i].eff;
        for (int j = 0; j < s_core[i].n; j++) if (ga.Group == 0 && s_core[i].lp[j] == 0) c0 = i;
    }
    /* кэш последнего уровня - ядра CPU 0 (или первого ядра P); если в нём, кроме ядра CPU 0, ядер P нет - любой */
    int ref = (c0 >= 0 && s_core[c0].eff == emax) ? c0 : -1;
    for (int i = 0; i < s_ncore && ref < 0; i++) if (s_core[i].eff == emax) ref = i;
    const BYTE llc = s_core[ref].llc;
    int in_llc = 0;
    for (int i = 0; i < s_ncore; i++) if (s_core[i].eff == emax && i != c0 && s_core[i].llc == llc) in_llc++;
    int best = -1;
    unsigned char cand[TP_MAX];
    memset(cand, 0, sizeof cand);
    for (int i = 0; i < s_ncore; i++) {
        if (s_core[i].eff != emax || i == c0 || (in_llc && s_core[i].llc != llc)) continue;
        cand[i] = 1;
        if (best < 0 || s_core[i].sched > s_core[best].sched || (s_core[i].sched == s_core[best].sched && s_core[i].core > s_core[best].core)) best = i;
    }
    if (best < 0) { tp_off("no P-core besides the one of CPU 0"); return; }
    ULONG mid[TP_MAX];
    int nm = 0;
    unsigned long long mm = 0, hm = 0;
    s_nhot = 0;
    for (int i = 0; i < s_ncore; i++) {
        const TpCore *t = &s_core[i];
        for (int j = 0; j < t->n; j++) {
            if (cand[i] && nm < TP_MAX) { mid[nm++] = t->id[j]; mm |= 1ull << t->lp[j]; }
            if (i != best && t->eff == emax && (!in_llc || t->llc == llc) && s_nhot < TP_MAX) { s_hot[s_nhot++] = t->id[j]; hm |= 1ull << t->lp[j]; }
        }
    }
    if (!s_stscs(GetCurrentThread(), mid, (ULONG)nm)) { tp_off("the main thread set was refused"); return; }
    PROCESSOR_NUMBER pn;
    memset(&pn, 0, sizeof pn);
    pn.Group = ga.Group; pn.Number = s_core[best].lp[0];
    SetThreadIdealProcessorEx(GetCurrentThread(), &pn, NULL);
    char a[100], h[100];
    tp_ranges(mm, a, sizeof a); tp_ranges(hm, h, sizeof h);
    snprintf(s_desc, sizeof s_desc, "threads: main thread on CPUs %s, prefers CPU %d (core preference %d); present and software raster on CPUs %s; "
             "other threads where Windows puts them", a, s_core[best].lp[0], s_core[best].sched, s_nhot ? h : "any");
    fprintf(stderr, "%s\n", s_desc);
}

void dc_threads_place_hot(void) {
    if (s_stscs && s_nhot) s_stscs(GetCurrentThread(), s_hot, (ULONG)s_nhot);
}

const char *dc_threads_desc(void) { return s_desc; }

#else
void dc_threads_main_init(void) {}
void dc_threads_place_hot(void) {}
const char *dc_threads_desc(void) { return "threads: placement not used on this system"; }
#endif
