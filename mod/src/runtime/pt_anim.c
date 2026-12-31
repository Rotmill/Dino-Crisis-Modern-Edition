/* ---------------------------------------------------------------------------
 * Animation cross-fade for the player character (DC_ANIM_SMOOTH=1).
 *
 * The game swaps motions outright: idle -> walk -> run replace the pose in one
 * frame and read as a snap. It does own a cross-fade (func_80050D60, which
 * unpacks two frames and mixes them), but the movement state machine
 * (func_800607FC) does not route through it — it just unpacks the new motion's
 * frame straight into the scratchpad.
 *
 * This hook sits right after that unpack. The buffer at 0x1F80002C holds the
 * frame's BONE ANGLES; blending those and letting the game build the skeleton
 * from them is a real animation cross-fade. (Blending world matrices instead
 * drags the body through space — a second copy sliding into place.)
 *
 * Angles are 12-bit, 4096 = 360 degrees, so blending takes the shortest arc,
 * the same +-2048 rule the game's own interpolator (func_80066630) uses.
 * ------------------------------------------------------------------------- */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "cpu_state.h"
/* dc_embedded.c: our own data, built into the program */
const unsigned char *dc_embedded(const char *name, unsigned *size);
/* 10.10.2026: объявления для бесплатного компилятора установщика (Clang): здесь вызывались функции без объявления
 * выше по файлу - MSVC подставлял int f() сам, Clang требует объявления. */
static int ao_bone_ours(int b);
extern uint8_t *memory_get_ram_ptr(void);   /* memory.c */
static void ft_draw_enter(uint8_t *ram);    /* 11.12: стопы на полу в кат-сценах (DC_CUT_FEET) - в конце файла */
static void ft_draw_exit(uint8_t *ram);

#define ANIM_MAX_HALF 256          /* angle halfwords we track */

static int16_t s_prev[ANIM_MAX_HALF];   /* pose shown last frame */
static int16_t s_src[ANIM_MAX_HALF];    /* pose the blend starts from */
static int     s_have = 0, s_n = 0;
static int     s_left = 0;              /* frames left in the blend */
static uint32_t s_blk_lo = 0xFFFFFFFFu, s_blk_hi = 0;
static long    s_switches = 0;

int pt_anim_smooth(void);               /* pt_renderer.c */

static int anim_frames(void) {
    static int n = -1;
    if (n < 0) { const char *e = getenv("DC_ANIM_FRAMES");
                 /* OFF by default: pose blending is parked while the movement
                  * and camera problems are investigated, so nothing of ours
                  * touches her pose. DC_ANIM_FRAMES=15 restores it. */
                 n = (e && *e) ? atoi(e) : 0;
                 /* 0 means OFF (instant swap, as the console does). It used to
                  * be clamped up to 2, so blending could never be compared
                  * against no blending at all. */
                 if (n != 0 && n < 2) n = 2;
                 if (n > 60) n = 60; }
    return n;
}
static int anim_stat(void) {
    static int s = -1;
    if (s < 0) { const char *e = getenv("DC_ANIM_STAT"); s = (e && *e == '1') ? 1 : 0; }
    return s;
}

/* Shortest-arc blend of two 12-bit angles (4096 = 360 degrees), the same
 * +-2048 rule the game's own interpolator uses. Returns `b` untouched for
 * anything that is not a 12-bit angle: the unpacked frame buffer also carries
 * values outside that range, and forcing them through the angle path (or
 * masking them to 12 bits) corrupts the pose. */
static int blend_is_angle(int v) { return v >= 0 && v < 4096; }

static int16_t blend_angle(int a, int b, float t) {
    if (!blend_is_angle(a) || !blend_is_angle(b)) return (int16_t)b;
    int d = b - a;
    if (d >  2048) d -= 4096;
    if (d < -2048) d += 4096;
    int r = a + (int)(d * t + (d < 0 ? -0.5f : 0.5f));
    r &= 0xFFF;
    return (int16_t)r;
}

/* Для харнеса (debug-команда anim_src): адрес последнего распакованного кадра и
 * счётчик вызовов — обновляются на ВХОДЕ, до любых ранних выходов ниже. */
static uint32_t s_seen_src = 0; static uint64_t s_seen_n = 0;
uint32_t pt_anim_last_src(void) { return s_seen_src; }
uint64_t pt_anim_last_seq(void) { return s_seen_n; }
void pt_anim_frame(CPUState *cpu, uint32_t src, uint32_t dst, uint32_t nbones) {
    { uint32_t s0 = cpu->gpr[16] & 0x1FFFFFu;              /* только контекст Регины (0xB9280..0xB9300) */
      if (s0 >= 0xB9280u && s0 < 0xB9300u) { s_seen_src = src; s_seen_n++; } }
    /* who unpacks through here: one line per distinct actor context (s0) */
    { static int ph = -1;
      if (ph < 0) { const char *e = getenv("DC_PHASEDBG"); ph = (e && *e == '1') ? 1 : 0; }
      if (ph) { static uint32_t seen[8]; static int ns = 0;
          uint32_t s0 = cpu->gpr[16]; int k;
          for (k = 0; k < ns; k++) if (seen[k] == s0) break;
          if (k == ns && ns < 8) { seen[ns++] = s0;
              fprintf(stderr, "phN s0=%08X s8=%08X src=%08X dst=%08X n=%u%c",
                      cpu->gpr[16], cpu->gpr[30], src, dst, nbones, 10); } } }
    if (!pt_anim_smooth()) return;
    int nh = (int)nbones * 3;                 /* three angles per bone */
    if (nh <= 0 || nh > ANIM_MAX_HALF) return;

    /* The unpacker writes SIX bytes per bone: a word holding two 12-bit
     * angles unpacked to 16 bits, then a halfword with the third. So the
     * angles are a flat array of nbones*3 int16 starting at offset 0.
     * Starting at +6 shifted every angle onto the next bone — which is what
     * tilted her instead of blending the transition. */
    const uint32_t base = dst;
    int16_t cur[ANIM_MAX_HALF];
    for (int i = 0; i < nh; i++)
        cur[i] = (int16_t)cpu->read_half(base + (uint32_t)i * 2u);

    if (s_have && s_n == nh) {
        /* A motion swap shows up as the frame pointer leaving the block it was
         * walking through. Stepping to the next frame of the same motion moves
         * it by one frame size; a loop back to the start moves it backwards
         * within the same motion, and blending that is harmless (the poses
         * match). */
        /* One motion's frames live in one contiguous block, and playback walks
         * inside it (forward frame by frame, or back to its start on a loop).
         * A motion SWAP lands outside that block. Track the block's extent as
         * playback reveals it, and treat leaving it as the swap. */
        uint32_t fsz = (uint32_t)(12 + ((nbones * 3 * 12 + 7) / 8));
        fsz = (fsz + 3u) & ~3u;                       /* frame size, 80B at 15 bones */
        uint32_t pad = fsz * 4u;
        if (src + pad < s_blk_lo || src > s_blk_hi + pad) {
            if (s_left == 0) {
                memcpy(s_src, s_prev, sizeof(int16_t) * nh);
                s_left = anim_frames();
                if (s_left == 0) { s_have = 0; }   /* blending disabled */
                s_switches++;
            }
            s_blk_lo = s_blk_hi = src;                /* new motion's block */
        } else {
            if (src < s_blk_lo) s_blk_lo = src;
            if (src > s_blk_hi) s_blk_hi = src;
        }
        if (s_left > 0) {
            int n = anim_frames();
            float t = (float)(n - s_left + 1) / (float)n;
            t = t * t * (3.f - 2.f * t);          /* ease in/out */
            for (int i = 0; i < nh; i++) {
                int16_t v = blend_angle(s_src[i], cur[i], t);
                cur[i] = v;
                cpu->write_half(base + (uint32_t)i * 2u, (uint16_t)v);
            }
            s_left--;
        }
    }
    memcpy(s_prev, cur, sizeof(int16_t) * nh);
    s_have = 1; s_n = nh;

    /* diagnostic: how much each half-word moved this frame, and what the
     * words around the angle block look like */
    if (anim_stat()) {
        static int16_t dbg_prev[ANIM_MAX_HALF + 8];
        int16_t now[8];
        for (int i = 0; i < 8; i++) now[i] = (int16_t)cpu->read_half(dst + (uint32_t)i * 2u);
        int biggest = 0, at = -1;
        for (int i = 0; i < nh; i++) {
            if (!blend_is_angle(cur[i]) || !blend_is_angle(dbg_prev[i])) continue;
            int d = cur[i] - dbg_prev[i];
            if (d >  2048) d -= 4096;
            if (d < -2048) d += 4096;
            if (d < 0) d = -d;
            if (d > biggest) { biggest = d; at = i; }
        }
        for (int i = 0; i < nh; i++) dbg_prev[i] = cur[i];
        static long q = 0;
        if (biggest > 200 || (q++ % 200) == 0)
            fprintf(stderr, "anim: src=%08X sw=%ld bl=%d maxstep=%d(bone%d) head=[%d %d %d %d %d %d]%c",
                    src, s_switches, s_left, biggest, at < 0 ? -1 : at / 3,
                    now[0], now[1], now[2], now[3], now[4], now[5], 10);
    }
}

/* ---------------------------------------------------------------------------
 * Camera collision against the GAME's own collision records.
 *
 * Found by logging what the movement module reads while she walks into a wall:
 * the room's collision section (ctx+340) carries 16-byte records from +0x11C,
 * four int16 each, in world units — the same data that stops the character.
 * Using it means the camera is blocked by exactly what blocks Regina, with no
 * mesh, no room library and no matrices.
 * ------------------------------------------------------------------------- */
#define COLLREC_MAX 128
static float s_coll[COLLREC_MAX][4];   /* x0,z0,x1,z1 (min/max) */
static int   s_coll_n = 0;

int dc_coll_count(void) { return s_coll_n; }

void dc_coll_refresh(CPUState *cpu)
{
    static int en = -1;
    if (en < 0) { const char *e = getenv("DC_CAM_GAMECOLL"); en = (e && *e == '0') ? 0 : 1; }
    if (!en) { s_coll_n = 0; return; }
    uint32_t ctx = cpu->read_word(0x1F800000u) & 0x1FFFFFu;
    if (!ctx || ctx + 400u >= 0x200000u) { s_coll_n = 0; return; }
    uint32_t sec = cpu->read_word(ctx + 340u) & 0x1FFFFFu;
    if (!sec || sec + 0x400u >= 0x200000u) { s_coll_n = 0; return; }
    static uint32_t off = 0;
    if (!off) { const char *e = getenv("DC_COLL_OFF"); off = e ? (uint32_t)strtoul(e,0,0) : 0x114u; }
    int n = 0;
    for (int r = 0; r < COLLREC_MAX; r++) {
        uint32_t a = sec + off + (uint32_t)r * 16u;
        int v0 = (int16_t)cpu->read_half(a);
        int v1 = (int16_t)cpu->read_half(a + 2);
        int v2 = (int16_t)cpu->read_half(a + 4);
        int v3 = (int16_t)cpu->read_half(a + 6);
        if (!v0 && !v1 && !v2 && !v3) break;              /* end of list */
        float x0 = (float)v0, z0 = (float)v1, x1 = (float)v2, z1 = (float)v3;
        static int mode = -1;
        if (mode < 0) { const char *e = getenv("DC_COLL_FMT"); mode = e ? atoi(e) : 0; }
        if (mode == 1) { x1 = x0 + x1; z1 = z0 + z1; }    /* x,z,w,h */
        s_coll[n][0] = x0 < x1 ? x0 : x1;
        s_coll[n][1] = z0 < z1 ? z0 : z1;
        s_coll[n][2] = x0 < x1 ? x1 : x0;
        s_coll[n][3] = z0 < z1 ? z1 : z0;
        n++;
    }
    s_coll_n = n;
    { static int st = -1, k = 0;
      if (st < 0) { const char *e = getenv("DC_CAM_MESH_STAT"); st = (e && *e=='1') ? 1 : 0; }
      if (st && (k++ % 300) == 0)
        fprintf(stderr, "gamecoll: %d records from %06X%c", n, sec + off, 10); }
}

/* Nearest blocking distance along the horizontal ray, or maxt if clear. */
float dc_coll_raycast(float ox, float oz, float dx, float dz, float maxt)
{
    float best = maxt;
    for (int i = 0; i < s_coll_n; i++) {
        const float *b = s_coll[i];
        /* slab test in 2D */
        float t0 = 0.f, t1 = maxt;
        for (int ax = 0; ax < 2; ax++) {
            float o = ax ? oz : ox, d = ax ? dz : dx;
            float lo = ax ? b[1] : b[0], hi = ax ? b[3] : b[2];
            if (d > -1e-6f && d < 1e-6f) { if (o < lo || o > hi) { t0 = 1.f; t1 = 0.f; break; } continue; }
            float ta = (lo - o) / d, tb = (hi - o) / d;
            if (ta > tb) { float s = ta; ta = tb; tb = s; }
            if (ta > t0) t0 = ta;
            if (tb < t1) t1 = tb;
            if (t0 > t1) break;
        }
        if (t0 <= t1 && t0 > 1.f && t0 < best) best = t0;
    }
    return best;
}

/* ===== КОЛЬЦО ВСЕХ РАСПАКОВОК КАДРОВ (2026-09-05, вопрос игрока «используются
 * ли стойки прицела в нашем аиме?») =========================================
 * Настоящий распаковщик — func_80060CEC(a0 = кадр-источник, a1 = буфер углов,
 * a2 = число костей). Хук pt_anim_frame выше стоит только на двух его вызовах
 * из машины состояний движения (func_800607FC); позу прицела игра строит
 * другим путём (func_80050D60 — смесь двух кадров — тоже зовёт распаковщик).
 * Этот хук стоит на ВХОДЕ func_80060CEC (генкод) и пишет каждый вызов в
 * кольцо; debug-команда anim_ring отдаёт хвост, харнес сопоставляет адреса
 * источников с таблицами моушенов (CORE @0x180000, оружейный набор @0x160000). */
typedef struct { uint32_t src, dst, n, ra; uint32_t frame; } AnimRingEnt;
#define ANIM_RING 256
static AnimRingEnt s_aring[ANIM_RING]; static uint32_t s_aring_head = 0; static uint64_t s_aring_total = 0;
static void ap_tick(CPUState *cpu, uint32_t src);   /* aim patch, ниже */
void pt_anim_unpack_note(CPUState *cpu) {
    extern uint64_t s_frame_count;
    AnimRingEnt *e = &s_aring[s_aring_head];
    e->src = cpu->gpr[4]; e->dst = cpu->gpr[5]; e->n = cpu->gpr[6]; e->ra = cpu->gpr[31];
    e->frame = (uint32_t)s_frame_count;
    s_aring_head = (s_aring_head + 1) % ANIM_RING; s_aring_total++;
    ap_tick(cpu, cpu->gpr[4]);       /* до распаковки: переписанный кадр игра прочитает сразу */
}
/* хвост кольца: count последних записей, от старой к новой; возвращает число */
int pt_anim_ring_tail(int count, uint32_t *src, uint32_t *dst, uint32_t *n, uint32_t *ra, uint32_t *frame) {
    if (count > ANIM_RING) count = ANIM_RING;
    if ((uint64_t)count > s_aring_total) count = (int)s_aring_total;
    for (int i = 0; i < count; i++) {
        const AnimRingEnt *e = &s_aring[(s_aring_head + ANIM_RING - count + i) % ANIM_RING];
        src[i] = e->src; dst[i] = e->dst; n[i] = e->n; ra[i] = e->ra; frame[i] = e->frame;
    }
    return count;
}

/* ===== СНЯТИЕ ИТОГОВОЙ ПОЗЫ (2026-09-05 ночь, аддитивный выстрел) ===========
 * Формат выхода распаковщика func_80060CEC (по коду): на кость 8 байт —
 * три полуслова углов 12-бит (x, y, z) и полуслово-заполнитель; кости идут
 * подряд с a1. Смеситель func_80050D60 распаковывает две стойки в стек
 * (скретчпад — читать снаружи бесполезно, стек затирается) и сводит их
 * func_80066630(a0 = текущая поза, a1 = цель, ...). Хуки ниже пишут:
 *  - вход интерполятора: a0..a3, ra (где лежит итоговая поза);
 *  - выход распаковщика: снимок буфера a1 (n костей × 8 байт) — сами углы. */
typedef struct { uint32_t a0, a1, a2, a3, ra, frame; } InterpEnt;
#define INTERP_RING 64
static InterpEnt s_iring[INTERP_RING]; static uint32_t s_iring_head = 0; static uint64_t s_iring_total = 0;
void pt_anim_interp_note(CPUState *cpu) {
    extern uint64_t s_frame_count;
    InterpEnt *e = &s_iring[s_iring_head];
    e->a0 = cpu->gpr[4]; e->a1 = cpu->gpr[5]; e->a2 = cpu->gpr[6]; e->a3 = cpu->gpr[7]; e->ra = cpu->gpr[31];
    e->frame = (uint32_t)s_frame_count;
    s_iring_head = (s_iring_head + 1) % INTERP_RING; s_iring_total++;
}
int pt_anim_interp_tail(int count, uint32_t *a0, uint32_t *a1, uint32_t *a2, uint32_t *a3, uint32_t *ra, uint32_t *frame) {
    if (count > INTERP_RING) count = INTERP_RING;
    if ((uint64_t)count > s_iring_total) count = (int)s_iring_total;
    for (int i = 0; i < count; i++) {
        const InterpEnt *e = &s_iring[(s_iring_head + INTERP_RING - count + i) % INTERP_RING];
        a0[i] = e->a0; a1[i] = e->a1; a2[i] = e->a2; a3[i] = e->a3; ra[i] = e->ra; frame[i] = e->frame;
    }
    return count;
}
/* снимки выхода распаковщика: последние 8 вызовов, до 16 костей */
typedef struct { uint32_t src, dst, n, ra, frame; uint16_t q[16][4]; } UnpackOut;
#define UOUT_RING 8
static UnpackOut s_uout[UOUT_RING]; static uint32_t s_uout_head = 0; static uint64_t s_uout_total = 0;
void pt_anim_unpack_done(CPUState *cpu) {
    /* последняя запись кольца входов = этот вызов (функция не рекурсивна) */
    const AnimRingEnt *e = &s_aring[(s_aring_head + ANIM_RING - 1) % ANIM_RING];
    UnpackOut *o = &s_uout[s_uout_head];
    o->src = e->src; o->dst = e->dst; o->n = e->n; o->ra = e->ra; o->frame = e->frame;
    uint32_t n = e->n > 16 ? 16 : e->n;
    for (uint32_t b = 0; b < n; b++)
        for (int k = 0; k < 4; k++) o->q[b][k] = cpu->read_half(e->dst + b * 8u + (uint32_t)k * 2u);
    s_uout_head = (s_uout_head + 1) % UOUT_RING; s_uout_total++;
}
int pt_anim_unpack_out(int idx_from_newest, uint32_t *src, uint32_t *dst, uint32_t *n, uint32_t *ra, uint32_t *frame, uint16_t q[16][4]) {
    if ((uint64_t)idx_from_newest >= s_uout_total || idx_from_newest >= UOUT_RING) return 0;
    const UnpackOut *o = &s_uout[(s_uout_head + UOUT_RING - 1 - idx_from_newest) % UOUT_RING];
    *src = o->src; *dst = o->dst; *n = o->n; *ra = o->ra; *frame = o->frame;
    for (int b = 0; b < 16; b++) for (int k = 0; k < 4; k++) q[b][k] = o->q[b][k];
    return 1;
}

/* ===== AIM PATCH: ПРАВЛЕНЫЕ СТОЙКИ ПРИЦЕЛА + АДДИТИВНЫЙ ВЫСТРЕЛ (2026-09-05 ночь) ====
 * Игрок правит стойки прицела в Maya (export/regina_fbx/edited), tools/dc_extract/
 * make_aim_patch.py переводит их обратно в 12-бит углы игры и пишет assets/aim_patch.bin.
 * Здесь: (1) пока оружейный набор лежит в RAM по 0x160000 (MOTION_BASE), кадры его
 * стоек заменяются на правленые — смешивание по углу прицела делает сама игра
 * (func_80050D60: две стойки -> вес -> углы узлов скелета 0xB94EC+172k+40);
 * (2) выстрел аддитивный: на первом кадре анимации выстрела (любой из трёх) её
 * кадры в RAM переписываются как (текущая смешанная поза из узлов) + (кадр_j −
 * кадр_0 эталона), т.е. одна и та же отдача поверх любого направления прицела —
 * «Регина стреляет туда, куда мы смотрим». Хук стоит на входе распаковщика, так
 * что переписанный кадр 0 игра читает сразу. DC_AIM_PATCH=0 — всё выключить,
 * DC_SHOT_ADDITIVE=0 — только стойки. */
#define AP_BLOCK 0x160000u
#define AP_NODES 0xB94ECu
#define AP_NODE_STRIDE 172u
#define AP_NODE_ANG 40u
typedef struct { uint16_t motion, kind; uint32_t off; uint16_t nframes; const uint8_t *frames;
                 uint32_t hdr_off; uint8_t hdr[8]; int has_hdr;
                 uint8_t *orig;   /* orig: кадры из RAM до нашей первой записи (стойка) — для выключения на лету */
                 /* v3 (17.09.2026, игрок: «aim_patch.bin хранить разницей с оригинальными кадрами, а сигнатуры —
                  * хешами»): в файле нет байтов игры. frames == NULL, пока кадры не собраны из RAM: оригинал
                  * берётся из блока набора в памяти (хеш orig_hash сверяет, что это кадры с диска) и к нему
                  * прибавляется delta (NULL — моушен не правлен, кадры = оригинал). */
                 int v3; uint64_t hdr_hash, orig_hash; const uint8_t *delta; uint32_t mat_try; } ApMotion;
typedef struct { char name[5]; uint32_t sig_off; uint8_t sig[64]; int v3; uint64_t sig_hash; int nmot; ApMotion mot[16]; } ApSet;
static ApSet s_ap[8]; static int s_ap_n = -1; static uint8_t *s_ap_blob = 0; static int s_ap_on = 1, s_ap_shot = 1;
static int s_ap_cur = -1;   /* (07.09) какой набор патча лежит в RAM (индекс s_ap) — ao_enter узнаёт по нему выстрел (kind 1) */
static struct { uint16_t base[45]; int motion, set, nframes, from_aim; uint32_t frame, seq; } s_ap_last;   /* последний переписанный выстрел (debug aim_shot_last) */
static struct { uint16_t pose[45]; uint32_t frame; int valid; } s_ap_aim;   /* поза спокойного прицела: снимок узлов при распаковке стойки */

/* ---- v3: хеши вместо байтов игры, кадры = оригинал из RAM + наша разница (17.09.2026) ---- */
static uint64_t ap_fnv64(const uint8_t *p, size_t n) {   /* FNV-1a 64 */
    uint64_t h = 1469598103934665603ull;
    while (n--) { h ^= *p++; h *= 1099511628211ull; }
    return h;
}
static int ap_sig_match(const ApSet *S, const uint8_t *ram) {
    return S->v3 ? ap_fnv64(ram + AP_BLOCK + S->sig_off, 64) == S->sig_hash
                 : memcmp(ram + AP_BLOCK + S->sig_off, S->sig, 64) == 0;
}
static int ap_hdr_match(const ApMotion *M, const uint8_t *ram) {
    if (!M->has_hdr) return 1;
    return M->v3 ? ap_fnv64(ram + AP_BLOCK + M->hdr_off, 8) == M->hdr_hash
                 : memcmp(ram + AP_BLOCK + M->hdr_off, M->hdr, 8) == 0;
}
/* Кадр (80 байт) +/- разница: 6 полуслов корня — сложение с переносом, 45 углов по 12 бит — по модулю 4096.
 * Угол i лежит в битах 12*i от байта 12 и умещается в два байта (сдвиг 0 или 4); старшие 4 бита байта 79
 * после последнего угла не трогаются. */
static void ap_delta(uint8_t *fr, const uint8_t *d, int sign) {
    for (int i = 0; i < 12; i += 2) {
        uint16_t a = (uint16_t)(fr[i] | (fr[i + 1] << 8)), b = (uint16_t)(d[i] | (d[i + 1] << 8));
        uint16_t r = (uint16_t)(sign > 0 ? a + b : a - b);
        fr[i] = (uint8_t)r; fr[i + 1] = (uint8_t)(r >> 8);
    }
    for (int i = 0; i < 45; i++) {
        int bo = i * 12, at = 12 + (bo >> 3), sh = bo & 7;
        uint32_t w  = (uint32_t)fr[at] | ((uint32_t)fr[at + 1] << 8);
        uint32_t dw = (uint32_t)d[at]  | ((uint32_t)d[at + 1] << 8);
        uint32_t v = (w >> sh) & 0xFFF, dv = (dw >> sh) & 0xFFF;
        v = (sign > 0 ? v + dv : v + 4096u - dv) & 0xFFF;
        w = (w & ~(0xFFFu << sh)) | (v << sh);
        fr[at] = (uint8_t)w; fr[at + 1] = (uint8_t)(w >> 8);
    }
}
/* Собрать кадры моушена v3 из RAM. Блок набора в памяти держит либо кадры с диска (хеш совпал сразу),
 * либо уже наши (квиклоад сейва, снятого с правлеными кадрами): тогда разница вычитается и хеш сверяется
 * ещё раз. Не сошлось — данные чужие, моушен не трогаем (повтор не чаще раза в 30 кадров). */
static int ap_materialize(ApMotion *M, const uint8_t *ram) {
    size_t len = (size_t)M->nframes * 80u;
    uint8_t *buf = (uint8_t *)malloc(len);
    if (!buf) return 0;
    memcpy(buf, ram + AP_BLOCK + M->off, len);
    int ok = (ap_fnv64(buf, len) == M->orig_hash);
    if (!ok && M->delta) {
        for (uint32_t j = 0; j < M->nframes; j++) ap_delta(buf + j * 80u, M->delta + j * 80u, -1);
        ok = (ap_fnv64(buf, len) == M->orig_hash);
    }
    if (!ok) { free(buf); return 0; }
    if (!M->orig) { M->orig = (uint8_t *)malloc(len); if (M->orig) memcpy(M->orig, buf, len); }   /* 04.10 (6): кадры с диска — для оригинального режима */
    if (M->delta) for (uint32_t j = 0; j < M->nframes; j++) ap_delta(buf + j * 80u, M->delta + j * 80u, +1);
    M->frames = buf;
    return 1;
}
/* ⭐ 04.10 (6): кадры с диска для файла v2 (дев) — из файла v3 того же патча (assets/aim_patch_v3.bin, собран
 * make_aim_patch_v3.py из этого v2 и диска: разница и хеш оригинала, байтов игры нет): оригинал = правленый − разница,
 * сверка хешем. Нужен оригинальному режиму: сейвы сняты в нашем режиме — в их RAM правленые стойки, и снять копию
 * с диска «до первой записи» (M->orig в ap_tick) рантайм может так и не успеть. */
static void ap_v2_orig_from_v3(void) {
    const char *paths[] = { getenv("DC_AIM_PATCH_ORIG"), "assets/aim_patch_v3.bin", "../../assets/aim_patch_v3.bin", "../../../assets/aim_patch_v3.bin" };
    FILE *f = 0;
    for (int i = 0; i < 4 && !f; i++) if (paths[i] && *paths[i]) f = fopen(paths[i], "rb");
    if (!f) { fprintf(stderr, "aimpatch: no assets/aim_patch_v3.bin - disc frames for the original mode only from RAM\n"); return; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = (uint8_t *)malloc((size_t)(n > 0 ? n : 1));
    if (!b || n < 12 || fread(b, 1, (size_t)n, f) != (size_t)n || memcmp(b, "DCAP", 4) != 0 || *(uint32_t *)(b + 4) < 3) {
        fclose(f); free(b); fprintf(stderr, "aimpatch: aim_patch_v3.bin is not v3 - skipped\n"); return; }
    fclose(f);
    const uint8_t *p = b + 12, *end = b + n;
    const uint32_t nsets = *(uint32_t *)(b + 8);
    int got = 0, same = 0, bad = 0;
    for (uint32_t s = 0; s < nsets && p + 20 <= end; s++) {
        char name[5]; memcpy(name, p, 4); name[4] = 0; p += 4 + 4 + 8;
        const uint32_t nm = *(uint32_t *)p; p += 4;
        for (uint32_t m = 0; m < nm && p + 32 <= end; m++) {
            const uint16_t motion = *(uint16_t *)p, nfr = *(uint16_t *)(p + 8), flags = *(uint16_t *)(p + 10);
            const uint32_t off = *(uint32_t *)(p + 4);
            uint64_t oh; memcpy(&oh, p + 24, 8);
            p += 32;
            const uint8_t *delta = (flags & 1) ? p : NULL;
            if (flags & 1) p += (size_t)nfr * 80u;
            if (p > end) break;
            for (int k = 0; k < s_ap_n; k++) {
                if (strcmp(s_ap[k].name, name) != 0) continue;
                for (int q = 0; q < s_ap[k].nmot; q++) {
                    ApMotion *M = &s_ap[k].mot[q];
                    if (M->motion != motion || M->off != off || M->nframes != nfr || !M->frames || M->orig) continue;
                    const size_t len = (size_t)nfr * 80u;
                    uint8_t *o = (uint8_t *)malloc(len); if (!o) continue;
                    memcpy(o, M->frames, len);
                    if (delta) for (uint32_t j = 0; j < nfr; j++) ap_delta(o + j * 80u, delta + j * 80u, -1);
                    if (ap_fnv64(o, len) != oh) { free(o); bad++; continue; }
                    M->orig = o; if (delta) got++; else same++;
                }
            }
        }
    }
    free(b);
    fprintf(stderr, "aimpatch: disc frames from aim_patch_v3.bin - edited %d, unedited %d, mismatched %d\n", got, same, bad);
}
static int ap_frames_ready(ApMotion *M, const uint8_t *ram) {
    if (M->frames) return 1;
    if (!M->v3) return 0;
    extern uint64_t s_frame_count;
    uint32_t now = (uint32_t)s_frame_count;
    if (M->mat_try && now - M->mat_try < 30) return 0;
    M->mat_try = now ? now : 1;
    return ap_materialize(M, ram);
}

static void ap_load(void) {
    s_ap_n = 0;
    const char *e = getenv("DC_AIM_PATCH"); if (e && *e == '0') { s_ap_on = 0; return; }
    e = getenv("DC_SHOT_ADDITIVE"); if (e && *e == '0') s_ap_shot = 0;
    /* The edited stances are built into the program (dc_embedded.c) - they
     * do not belong next to the game as a loose file. DC_AIM_PATCH_FILE and
     * the paths below stay for a quick test of a fresh pose build. */
    long n = 0;
    const char *env_file = getenv("DC_AIM_PATCH_FILE");
    if (!env_file || !*env_file) {
        unsigned nb = 0;
        const unsigned char *blob = dc_embedded("aim_patch.bin", &nb);
        if (blob && nb) {
            s_ap_blob = (uint8_t *)malloc(nb);
            if (!s_ap_blob) return;
            memcpy(s_ap_blob, blob, nb);
            n = (long)nb;
        }
    }
    if (!n) {
        const char *paths[] = { env_file, "assets/aim_patch.bin", "../../assets/aim_patch.bin", "../../../assets/aim_patch.bin" };
        FILE *f = 0;
        for (int i = 0; i < 4 && !f; i++) if (paths[i] && *paths[i]) f = fopen(paths[i], "rb");
        if (!f) { fprintf(stderr, "aimpatch: aim_patch.bin not found - no edited stances\n"); return; }
        fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
        s_ap_blob = (uint8_t *)malloc((size_t)n); if (!s_ap_blob || fread(s_ap_blob, 1, (size_t)n, f) != (size_t)n) { fclose(f); return; }
        fclose(f);
    }
    const uint8_t *p = s_ap_blob, *end = s_ap_blob + n;
    if (n < 12 || memcmp(p, "DCAP", 4) != 0) { fprintf(stderr, "aimpatch: bad header\n"); return; }
    uint32_t ver = *(uint32_t *)(p + 4), nsets = *(uint32_t *)(p + 8); p += 12;
    /* v1 брала сигнатурой первые 64 байта блока — а они у ВСЕХ наборов одинаковы (общий M00
     * idle): с гранатомётом в RAM рантайм «узнавал» P20 и писал стойки пистолета в кадры P30 M10
     * (выстрел гранатомёта) — «меш ломается на пару кадров при входе в прицел» (игрок, 05.09).
     * v2: сигнатура со смещения sig_off (96 — там наборы различаются) + заголовок каждого
     * моушена (dptr,cnt) сверяется перед записью. v1-файл больше не принимаем. */
    if (ver < 2) { fprintf(stderr, "aimpatch: the file of version %u is outdated (the signature does not tell the sets apart) - rebuild it with make_aim_patch.py, the patch is off\n", ver); return; }
    if (ver >= 3) {
        /* v3 (17.09.2026; релиз, _source/tools/make_aim_patch_v3.py из v2 и диска): байтов игры нет.
         *   набор:  char name[4], u32 sig_off, u64 sig_hash (FNV-1a 64 байт блока с sig_off), u32 n_motions
         *   моушен: u16 motion, u16 kind, u32 off, u16 nframes, u16 flags, u32 hdr_off, u64 hdr_hash (8 байт
         *           заголовка), u64 orig_hash (кадры с диска); flags bit0 — дальше nframes*80 байт разницы
         *           (корень: полуслова, углы: 12 бит по модулю 4096 в раскладке кадра). */
        for (uint32_t s = 0; s < nsets && s < 8 && p + 4 + 4 + 8 + 4 <= end; s++) {
            ApSet *S = &s_ap[s]; memcpy(S->name, p, 4); S->name[4] = 0; p += 4;
            S->sig_off = *(uint32_t *)p; p += 4;
            memcpy(&S->sig_hash, p, 8); p += 8; S->v3 = 1;
            uint32_t nm = *(uint32_t *)p; p += 4; S->nmot = 0;
            for (uint32_t m = 0; m < nm && p + 32 <= end; m++) {
                ApMotion M; memset(&M, 0, sizeof M);
                M.motion = *(uint16_t *)p; M.kind = *(uint16_t *)(p + 2); M.off = *(uint32_t *)(p + 4);
                M.nframes = *(uint16_t *)(p + 8);
                uint16_t flags = *(uint16_t *)(p + 10);
                M.hdr_off = *(uint32_t *)(p + 12); memcpy(&M.hdr_hash, p + 16, 8); memcpy(&M.orig_hash, p + 24, 8);
                M.has_hdr = 1; M.v3 = 1; p += 32;
                if (flags & 1) { M.delta = p; p += (size_t)M.nframes * 80u; }
                if (p > end) break;
                if (S->nmot < 16) S->mot[S->nmot++] = M;
            }
            s_ap_n = (int)s + 1;
        }
    } else
    for (uint32_t s = 0; s < nsets && s < 8 && p + 4 + 4 + 64 + 4 <= end; s++) {
        ApSet *S = &s_ap[s]; memcpy(S->name, p, 4); S->name[4] = 0; p += 4;
        S->sig_off = *(uint32_t *)p; p += 4;
        memcpy(S->sig, p, 64); p += 64;
        uint32_t nm = *(uint32_t *)p; p += 4; S->nmot = 0;
        for (uint32_t m = 0; m < nm && p + 24 <= end; m++) {
            ApMotion M; memset(&M, 0, sizeof M);
            M.motion = *(uint16_t *)p; M.kind = *(uint16_t *)(p + 2); M.off = *(uint32_t *)(p + 4);
            M.nframes = *(uint16_t *)(p + 8); p += 12;
            M.hdr_off = *(uint32_t *)p; memcpy(M.hdr, p + 4, 8); M.has_hdr = 1; p += 12;
            M.frames = p; p += (size_t)M.nframes * 80u;
            if (p > end) break;
            if (S->nmot < 16) S->mot[S->nmot++] = M;
        }
        s_ap_n = (int)s + 1;
    }
    fprintf(stderr, "aimpatch: %d sets loaded (edited/original stances + reference shots), additive shot %s\n",
            s_ap_n, s_ap_shot ? "on" : "off");
    if (ver == 2 && s_ap_n > 0) ap_v2_orig_from_v3();
}
/* 23.10.2026: файл стоек прицела - при запуске (main.cpp, DC_PRELOAD); кадры с диска сверяются потом, по RAM игры */
void pt_anim_preload(void) { if (s_ap_n < 0) ap_load(); }
/* 12-бит углы кадра (80 байт) <-> 45 значений */
/* 18.10.2026 (разбор кода): 45 углов по 12 бит - ровно байты 12..79 кадра; угол со сдвигом 0 или 4 целиком в двух
 * байтах. Третий байт брался лишним, и у последнего угла (байт 66) он за концом кадра: чтение за последним кадром
 * набора (за концом выделенной памяти) и запись ap_pack45 на байт за своим буфером. */
static void ap_unpack45(const uint8_t *fr, uint16_t *out) {
    const uint8_t *bits = fr + 12;
    for (int i = 0; i < 45; i++) {
        int bo = i * 12, byte = bo >> 3, sh = bo & 7;
        uint32_t w = bits[byte] | ((uint32_t)bits[byte + 1] << 8) | (byte + 2 < 68 ? ((uint32_t)bits[byte + 2] << 16) : 0u);
        out[i] = (uint16_t)((w >> sh) & 0xFFF);
    }
}
static void ap_pack45(uint8_t *fr, const uint16_t *ang) {   /* только биты углов, корень не трогаем */
    uint8_t bits[68]; memset(bits, 0, sizeof bits);
    for (int i = 0; i < 45; i++) {
        int bo = i * 12, byte = bo >> 3, sh = bo & 7;
        uint32_t w = (uint32_t)(ang[i] & 0xFFF) << sh;
        bits[byte] |= (uint8_t)(w & 0xFF); bits[byte + 1] |= (uint8_t)((w >> 8) & 0xFF);
        if (byte + 2 < 68) bits[byte + 2] |= (uint8_t)((w >> 16) & 0xFF);
    }
    bits[67] |= (uint8_t)(fr[12 + 67] & 0xF0);   /* 18.10: старшая тетрада байта 79 - не угол, остаётся как была (как в ap_delta) */
    memcpy(fr + 12, bits, 68);
}
static int s_ao_byte; static uint32_t s_ao_byte_frame;   /* определены ниже (аим-оффсет) */
static long s_ao_byte_writes = 0; static int s_ao_byte_last = -1;
static void ap_restore_disk(uint8_t *ram, const char *why);
static void ap_tick(CPUState *cpu, uint32_t src) {
    (void)cpu;
    if (s_ap_n < 0) ap_load();
    if (!s_ap_on || s_ap_n <= 0) return;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    /* ⭐ 04.10 (6): в оригинальном режиме стойки прицела и выстрелы — родные с диска (игрок: «отключай при переключении на
     * оригинальный режим все нововведения… прицеливания»). На входе в режим кадры возвращаются к диску, пока режим идёт —
     * ни стоек, ни аддитивного выстрела, ни байта высоты от нашего прицела; на выходе правленые кадры пишутся сами (ниже,
     * memcmp). DC_ORIG_PURE=0 — как было. */
    { extern int dc_orig_pure(void);
      static int was_pure = 0;
      const int pure = dc_orig_pure();
      if (pure && !was_pure) ap_restore_disk(ram, "original mode");
      if (!pure && was_pure) fprintf(stderr, "aimpatch: our mode - the edited stances come back with the first unpacking\n");
      was_pure = pure;
      if (pure) {
          /* и дальше держать диск: быстрая загрузка сейва, снятого в нашем режиме, приносит в RAM правленые кадры */
          static long nk = 0;
          for (int s = 0; s < s_ap_n; s++) {
              if (!ap_sig_match(&s_ap[s], ram)) continue;
              for (int m = 0; m < s_ap[s].nmot; m++) {
                  ApMotion *M = &s_ap[s].mot[m];
                  const uint8_t *disk = (M->kind == 1) ? M->frames : M->orig;
                  if (!disk || !ap_hdr_match(M, ram)) continue;
                  uint8_t *dst = ram + AP_BLOCK + M->off; const size_t len = (size_t)M->nframes * 80u;
                  if (memcmp(dst, disk, len) != 0) {
                      memcpy(dst, disk, len);
                      if (++nk <= 20) fprintf(stderr, "aimpatch: original mode - %s M%02d from the disc again (the edited frames came from a save)\n", s_ap[s].name, M->motion);
                  }
              }
          }
          return;
      } }
    /* какой набор сейчас лежит по 0x160000 */
    /* какой набор сейчас лежит по 0x160000: сигнатура со смещения sig_off (у v1 — первые 64
     * байта — наборы не различались, см. ap_load). Пересчитывать при любой смене этих байт. */
    static int cur = -1; static uint32_t chk = 0; static int chk_valid = 0;
    uint32_t so = s_ap[0].sig_off;
    uint32_t head = *(uint32_t *)(ram + AP_BLOCK + so) ^ *(uint32_t *)(ram + AP_BLOCK + so + 60) ^ *(uint32_t *)(ram + AP_BLOCK + so + 28);
    if (!chk_valid || head != chk) {
        cur = -1; chk = head; chk_valid = 1;
        for (int s = 0; s < s_ap_n; s++) if (ap_sig_match(&s_ap[s], ram)) { cur = s; break; }
        static int lastlog = -2;
        if (cur != lastlog) { lastlog = cur; fprintf(stderr, "aimpatch: set in RAM %s\n", cur >= 0 ? s_ap[cur].name : "(unknown)"); }
        s_ap_cur = cur;
    }
    { extern uint64_t s_frame_count; uint32_t sp0 = src & 0x1FFFFFu;
    /* миксер игры (func_80050D60) распаковывает пару кадров и ПОСЛЕ этого читает байт высоты
     * прицела ctx+102 = 0xB94B2 как вес смеси: пишем сюда наш байт — он переживает и запись игрой
     * 128 / её шаг 16/тик к «прямо» при зажатой кнопке выстрела («стреляет просто прямо», рука
     * уезжает вниз на старте выстрела — кадры 54–56 игрока, 06.09). Любой моушен оружейного
     * блока: блок @0x160000 распаковывает только Регина, наборы вне патча тоже. */
      if (sp0 >= AP_BLOCK && sp0 < AP_BLOCK + 0x20000u && s_ao_byte >= 0 && (uint32_t)s_frame_count - s_ao_byte_frame <= 30 && ram[0xB92C9] == 6)
          { ram[0xB94B2] = (uint8_t)s_ao_byte; s_ao_byte_writes++; s_ao_byte_last = s_ao_byte; } }
    if (cur < 0) return;
    ApSet *S = &s_ap[cur];
    /* (1) стойки: держать правленые кадры в RAM — только если заголовок моушена на месте.
     * Попутно: распаковка кадра СТОЙКИ = тик спокойного прицела → снимок углов узлов (поза
     * предыдущего тика, тоже спокойная) — это база для аддитивного выстрела. Брать базу из
     * узлов в момент распаковки кадра 0 выстрела НЕЛЬЗЯ (игрок 06.09: «при выстреле вниз на 5°
     * выше, вверх — на 5° ниже»; замер node_ring: в первый тик выстрела игра ДО распаковки
     * пишет в узлы переходную позу, смещённую к «прямо» — плечо 5.1°, кисть 2.5°, — в
     * оригинале это одно-тиковый рывок с возвратом за ~3 тика, а у нас он становился базой
     * всего выстрела). */
    extern uint64_t s_frame_count;
    uint32_t sp = src & 0x1FFFFFu;
    for (int m = 0; m < S->nmot; m++) {
        ApMotion *M = &S->mot[m];
        if (M->kind != 0) continue;
        if (!ap_hdr_match(M, ram)) continue;   /* не тот набор/моушен — не трогать */
        uint32_t f0 = AP_BLOCK + M->off;
        if (M->nframes <= 2 && sp >= f0 + 12 && sp < f0 + (uint32_t)M->nframes * 80u) {   /* стойка = 1–2 кадра; выстрелы (тоже kind 0) не считаются */
            for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++)
                s_ap_aim.pose[b*3+c] = (uint16_t)(*(uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)b + AP_NODE_ANG + 2u * (uint32_t)c) & 0xFFF);
            s_ap_aim.frame = (uint32_t)s_frame_count; s_ap_aim.valid = 1;
        }
        if (!ap_frames_ready(M, ram)) continue;   /* v3: кадры ещё не собраны из RAM */
        uint8_t *dst = ram + AP_BLOCK + M->off; size_t len = (size_t)M->nframes * 80u;
        if (memcmp(dst, M->frames, len) != 0) {
            if (!M->orig) { M->orig = (uint8_t *)malloc(len); if (M->orig) memcpy(M->orig, dst, len); }   /* первый раз: запомнить диск */
            memcpy(dst, M->frames, len);
            static long np = 0; if (++np <= 12) fprintf(stderr, "aimpatch: %s M%02d - stance frames written to RAM\n", S->name, M->motion);
        }
    }
    /* (2) аддитивный выстрел: на ПЕРВОМ кадре 0 нового проигрывания анимации выстрела
     * переписать её кадры. Игра смешивает ДВЕ анимации выстрела (соседние стойки по
     * углу) и зовёт распаковщик для обеих по очереди, кадр 0 может держаться
     * несколько тиков — поэтому «новый экземпляр» считаем по-моушенно: k==0 после
     * k!=0 или после паузы >15 кадров хоста. */
    if (!s_ap_shot) return;
    for (int m = 0; m < S->nmot; m++) {
        ApMotion *M = &S->mot[m];
        if (M->kind != 1) continue;
        uint32_t f0 = AP_BLOCK + M->off;
        if (sp < f0 + 12 || sp >= f0 + (uint32_t)M->nframes * 80u) continue;
        if (!ap_hdr_match(M, ram)) return;   /* заголовок моушена не совпал — чужие данные */
        if (!ap_frames_ready(M, ram)) return;   /* v3: эталон ещё не собран из RAM */
        uint32_t k = (sp - 12 - f0) / 80u;
        static uint32_t lastk[8][16], lastfr[8][16];
        uint32_t pk = lastk[cur][m], pf = lastfr[cur][m], now = (uint32_t)s_frame_count;
        lastk[cur][m] = k; lastfr[cur][m] = now;
        if (k != 0) return;                          /* середина выстрела */
        if (pk == 0 && pf && now - pf <= 15) return; /* тот же кадр 0 держится ещё тик */
        uint16_t base[45], o0[45], oj[45], nw[45];
        int from_aim = (s_ap_aim.valid && now - s_ap_aim.frame <= 8);   /* стойка распаковывалась ≤4 тика назад */
        if (from_aim) memcpy(base, s_ap_aim.pose, sizeof base);
        else for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++)       /* выстрел не из спокойного прицела — текущие узлы */
            base[b*3+c] = (uint16_t)(*(uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)b + AP_NODE_ANG + 2u * (uint32_t)c) & 0xFFF);
        s_ap_last.from_aim = from_aim;
        memcpy(s_ap_last.base, base, sizeof base); s_ap_last.motion = M->motion; s_ap_last.set = cur;
        s_ap_last.frame = now; s_ap_last.nframes = M->nframes; s_ap_last.seq++;
        ap_unpack45(M->frames, o0);
        for (uint32_t j = 0; j < M->nframes; j++) {
            ap_unpack45(M->frames + j * 80u, oj);
            for (int i = 0; i < 45; i++) {
                int d = ((int)oj[i] - (int)o0[i] + 2048) & 0xFFF; d -= 2048;   /* кратчайшая дуга */
                nw[i] = (uint16_t)(((int)base[i] + d) & 0xFFF);
            }
            uint8_t *fr = ram + f0 + j * 80u;
            memcpy(fr, M->frames + j * 80u, 12);        /* корень — эталонный */
            ap_pack45(fr, nw);
        }
        static long ns = 0; if (++ns <= 20) fprintf(stderr, "aimpatch: shot %s M%02d - %u frames rewritten additively over the current pose (base0=%u,%u,%u)\n",
                                                   S->name, M->motion, M->nframes, base[0], base[1], base[2]);
        return;
    }
}
/* debug: последний аддитивно переписанный выстрел — база (углы узлов на кадре 0), моушен, набор */
int pt_anim_aim_shot_last(uint16_t *base45, int *motion, char *setname, int *nframes, uint32_t *frame, uint32_t *seq) {
    if (!s_ap_last.seq) return 0;
    memcpy(base45, s_ap_last.base, sizeof s_ap_last.base); *motion = s_ap_last.motion;
    strcpy(setname, s_ap_n > 0 && s_ap_last.set >= 0 ? s_ap[s_ap_last.set].name : "?");
    *nframes = s_ap_last.nframes; *frame = s_ap_last.frame; *seq = s_ap_last.seq; return 1;
}
/* debug aim_patch {"on":0|1}: переключение на лету. При выключении кадры выстрелов (kind 1)
 * резидентного набора возвращаются к эталону — иначе «выкл» играл бы прошлую аддитивную
 * перезапись. Стойки (kind 0) при выключении к диску не возвращаются (сейчас они и так
 * оригинальные; правленые вернутся сами при включении). on<0 — только спросить. */
/* кадры резидентного набора — к диску: выстрелы (kind 1) — эталон, стойки (kind 0) — снятая при первой записи копия */
static void ap_restore_disk(uint8_t *ram, const char *why) {
    if (!ram || s_ap_n <= 0) return;
    for (int s = 0; s < s_ap_n; s++) {
        if (!ap_sig_match(&s_ap[s], ram)) continue;
        for (int m = 0; m < s_ap[s].nmot; m++) {
            ApMotion *M = &s_ap[s].mot[m];
            if (!ap_hdr_match(M, ram)) continue;
            if (M->kind == 1) { if (M->frames) memcpy(ram + AP_BLOCK + M->off, M->frames, (size_t)M->nframes * 80u); }   /* эталон выстрела */
            else if (M->orig) memcpy(ram + AP_BLOCK + M->off, M->orig, (size_t)M->nframes * 80u);     /* стойка — как на диске */
        }
        fprintf(stderr, "aimpatch: %s - shot and stance frames of %s returned to the disc ones\n", why, s_ap[s].name);
    }
}
int pt_anim_aim_patch_toggle(int on) {
    if (s_ap_n < 0) ap_load();
    if (on < 0) return s_ap_on;
    uint8_t *ram = memory_get_ram_ptr();
    if (!on && ram && s_ap_n > 0) ap_restore_disk(ram, "off");
    s_ap_on = on ? 1 : 0;
    if (s_ap_on) fprintf(stderr, "aimpatch: on\n");
    return s_ap_on;
}

/* ===== ПРОЦЕДУРНЫЙ АИМ-ОФФСЕТ (2026-09-06, план «1 и 2», игрок: «не так высоко задирает
 * оружие и не так низко опускает») =====================================================
 * 1) dc_aimoff_blend(): байт высоты прицела 0xB94B2 (0 = руки вверх, 128 = прямо, 255 = вниз;
 *    вес смеси стоек = |b-128|/128) считается не «камера x 110», а так, чтобы ОСЬ ОРУЖИЯ смотрела
 *    на высоту перекрестия: угол крайних стоек резидентного набора берётся из RAM (таблица
 *    моушенов блока @0x160000: три подряд 1-2-кадровых = стойки вверх/прямо/вниз) прямой
 *    кинематикой по тем же 15 костям, что и игра. Ось: пистолет (байт оружия 0x20) - плечо->кисть,
 *    дробовик/гранатомёт - правая кисть->левая (ствол). Работает для всех состояний здоровья.
 * 2) pt_anim_aimoff_enter/exit(): на входе в сборку скелета игры (func_80073F10) для Регины
 *    остаток (высота перекрестия - текущая высота оси) доворачивается ЖЁСТКИМ поворотом вокруг
 *    ЛИНИИ ПЛЕЧ (обе руки при двуручном хвате - кисти не расходятся, FK-проверка 06.09),
 *    долей на корпус (спина +s*th, таз -s*th - ноги на месте) и на голову; на выходе углы узлов
 *    возвращаются, чтобы кроссфейды игры доворот не видели. DC_AIMOFF=0 выкл, DC_AIMOFF_MAX
 *    (25 град), DC_AIMOFF_TORSO (0.25), DC_AIMOFF_HEAD (0.6), DC_AIMOFF_GAIN (1.0), DC_AIM_REMAP=0
 *    - старая формула байта. debug: aimoff. */
#include <math.h>
typedef struct { const char *name; int parent; float off[3]; } AoBone;
static const AoBone AO_BONES[15] = {
    {"spine", -1, {0, -1179, 0}}, {"arm_r_upper", 0, {145, -282, -49}}, {"arm_r_lower", 1, {50, 251, 1}},
    {"hand_r", 2, {42, 223, 36}}, {"arm_l_upper", 0, {-145, -282, -49}}, {"arm_l_lower", 4, {-50, 251, 1}},
    {"hand_l", 5, {-42, 223, 36}}, {"head", 0, {0, -291, -41}}, {"pelvis", 0, {0, -7, 0}},
    {"leg_r_upper", 8, {87, 198, -20}}, {"leg_r_lower", 9, {-9, 433, 0}}, {"foot_r", 10, {-7, 444, -49}},
    {"leg_l_upper", 8, {-87, 198, -20}}, {"leg_l_lower", 12, {9, 433, 0}}, {"foot_l", 13, {7, 444, -49}} };
enum { AO_SPINE = 0, AO_ARM_R = 1, AO_ELB_R = 2, AO_HAND_R = 3, AO_ARM_L = 4, AO_HAND_L = 6, AO_HEAD = 7, AO_PELVIS = 8 };
#define AO_ANG (6.283185307f / 4096.f)
static void ao_mul(const float *a, const float *b, float *o) {
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++)
        o[i*3+j] = a[i*3]*b[j] + a[i*3+1]*b[3+j] + a[i*3+2]*b[6+j];
}
static void ao_tr(const float *a, float *o) { for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) o[i*3+j] = a[j*3+i]; }
static void ao_mv(const float *m, const float *v, float *o) { for (int i = 0; i < 3; i++) o[i] = m[i*3]*v[0] + m[i*3+1]*v[1] + m[i*3+2]*v[2]; }
static void ao_euler(int ax, int ay, int az, float *m) {      /* libgte RotMatrix: Rx*Ry*Rz */
    float cx = cosf(ax * AO_ANG), sx = sinf(ax * AO_ANG), cy = cosf(ay * AO_ANG), sy = sinf(ay * AO_ANG), cz = cosf(az * AO_ANG), sz = sinf(az * AO_ANG);
    float rx[9] = {1,0,0, 0,cx,-sx, 0,sx,cx}, ry[9] = {cy,0,sy, 0,1,0, -sy,0,cy}, rz[9] = {cz,-sz,0, sz,cz,0, 0,0,1}, t[9];
    ao_mul(rx, ry, t); ao_mul(t, rz, m);
}
static void ao_decompose(const float *m, int *q) {           /* M = Rx Ry Rz -> 12-бит углы */
    float sy = m[2]; if (sy > 1.f) sy = 1.f; if (sy < -1.f) sy = -1.f;
    float ay = asinf(sy), ax, az;
    if (fabsf(m[2]) < 0.999999f) { ax = atan2f(-m[5], m[8]); az = atan2f(-m[1], m[0]); }
    else { ax = atan2f(m[7], m[4]); az = 0.f; }
    q[0] = (int)lroundf(ax / AO_ANG) & 0xFFF; q[1] = (int)lroundf(ay / AO_ANG) & 0xFFF; q[2] = (int)lroundf(az / AO_ANG) & 0xFFF;
}
static void ao_axis_rot(const float *axis, float deg, float *m) {   /* Родригес */
    float n = sqrtf(axis[0]*axis[0] + axis[1]*axis[1] + axis[2]*axis[2]); if (n < 1e-6f) n = 1.f;
    float x = axis[0]/n, y = axis[1]/n, z = axis[2]/n, a = deg * 3.14159265f / 180.f, c = cosf(a), s = sinf(a), C = 1.f - c;
    float r[9] = { c + x*x*C, x*y*C - z*s, x*z*C + y*s,  y*x*C + z*s, c + y*y*C, y*z*C - x*s,  z*x*C - y*s, z*y*C + x*s, c + z*z*C };
    memcpy(m, r, sizeof r);
}
/* прямая кинематика: углы 45 -> мировые повороты W[15][9] и позиции P[15][3] (система персонажа) */
static void ao_fk(const int *ang, float W[15][9], float P[15][3]) {
    for (int b = 0; b < 15; b++) {
        float L[9]; ao_euler(ang[b*3], ang[b*3+1], ang[b*3+2], L);
        int p = AO_BONES[b].parent;
        if (p < 0) { memcpy(W[b], L, sizeof L); P[b][0] = AO_BONES[b].off[0]; P[b][1] = AO_BONES[b].off[1]; P[b][2] = AO_BONES[b].off[2]; }
        else { ao_mul(W[p], L, W[b]); float o[3]; ao_mv(W[p], AO_BONES[b].off, o); for (int i = 0; i < 3; i++) P[b][i] = P[p][i] + o[i]; }
    }
}
/* ось оружия -> угол возвышения, градусы, вверх положительно (Y игры вниз).
 * (06.09 вечер) Раньше: пистолет — плечо->кисть, двуручные — кисть->кисть. Для гранатомёта линия
 * кисть->кисть идёт ПОПЕРЁК тела (левая держит трубу сбоку-снизу: Δ по оси плеч 225, вперёд 5), и
 * поворот рук вокруг линии плеч её возвышения не менял вовсе (замер node_ring: руки поднялись на
 * 26–29°, ось «кисть->кисть» осталась +32°). Теперь ось = фиксированный вектор u в системе правой
 * кисти, откалиброванный по стойке «прямо»: там ствол горизонтален и смотрит вперёд (перпендикуляр
 * к линии плеч в сторону кистей). Жёсткий поворот руки на θ поднимает такой вектор ровно на θ. */
static void ao_unpack45(const uint8_t *fr, int *out) {
    const uint8_t *bits = fr + 12;
    for (int i = 0; i < 45; i++) { int bo = i * 12, by = bo >> 3, sh = bo & 7;
        uint32_t w = bits[by] | ((uint32_t)bits[by+1] << 8) | (by + 2 < 68 ? ((uint32_t)bits[by+2] << 16) : 0u); out[i] = (int)((w >> sh) & 0xFFF); }   /* 18.10: см. ap_unpack45 */
}
/* крайние стойки резидентного набора: три подряд моушена <=2 кадров в таблице блока @0x160000 */
static struct { uint32_t key; int valid; float e_up, e_level, e_down; int pistol; int mot[3]; int st_ang[3][45]; float u[3]; } s_ao_ext;   /* u = ствол в системе правой кисти (калибровка по стойке «прямо») */
static struct { uint32_t data; int nf; } s_ao_mots[64]; static int s_ao_nmot = 0;   /* все моушены набора: для прогресса вскидывания */
static int s_ao_axis_hand = 0;   /* DC_AIMOFF_AXIS=hand: ось = вектор в системе кисти (ствол); по умолчанию — прежняя мера */
static float ao_elev2(const float W[15][9], const float P[15][3]) {
    /* (06.09 ~18:00, игрок: «пистолет не направлен в сторону прицела, раньше прям хорошо направлен был»)
     * ПРЕЖНЯЯ мера возвращена по умолчанию: пистолет — линия плечо->кисть, двуручные — кисть->кисть.
     * Именно её игрок видел как «направлен на прицел»: в OTS-виде читается направление РУКИ, а не ствола
     * (ствол в стойке «вверх» на ~13° положе). Калиброванный вектор кисти (DC_AIMOFF_AXIS=hand) при том же
     * перекрестии поднимал руку на те 13° выше — «рука на 90°». */
    if (!s_ao_axis_hand) {
        float v[3];
        if (s_ao_ext.pistol) for (int i = 0; i < 3; i++) v[i] = P[AO_HAND_R][i] - P[AO_ARM_R][i];
        else                 for (int i = 0; i < 3; i++) v[i] = P[AO_HAND_L][i] - P[AO_HAND_R][i];
        return atan2f(-v[1], sqrtf(v[0]*v[0] + v[2]*v[2])) * 180.f / 3.14159265f;
    }
    float d[3]; ao_mv(W[AO_HAND_R], s_ao_ext.u, d);
    return atan2f(-d[1], sqrtf(d[0]*d[0] + d[2]*d[2])) * 180.f / 3.14159265f;
}
static void ao_calib_u(const float W[15][9], const float P[15][3]) {   /* по стойке «прямо» */
    float ax0 = P[AO_ARM_R][0] - P[AO_ARM_L][0], ax2 = P[AO_ARM_R][2] - P[AO_ARM_L][2];   /* линия плеч, горизонталь */
    float f[3] = { -ax2, 0.f, ax0 };                                                        /* перпендикуляр к ней */
    float fw0 = P[AO_HAND_R][0] - P[AO_SPINE][0], fw2 = P[AO_HAND_R][2] - P[AO_SPINE][2];   /* кисть — впереди тела */
    if (f[0]*fw0 + f[2]*fw2 < 0.f) { f[0] = -f[0]; f[2] = -f[2]; }
    float n = sqrtf(f[0]*f[0] + f[2]*f[2]); if (n < 1e-6f) n = 1.f; f[0] /= n; f[2] /= n;
    float WT[9]; ao_tr(W[AO_HAND_R], WT); ao_mv(WT, f, s_ao_ext.u);
}
/* 24.10.2026 (игрок, слот 2 - Wipe Out, дробовик 0x11: «идёшь вперёд и зажимаешь прицел - Регина искажается; при смене типа
 * патронов модель ломается и летает по комнате»). Смена патронов (дробь -> дротики) грузит по 0x80160000 другой набор движений
 * оружия, а ключ набора был из двух слов (+96, +128) и байта оружия - у этих двух наборов они одинаковые: таблица движений
 * оставалась от прежнего набора, «походка» M16/M17/M18 читалась из чужих кадров (корень +140 и +1504 вместо -1094) - ноги
 * опускались на 1255..2619, руки брали позу из мусора. Теперь ключ - по всей цепочке заголовков набора (адрес и число ключей
 * каждого движения) и корню кадра 0 каждого движения длиннее двух кадров; раз за кадр. DC_AO_SETKEY=0 - прежний ключ. */
static uint32_t ao_set_key(const uint8_t *ram) {
    extern uint64_t s_frame_count;
    static int en = -1; if (en < 0) { const char *e = getenv("DC_AO_SETKEY"); en = (e && *e == '0') ? 0 : 1; }
    if (!en) return *(const uint32_t *)(ram + AP_BLOCK + 96) ^ *(const uint32_t *)(ram + AP_BLOCK + 128) ^ ((uint32_t)ram[0xB94CC] << 24);
    static uint64_t fr = ~0ull; static uint32_t key = 0;
    if (fr == s_frame_count) return key;
    fr = s_frame_count;
    uint32_t h = 2166136261u ^ ((uint32_t)ram[0xB94CC] << 24), pos = 0;
    for (int idx = 0; idx < 64 && pos + 8 <= 0x20000u; idx++) {
        const uint32_t dptr = *(const uint32_t *)(ram + AP_BLOCK + pos), cnt = *(const uint32_t *)(ram + AP_BLOCK + pos + 4);
        if (dptr < 0x80160000u || dptr >= 0x80180000u || cnt > 500) break;
        const uint32_t nk = cnt + 1; if (dptr - 0x80160000u != pos + 8 + nk * 4) break;
        int nf = 0; for (uint32_t k = 0; k < nk; k++) { const int fi = ram[AP_BLOCK + pos + 8 + k * 4 + 1]; if (fi + 1 > nf) nf = fi + 1; }
        const uint32_t data = dptr - 0x80160000u, end = data + (uint32_t)nf * 80u; if (end > 0x20000u) break;
        h = (h ^ dptr) * 16777619u; h = (h ^ cnt) * 16777619u;
        if (nf > 2) h = (h ^ *(const uint32_t *)(ram + AP_BLOCK + data)) * 16777619u;   /* корень кадра 0; стойки (1-2 кадра) переписывает
                                                                                    * aim_patch, у выстрелов он корень оставляет эталонным */
        pos = end;
    }
    key = h;
    return key;
}
static int ao_extremes(uint8_t *ram) {
    uint32_t key = ao_set_key(ram);
    if (s_ao_ext.valid && s_ao_ext.key == key) return 1;
    if (!s_ao_ext.valid && s_ao_ext.key == key) return 0;      /* уже пробовали этот набор */
    s_ao_ext.key = key; s_ao_ext.valid = 0;
    uint32_t pos = 0, n = 0x20000; int idx = 0, run = 0; uint32_t f0s[3] = {0,0,0}; int mots[3] = {0,0,0};
    while (pos + 8 <= n && idx < 64) {
        uint32_t dptr = *(uint32_t *)(ram + AP_BLOCK + pos), cnt = *(uint32_t *)(ram + AP_BLOCK + pos + 4);
        if (dptr < 0x80160000u || dptr >= 0x80160000u + n || cnt > 500) break;
        uint32_t nk = cnt + 1; if (dptr - 0x80160000u != pos + 8 + nk * 4) break;
        int nf = 0; for (uint32_t k = 0; k < nk; k++) { int fi = ram[AP_BLOCK + pos + 8 + k*4 + 1]; if (fi + 1 > nf) nf = fi + 1; }
        uint32_t data = dptr - 0x80160000u; uint32_t end = data + (uint32_t)nf * 80u; if (end > n) break;
        if (idx < 64) { s_ao_mots[idx].data = data; s_ao_mots[idx].nf = nf; }
        if (nf <= 2) { if (run < 3) { f0s[run] = data; mots[run] = idx; } run++; } else if (run < 3) run = 0;
        pos = end; idx++;
    }
    s_ao_nmot = idx;
    if (run < 3) { fprintf(stderr, "aimoff: stances not found in the set (remap off)\n"); return 0; }
    int pistol = ((ram[0xB94CC] & 0xF0) == 0x20); float e[3]; s_ao_ext.pistol = pistol;   /* до ao_elev2: мера зависит от хвата */
    for (int j = 0; j < 3; j++) { int i = (j == 0) ? 1 : (j == 1 ? 0 : 2);            /* «прямо» первой: по ней калибруется ось */
                                  int ang[45]; float W[15][9], P[15][3]; ao_unpack45(ram + AP_BLOCK + f0s[i], ang); ao_fk(ang, W, P);
                                  if (i == 1) ao_calib_u(W, P);
                                  e[i] = ao_elev2(W, P); memcpy(s_ao_ext.st_ang[i], ang, sizeof ang); }
    s_ao_ext.e_up = e[0]; s_ao_ext.e_level = e[1]; s_ao_ext.e_down = e[2]; s_ao_ext.pistol = pistol;
    memcpy(s_ao_ext.mot, mots, sizeof mots); s_ao_ext.valid = (e[0] > e[1] && e[1] > e[2]);
    fprintf(stderr, "aimoff: set in RAM: stances M%02d/M%02d/M%02d, axis %s: up %+.0f straight %+.0f down %+.0f deg%s\n",
            mots[0], mots[1], mots[2], s_ao_axis_hand ? "forward of the right hand (calibrated by the straight stance)" : (pistol ? "shoulder->hand" : "hand->hand"), e[0], e[1], e[2], s_ao_ext.valid ? "" : " (the order is not up/straight/down - remap off)");
    return s_ao_ext.valid;
}
/* ось оружия при данном байте высоты: та же смесь стоек, что делает миксер игры (прямо -> крайняя,
 * вес |b-128|/128, кратчайшая дуга по углам), прямой кинематикой */
static float ao_elev_for_byte(int b) {
    int up = (b < 128); float w = (b < 128 ? (128 - b) : (b - 128)) / 128.f; if (w > 1.f) w = 1.f;
    const int *A = s_ao_ext.st_ang[1], *B = up ? s_ao_ext.st_ang[0] : s_ao_ext.st_ang[2];
    int ang[45];
    for (int i = 0; i < 45; i++) { int d = ((B[i] - A[i] + 2048) & 0xFFF) - 2048; ang[i] = (A[i] + (int)lroundf(d * w)) & 0xFFF; }
    float W[15][9], P[15][3]; ao_fk(ang, W, P); return ao_elev2(W, P);
}
/* углы смеси стоек при байте b (та же интерполяция, что у миксера) */
static void ao_blend_stances(int b, int *out) {
    int up = (b < 128); float w = (b < 128 ? (128 - b) : (b - 128)) / 128.f; if (w > 1.f) w = 1.f;
    const int *A = s_ao_ext.st_ang[1], *B = up ? s_ao_ext.st_ang[0] : s_ao_ext.st_ang[2];
    for (int i = 0; i < 45; i++) { int d = ((B[i] - A[i] + 2048) & 0xFFF) - 2048; out[i] = (A[i] + (int)lroundf(d * w)) & 0xFFF; }
}
static float s_ao_torso_g = 0.0f, s_ao_head_g = 0.6f;   /* копии параметров для ao_offset_pose (определены ниже) */
/* три поворота доводки: наклон th вокруг линии плеч + поворот side вокруг вертикали персонажа (Y вниз →
 * ось (0,−1,0)); доли: корпус, руки (остаток), голова (сверх корпуса) */
static void ao_rot3(const float axis[3], float th, float side, float Rs[9], float Ra[9], float Rh[9]) {
    const float up[3] = { 0.f, 1.f, 0.f }; float A[9], B[9];   /* ось (0,+1,0): замер 07.09 — так + = вправо (с (0,−1,0) уходило влево) */
    ao_axis_rot(axis, th * s_ao_torso_g, A);         ao_axis_rot(up, side * s_ao_torso_g, B);         ao_mul(B, A, Rs);
    ao_axis_rot(axis, th * (1.f - s_ao_torso_g), A); ao_axis_rot(up, side * (1.f - s_ao_torso_g), B); ao_mul(B, A, Ra);
    ao_axis_rot(axis, th * s_ao_head_g, A);          ao_axis_rot(up, side * s_ao_head_g, B);          ao_mul(B, A, Rh);
}
/* доворот на th градусов вокруг линии плеч (+ side вокруг вертикали) поверх позы ang -> out (спина, таз, руки, голова) */
static void ao_offset_pose(const int *ang, float th, float side, int two_hands, int *out) {
    memcpy(out, ang, 45 * sizeof(int));
    if (fabsf(th) < 0.05f && fabsf(side) < 0.05f) return;
    float W[15][9], P[15][3]; ao_fk(ang, W, P);
    float axis[3] = { P[AO_ARM_R][0] - P[AO_ARM_L][0], P[AO_ARM_R][1] - P[AO_ARM_L][1], P[AO_ARM_R][2] - P[AO_ARM_L][2] };
    float Rs[9], Ra[9], Rh[9], Ws[9], WsT[9], tmp[9], Ln[9]; int q[3];
    ao_rot3(axis, th, side, Rs, Ra, Rh);
    ao_mul(Rs, W[AO_SPINE], Ws); ao_tr(Ws, WsT);
    int list[5] = { AO_SPINE, AO_PELVIS, AO_ARM_R, AO_ARM_L, AO_HEAD };
    for (int k = 0; k < 5; k++) {
        int b = list[k]; if (b == AO_ARM_L && !two_hands) continue;
        if ((b == AO_SPINE || b == AO_PELVIS) && !ao_bone_ours(b)) continue;   /* корень/таз — никогда (дрейф) */
        if (b == AO_SPINE) memcpy(Ln, Ws, sizeof Ln);
        else if (b == AO_PELVIS) ao_mul(WsT, W[AO_PELVIS], Ln);
        else { float Wd[9]; ao_mul(Rs, W[b], tmp); ao_mul(b == AO_HEAD ? Rh : Ra, tmp, Wd); ao_mul(WsT, Wd, Ln); }
        ao_decompose(Ln, q); out[b*3] = q[0]; out[b*3+1] = q[1]; out[b*3+2] = q[2];
    }
}
static float s_ao_slew;   /* определена ниже */
/* (06.09 вечер, игрок: «сейчас ~90°, а было 60–70 — верни прежний угол») s_ao_gain = 0.62: цель = высота
 * перекрестия × 0.62 — и для перекарты байта, и для остатка. Прежняя картинка (до того, как доворот стал
 * доходить до рендера) = смесь стоек по мере плечо→кисть, которая круче ствола на ~13°: при 34° камеры
 * ствол был на ~21°, при 57° — 40 (стойка «вверх»), при −57° — −39; при 72° (предел камеры) — та же
 * стойка 40. Коэффициент 0.62 повторяет это с точностью до 2–5° по всему диапазону (72° → 45).
 * DC_AIMOFF_GAIN=1 — ствол ровно на перекрестии (игроку показалось слишком высоко). */
/* (06.09 ~18:00) ОТКАТ К ПРЕЖНЕМУ ВИДУ (игрок: гранатомёт/дробовик «сгибается неестественно при крайних
 * углах — откати эти позы тоже, как с пистолетом»; пистолет «раньше прям хорошо направлен был»):
 * остаток сверх стоек ВЫКЛЮЧЕН (s_ao_max = 0: доворот рук/корпуса/головы не применяется; включить —
 * DC_AIMOFF_MAX=60), gain = 1, мера оси прежняя. Остаются: перекарта байта по стойкам из RAM, морф
 * вскидывания в смесь стоек и кроссфейд стыка (переходы игрок подтвердил), хуки на отрисовке. */
static int s_ao_on = -1; static float s_ao_max = 0.f, s_ao_torso = 0.0f, s_ao_head = 0.6f, s_ao_gain = 1.f; static int s_ao_remap = 1;   /* torso 0 (07.09): спина/таз не трогаются — дрейф */
static float s_ao_force = -999.f;   /* DC_AIMOFF_FORCE=<град>: отладка — доворот фиксирован, чтобы видеть, доходит ли он до рендера */
/* (06.09 ~18:00, игрок: «гранатомёт и дробовик немного доведи, чтобы было похоже, что целится вперёд, куда
 * прицел смотрит») ПОСТОЯННАЯ ПОПРАВКА для двуручных стволов: в их стойках ствол смотрит чуть ниже линии
 * взгляда. Поправка = тот же жёсткий поворот обеих рук вокруг линии плеч (кисти на оружии), не зависит от
 * перекрестия, добавляется во всех фазах прицела (при опускании затухает). DC_AIMOFF_BIAS_SG (0x10 дробовик),
 * DC_AIMOFF_BIAS_GL (0x30 гранатомёт), градусы, + = выше; debug aimoff_bias {sg,gl} — живо. */
/* Подбор 06.09 по скринам (tools/aimoff_bias_gl0: ствол гранатомёта проходит через перекрестие при +10;
 * дробовик в OTS-виде почти не виден — линия кисть→кисть у него вдоль ствола, поправка мягкая +6,
 * tools/aimoff_bias_sg_down). */
/* (07.09, игрок: «в дебаг-окне параметры: оффсет оружия по forward и side оси аим-позы, вкл/выкл доводки
 * на конкретном оружии») ПАРАМЕТРЫ ПО ОРУЖИЮ: индекс 0 пистолет (0x20), 1 дробовик (0x10), 2 гранатомёт
 * (0x30). on — вся наша доводка позы на этом оружии (морф вскидывания, кроссфейд стыка, поправки);
 * fwd — наклон вперёд, град, + = ствол выше (поворот рук вокруг линии плеч); side — поворот вбок, град,
 * + = вправо (поворот рук вокруг вертикали). Меню (вкладка WEAPON AIM, dc_user.cfg aim.*), debug aimoff_w,
 * env DC_AIMOFF_BIAS_SG/GL — только пока меню не задало своё. */
/* ДЕФОЛТЫ = ПОДГОНКА ИГРОКА (F8, 07.09 ~10:00, dc_user.cfg): пистолет вкл 4.0/1.1, дробовик ВЫКЛ 6.0/0.0,
 * гранатомёт вкл 8.9/-1.9; режим clamp у всех. */
/* ⭐ 30.09.2026 (игрок, слот 0: «надо в дебаге так же добавить параметры для пистолета в двойном хвате; и подогнать его аим —
 * сейчас быстрее вверх поднимается, чем нужно, и недостаточно вниз опускается»). Индекс 3 — ПИСТОЛЕТ ДВУМЯ РУКАМИ: байт оружия
 * 0x22/0x23 (набор P22/P23, костюмы 2–3; 0x20/0x21 — одной рукой, P20/P21). До этого у него были параметры пистолета одной
 * руки. DC_AIM_PISTOL2=0 — как было (общие с пистолетом). */
#define AO_NW 4
static int s_ao_w_on[AO_NW] = { 1, 0, 1, 1 }; static float s_ao_w_fwd[AO_NW] = { 4.0f, 6.0f, 8.9f, 4.0f }, s_ao_w_side[AO_NW] = { 1.1f, 0.0f, -1.9f, 1.1f }; static int s_ao_w_menu[AO_NW] = { 0, 0, 0, 0 };
/* (07.09, игрок: «сделай, чтобы можно было заскейлить clamp: к крайним позам оружие поднимается раньше
 * перекрестия») усиление по оружию: цель = перекрестие × gain (в clamp — до упора в стойки; в scale —
 * доля хода камеры × gain). gain < 1 — рука доходит до крайней стойки позже, синхронно с перекрестием. */
static float s_ao_w_gain[AO_NW] = { 0.98f, 1.0f, 0.80f, 0.80f };   /* подгонка игрока 07.09 ~10:40 (dc_user.cfg): пистолет 0.98, дробовик 1.00, гранатомёт 0.80;
                                                                     * 01.10: двумя руками 0.80 (игрок: «вверх поднимается быстрее, чем нужно») */
/* 30.09: усиление ВНИЗ отдельно от вверх (gain — вверх, gain_dn — вниз; у прежних стволов по умолчанию одинаковые) и запас
 * ВНИЗ сверх нижней стойки (градусы доворота рук вокруг линии плеч, когда перекрестие ниже стойки «вниз»; 0 — упор в стойку,
 * как было: «докрутка сверх стоек» у остальных стволов отвергнута 06.09) */
static float s_ao_w_gain_dn[AO_NW] = { 0.98f, 1.0f, 0.80f, 0.98f };
static float s_ao_w_over_dn[AO_NW] = { 0.f, 0.f, 0.f, 18.f };   /* 01.10: двумя руками ниже стойки −39 ещё до 18° (игрок: «недостаточно вниз») */
/* (07.09) режим диапазона по оружию: 0 = clamp — перекрестие 1:1, у пределов стоек рука упирается;
 * 1 = scale — весь ход камеры (пределы DC_CAM_PITCH_UP/DOWN) растягивается на диапазон стоек, рука доходит
 * до крайней стойки ровно у предела камеры */
static int s_ao_w_range[AO_NW] = { 0, 0, 0, 0 };
static void ao_cam_limits(float *up_rad, float *dn_rad) {
    static float up = -1.f, dn = -1.f;
    if (up < 0.f) { const char *e = getenv("DC_CAM_PITCH_UP"); up = e ? (float)atof(e) : 1.26f; e = getenv("DC_CAM_PITCH_DOWN"); dn = e ? (float)atof(e) : 1.31f;
                    if (up < 0.1f) up = 1.26f; if (dn < 0.1f) dn = 1.31f; }
    *up_rad = up; *dn_rad = dn;
}
static int ao_pistol2_env(void) { static int v = -1; if (v < 0) { const char *e = getenv("DC_AIM_PISTOL2"); v = (e && *e == '0') ? 0 : 1; } return v; }
int dc_aimoff_widx_of(int wb) {                  /* 20.09: без битов модификаций; 30.09: 0x22/0x23 — пистолет двумя руками (3) */
    int w = wb & 0xF0;
    if (w == 0x10) return 1;
    if (w == 0x30) return 2;
    if (w == 0x20 && (wb & 0x0F) >= 2 && ao_pistol2_env()) return 3;
    return 0;
}
static int ao_widx(const uint8_t *ram) { return dc_aimoff_widx_of(ram[0xB94CC]); }
static float ao_bias(const uint8_t *ram) { return s_ao_w_fwd[ao_widx(ram)]; }
static float ao_side(const uint8_t *ram) { return s_ao_w_side[ao_widx(ram)]; }
/* what: 0 on, 1 fwd, 2 side, 3 range, 4 gain (вверх), 5 gain вниз, 6 запас вниз сверх стойки (град) */
float dc_aimoff_weapon_get(int w, int what) {
    if (w < 0 || w >= AO_NW) return 0.f;
    switch (what) { case 0: return (float)s_ao_w_on[w]; case 1: return s_ao_w_fwd[w]; case 2: return s_ao_w_side[w];
                    case 3: return (float)s_ao_w_range[w]; case 4: return s_ao_w_gain[w]; case 5: return s_ao_w_gain_dn[w];
                    case 6: return s_ao_w_over_dn[w]; default: return 0.f; }
}
void dc_aimoff_weapon_set(int w, int what, float v) {
    if (w < 0 || w >= AO_NW) return;
    if (what == 0) s_ao_w_on[w] = (v >= 0.5f); else if (what == 1) s_ao_w_fwd[w] = v; else if (what == 2) s_ao_w_side[w] = v; else if (what == 3) s_ao_w_range[w] = (v >= 0.5f);
    else if (what == 4 || what == 5) { if (v < 0.1f) v = 0.1f; if (v > 3.f) v = 3.f; if (what == 4) s_ao_w_gain[w] = v; else s_ao_w_gain_dn[w] = v; }
    else if (what == 6) { if (v < 0.f) v = 0.f; if (v > 45.f) v = 45.f; s_ao_w_over_dn[w] = v; }
    else return;
    s_ao_w_menu[w] |= (1 << what);
}
void dc_aimoff_set_bias(float sg, float gl) { if (sg > -900.f) s_ao_w_fwd[1] = sg; if (gl > -900.f) s_ao_w_fwd[2] = gl; }
static void ao_cfg(void) {
    if (s_ao_on >= 0) return;
    const char *e = getenv("DC_AIMOFF"); s_ao_on = (e && *e == '0') ? 0 : 1;
    e = getenv("DC_AIMOFF_MAX"); if (e && *e) s_ao_max = (float)atof(e);
    e = getenv("DC_AIMOFF_SLEW"); if (e && *e) s_ao_slew = (float)atof(e);
    e = getenv("DC_AIMOFF_TORSO"); if (e && *e) s_ao_torso = (float)atof(e);
    e = getenv("DC_AIMOFF_HEAD"); if (e && *e) s_ao_head = (float)atof(e);
    e = getenv("DC_AIMOFF_GAIN"); if (e && *e) s_ao_gain = (float)atof(e);
    e = getenv("DC_AIM_REMAP"); if (e && *e == '0') s_ao_remap = 0;
    e = getenv("DC_AIMOFF_FORCE"); if (e && *e) s_ao_force = (float)atof(e);
    e = getenv("DC_AIMOFF_AXIS"); if (e && (*e == 'h' || *e == 'H')) s_ao_axis_hand = 1;
    e = getenv("DC_AIMOFF_BIAS_SG"); if (e && *e && !(s_ao_w_menu[1] & 2)) s_ao_w_fwd[1] = (float)atof(e);
    e = getenv("DC_AIMOFF_BIAS_GL"); if (e && *e && !(s_ao_w_menu[2] & 2)) s_ao_w_fwd[2] = (float)atof(e);
    s_ao_torso_g = s_ao_torso; s_ao_head_g = s_ao_head;
    fprintf(stderr, "aimoff: %s (max %.0f deg, torso %.2f, head %.2f, gain %.2f), height byte remap %s\n",
            s_ao_on ? "on" : "off", s_ao_max, s_ao_torso, s_ao_head, s_ao_gain, s_ao_remap ? "on" : "off");
}
/* (1) байт высоты прицела по высоте перекрестия. pitch_down_rad - наклон камеры (>0 вниз) минус
 * уровень; legacy_gain - старый множитель для отката. Возвращает 0..255. */
float dc_aimoff_blend(float pitch_down_rad, float legacy_gain) {
    ao_cfg();
    uint8_t *ram = memory_get_ram_ptr();
    float bv;
    if (!s_ao_remap || !ram || !ao_extremes(ram)) { bv = 128.f + pitch_down_rad * legacy_gain; }
    else {
        const int wi = ao_widx(ram);
        const float gw = (pitch_down_rad > 0.f) ? s_ao_w_gain_dn[wi] : s_ao_w_gain[wi];   /* 30.09: вниз — своё усиление */
        float target = -pitch_down_rad * 180.f / 3.14159265f * s_ao_gain * gw;   /* высота перекрестия, вверх +, × gain оружия */
        float w;
        if (s_ao_w_range[wi]) {
            /* SCALE: доля хода камеры до её предела = доля хода до крайней стойки */
            float up, dn; ao_cam_limits(&up, &dn);
            float g = gw;
            if (pitch_down_rad <= 0.f) { w = -pitch_down_rad / up * g; if (w > 1.f) w = 1.f; bv = 128.f - 128.f * w; }
            else { w = pitch_down_rad / dn * g; if (w > 1.f) w = 1.f; bv = 128.f + 128.f * w; }
        }
        else if (target >= s_ao_ext.e_level) { w = (target - s_ao_ext.e_level) / (s_ao_ext.e_up - s_ao_ext.e_level); if (w > 1.f) w = 1.f; bv = 128.f - 128.f * w; }
        else { w = (s_ao_ext.e_level - target) / (s_ao_ext.e_level - s_ao_ext.e_down); if (w > 1.f) w = 1.f; bv = 128.f + 128.f * w; }
    }
    if (bv < 0.f) bv = 0.f; if (bv > 255.f) bv = 255.f;
    return bv;
}
/* (2) доворот на сборке скелета */
typedef struct { int active; int saved[5][3]; int bones[5]; int n; float cur, target, elev, theta; uint32_t frame; long applied, seen; int reason; uint32_t last_actor; int two, phase, had_stance; float e_start, prog; int prev_phase, xfade, prev_valid; int prev_out[45]; int saved_all[45]; int saved_all_valid; int morph[45]; int morph_valid; int slew_hold; float side_cur; int last_k; } AoState;
static AoState s_ao, s_ao_snap;                                  /* снимок состояния на первом вызове кадра хоста (см. pt_anim_aimoff_enter) */
static uint32_t s_ao_key_frame = 0xFFFFFFFFu, s_ao_ring_n_snap = 0; static int s_ao_calls_in_frame = 0;
static float s_ao_target_deg = 0.f; static int s_ao_want = 0;
static int s_ao_byte = -1; static uint32_t s_ao_byte_frame = 0;   /* байт высоты прицела от слоя прицела (−1 = не навязывать) */
static long s_ao_byte_calls = 0;
void dc_aimoff_set_byte(int b) { extern uint64_t s_frame_count; s_ao_byte = b; s_ao_byte_frame = (uint32_t)s_frame_count; s_ao_byte_calls++; }
#define AO_RING 512
static struct { uint32_t frame; int phase, two, sub; float elev, theta, eref; int bnow, bours, bram, age; int xf; float mstep; int mbone; int root[6]; int calls; } s_ao_ring[AO_RING]; static uint32_t s_ao_ring_n = 0;
int dc_aimoff_ring(int idx_from_newest, uint32_t *frame, int *phase, int *two, int *sub, float *elev, float *theta) {
    if ((uint32_t)idx_from_newest >= s_ao_ring_n || idx_from_newest >= AO_RING) return 0;
    uint32_t i = (s_ao_ring_n - 1 - (uint32_t)idx_from_newest) % AO_RING;
    *frame = s_ao_ring[i].frame; *phase = s_ao_ring[i].phase; *two = s_ao_ring[i].two; *sub = s_ao_ring[i].sub; *elev = s_ao_ring[i].elev; *theta = s_ao_ring[i].theta; return 1;
}
int dc_aimoff_ring_root(int idx_from_newest, int *root6) {
    if ((uint32_t)idx_from_newest >= s_ao_ring_n || idx_from_newest >= AO_RING) return 0;
    uint32_t i = (s_ao_ring_n - 1 - (uint32_t)idx_from_newest) % AO_RING; memcpy(root6, s_ao_ring[i].root, 6 * sizeof(int)); return 1;
}
int dc_aimoff_ring_bytes(int idx_from_newest, float *eref, int *bnow, int *bours, int *bram, int *age) {
    if ((uint32_t)idx_from_newest >= s_ao_ring_n || idx_from_newest >= AO_RING) return 0;
    uint32_t i = (s_ao_ring_n - 1 - (uint32_t)idx_from_newest) % AO_RING;
    *eref = s_ao_ring[i].eref; *bnow = s_ao_ring[i].bnow; *bours = (int)lroundf(s_ao_ring[i].mstep * 10.f); *bram = s_ao_ring[i].mbone; *age = s_ao_ring[i].xf * 1000 + s_ao_ring[i].age; return s_ao_ring[i].calls > 0 ? s_ao_ring[i].calls : 1;   /* bours = шаг*10, bram = кость шага, age = xf*1000 + возраст */
}
void dc_aimoff_set_target(float pitch_down_rad, int want) {     /* из слоя прицела каждый кадр хоста */
    ao_cfg();
    s_ao_target_deg = -pitch_down_rad * 180.f / 3.14159265f * s_ao_gain; s_ao_want = want;
}
#define AO_XFADE 6
/* 30.09: остаток «цель − ось» (доворот рук вокруг линии плеч): по умолчанию упор ±s_ao_max (0 — выкл, 06.09); у оружия с запасом
 * вниз (s_ao_w_over_dn) перекрестие ниже нижней стойки доводит руки ещё на столько градусов (цель — с усилением вниз) */
static float ao_resid(const uint8_t *ram, float ref) {
    const int w = ao_widx(ram);
    float th = s_ao_target_deg - ref, lo = -s_ao_max, hi = s_ao_max;
    const float od = s_ao_w_over_dn[w];
    if (od > 0.f && s_ao_target_deg < 0.f) {
        const float t = s_ao_target_deg * s_ao_w_gain_dn[w];
        if (t < s_ao_ext.e_down) { th = t - ref; if (-od < lo) lo = -od; }
    }
    if (th > hi) th = hi; if (th < lo) th = lo;
    return th;
}
static float ao_resid_lo(const uint8_t *ram) {            /* нижний упор общего ограничения для фаз 2..4 */
    const float od = s_ao_w_over_dn[ao_widx(ram)];
    return (od > s_ao_max && s_ao_target_deg < 0.f) ? -od : -s_ao_max;
}
/* (07.09, баг игрока: быстрые нажатия прицела сдвигали Регину на ~170 ед. за нажатие — tools/aim_tap_test.py:
 * с доводкой −405/−543 за 5 нажатий, без неё 0) корень (0), таз (8) и ноги (9..14) НЕ ТРОГАЕМ: их углы игра
 * использует для движения; наши записи туда во время вскидывания/опускания давали дрейф. Всё наше — только
 * верх тела: руки 1..6 и голова 7. */
#define AO_UPPER_ONLY 1
static int ao_bone_ours(int b) { return b >= 1 && b <= 7; }
static float s_ao_slew = 0.f;    /* макс. шаг угла за тик на вскидывании/стыке, град (DC_AIMOFF_SLEW; 0 = выкл, по умолчанию выкл) */
/* ОГРАНИЧИТЕЛЬ СКОРОСТИ выхода (игрок 06.09, кадры 52→53: «переключение в один кадр»). У авторских
 * анимаций вскидывания последний кадр делает шаг локтя 38–39° за тик (P20 M01 к.8, M08 к.6 — данные
 * диска), с близкой камерой на большом угле это читается как переключение. Здесь любой угол любой
 * кости не может уйти от прошлого выхода больше чем на s_ao_slew за тик; поза догоняет за 2–3 тика. */
static void ao_slew(uint8_t *ram) {
    if (!s_ao.prev_valid || s_ao_slew <= 0.f) return;
    int lim = (int)lroundf(s_ao_slew * 4096.f / 360.f);
    for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++) {
        if (!ao_bone_ours(b)) continue;
        uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c);
        int v = *pp & 0xFFF, pv = s_ao.prev_out[b*3+c];
        int d = ((v - pv + 2048) & 0xFFF) - 2048;
        if (d > lim) d = lim; if (d < -lim) d = -lim;
        *pp = (uint16_t)((*pp & ~0xFFF) | ((pv + d) & 0xFFF));
    }
}
static float s_ao_mstep = 0.f;   /* макс. шаг угла (град) между выходами двух тиков */
static void ao_note_out(uint8_t *ram) {          /* запомнить, что увидит сборка скелета в этот тик */
    int mx = 0, mb = -1;
    for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++) {
        int v = *(uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c) & 0xFFF;
        if (s_ao.prev_valid) { int d = ((v - s_ao.prev_out[b*3+c] + 2048) & 0xFFF) - 2048; if (d < 0) d = -d; if (d > mx) { mx = d; mb = b; } }
        s_ao.prev_out[b*3+c] = v;
    }
    s_ao_mstep = s_ao.prev_valid ? mx * 360.f / 4096.f : 0.f;
    s_ao.prev_valid = 1;
    { uint32_t i = (s_ao_ring_n + AO_RING - 1) % AO_RING; s_ao_ring[i].mstep = s_ao_mstep; s_ao_ring[i].mbone = mb; }   /* в запись этого тика */
}
static void ao_enter(CPUState *cpu, int gate_actor);
/* ДВА ХУКА (06.09 вечер, тест DC_AIMOFF_FORCE=60: позиции узлов в RAM ушли на 60°, а картинка — нет):
 * рисует игра НЕ по матрицам func_80066260. Порядок тика (wtrace по матрице узла): func_80072C84 —
 * RotMatrix углов ВСЕХ актёров (node+40 -> node+0, локальные) -> func_80073F10 сцепляет -> отрисовка ->
 * и только потом func_80066260 ×4 (логика). Поэтому доворот ставится на вход func_80072C84 (без гейта
 * по a0 — там нет актёра, а узлы Регины по фиксированному адресу) и, для RAM-скелета/логики, на
 * func_80066260. Оба вызова в одном кадре хоста дают одну и ту же позу (снимок состояния). */
/* ОТЛОЖЕННЫЙ ВЗРЫВ ГРАНАТЫ (06.09): игра не считает потолок поверхностью — снаряд летит сквозь него.
 * Когда наш снаряд прошёл точку прицела (pt_renderer.c dc_grenade_tick), здесь, уже ВНУТРИ тика игры
 * (вход func_80072C84 — все актёры, валидный CPUState), вызывается её же func_80046330(obj, 1, 1):
 * запрос эффекта взрыва {11,12,0x8009C6E0} в позиции объекта + звук 23; затем состояние +60 = 3 (мёртв),
 * как делает сам обработчик полёта. Регистры сохраняются/восстанавливаются целиком. */
static struct { int pending; uint32_t obj; int16_t pos[3]; } s_gl_call;
void dc_grenade_defer_explode(uint32_t obj, const int16_t pos[3]) { s_gl_call.obj = obj & 0x1FFFFFu; s_gl_call.pos[0] = pos[0]; s_gl_call.pos[1] = pos[1]; s_gl_call.pos[2] = pos[2]; s_gl_call.pending = 1; }
extern void func_80046330(CPUState *cpu);
static void gl_run_deferred(CPUState *cpu) {
    { extern int g_savestate_loads; static int ld = 0;   /* 18.10: отложенный взрыв прежнего мира после быстрой загрузки - */
      if (ld != g_savestate_loads) { ld = g_savestate_loads; s_gl_call.pending = 0; } }   /* не трогать гранату сейва */
    if (!s_gl_call.pending) return;
    s_gl_call.pending = 0;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    uint32_t o = s_gl_call.obj;
    /* 25.09: и в баллистическом полёте (состояние 2 — без цели игра пускает гранату сразу так); DC_GRENADE_ST2=0 — как было */
    static int st2 = -1;
    if (st2 < 0) { const char *e2 = getenv("DC_GRENADE_ST2"); st2 = (e2 && *e2 == '0') ? 0 : 1; }
    if (ram[o + 39] != 12 || ram[o + 60] > (st2 ? 2 : 1)) { fprintf(stderr, "grenade: deferred explode skipped (cls %d st %d)\n", ram[o + 39], ram[o + 60]); return; }
    for (int i = 0; i < 3; i++) { ram[o + 32 + 2*i] = (uint8_t)s_gl_call.pos[i]; ram[o + 33 + 2*i] = (uint8_t)(s_gl_call.pos[i] >> 8); }
    uint32_t save[32]; memcpy(save, cpu->gpr, sizeof save); uint32_t hi = cpu->hi, lo = cpu->lo;
    cpu->gpr[4] = 0x80000000u | o; cpu->gpr[5] = 1; cpu->gpr[6] = 1; cpu->gpr[31] = 0x80072C84u;
    func_80046330(cpu);
    memcpy(cpu->gpr, save, sizeof save); cpu->hi = hi; cpu->lo = lo;
    ram[o + 60] = 3;
    { static long n = 0; if (++n <= 40) fprintf(stderr, "grenade: deferred explode at %d,%d,%d done\n", s_gl_call.pos[0], s_gl_call.pos[1], s_gl_call.pos[2]); }
}
/* (07.09) последняя распаковка кадра оружейного блока: индекс моушена (по таблице набора) и кадр */
static int ao_last_motion(int *m_out, int *k_out) {
    uint32_t src = 0;
    for (int q = 1; q <= 8; q++) { AnimRingEnt *e = &s_aring[(s_aring_head + ANIM_RING - q) % ANIM_RING];
        uint32_t sp2 = e->src & 0x1FFFFFu; if (sp2 >= AP_BLOCK && sp2 < AP_BLOCK + 0x20000) { src = sp2; break; } }
    if (src < AP_BLOCK + 12) return 0;
    uint32_t off = src - AP_BLOCK - 12;
    for (int m = 0; m < s_ao_nmot; m++) if (off >= s_ao_mots[m].data && off < s_ao_mots[m].data + (uint32_t)s_ao_mots[m].nf * 80u) {
        *m_out = m; *k_out = (int)((off - s_ao_mots[m].data) / 80u); return 1; }
    return 0;
}
/* моушен m — выстрел резидентного набора (kind 1 в assets/aim_patch.bin; без патча выстрел не распознаётся) */
static int ao_motion_is_shot(int m) {
    if (s_ap_cur < 0 || s_ap_n <= 0 || s_ap_cur >= s_ap_n || m < 0 || m >= s_ao_nmot) return 0;
    for (int i = 0; i < s_ap[s_ap_cur].nmot; i++) { ApMotion *M = &s_ap[s_ap_cur].mot[i];
        if (M->kind == 1 && s_ao_mots[m].data >= M->off && s_ao_mots[m].data < M->off + (uint32_t)M->nframes * 80u) return 1; }
    return 0;
}
/* 11.10.2026 ГОЛОВА ПОСЛЕ ВЗАИМОДЕЙСТВИЯ (игрок, слот 0: «взаимодействуешь, жмёшь cancel - и Регина при беге мотает головой;
 * с текстами то же»). Контроллер головы (актёр +356, режимы команды 0x3D: 7 взгляд на точку, 9 на актёра, 8 авто-взгляд) ставит
 * части 7 (голова) байт +67 = 1 - «голову ведёт контроллер», и func_80072C84 строит её матрицу другим порядком поворотов
 * (func_8008F984 вместо func_8008F6F4). Взгляд при взаимодействии ставит 1, авто-взгляд (режим 8) после текста так и
 * оставляет, хотя углы головы пишет уже анимация бега (у контроллера крен +44 всегда 0): наклон и поворот бега в чужом порядке
 * дают лишний крен и поворот в такт шагам (замер, слот 45: крен головы 5.2° против 1.1°, поворот 4.7° против 2.6°). Здесь, на
 * входе func_80072C84: режим 8, +67 = 1, крен не 0 (углы - анимации) -> +67 = 0, голову строит обычный порядок; когда
 * контроллер правда ведёт голову (крен 0) - не трогаем. В «оригинальном» виде игры - как у игры. DC_HEAD_FREE=0 - как было. */
static void head_free_tick(uint8_t *ram) {
    static int en = -1; static long n = 0;
    if (en < 0) { const char *e = getenv("DC_HEAD_FREE"); en = (e && *e == '0') ? 0 : 1; }
    if (!en || !ram) return;
    extern int dc_orig_pure(void);
    if (dc_orig_pure()) return;
    const uint32_t P = 0xB928Cu, N7 = AP_NODES + AP_NODE_STRIDE * 7u;
    if (ram[P + 356] != 8 || ram[N7 + 67] != 1) return;
    if ((*(uint16_t *)(ram + N7 + AP_NODE_ANG + 4) & 0xFFF) == 0) return;
    ram[N7 + 67] = 0;
    if (n < 20) { n++; fprintf(stderr, "headfree: Regina's head stayed on the head controller (auto look) while the animation drives it - "
                                       "built in the animation's order again (DC_HEAD_FREE=0 off)%c", 10); }
}
static void kick_feet_draw(uint8_t *ram);   /* 14.12: шаг из удара (DC_KICK_FEET) - в конце файла */
void pt_anim_aimoff_draw_enter(CPUState *cpu) { gl_run_deferred(cpu); head_free_tick(memory_get_ram_ptr()); ao_enter(cpu, 0);
                                                ft_draw_enter(memory_get_ram_ptr());   /* 11.12: стопы на полу в кат-сценах */
                                                kick_feet_draw(memory_get_ram_ptr()); }
void pt_anim_aimoff_enter(CPUState *cpu) { ao_enter(cpu, 1); }
/* 12.10.2026 поздно, РЕЖИМ 3 заново (игрок: «то же самое, что в режиме 0; только когда жмёшь направление и она
 * поворачивается, уже в повороте принимает позу приготовления к стрельбе - верх тела как на ходу. Сейчас слайдится назад при
 * смене направления, рывки, позы переключаются в один кадр»). Прежняя вставка выходила из ao_enter до снимка углов: выход
 * возвращал в скелет давний снимок всех 15 костей (ноги и корень) - игра двигала её до 400 ед. за такт (на одном вводе: режим 3
 * - скольжения 4.4 и 12.5 м, режим 0 - ни одного), позы скакали. Теперь отдельный проход ПОСЛЕ доводки прицела:
 *  - цель - руки и голова (кости 1..7; корень, таз и ноги - никогда) ПОХОДКИ С ОРУЖИЕМ самой игры для этого оружия: её моушен
 *    в наборе оружия узнаётся по кольцу распаковок, пока она идёт в прицеле (3 такта подряд один моушен), до того - «на 4
 *    раньше стоек» (у пистолета M11 при стойках M15-17); поза - среднее по циклу (размах рук в цикле до 9 град);
 *  - выход костей 1..7 ведёт пружина с критическим затуханием (разгон и торможение плавные, DC_AIM3_OMEGA 24 - 90 % за 0.16 с)
 *    к цели: направление нажато и она стоит или доворачивается - поза походки; уже идёт и игра в походке - сама походка игры;
 *    отпущено - то, что дали игра и доводка прицела; выстрел - та же пружина, втрое быстрее. Сошлось с игрой - отпускаем. */
static struct { int on; float x[21], v[21]; uint32_t frame; uint32_t key; int walk_m, learned, seen_m, seen_n, pose_m; float pose[21];
                int sh_on, sh_ref_ok; int sh_ref[21]; float sh_d[21]; } s_m3 = { 0 };   /* sh_*: ход выстрела мимо пружины (13.10) */
int dc_aim_walk_mode(void);                              /* main.cpp: режим ходьбы в прицеле (F7) */
int dc_aim_walk_raw(void);                               /* main.cpp: номер режима с F7 (6 - свой, в прицеле как 3) */
float dc_strafe_live_f(const char *key, float def);      /* ниже: живые настройки dc_strafe_live.cfg */
static int m3_wrap(int d) { return ((d + 2048) & 4095) - 2048; }
static int m3_pose(uint8_t *ram) {                       /* поза рук походки текущего набора; 0 - нет */
    if (!ao_extremes(ram)) return 0;
    if (s_m3.key != s_ao_ext.key) { s_m3.key = s_ao_ext.key; s_m3.learned = 0; s_m3.walk_m = -1; s_m3.pose_m = -1; s_m3.seen_n = 0; }
    int m = s_m3.learned ? s_m3.walk_m : s_ao_ext.mot[0] - 4;
    if (m < 0 || m >= s_ao_nmot || s_ao_mots[m].nf < 16 || s_ao_mots[m].nf > 64) return 0;
    if (s_m3.pose_m != m) {
        float cs[21], sn[21]; memset(cs, 0, sizeof cs); memset(sn, 0, sizeof sn);
        for (int k = 0; k < s_ao_mots[m].nf; k++) { int ang[45]; ao_unpack45(ram + AP_BLOCK + s_ao_mots[m].data + (uint32_t)k * 80u, ang);
            for (int i = 0; i < 21; i++) { const float a = (float)ang[3 + i] * AO_ANG; cs[i] += cosf(a); sn[i] += sinf(a); } }
        for (int i = 0; i < 21; i++) { float q = atan2f(sn[i], cs[i]) / AO_ANG; if (q < 0.f) q += 4096.f; s_m3.pose[i] = q; }
        s_m3.pose_m = m;
        fprintf(stderr, "aimwalk: mode 3 - walk stance of the arms = motion M%02d of the weapon set (%s, %d frames)%c", m,
                s_m3.learned ? "seen while she walked" : "4 before the stances", s_ao_mots[m].nf, 10);
    }
    return 1;
}
static void m3_fold(void) {                              /* ход выстрела - в состояние пружины: выход не прыгает */
    if (s_m3.sh_on && s_m3.on) for (int i = 0; i < 21; i++) s_m3.x[i] += s_m3.sh_d[i];
    s_m3.sh_on = 0; memset(s_m3.sh_d, 0, sizeof s_m3.sh_d);
}
static void ao_m3_post(void) {
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    extern int dc_orig_pure(void); extern int dc_aim_walk_pose_now(void); extern uint64_t s_frame_count;
    extern int g_dc_fire_btn;
    if (dc_orig_pure()) { s_m3.on = 0; s_m3.sh_on = 0; s_m3.sh_ref_ok = 0; return; }
    const uint32_t fr = (uint32_t)s_frame_count;
    const int act = ram[0xB92C9], sub = ram[0xB92CA];
    int live[21];
    for (int i = 0; i < 21; i++) live[i] = *(uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)(1 + i / 3) + AP_NODE_ANG + 2u * (uint32_t)(i % 3)) & 0xFFF;
    /* 13.10.2026 день, МУСОРНЫЙ КАДР ВЫСТРЕЛА (игрок: «прицеливаешься, жмёшь направление, хоть назад, и стреляешь - Регина в этот
     * момент немного повёрнута вправо, видно по руке и пистолету»). Замер нарисованной позы против позы игры (DC_DRAWPOSE_LOG и
     * node_ring): во 2-м такте выстрела анимация игры разом поворачивает корпус (узел 0, пружина его не ведёт) вправо на 26° и назад
     * на 12° и в том же такте доворачивает обратно руку (Rz +27°) и голову (-27°) - ствол и взгляд стоят на цели; в 3-м сгибает
     * локоть на 57°. Руки и голову после походки ведёт эта пружина, а цель она берёт раз за кадр, в первом вызове - ДО распаковки
     * нового такта: доворот руки и головы опаздывал на кадр-два - рука с пистолетом и голова уходили вправо вместе с корпусом, на
     * следующем такте рука вытянута (локоть ещё не согнут). В режиме 0 позы походки нет - пружина не включается, рука сразу как у
     * игры. Теперь ход анимации выстрела (подсостояние 2, многокадровый моушен набора оружия) от позы её кадра 0 идёт мимо пружины,
     * в каждом вызове: выход = пружина + ход, пружина ведёт к позе без хода (к спокойному прицелу). Кончился выстрел или начался
     * новый - ход переходит в состояние пружины, выход не прыгает. Отдача - как у игры. */
    { int mm = -1, kk = 0;
      const int sh = act == 6 && sub == 2 && ao_last_motion(&mm, &kk) && mm >= 0 && mm < s_ao_nmot && s_ao_mots[mm].nf > 2;
      if (sh && kk == 0) { m3_fold(); memcpy(s_m3.sh_ref, live, sizeof s_m3.sh_ref); s_m3.sh_ref_ok = 1; }   /* кадр 0 - поза отсчёта */
      else if (sh && s_m3.sh_ref_ok) { s_m3.sh_on = 1; for (int i = 0; i < 21; i++) s_m3.sh_d[i] = (float)m3_wrap(live[i] - s_m3.sh_ref[i]); }
      else if (!sh) { m3_fold(); s_m3.sh_ref_ok = 0; } }
    if (fr != s_m3.frame) {                              /* раз за кадр: цель и шаг пружины */
        const uint32_t df = s_m3.frame ? fr - s_m3.frame : 1u; s_m3.frame = fr;
        int mm = -1, kk = 0; const int got = ao_last_motion(&mm, &kk); const int shot = got && ao_motion_is_shot(mm);
        int have = 0;
        if (act == 6) {
            have = m3_pose(ram);
            if (sub == 5 && got && !shot && mm >= 0 && mm < s_ao_nmot && s_ao_mots[mm].nf >= 16 && s_ao_mots[mm].nf <= 64) {
                if (mm == s_m3.seen_m) s_m3.seen_n++; else { s_m3.seen_m = mm; s_m3.seen_n = 1; }
                if (s_m3.seen_n >= 3 && (!s_m3.learned || s_m3.walk_m != mm)) { s_m3.learned = 1; s_m3.walk_m = mm; have = m3_pose(ram); }
            }
        }
        const int want = have && dc_aim_walk_pose_now() && act == 6 && (sub == 1 || sub == 5 || sub == 6 || sub == 7) && !shot;
        { static int lg = -1; if (lg < 0) { const char *e = getenv("DC_AIMWALK_LOG"); lg = (e && *e == '1') ? 1 : 0; }
          if (lg && act == 6) fprintf(stderr, "m3: f=%u sub=%d want=%d have=%d posenow=%d shot=%d last=M%02d k%d on=%d%c", fr, sub, want, have,
                                      dc_aim_walk_pose_now(), shot, mm, kk, s_m3.on, 10); }
        float T[21];
        int gait_in = 0;
        if (want && (sub == 5 || sub == 6)) {            /* походка игры уже целиком в позе - её и держим (свой размах рук) */
            gait_in = 1;
            for (int i = 0; i < 21; i++) { int d = m3_wrap(live[i] - (int)lroundf(s_m3.pose[i])); if (d < 0) d = -d; if (d > 285) { gait_in = 0; break; } }
        }
        for (int i = 0; i < 21; i++) {
            if (want && !gait_in) { float d = s_m3.pose[i] - (float)live[i]; while (d > 2048.f) d -= 4096.f; while (d < -2048.f) d += 4096.f;
                                    T[i] = (float)live[i] + d; }
            else T[i] = (float)live[i];
            if (s_m3.sh_on) T[i] -= s_m3.sh_d[i];            /* пружине - поза без хода выстрела */
        }
        if (!s_m3.on && want && !gait_in) {
            s_m3.on = 1; for (int i = 0; i < 21; i++) { s_m3.x[i] = (float)live[i]; s_m3.v[i] = 0.f; }
            { static long n = 0; if (++n <= 12 || (n % 200) == 0) fprintf(stderr, "aimwalk: mode 3 - arms to the walk stance while she turns (sub %d)%c", sub, 10); }
        }
        if (s_m3.on) {
            static float om = -1.f; if (om < 0.f) { const char *e = getenv("DC_AIM3_OMEGA"); om = e ? (float)atof(e) : 24.f; if (om < 4.f) om = 4.f; }
            /* 13.10 (игрок: «жмёшь идти вбок и стрельбу - на кадр пистолет куда-то в сторону, потом переход»): выстрел (кнопка, подсостояние
             * 2) - к позе игры втрое быстрее: к выстрелу руки уже в прицеле, а не в позе походки стволом вверх */
            const float w = (shot || g_dc_fire_btn || sub == 2) ? om * 3.f : om;
            const float dt = (float)(df > 4u ? 4u : df) / 60.f, ex = expf(-w * dt);
            int settled = !want;
            for (int i = 0; i < 21; i++) {
                float e = s_m3.x[i] - T[i]; while (e > 2048.f) e -= 4096.f; while (e < -2048.f) e += 4096.f;
                const float v = s_m3.v[i], c = v + w * e;
                const float en = (e + c * dt) * ex, vn = (v - w * c * dt) * ex;
                s_m3.x[i] = T[i] + en; s_m3.v[i] = vn;
                if (fabsf(en) > 6.f || fabsf(vn) > 30.f) settled = 0;
            }
            if (settled) s_m3.on = 0;
        }
        { static int lg2 = -1; if (lg2 < 0) { const char *e = getenv("DC_M3ARM_LOG"); lg2 = (e && *e == '1') ? 1 : 0; }   /* 13.10: поза рук по кадрам (разбор выстрела на ходу) */
          if (lg2 && act == 6) { fprintf(stderr, "m3arm: f=%u sub=%d want=%d gait=%d shot=%d on=%d live", fr, sub, want, gait_in, shot, s_m3.on);
                                 for (int i = 0; i < 21; i++) fprintf(stderr, " %d", live[i]);
                                 fprintf(stderr, " T"); for (int i = 0; i < 21; i++) fprintf(stderr, " %.0f", T[i]);
                                 fprintf(stderr, " x"); for (int i = 0; i < 21; i++) fprintf(stderr, " %.0f", s_m3.on ? s_m3.x[i] : (float)live[i]);
                                 fprintf(stderr, "%c", 10); } }
    }
    if (!s_m3.on) return;
    for (int i = 0; i < 21; i++) {
        uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)(1 + i / 3) + AP_NODE_ANG + 2u * (uint32_t)(i % 3));
        const int q = (int)lroundf(s_m3.x[i] + (s_m3.sh_on ? s_m3.sh_d[i] : 0.f)) & 0xFFF;   /* + ход выстрела как есть */
        *pp = (uint16_t)((*pp & ~0xFFF) | q);
    }
    s_ao.active = 1;                                     /* выход вернёт снимок входа (s_ao.saved_all) */
}
static void ao_drawpose_log(uint8_t *ram) {                     /* 13.10: DC_DRAWPOSE_LOG=1 - углы узлов 0-8, по которым рисуется кадр */
    static int lg = -1; if (lg < 0) { const char *e = getenv("DC_DRAWPOSE_LOG"); lg = (e && *e == '1') ? 1 : 0; }
    if (!lg || ram[0xB92C9] != 6) return;
    extern uint64_t s_frame_count; int mm = -1, kk = -1; ao_last_motion(&mm, &kk);
    fprintf(stderr, "drawpose: f=%u sub=%d m=%d k=%d m3=%d sh=%d a", (uint32_t)s_frame_count, ram[0xB92CA], mm, kk, s_m3.on, s_m3.sh_on);
    for (int i = 0; i < 27; i++) fprintf(stderr, " %d", *(uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)(i / 3) + AP_NODE_ANG + 2u * (uint32_t)(i % 3)) & 0xFFF);
    fprintf(stderr, "%c", 10);
}
/* ===== 12.11.2026 вечер (C2): СМЕНА ОРУЖИЯ БЫСТРЫМ СЛОТОМ - ПОЗА НЕ ОДНИМ КАДРОМ =========================================
 * Игрок (слот 1): «...ее саму модельку Mesh не одним кадром переводить в дефолтное идол состояние, а все-таки плавнее и с той
 * анимации, в которой она была, перевести в дефолтное состояние, какой-то интерполяцией все-таки». Быстрый слот
 * (dc_quickslots.c qs_equip) после загрузки оружия ставит стойку новым оружием (func_800539DC), и кости в один такт прыгали из
 * прежней позы (стойка, прицел) в новую. Здесь - после всех наших проходов: каждый вызов запоминает выданные углы 15 костей;
 * конец смены (dc_qslot_pose_switch) - последняя поза до загрузки замораживается, и DC_QS_POSE_BLEND тактов (10) выход =
 * прежняя + (живая - прежняя) * s(t), кратчайшей дугой; s - плавный шаг (без рывка на входе и на выходе), t - развёртки от
 * конца смены / (2 * N): вес один на весь такт, между тактами - сглаживание растра. Логика игры наших углов не видит (выход
 * вернёт снимок входа). На ходу смена сначала ждёт её остановки (dc_quickslots.c, DC_QS_STOP_FIRST). DC_QS_POSE_BLEND=0 - как было. */
int dc_qslot_pose_switch(uint64_t *f0, uint64_t *f1);   /* dc_quickslots.c */
static struct { int last[45]; int last_ok; uint64_t last_f; int seen_n; int on; int src[45]; uint64_t f1;
                int nlog, nt;
                /* отрисовка (qsb_draw_enter): доворот модели к перекрестию (стрейф) и смещение корня, как нарисованы до смены */
                int turn_now, turn_last, droot_ok, src_turn, src_root_ok, rapplied; uint64_t draw_f;
                int16_t droot_last[3], src_droot[3], rsaved[3], rwrote[3]; } s_qsb = { .seen_n = -2 };
static int qsb_ang(const uint8_t *ram, int i) {
    return *(const uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)(i / 3) + AP_NODE_ANG + 2u * (uint32_t)(i % 3)) & 0xFFF;
}
static int lad_fit_down_ended(const uint8_t *ram);       /* 23.12 (DC_LADDER_FIT), below */
static void ao_qs_blend_post(void) {
    static int nt = -1;
    if (nt < 0) { const char *e = getenv("DC_QS_POSE_BLEND"); nt = e ? atoi(e) : 10; if (nt < 0) nt = 0; if (nt > 30) nt = 30;
                  fprintf(stderr, nt ? "qsblend: after a quick-slot weapon switch her pose moves from the last one before the load to the new "
                                       "stance over %d game ticks (DC_QS_POSE_BLEND=0 - in one frame, as before)%c"
                                     : "qsblend: off - a quick-slot weapon switch changes her pose in one frame (DC_QS_POSE_BLEND=0; %d)%c", nt, 10); }
    if (!nt) return;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    extern uint64_t s_frame_count; const uint64_t fr = s_frame_count;
    uint64_t f0 = 0, f1 = 0;
    const int n = dc_qslot_pose_switch(&f0, &f1);
    if (n < 0) return;                                   /* идёт загрузка: в last остаётся поза до неё */
    if (s_qsb.seen_n == -2) s_qsb.seen_n = n;            /* первый вызов: прежние смены не в счёт */
    if (n != s_qsb.seen_n) {
        s_qsb.seen_n = n;
        const int16_t *rp = (const int16_t *)(ram + AP_NODES + 68u);
        int big = 0;
        for (int i = 0; i < 45; i++) { int d = ((qsb_ang(ram, i) - s_qsb.last[i] + 2048) & 0xFFF) - 2048; if (d < 0) d = -d; if (d > big) big = d; }
        if (s_qsb.last_ok && s_qsb.last_f + 8 >= f0) {
            memcpy(s_qsb.src, s_qsb.last, sizeof s_qsb.src); s_qsb.on = 1; s_qsb.f1 = f1; s_qsb.nt = nt;
            const int dr = s_qsb.droot_ok && s_qsb.draw_f + 8 >= f0;   /* отрисовка до загрузки (доворот, корень) */
            s_qsb.src_turn = dr ? s_qsb.turn_last : 0;
            s_qsb.src_root_ok = dr;
            memcpy(s_qsb.src_droot, s_qsb.droot_last, sizeof s_qsb.src_droot);
            if (s_qsb.nlog++ < 40)
                fprintf(stderr, "qsblend: weapon switch done f=%llu - her pose goes from the last one before the load (f=%llu; the biggest bone "
                                "turn now %.0f deg, drawn root offset %d %d %d -> %d %d %d, the model turned to the crosshair by %.0f deg) to "
                                "the new stance over %d ticks%c",
                        (unsigned long long)f1, (unsigned long long)s_qsb.last_f, big * 360.0 / 4096.0, s_qsb.src_droot[0],
                        s_qsb.src_droot[1], s_qsb.src_droot[2], rp[0], rp[1], rp[2], s_qsb.src_turn * 360.0 / 4096.0, nt, 10);
        } else if (s_qsb.nlog++ < 40)
            fprintf(stderr, "qsblend: weapon switch done f=%llu - no pose right before the load (last f=%llu, load from f=%llu), no blend%c",
                    (unsigned long long)f1, (unsigned long long)s_qsb.last_f, (unsigned long long)f0, 10);
    }
    if (lad_fit_down_ended(ram) && s_qsb.last_ok && s_qsb.last_f + 8 >= fr) {   /* 23.12: down the ladder - for one tick the script puts on a stance with the left
                                                                                * hand 220 away; from the last pose of the way down to the stance over nt ticks */
        memcpy(s_qsb.src, s_qsb.last, sizeof s_qsb.src); s_qsb.on = 1; s_qsb.f1 = fr; s_qsb.nt = nt; s_qsb.src_turn = 0;
        s_qsb.src_root_ok = s_qsb.droot_ok && s_qsb.draw_f + 8 >= fr; memcpy(s_qsb.src_droot, s_qsb.droot_last, sizeof s_qsb.src_droot);
    }
    if (s_qsb.on) {
        const float t = (float)(fr - s_qsb.f1) / (2.f * (float)nt);
        if (fr < s_qsb.f1 || t >= 1.f) s_qsb.on = 0;
        else {
            const float s = t * t * (3.f - 2.f * t);
            for (int i = 0; i < 45; i++) {
                uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)(i / 3) + AP_NODE_ANG + 2u * (uint32_t)(i % 3));
                const int d = (((*pp & 0xFFF) - s_qsb.src[i] + 2048) & 0xFFF) - 2048;
                *pp = (uint16_t)((*pp & ~0xFFF) | ((s_qsb.src[i] + (int)lroundf((float)d * s)) & 0xFFF));
            }
            s_ao.saved_all_valid = 1; s_ao.active = 1;   /* выход вернёт снимок входа (s_ao.saved_all - углы игры) */
        }
    }
    for (int i = 0; i < 45; i++) s_qsb.last[i] = qsb_ang(ram, i);
    s_qsb.last_ok = 1; s_qsb.last_f = fr;
}
/* ===== 14.11.2026 (сборка Dev_Kick): УДАР НОГОЙ - ПОЗА РЕГИНЫ ================================================================
 * Игрок: «крит удара после того, как ты критически оглушил противника»; движение - из сцены у вертолёта, где она бьёт ногой
 * Кирка (dc_kick.c читает его кадры с диска игрока). Игра этого движения в мире не играет: для неё Регина стоит (пад отпущен
 * замком), а поза удара ложится здесь, последним проходом, поверх всех костей - вес входа и выхода и кадр по тактам удара даёт
 * dc_kick_pose; углы - кратчайшей дугой от живой позы. Логика игры наших углов не видит (выход вернёт снимок входа). Корень
 * скелета - на отрисовке (kick_draw_enter ниже). DC_KICK=0 - удара нет. */
float dc_kick_pose(int *ang, int *root);   /* dc_kick.c */
static struct { int rapplied; int16_t rsaved[3], rwrote[3]; } s_kk;
static int s_kk_live[45], s_kk_live_ok;   /* 14.12: её поза под ударом (до смеси) - шагу из удара */
/* 14.12.2026 (игрок: «Регина из окончания своей анимации интерполейтится в дефолтную стойку... делает это криво, у неё ноги
 * едут»): поворот каждой кости между позой удара и живой позой - кватернионом по кратчайшей дуге (slerp), а не тремя углами
 * Эйлера по отдельности. Замер (удар в пустоту из стойки, места узлов): лодыжки в конце удара и в стойке рядом (до 70 ед.), а
 * за 15 тактов выхода обе уходили вбок на ~300 ед. и возвращались - смесь по углам шла через чужие повороты (одна и та же
 * поза записывается разными тройками углов). Кадры самого удара (вес 1) - как были. DC_KICK_SLERP=0 - по углам, как было. */
static void sl_m2q(const float *m, float *q);           /* ниже (ноги стрейфа) */
static void sl_q2m(const float *q, float *m);
static int kk_slerp_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_KICK_SLERP"); v = (e && *e == '0') ? 0 : 1;
                 fprintf(stderr, "kick: the blend of the kick pose with her own (entry, exit) - each bone by the shortest arc (slerp): %s "
                                 "(DC_KICK_SLERP)%c", v ? "on" : "off - by the three angles, as before", 10); }
    return v;
}
static void kk_blend_node(const int *live, const int *kick, float w, int *out) {
    float ml[9], mk[9], ql[4], qk[4], q[4], m[9];
    ao_euler(live[0], live[1], live[2], ml); ao_euler(kick[0], kick[1], kick[2], mk);
    sl_m2q(ml, ql); sl_m2q(mk, qk);
    float dt = ql[0] * qk[0] + ql[1] * qk[1] + ql[2] * qk[2] + ql[3] * qk[3];
    if (dt < 0.f) { for (int i = 0; i < 4; i++) qk[i] = -qk[i]; dt = -dt; }
    float wa = 1.f - w, wb = w;
    if (dt < 0.9995f) { const float th = acosf(dt), s = sinf(th); wa = sinf((1.f - w) * th) / s; wb = sinf(w * th) / s; }
    float n = 0.f;
    for (int i = 0; i < 4; i++) { q[i] = wa * ql[i] + wb * qk[i]; n += q[i] * q[i]; }
    n = sqrtf(n);
    if (n < 1e-6f) { for (int c = 0; c < 3; c++) out[c] = kick[c]; return; }
    for (int i = 0; i < 4; i++) q[i] /= n;
    sl_q2m(q, m); ao_decompose(m, out);
}
static void ao_kick_post(void) {
    int ang[45], root[3];
    const float w = dc_kick_pose(ang, root);
    if (w <= 0.f) return;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    for (int i = 0; i < 45; i++)                         /* 14.12: её поза под ударом - шагу из удара (kick_feet_draw) */
        s_kk_live[i] = *(uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)(i / 3) + AP_NODE_ANG + 2u * (uint32_t)(i % 3)) & 0xFFF;
    s_kk_live_ok = 1;
    if (kk_slerp_on() && w < 0.9999f) {
        for (int b = 0; b < 15; b++) {
            uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)b + AP_NODE_ANG);
            const int live[3] = { pp[0] & 0xFFF, pp[1] & 0xFFF, pp[2] & 0xFFF };
            int o[3];
            kk_blend_node(live, ang + 3 * b, w, o);
            for (int c = 0; c < 3; c++) pp[c] = (uint16_t)((pp[c] & ~0xFFF) | (o[c] & 0xFFF));
        }
    } else
    for (int i = 0; i < 45; i++) {
        uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)(i / 3) + AP_NODE_ANG + 2u * (uint32_t)(i % 3));
        const int live = *pp & 0xFFF;
        const int d = ((ang[i] - live + 2048) & 0xFFF) - 2048;
        *pp = (uint16_t)((*pp & ~0xFFF) | ((live + (int)lroundf((float)d * w)) & 0xFFF));
    }
    s_ao.saved_all_valid = 1; s_ao.active = 1;           /* выход вернёт снимок входа (s_ao.saved_all - углы игры) */
}
static void ao_enter_main(CPUState *cpu, int gate_actor);
static void ao_enter(CPUState *cpu, int gate_actor) {
    if (gate_actor && (cpu->gpr[4] & 0x1FFFFFu) != 0xB928Cu) return;
    ao_enter_main(cpu, gate_actor);
    ao_m3_post();
    ao_qs_blend_post();                                  /* 12.11 вечер (C2): смена оружия быстрым слотом - поза плавно */
    ao_kick_post();                                      /* 14.11 (Dev_Kick): поза удара ногой - поверх всего */
    if (!gate_actor) { uint8_t *ram = memory_get_ram_ptr(); if (ram) ao_drawpose_log(ram); }
}
static void ao_enter_main(CPUState *cpu, int gate_actor) {
    /* Хук стоит на входе func_80066260 — построение ЛОКАЛЬНЫХ матриц узлов актёра из углов
     * (a0 = актёр; libgte RotMatrix по узлам, запись node+0 с ra 0x800662DC). Раньше стоял на
     * func_80073F10 — а та лишь сцепляет уже готовые матрицы: правки углов там до рендера не
     * доходили вовсе (06.09, скрины с доворотом 33° и без — попиксельно одинаковы). Только Регина. */
    if (gate_actor && (cpu->gpr[4] & 0x1FFFFFu) != 0xB928Cu) return;
    /* ОДИН ТИК — ОДИН ШАГ (06.09, замер кольца: func_80066260 для Регины зовут 4 раза за тик игры,
     * все в одном кадре хоста; первый — до распаковки кадра моушена, остальные — после). Раньше
     * каждый вызов двигал автомат (кроссфейд 6 тиков схлопывался в полтора — «переключение в один
     * кадр» на стыке вскидывания и стойки), а шаг позы между вызовами был нулевым. Теперь: первый
     * вызов кадра снимает состояние, каждый следующий восстанавливает его и считает заново от живых
     * углов — итог тика = последний вызов, автомат двигается один раз. */
    { extern uint64_t s_frame_count; uint32_t fr = (uint32_t)s_frame_count;
      if (fr != s_ao_key_frame) { s_ao_key_frame = fr; s_ao_calls_in_frame = 1; s_ao_snap = s_ao; s_ao_ring_n_snap = s_ao_ring_n; }
      else { s_ao_calls_in_frame++; s_ao = s_ao_snap; s_ao_ring_n = s_ao_ring_n_snap; } }
    ao_cfg(); s_ao.active = 0;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    /* 12.10.2026 поздно (режим 3: «слайдится назад при смене направления, позы в один кадр»): снимок углов ВСЕХ костей на
     * входе - всегда, на каждом вызове. Выход (pt_anim_aimoff_exit) возвращает его, если мы что-то меняли; раньше пути с
     * ранним выходом (режим 3, стойка DC_AIM_READY_POSE) ставили active, а снимок оставался давний - выход каждый такт
     * возвращал в скелет ноги и корень из старого кадра, и игра двигала её до 400 ед. за такт. */
    for (int b0 = 0; b0 < 15; b0++) for (int c0 = 0; c0 < 3; c0++)
        s_ao.saved_all[b0*3+c0] = *(uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b0 + AP_NODE_ANG + 2*c0) & 0xFFF;
    s_ao.saved_all_valid = 1;
    /* (07.09) ходьба с оружием (подсостояния 5 вперёд / 6 назад): миксер стоек игры НЕ работает — анимация
     * походки держит руку на своей высоте (замер: ось −17° при байте 0 «вверх»), и оружие не смотрит на
     * перекрестие. Верх тела на ходу собираем сами (фаза 6 ниже) — и при существе под перекрестием тоже
     * (байт тогда игровой), поэтому гейт «нет цели» здесь не выходит для ходьбы. */
    int walking_now = (ram[0xB92C9] == 6 && (ram[0xB92CA] == 5 || ram[0xB92CA] == 6));
    /* (07.09 ~11:30, игрок: «верни оригинальные анимации при ходьбе в прицеле — Регина не вскидывает пистолет как
     * раньше») подмена верха тела на ходу ВЫКЛЮЧЕНА по умолчанию: на ходу играет походка игры как есть, без наших
     * поправок; DC_AIMOFF_WALK=1 — включить подмену (руки+голова = смесь стоек по перекрестию + fwd/side). */
    static int s_ao_walk = -1;
    if (s_ao_walk < 0) { const char *e = getenv("DC_AIMOFF_WALK"); s_ao_walk = (e && *e == '1') ? 1 : 0; }
    /* 04.10 (6): в оригинальном режиме руки ведёт игра (её автоприцел) — доворота от нашего прицела нет (DC_ORIG_PURE) */
    { extern int dc_orig_pure(void);
      if (dc_orig_pure()) { s_ao_want = 0; s_ao.cur = 0.f; s_ao.side_cur = 0.f; s_ao.reason = 6; s_ao.prev_valid = 0; s_ao.xfade = 0; return; } }
    if (!s_ao_on || (!s_ao_want && !(walking_now && s_ao_walk))) { s_ao.cur *= 0.8f; s_ao.reason = 4; return; }
    /* func_80073F10 обходит ВСЕХ актёров за один вызов (список на стеке от func_80073E34), поэтому
     * отбор по объекту не нужен: узлы Регины лежат по фиксированному 0xB94EC — правим их на входе,
     * возвращаем на выходе (объект в скретчпаде 0x1F800000 = 0xB7850, это не актор). */
    s_ao.last_actor = cpu->read_word(0x1F800000u) & 0x1FFFFFu;
    if (ram[0xB92C9] != 6) {
        /* вышли из прицела: если кроссфейд ещё идёт (или доворот не затух) — дожить его к чистой игровой
         * позе, без доворотов; иначе сброс (07.09, игрок: резкий выход из tuning) */
        if (s_ao.prev_valid && (s_ao.xfade > 0 || fabsf(s_ao.cur) >= 0.5f || fabsf(s_ao.side_cur) >= 0.5f)) {
            if (s_ao.xfade <= 0) s_ao.xfade = AO_XFADE;
            int ang0[45];
            for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++) ang0[b*3+c] = *(uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c) & 0xFFF;
            memcpy(s_ao.saved_all, ang0, sizeof s_ao.saved_all); s_ao.saved_all_valid = 1;
            float t = 1.f / (float)(s_ao.xfade + 1);
            for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++) {
                if (!ao_bone_ours(b)) continue;
                uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c);
                int cur = *pp & 0xFFF, prev = s_ao.prev_out[b*3+c];
                int d = ((cur - prev + 2048) & 0xFFF) - 2048;
                *pp = (uint16_t)((*pp & ~0xFFF) | ((prev + (int)lroundf(d * t)) & 0xFFF));
            }
            s_ao.xfade--; s_ao.cur = 0.f; s_ao.side_cur = 0.f; s_ao.phase = 0; s_ao.active = 1; ao_note_out(ram);
            if (s_ao.xfade <= 0) s_ao.prev_valid = 0;
            return;
        }
        s_ao.cur *= 0.8f; s_ao.reason = 2; s_ao.prev_valid = 0; s_ao.prev_phase = 0; s_ao.xfade = 0; s_ao.saved_all_valid = 0; return; }   /* только в прицеле (и выстреле: act остаётся 6) */
    if (!s_ao_w_on[ao_widx(ram)]) { s_ao.cur *= 0.8f; s_ao.side_cur *= 0.8f; s_ao.reason = 5; s_ao.prev_valid = 0; s_ao.prev_phase = 0; s_ao.xfade = 0; s_ao.saved_all_valid = 0; return; }   /* доводка выключена для этого оружия (меню) */
    if (!ao_extremes(ram)) { s_ao.reason = 3; return; }
    /* 12.10.2026 ХОДЬБА В ПРИЦЕЛЕ, режим «СТОЙКА» (main.cpp dc_aim_walk_mode = 2; игрок: «пошёл в стороны - Регина переходит в
     * стойку, где пистолет поднят»): пока флаг стоит, руки (кости 1..6) - стойка «вверх» резидентного набора (байт высоты 0) и
     * ещё DC_AIM_READY_UP градусов вверх вокруг линии плеч; голова, корпус и ноги - походка игры. Вход и выход - смесь за
     * несколько тиков (вес раз за тик). Вскидывание (подсостояние 0) и опускание (4) - как у игры. */
    /* 12.10.2026 вечер (игрок: «в режиме поднятого оружия оставь всё как в оригинальном поведении, только отдаляй камеру и
     * скрывай прицел»): поза рук больше не меняется - походка и руки игры; DC_AIM_READY_POSE=1 - вернуть руки «вверх». */
    { extern int dc_aim_ready_now(void); extern uint64_t s_frame_count;
      static float rw = 0.f, rup = -999.f; static uint32_t rw_frame = 0xFFFFFFFFu; static int rpose = -1;
      if (rup < -900.f) { const char *e = getenv("DC_AIM_READY_UP"); rup = e ? (float)atof(e) : 15.f; }
      if (rpose < 0) { const char *e = getenv("DC_AIM_READY_POSE"); rpose = (e && *e == '1') ? 1 : 0; }
      const int want_ready = rpose && dc_aim_ready_now() && ram[0xB92CA] != 0 && ram[0xB92CA] != 4;
      const uint32_t fr = (uint32_t)s_frame_count;
      if (fr != rw_frame) { rw_frame = fr; rw += ((want_ready ? 1.f : 0.f) - rw) * 0.35f;
                            if (!want_ready && rw < 0.02f) rw = 0.f; if (want_ready && rw > 0.98f) rw = 1.f; }
      if (rw > 0.f) {
          int up[45], fin[45]; ao_blend_stances(0, up);
          float Wu[15][9], Pu[15][3]; ao_fk(up, Wu, Pu);
          const float hx2 = Pu[AO_HAND_R][0]-Pu[AO_HAND_L][0], hy2 = Pu[AO_HAND_R][1]-Pu[AO_HAND_L][1], hz2 = Pu[AO_HAND_R][2]-Pu[AO_HAND_L][2];
          const int two = (sqrtf(hx2*hx2 + hy2*hy2 + hz2*hz2) < 500.f);
          ao_offset_pose(up, rup, 0.f, two, fin);
          for (int b = 1; b <= 6; b++) for (int c = 0; c < 3; c++) {
              uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c);
              const int cur = *pp & 0xFFF, d = ((fin[b*3+c] - cur + 2048) & 0xFFF) - 2048;
              *pp = (uint16_t)((*pp & ~0xFFF) | ((cur + (int)lroundf(d * rw)) & 0xFFF));
          }
          s_ao.cur = 0.f; s_ao.side_cur = 0.f; s_ao.prev_valid = 0; s_ao.xfade = 0; s_ao.phase = 8; s_ao.reason = 8; s_ao.active = 1;
          { static long n = 0; if (++n <= 6 || (n % 600) == 0) fprintf(stderr, "aimwalk: ready stance, arms up (weight %.2f, extra %.0f deg, %s)%c", rw, rup, two ? "two hands" : "one hand", 10); }
          return;
      } }
    s_ao.reason = 0; s_ao.seen++;
    int ang[45]; float W[15][9], P[15][3];
    for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++) ang[b*3+c] = *(uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c) & 0xFFF;
    ao_fk(ang, W, P);
    float elev = ao_elev2(W, P);
    float hx = P[AO_HAND_R][0]-P[AO_HAND_L][0], hy = P[AO_HAND_R][1]-P[AO_HAND_L][1], hz = P[AO_HAND_R][2]-P[AO_HAND_L][2];
    int hands_close = (sqrtf(hx*hx + hy*hy + hz*hz) < 500.f);      /* обе кисти на оружии */
    /* ФАЗЫ (игрок 06.09: «сначала встаёт в дефолтную позу, потом одним кадром в расширенную» и
     * «выстрел начинается выше/ниже»):
     *  вскидывание (подсостояние 0): доворот растёт с прогрессом анимации вскидывания и в её
     *    последнем кадре равен (цель − уровень) — рука приходит СРАЗУ в расширенную позу; на первом
     *    тике смешивания стоек остаток пересчитывается от живой позы, сумма непрерывна;
     *  спокойный прицел (стойки распаковывались только что): остаток = цель − ось живой позы;
     *  всё остальное в act 6 (выстрел, перезарядка, помпа): доворот ЗАМОРОЖЕН на значении прицела,
     *    отдача играет поверх — старт выстрела ровно в позе прицела; хват тоже защёлкнут. */
    extern uint64_t s_frame_count;
    int is_stance = (s_ap_aim.valid && (uint32_t)s_frame_count - s_ap_aim.frame <= 1);   /* стойка распакована в ЭТОМ тике */
    int raising = (ram[0xB92CA] == 0), lowering = (ram[0xB92CA] == 4);
    int byte_now = (s_ao_byte >= 0 && (uint32_t)s_frame_count - s_ao_byte_frame <= 30) ? s_ao_byte : ram[0xB94B2];   /* НАШ байт (единственный честный источник в прицеле: в RAM игра при очереди прибавляет по 16 за выстрел) */
    float e_ref = ao_elev_for_byte(byte_now);          /* ось, которую даёт смесь стоек при этом байте */
    /* (07.09) ходьба с оружием: какой моушен играет — походка или выстрел (у выстрела верх тела не подменяем,
     * отдача остаётся игровой; после выстрела сразу возвращаемся к стойке кроссфейдом) */
    int mcur = -1, kcur = 0; int shot_now = ao_last_motion(&mcur, &kcur) && ao_motion_is_shot(mcur);
    float theta;
    /* (07.09 ~11:45) ФАЗА 7 — вскидывание при удерживаемом движении: у двуручных «иду → прицел» игра сначала играет
     * отдельное вскидывание (sub 0), потом походку с оружием; наш морф заканчивал вскидывание в подогнанной стойке,
     * и кроссфейд в игровую походку давал лишний провал (гранатомёт: ось −10 → −14 → 0). Игрок хочет оригинальную
     * походку — значит и вскидывание перед ней оригинальное: руки прочь, пока держится направление. */
    int handsoff_raise = 0;
    { extern int dc_ots_move_intent(void);
      /* + тик(и) sub 1 сразу после такого вскидывания: игра переходит в походку через одно стояние — иначе один тик
       * фазы 4 с наклоном fwd (пистолет: «7/0 ×12, 4/1, 6/5», доворот 8.9 на тик) */
      handsoff_raise = ((raising || (s_ao.prev_phase == 7 && ram[0xB92CA] == 1 && !is_stance)) && dc_ots_move_intent() && !s_ao_walk); }
    if (handsoff_raise) {
        theta = 0.f; s_ao.morph_valid = 0; s_ao.phase = 7; s_ao.had_stance = 0;
    } else if (raising) {
        /* вскидывание: ЖЕЛАЕМАЯ траектория суммы от позы старта к цели (smoothstep по кадру анимации
         * вскидывания), доворот = желаемое − живая ось. Прежний prog² давал горб: при прицеле вниз рука
         * сначала поднималась к уровню за анимацией и только потом опускалась (кадры игрока 06.09). */
        uint32_t src = 0; float prog = 0.f;
        for (int q = 1; q <= 8; q++) { AnimRingEnt *e = &s_aring[(s_aring_head + ANIM_RING - q) % ANIM_RING];
            uint32_t sp2 = e->src & 0x1FFFFFu; if (sp2 >= AP_BLOCK && sp2 < AP_BLOCK + 0x20000) { src = sp2; break; } }
        if (src >= AP_BLOCK + 12) {
            uint32_t off = src - AP_BLOCK - 12;
            for (int m = 0; m < s_ao_nmot; m++) if (off >= s_ao_mots[m].data && off < s_ao_mots[m].data + (uint32_t)s_ao_mots[m].nf * 80u) {
                int k = (int)((off - s_ao_mots[m].data) / 80u); int nf = s_ao_mots[m].nf;
                prog = nf > 2 ? (float)(k + 1) / (float)(nf - 1) : 1.f; if (prog > 1.f) prog = 1.f;
                /* (07.09, игрок: «при отжатии/нажатии в определённом тайминге анимация перехода сбрасывается
                 * и Регина одним кадром встаёт в позу прицела») кадр вскидывания пошёл с начала = игра
                 * перезапустила вскидывание: морф тоже заново, с текущей позы (если phase 1 не прерывался,
                 * prog «только вперёд» держал бы ~1 и первый же кадр давал бы полную стойку) */
                if (s_ao.phase == 1 && k + 1 < s_ao.last_k) { s_ao.prog = 0.f; s_ao.e_start = elev; s_ao.prev_valid = 0; }
                s_ao.last_k = k + 1; break; }
        }
        if (s_ao.phase != 1) { s_ao.e_start = elev; s_ao.prog = 0.f; s_ao.last_k = 0; }
        if (prog < s_ao.prog) prog = s_ao.prog;                        /* только вперёд */
        s_ao.prog = prog;
        float sm = prog * prog * (3.f - 2.f * prog);
        /* МОРФ ПОЗЫ (игрок 06.09: «переключение видно на максимальных углах»): жёсткий поворот
         * анимации вскидывания давал согнутую руку под большим углом, а первый тик миксера — вытянутую
         * стойку. Теперь целевая поза считается сразу: смесь стоек при нашем байте + остаток доворота,
         * и поза вскидывания по всем костям морфится в неё по smoothstep. В конце вскидывания поза
         * равна тому, что даст миксер, — стык исчезает по построению. */
        int aim_ang[45], fin[45]; ao_blend_stances(byte_now, aim_ang);
        { float Wa[15][9], Pa[15][3]; ao_fk(aim_ang, Wa, Pa);
          float hx2 = Pa[AO_HAND_R][0]-Pa[AO_HAND_L][0], hy2 = Pa[AO_HAND_R][1]-Pa[AO_HAND_L][1], hz2 = Pa[AO_HAND_R][2]-Pa[AO_HAND_L][2];
          s_ao.two = (sqrtf(hx2*hx2 + hy2*hy2 + hz2*hz2) < 500.f); }
        float th_ref = ao_resid(ram, e_ref);                           /* 30.09: + запас вниз оружия (ao_resid) */
        th_ref += ao_bias(ram);                                        /* постоянная поправка двуручных */
        ao_offset_pose(aim_ang, th_ref, ao_side(ram), s_ao.two, fin);
        for (int i2 = 0; i2 < 45; i2++) { int d = ((fin[i2] - ang[i2] + 2048) & 0xFFF) - 2048; s_ao.morph[i2] = (ang[i2] + (int)lroundf(d * sm)) & 0xFFF; }
        { float Wm[15][9], Pm[15][3]; ao_fk(s_ao.morph, Wm, Pm); theta = ao_elev2(Wm, Pm) - elev; }   /* для кольца: сумма = ось выхода */
        s_ao.morph_valid = 1;
        s_ao.two = hands_close; s_ao.phase = 1; s_ao.had_stance = 0;
    } else if (lowering) {
        theta = s_ao.cur * 0.75f; s_ao.phase = 5;                     /* опускание оружия: доворот затухает */
    } else if (walking_now && !shot_now && !s_ao_walk) {   /* и в тик распаковки стойки на входе в походку — иначе один тик наклона fwd */
        /* ФАЗА 6 по умолчанию — ХОДЬБА С ОРУЖИЕМ БЕЗ НАШИХ ПРАВОК (07.09 ~11:30, игрок: «верни оригинальные
         * анимации»). Игра в подсостояниях 5/6 играет походку целиком (байт высоты не читает), стойки не
         * распаковываются; раньше доводка сидела здесь в фазе 3 и добавляла к походке постоянный наклон fwd/side
         * — «оружие задирается на оффсеты». Теперь на ходу поза игры остаётся как есть: ни доворота, ни поправок;
         * на стыках стойка<->ходьба — только кроссфейд AO_XFADE (ниже), чтобы не было щелчка. */
        theta = 0.f; s_ao.morph_valid = 0; s_ao.phase = 6; s_ao.had_stance = 1;
    } else if (walking_now && !shot_now && !is_stance) {
        /* ФАЗА 6 с DC_AIMOFF_WALK=1 — ПОДМЕНА ВЕРХА ТЕЛА (07.09 ~11:00; игрок отверг: хочет оригинальную походку).
         * Верх тела (руки, голова — кости 1..7) на ходу = ТА ЖЕ смесь стоек по байту высоты + те же поправки
         * fwd/side, что стоя; корпус, таз и ноги — походка игры (AO_UPPER_ONLY), покачивание спины несёт руки.
         * Стыки — кроссфейд AO_XFADE. Выстрел на ходу (моушен kind 1) — фаза 3: отдача игровая. При существе под
         * перекрестием байт игровой — руки идут за её прицелом. Оставлено на случай, если игрок захочет попробовать. */
        int aim_ang[45], fin[45]; ao_blend_stances(byte_now, aim_ang);
        { float Wa[15][9], Pa[15][3]; ao_fk(aim_ang, Wa, Pa);
          float hx2 = Pa[AO_HAND_R][0]-Pa[AO_HAND_L][0], hy2 = Pa[AO_HAND_R][1]-Pa[AO_HAND_L][1], hz2 = Pa[AO_HAND_R][2]-Pa[AO_HAND_L][2];
          s_ao.two = (sqrtf(hx2*hx2 + hy2*hy2 + hz2*hz2) < 500.f); }
        float th_ref = s_ao_want ? (s_ao_target_deg - e_ref) : 0.f; if (th_ref > s_ao_max) th_ref = s_ao_max; if (th_ref < -s_ao_max) th_ref = -s_ao_max;
        th_ref += ao_bias(ram);
        ao_offset_pose(aim_ang, th_ref, ao_side(ram), s_ao.two, fin);
        memcpy(s_ao.morph, fin, sizeof s_ao.morph); s_ao.morph_valid = 1;
        { float Wm[15][9], Pm[15][3]; ao_fk(fin, Wm, Pm); theta = ao_elev2(Wm, Pm) - elev; }   /* для кольца: на сколько подняли относительно походки */
        s_ao.phase = 6; s_ao.had_stance = 1;
    } else if (!s_ao.had_stance) {
        theta = s_ao_want ? ao_resid(ram, elev) : s_ao.cur * 0.8f; s_ao.phase = 4;   /* мост: сумма на цели */
        if (is_stance) s_ao.had_stance = 1;
    } else {
        /* прицел и выстрел/перезарядка/помпа: доворот считается от БАЙТА, а не от живой позы —
         * переходные позы (кроссфейд после выстрела, шаг байта игрой при очереди) не замораживаются
         * в доворот (у игрока: −40° вместо −16°, ствол на 30° ниже перекрестия). Отдача и возврат
         * видны как разница живой позы и смеси стоек. */
        theta = s_ao_want ? ao_resid(ram, e_ref) : s_ao.cur * 0.8f;
        if (is_stance) s_ao.two = hands_close;
        s_ao.phase = is_stance ? 2 : 3;
    }
    int handsoff = (s_ao.phase == 6 || s_ao.phase == 7);                                 /* 6 походка (по умолчанию руки прочь / подмена целиком), 7 вскидывание при движении */
    if (s_ao.phase != 1 && !handsoff) { const float lo_c = ao_resid_lo(ram); if (theta > s_ao_max) theta = s_ao_max; if (theta < lo_c) theta = lo_c; }
    if (s_ao.phase == 2 || s_ao.phase == 3 || s_ao.phase == 4) theta += ao_bias(ram);   /* постоянная поправка двуручных */
    s_ao.side_cur = (s_ao.phase == 5) ? s_ao.side_cur * 0.75f : (handsoff ? 0.f : ao_side(ram));   /* поворот вбок (меню), при опускании затухает; 6/7 — нет */
    if (s_ao_force > -900.f) { theta = s_ao_force; s_ao.phase = 3; s_ao.morph_valid = 0; handsoff = 0; }   /* отладка: фиксированный доворот */
    s_ao.cur = handsoff ? 0.f : theta;                                                   /* 6/7: жёсткого доворота сверху нет */
    s_ao.elev = elev; s_ao.target = s_ao_target_deg; s_ao.theta = theta;
    { uint32_t i = s_ao_ring_n % AO_RING; s_ao_ring[i].frame = (uint32_t)s_frame_count; s_ao_ring[i].phase = s_ao.phase;
      s_ao_ring[i].elev = elev; s_ao_ring[i].theta = theta; s_ao_ring[i].two = s_ao.two; s_ao_ring[i].sub = ram[0xB92CA]; s_ao_ring[i].eref = e_ref; s_ao_ring[i].bnow = byte_now; s_ao_ring[i].bours = s_ao_byte; s_ao_ring[i].bram = ram[0xB94B2]; s_ao_ring[i].age = (int)((uint32_t)s_frame_count - s_ao_byte_frame); s_ao_ring[i].xf = s_ao.xfade;
      for (int r6 = 0; r6 < 3; r6++) { s_ao_ring[i].root[r6] = *(uint16_t *)(ram + AP_NODES + 24 + 2*r6) & 0xFFF; s_ao_ring[i].root[3+r6] = (int16_t)*(uint16_t *)(ram + AP_NODES + 68 + 2*r6); }
      s_ao_ring[i].calls = s_ao_calls_in_frame; s_ao_ring[i].mstep = 0.f; s_ao_ring[i].mbone = -1;
      s_ao_ring_n++; }
    /* КРОССФЕЙД НА СТЫКЕ (игрок 06.09: «#50 дефолтное вскидывание, #51 уже правленая смесь стоек» —
     * форма руки/головы меняется за один кадр: конец анимации вскидывания = оригинальная поза,
     * первый тик миксера = смесь с правленными стойками; у игры тут лишь один тик 50 %):
     * после фазы 1 в течение AO_XFADE тиков выход = смесь углов ВСЕХ костей между тем, что мы
     * записали в прошлый тик, и новой позой (с доворотом), кратчайшая дуга. */
    memcpy(s_ao.saved_all, ang, sizeof s_ao.saved_all); s_ao.saved_all_valid = 1;
    if (s_ao.prev_phase == 1 && s_ao.phase != 1 && s_ao.prev_valid) { s_ao.xfade = AO_XFADE; s_ao.slew_hold = 8; }
    /* (07.09, игрок: «при отжатии та же резкость, что была при нажатии») стык стойка -> опускание: тот же
     * кроссфейд всех костей от последнего выхода к позе опускания */
    if (s_ao.phase == 5 && s_ao.prev_phase != 5 && s_ao.prev_phase != 0 && s_ao.prev_valid) { s_ao.xfade = AO_XFADE; }
    /* (07.09) стыки стойка/выстрел <-> ходьба с оружием (фаза 6): тот же кроссфейд всех верхних костей */
    { int ho_now = (s_ao.phase == 6 || s_ao.phase == 7), ho_prev = (s_ao.prev_phase == 6 || s_ao.prev_phase == 7);
      if (ho_now != ho_prev && s_ao.prev_phase >= 2 && s_ao.prev_valid) { s_ao.xfade = AO_XFADE; } }
    s_ao.prev_phase = s_ao.phase;
    if (s_ao.phase == 6 && s_ao.morph_valid) {   /* ходьба с оружием: верх тела = смесь стоек + поправки; дальше — только кроссфейд стыка */
        for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++) {
            if (!ao_bone_ours(b)) continue;
            uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c);
            *pp = (uint16_t)((*pp & ~0xFFF) | (s_ao.morph[b*3+c] & 0xFFF)); }
        s_ao.morph_valid = 0; s_ao.active = 1; s_ao.applied++;
    }
    if (s_ao.phase == 1 && s_ao.morph_valid) {
        for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++) {
            if (!ao_bone_ours(b)) continue;
            uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c);
            *pp = (uint16_t)((*pp & ~0xFFF) | (s_ao.morph[b*3+c] & 0xFFF)); }
        s_ao.morph_valid = 0; ao_slew(ram); s_ao.active = 1; s_ao.applied++; ao_note_out(ram); return;
    }
    if (fabsf(s_ao.cur) < 0.05f && fabsf(s_ao.side_cur) < 0.05f && s_ao.xfade <= 0 && s_ao.slew_hold <= 0) { ao_note_out(ram); return; }
    if (fabsf(s_ao.cur) >= 0.05f || fabsf(s_ao.side_cur) >= 0.05f) {
    /* ось = линия плеч (левое плечо -> правое), в системе персонажа */
    float axis[3] = { P[AO_ARM_R][0] - P[AO_ARM_L][0], P[AO_ARM_R][1] - P[AO_ARM_L][1], P[AO_ARM_R][2] - P[AO_ARM_L][2] };
    int two_hands = s_ao.two;                                       /* хват защёлкнут в фазе прицела */
    float th = s_ao.cur, Rs[9], Ra[9], Rh[9];
    ao_rot3(axis, th, s_ao.side_cur, Rs, Ra, Rh);                   /* корпус / руки / голова: наклон + поворот вбок */
    /* желаемые мировые повороты: спина Rs*W; таз без изменений (ноги на месте); руки Ra*Rs*W = полный th;
     * голова Rh*Rs*W */
    float Ws[9], WsT[9], tmp[9], Ln[9]; int q[3];
    ao_mul(Rs, W[AO_SPINE], Ws); ao_tr(Ws, WsT);
    int list[5] = { AO_SPINE, AO_PELVIS, AO_ARM_R, AO_ARM_L, AO_HEAD }; s_ao.n = 0;
    for (int k = 0; k < 5; k++) {
        int b = list[k];
        if (b == AO_ARM_L && !two_hands) continue;
        if ((b == AO_SPINE || b == AO_PELVIS) && !ao_bone_ours(b)) continue;   /* корень/таз — никогда (дрейф) */
        if (b == AO_SPINE) memcpy(Ln, Ws, sizeof Ln);
        else if (b == AO_PELVIS) ao_mul(WsT, W[AO_PELVIS], Ln);
        else { float Wd[9]; ao_mul(Rs, W[b], tmp); ao_mul(b == AO_HEAD ? Rh : Ra, tmp, Wd); ao_mul(WsT, Wd, Ln); }
        ao_decompose(Ln, q);
        s_ao.bones[s_ao.n] = b;
        for (int c = 0; c < 3; c++) { uint16_t *p = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c);
            s_ao.saved[s_ao.n][c] = *p; *p = (uint16_t)((*p & ~0xFFF) | (q[c] & 0xFFF)); }
        s_ao.n++;
    }
    }
    if (s_ao.xfade > 0) {
        float t = 1.f / (float)(s_ao.xfade + 1);           /* 1/6, 1/5, ... 1/1 -> плавно до новой позы */
        for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++) {
            if (!ao_bone_ours(b)) continue;
            uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c);
            int cur = *pp & 0xFFF, prev = s_ao.prev_out[b*3+c];
            int d = ((cur - prev + 2048) & 0xFFF) - 2048;
            int out = (prev + (int)lroundf(d * t)) & 0xFFF;
            *pp = (uint16_t)((*pp & ~0xFFF) | out);
        }
        s_ao.xfade--;
    }
    if (s_ao.phase == 4 || s_ao.xfade > 0 || s_ao.slew_hold > 0) { ao_slew(ram); if (s_ao.slew_hold > 0) s_ao.slew_hold--; }
    s_ao.active = 1; s_ao.applied++;
    ao_note_out(ram);
    { extern uint64_t s_frame_count; s_ao.frame = (uint32_t)s_frame_count; }
    { static long n = 0; if ((++n % 120) == 1) fprintf(stderr, "aimoff: axis %+.1f target %+.1f extra turn %+.1f deg (%s)\n", elev, s_ao_target_deg, s_ao.cur, s_ao.two ? "both hands" : "right"); }
}
void pt_anim_aimoff_exit(CPUState *cpu) {
    (void)cpu;
    { uint8_t *r0 = memory_get_ram_ptr(); if (r0) ft_draw_exit(r0); }   /* 11.12: углы ног - как до правки (до возврата прицела) */
    if (!s_ao.active) return;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    if (s_ao.saved_all_valid)
        for (int b = 0; b < 15; b++) for (int c = 0; c < 3; c++) {
            uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * b + AP_NODE_ANG + 2*c);
            *pp = (uint16_t)((*pp & ~0xFFF) | (s_ao.saved_all[b*3+c] & 0xFFF)); }
    s_ao.active = 0;
}
/* ⭐ 28.09.2026 (3) — РЕГИНА НА ЛЕСТНИЦЕ НЕ В СТУПЕНЯХ (игрок, слот 19, комната 51 = ST408: «жмёшь взаимодействие, Регина
 * поднимается по лестнице, только она очень глубоко смещена в лестницу»). Родная отрисовка консоли даёт то же: так её ставит
 * анимация игры. Лестница — подпрограмма скрипта комнаты: ставит Регину к лестнице (0x36/0x37), помечает движение скриптовым
 * (+338 игрока = 2, команда 2A 00 21), играет движение из блока комнаты (подъём/спуск), затемнение, перенос на другой этаж.
 * Признак лестницы — само движение: корень поднимается над стойкой (y -1179) больше чем на 500 при вертикальном ходе >= 600 и
 * почти без хода по горизонтали (|x|, |z| <= 250) — у обоих подъёмов и спусков ST408 так, у ходьбы, стоек и поворотов нет.
 * На время ОТРИСОВКИ (вызов func_80073F10 в func_80073084, правка в сгенерированном коде) смещение корня скелета (узел 0 =
 * 0xB94EC, +68 — в системе персонажа; лицом к лестнице — +z) сдвигается назад от лестницы на DC_LADDER_SHIFT единиц (200:
 * замер на ST408 — при 160 ступени на подъёме ещё режут бёдра, при 240 на спуске косая камера уводит её от лестницы вбок); спуск,
 * который кончается у пола, последние кадры возвращает к нулю (без скачка к лестнице). На выходе смещение возвращается — логика игры
 * (руки, столкновения, камеры) сдвига не видит. DC_LADDER_SHIFT=0 — как было. */
#define LAD_NODE0 0xB94ECu
static int lad_shift_cfg(void) { static int d = -99999; if (d == -99999) { const char *e = getenv("DC_LADDER_SHIFT"); d = e ? atoi(e) : 200; } return d; }
/* 28.09 (3) (игрок: «спуск хорошо, а подъём ещё отодвигать надо»): подъём — своя величина DC_LADDER_SHIFT_UP (320); 0 — как спуск;
 * DC_LADDER_SHIFT=0 выключает оба */
static int lad_shift_up_cfg(void) { static int d = -99999; if (d == -99999) { const char *e = getenv("DC_LADDER_SHIFT_UP"); d = e ? atoi(e) : 320; } return d; }
static int16_t lad_s16(const uint8_t *ram, uint32_t a) { return (int16_t)(ram[a] | (ram[a + 1] << 8)); }
static uint32_t lad_u32(const uint8_t *ram, uint32_t a) { return (uint32_t)ram[a] | ((uint32_t)ram[a + 1] << 8) | ((uint32_t)ram[a + 2] << 16) | ((uint32_t)ram[a + 3] << 24); }
static uint32_t s_lad_key = 0; static int s_lad_is = 0, s_lad_endfloor = 0, s_lad_up = 0;
static int s_lad_applied = 0; static int16_t s_lad_saved[3], s_lad_wrote[3];
/* ===== ХОДЬБА В ПРИЦЕЛЕ, режим «СТРЕЙФ»: ОТРИСОВКА (12.10.2026, main.cpp dc_aim_walk_mode = 1) ===========================
 * Логика ведёт её по направлению шага (курс = направление, походка с оружием - коллизия и скорость игры), а рисуем лицом к
 * перекрестию: на входе func_80073F10 (она сцепляет узлы от матрицы актёра 0x800B928C) поворот матрицы актёра R' = R*Ry(δ),
 * δ = курс прицела - курс логики; на выходе - вернуть. Ноги - sl_legs. Углы в RAM не трогаем - логика (func_80066260) строит
 * свои матрицы заново. DC_STRAFE_SIGN=-1 - если поворот окажется не в ту сторону. */
static struct { int aim_q, legs_q; uint32_t frame; int applied; int16_t saved[9], wrote[9];
                int papplied; int16_t psaved[9], pwrote[9];
                int gapplied; int16_t gsaved[2][3][16], gwrote[2][3][16];
                int rapplied; int16_t rsaved[3], rwrote[3];
                int t0applied; int16_t t0saved[16], t0wrote[16]; int lf_q;
                uint32_t fpv; } s_sf;                    /* 14.12 ночь: такт, когда ветка первого лица main.cpp просила тело по камере прохода */
/* 12.10 (вечер, игрок: «на один-два кадра моделька поворачивается в противоположную сторону»): main.cpp отдаёт АБСОЛЮТНЫЙ курс
 * прицела, а не разницу: матрица актёра в кадре смены курса бывает ещё прошлой (её строит игра по курсу не в каждом кадре до
 * отрисовки), и поворот «на разницу» от неё давал разворот на 90° в другую сторону. Теперь курс матрицы меряется по ней самой.
 * torso_q - куда рисовать корпус (вся модель поворачивается на torso_q - курс логики), legs_q - направление шага для ног
 * (sl_legs: круг клипов набора стрейфов). 20.10: прежние виды ног (DC_STRAFE_LEGS 1 - приставной шаг из размаха бёдер,
 * 2 - поворот таза, 3 - свой шаг вбок) вырезаны. */
void dc_strafe_draw_set2(int torso_q, int legs_q) {
    extern uint64_t s_frame_count;
    s_sf.aim_q = torso_q & 4095; s_sf.legs_q = legs_q & 4095;
    s_sf.frame = (uint32_t)s_frame_count;
}
/* ⭐ 14.12.2026 ночь, последнее: от первого лица вне прицела (main.cpp, DC_FP_TURN_INSTANT) - тело рисуется ровно по курсу камеры
 * прохода (memory.c dc_nots_view_q), а не по курсу, что main.cpp видел на опросе пада: strafe_draw_enter берёт его на отрисовке,
 * направление ног сдвигается на ту же разницу */
void dc_strafe_draw_fp(void) { extern uint64_t s_frame_count; s_sf.fpv = (uint32_t)s_frame_count; }
/* 12.10 ночь: смещение перекрестия от направления камеры (кванты, + вправо; main.cpp, пока идёт стрейф) - оно правее камеры на
 * ~8-12°. Ноги считают направление на круге клипов от «камеры» (корпус минус это смещение; доворот режима 2 - вместе с корпусом). */
void dc_strafe_legs_frame(int q) { s_sf.lf_q = q; }
/* 13.10 поздний вечер (4): режим 3 - куда пойдут ноги от корпуса, когда он довернётся (нажатие минус цель корпуса, кванты, + вправо;
 * main.cpp, каждый кадр стрейфа режима 3). «Влево» за боком (h3, sl_legs) держится, только если и цель там */
static int s_goal_q; static uint32_t s_goal_f;
void dc_strafe_legs_goal(int q) { extern uint64_t s_frame_count; s_goal_q = q; s_goal_f = (uint32_t)s_frame_count; }
static void sf_load(const int16_t *m, float *f) { for (int i = 0; i < 9; i++) f[i] = (float)m[i] / 4096.f; }
static void sf_store(const float *f, int16_t *m) { for (int i = 0; i < 9; i++) { float v = f[i] * 4096.f; if (v > 32767.f) v = 32767.f; if (v < -32768.f) v = -32768.f; m[i] = (int16_t)lroundf(v); } }
static void sf_rmin(const float *a, const float *b, float *m) {   /* наименьший поворот, переводящий единичный a в b */
    float ax[3] = { a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0] };
    float dt = a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; if (dt > 1.f) dt = 1.f; if (dt < -1.f) dt = -1.f;
    float n = sqrtf(ax[0]*ax[0] + ax[1]*ax[1] + ax[2]*ax[2]);
    if (n < 1e-6f) { float I[9] = {1,0,0, 0,1,0, 0,0,1}; memcpy(m, I, sizeof I); return; }
    ao_axis_rot(ax, acosf(dt) * 180.f / 3.14159265f, m);
}
/* смещения суставов ног в системе родителя (0: бедро правое в тазу, 1: колено в бедре, 2: лодыжка в голени, 3-5 - левая):
 * на входе func_80073F10 в узлах свежие ЛОКАЛЬНЫЕ повороты, но смещения - мировые с прошлого кадра (замер: «бедро 9716»),
 * поэтому они считаются после сцепки: off = R_родителя^T (T_ребёнка - T_родителя) - постоянные, длины костей из скелета */
static float s_go[6][3]; static int s_go_ok = 0;
static void gait_offsets_capture(const uint8_t *ram) {
    static const int par[6] = { 8, 9, 10, 8, 12, 13 }, chi[6] = { 9, 10, 11, 12, 13, 14 };
    float o[6][3];
    for (int k = 0; k < 6; k++) {
        const int16_t *Mp = (const int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)par[k]);
        const int32_t *tp = (const int32_t *)((const uint8_t *)Mp + 20);
        const int32_t *tc = (const int32_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)chi[k] + 20);
        float R[9]; sf_load(Mp, R);
        const float d[3] = { (float)(tc[0] - tp[0]), (float)(tc[1] - tp[1]), (float)(tc[2] - tp[2]) };
        for (int r = 0; r < 3; r++) o[k][r] = R[0*3+r] * d[0] + R[1*3+r] * d[1] + R[2*3+r] * d[2];     /* R^T d */
        const float n = sqrtf(o[k][0]*o[k][0] + o[k][1]*o[k][1] + o[k][2]*o[k][2]);
        if (n < 40.f || n > 1500.f) return;
    }
    memcpy(s_go, o, sizeof s_go);
    if (!s_go_ok) { s_go_ok = 1;
        fprintf(stderr, "aimwalk: leg bones from the skeleton - hip R %.0f %.0f %.0f, L %.0f %.0f %.0f, knee %.0f %.0f %.0f, ankle %.0f %.0f %.0f%c",
                o[0][0], o[0][1], o[0][2], o[3][0], o[3][1], o[3][2], o[1][0], o[1][1], o[1][2], o[2][0], o[2][1], o[2][2], 10); }
}
/* ===== 12.10.2026 поздно: НОГИ СТРЕЙФА ИЗ НАБОРА ИГРОКА (вид ног 4, по умолчанию; main.cpp DC_STRAFE_LEGS) ==================
 * Игрок: «возьми из моего набора анимации стрейфов; все оригинальные анимации Регины оставь - перенимаешь только ноги стрейфа
 * влево-вправо, дальше как будет лучше»; выбрал стрейф с ногой сзади (BL/BR), диагонали тоже из набора, вперёд и назад - её
 * родная ходьба. Ноги - круг из 8 направлений движения относительно нарисованного корпуса (лицом на перекрестие): вперёд - её
 * походка с оружием (моушен ходьбы набора оружия, игра его и играет), назад - её походка назад (следующий моушен), ±45/±90/±135
 * - стрейфы набора, перенесённые на её скелет (pt_strafe_legs.h; scratchpad mocap/retarget.py: длины ног, высота стопы на
 * опоре как у неё - 111, шаг подогнан к её 1462 ед. за 34 кадра, колено - IK в плоскости колена записи, стопа - поворот записи
 * от плоской опоры). Между соседними направлениями - плавная смесь; фаза одна - от кадра её походки, которую играет игра
 * (выровнена по постановке правой стопы), поэтому корпус и руки игры идут в такт ногам. Скорость: вперёд и вбок - её шаг (43
 * за такт), назад - 1140 за цикл. На развороте больше 100° main.cpp тормозит по старому курсу и разгоняет по новому
 * (DC_STRAFE_BRAKE 8 / DC_STRAFE_ACCEL 12 развёрток): на малой скорости ноги уходят в стойку прицела, смена направления не видна.
 * Начало и конец - смесь с ногами игры (~0.17 с). Таз и смещение корня - тоже из смеси (покачивание шага), корпус и руки - игры. */
#include "pt_strafe_legs.h"
#include <sys/stat.h>
/* 12.10.2026 поздно (игрок: «анимации определил правильно, но в игре часть подставил неправильно и смешиваются плохо; давай
 * я буду тестировать в реальном времени, а ты править»): ЖИВЫЕ НАСТРОЙКИ - файл dc_strafe_live.cfg в папке игры,
 * перечитывается на ходу (раз в полсекунды по времени изменения): что играет на каждом из 8 направлений движения относительно
 * корпуса (dir.F/FR/R/BR/B/BL/L/FL = имя анимации набора BL BR FL FR L45 R45 L135 R135 F B или own_fwd / own_back - её
 * родная ходьба), ширина смешивания соседних (blend 0.1..1), пружины, скорости, доля ровного корпуса, сдвиг фазы клипа
 * (phase.<имя> в кадрах). Без файла - как ниже в sl_live_defaults. Фаза теперь по ОБЕИМ стопам: у каждого клипа кадры
 * постановки правой и левой (td_r, td_l), между ними - половина цикла, так что при смешивании стопы ставятся одновременно
 * (раньше - только по правой, и у BR она была определена на полцикла не там: ноги в смеси шли в противофазе). */
#define SL_NLV 96                                                   /* 13.10 вечер: 64 -> 96 ключей (было 54 из 64) */
static struct { char k[SL_NLV][32], v[SL_NLV][48]; int n; long long mtime; uint32_t check; int loaded; } s_lv;
static int sl_lv_find(const char *key) { for (int i = 0; i < s_lv.n; i++) if (!strcmp(s_lv.k[i], key)) return i; return -1; }
static const char *sl_lv_str(const char *key) { const int i = sl_lv_find(key); return i >= 0 ? s_lv.v[i] : NULL; }
static float sl_lv_f(const char *key, float def) { const char *v = sl_lv_str(key); return v ? (float)atof(v) : def; }
static void sl_live_poll(void);
float dc_strafe_live_f(const char *key, float def) { sl_live_poll(); return sl_lv_f(key, def); }   /* main.cpp: turn_omega, brake, accel; 13.10 день (3) - сам перечитывает файл (в режиме 4 ног стрейфа нет) */
static struct { float phi, th, thv, won; uint32_t frame, spd_frame; float spdk; int init; int nc; int dq[9], kd[9];
                float ws, wsv; int active, hold, prev_sub, t0m_m; uint32_t t0m_key; float t0m[3]; float k; uint32_t k_frame;
                int v_game, v_have, v_owned; int hold_x, hold_z; float ks;
                int idle_ok; uint32_t idle_key; float idle_pose[24]; float rho;
                float base_yaw; int base_m; uint32_t base_key;
                int kv[2]; float lv[2]; int lx[2]; float te;               /* 13.10: боковой вариант «нога сзади» (справа, слева) и его доля */
                float thp; int thp_lag;                                     /* 13.10: поза на круге (ждёт на боку, пока вариант не тот) */
                int h3, h3s; float t3;                                      /* 13.10 день (3): режим 3, слева за боком - «влево» (h3s - от старта); время от старта шага */
                int h3r; float h3r_t, h3r_from;                             /* 13.10 поздний вечер (4): «влево» отпущено - поза к направлению плавно (время, откуда) */
                int hg;                                                     /* 13.10 поздний вечер (4): цель шага (после поворота корпуса) - в зоне «влево» */
                float pm, pmv, pmc; int pm_on, pm_reset;                    /* 13.10 поздний вечер (5), режим 6: курс таза позы под пружиной, поправка */
                float py_last; uint32_t py_f;                               /* курс таза нарисованной позы ног (прошлый кадр) */
                int vw, vwd, dipk;                                          /* 13.10 день (3): режим 3, поза ждёт вариант бока, а направление ушло (vwd - смена ещё не началась; dipk - шаг игры не ниже m3_wait_speed) */
                float tg, twa, twc, tw0, twt; int tws, twi; uint32_t twf;   /* 13.10 поздний вечер: клэмп таза от корпуса (tw_max), кванты: поворот позы
                                                                             * в этом такте (tg), выдано (twa), цель (twc), бленд от tw0 и его время (twt,
                                                                             * меньше 0 - нет), сторона за 180° (tws), готово (twi), такт (twf) */
                float hdy; int hdy_m, hdy_ok; uint32_t hdy_key;            /* 13.10: рост клипов под ходьбу текущего оружия */
                int fp_idle_ok; float fp_idle[24]; } s_sl;                 /* 14.12: от первого лица вне прицела - её стойка (ноги и таз) */
#ifdef DCME_RELEASE   /* ME aim-walk tuning: our data from the program (dc_pak.c) */
#include "dc_pak.h"
#pragma push_macro("GetFileAttributesExA")
#undef GetFileAttributesExA
#pragma push_macro("FILE")
#undef FILE
#pragma push_macro("fopen")
#undef fopen
#pragma push_macro("fgets")
#undef fgets
#pragma push_macro("fread")
#undef fread
#pragma push_macro("fclose")
#undef fclose
#pragma push_macro("_stat64")
#undef _stat64
#pragma push_macro("_findfirst")
#undef _findfirst
#pragma push_macro("_findnext")
#undef _findnext
#pragma push_macro("_findclose")
#undef _findclose
#define GetFileAttributesExA(p, lvl, fa) dcme_file_attr((p), (fa))
#define FILE DcMemFile
#define fopen(p, m) dc_mf_open(p)
#define fgets(b, n, f) dc_mf_gets((b), (n), (f))
#define fread(d, s, c, f) dc_mf_read((d), (s), (c), (f))
#define fclose(f) dc_mf_close(f)
#define _stat64(p, st) dcme_stat64((p), (st))
#define _findfirst(p, fd) dcme_findfirst((p), (fd))
#define _findnext(h, fd) dcme_findnext((h), (fd))
#define _findclose(h) dcme_findclose(h)
#endif
static void sl_live_poll(void) {
    extern uint64_t s_frame_count; const uint32_t fr = (uint32_t)s_frame_count;
    if (s_lv.loaded && fr - s_lv.check < 30u) return;
    s_lv.check = fr;
    struct _stat64 st; long long mt = -1;
    if (_stat64("dc_strafe_live.cfg", &st) == 0) mt = (long long)st.st_mtime * 1000 + (long long)(st.st_size & 0x3FF);
    if (s_lv.loaded && mt == s_lv.mtime) return;
    s_lv.loaded = 1; s_lv.mtime = mt; s_lv.n = 0; s_sl.nc = 0;                 /* круг направлений - заново */
    FILE *f = mt >= 0 ? fopen("dc_strafe_live.cfg", "r") : NULL;
    char line[512], all[2048]; all[0] = 0;
    if (f) {
        while (fgets(line, sizeof line, f) && s_lv.n < SL_NLV) {
            /* 13.10 вечер: строка длиннее буфера (было 160 байт - 80 букв кириллицы) читалась кусками, и хвост комментария
             * «... m3_wait_dip = 0 - выкл» стал настройкой m3_wait_dip = 0 (первая находка выигрывает): нырок режима 3 был
             * выключен с 13.10 днём. Хвост длинной строки теперь пропускается */
            /* 13.10 поздний вечер (7): хвост читается через fgets - релиз берёт файл из программы (release_edits.py, шим загрузчика) */
            { const size_t L = strlen(line);
              if (L > 0 && line[L - 1] != '\n') { char tl[256];
                  while (fgets(tl, sizeof tl, f)) { const size_t T = strlen(tl); if (T > 0 && tl[T - 1] == '\n') break; } } }
            char *h = strchr(line, '#'); if (h) *h = 0;
            char *eq = strchr(line, '='); if (!eq) continue; *eq = 0;
            char *k = line, *v = eq + 1;
            while (*k == ' ' || *k == '\t') k++; for (char *e = k + strlen(k); e > k && (e[-1] == ' ' || e[-1] == '\t'); ) *--e = 0;
            while (*v == ' ' || *v == '\t') v++; for (char *e = v + strlen(v); e > v && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n'); ) *--e = 0;
            if (!*k) continue;
            snprintf(s_lv.k[s_lv.n], sizeof s_lv.k[0], "%s", k); snprintf(s_lv.v[s_lv.n], sizeof s_lv.v[0], "%s", v); s_lv.n++;
            if (strlen(all) + strlen(k) + strlen(v) + 3 < sizeof all) { strcat(all, k); strcat(all, "="); strcat(all, v); strcat(all, " "); }
        }
        fclose(f);
    }
    fprintf(stderr, "strafe live: %s %s%c", f ? "dc_strafe_live.cfg read:" : "no dc_strafe_live.cfg - defaults", all, 10);
}
#ifdef DCME_RELEASE   /* ME aim-walk tuning: end */
#undef GetFileAttributesExA
#pragma pop_macro("GetFileAttributesExA")
#undef FILE
#pragma pop_macro("FILE")
#undef fopen
#pragma pop_macro("fopen")
#undef fgets
#pragma pop_macro("fgets")
#undef fread
#pragma pop_macro("fread")
#undef fclose
#pragma pop_macro("fclose")
#undef _stat64
#pragma pop_macro("_stat64")
#undef _findfirst
#pragma pop_macro("_findfirst")
#undef _findnext
#pragma pop_macro("_findnext")
#undef _findclose
#pragma pop_macro("_findclose")
#endif
/* 12.10 поздно (игрок: «вперёд-влево и вправо - ноги скрещиваются и клипаются, подставь нормальные»): ЗЕРКАЛО клипа - имя
 * с приставкой m (mBL, mR45 ...): клип отражён в системе персонажа (x -> -x, ноги местами), то есть «вправо» = отражённое
 * «влево», которое игрока устраивает. Замер по клипам: у BR колени заходят друг за друга на 188 ед., у BL - 108; у L45 колени
 * сходятся до 21 ед., у R45 - 76; таз у BR развёрнут от прицела на 64°, у соседних направлений 13-41° - смесь в секторе
 * ломалась; у отражённого BL таз -21° (как у её ходьбы). */
/* (12.10 поздно, съёмка ног сзади отодвинутой камерой) на «вправо» чище всего FR набора: таз ровно к камере, колени не
 * заходят друг за друга (минимум 26 ед. между ними), голени сходятся на 1-2 кадрах; зеркало «влево» (mBL) - колени
 * перекрещиваются на 2-3 кадрах из 8. По умолчанию: вправо FR, вперёд-влево mR45, остальное - прежнее. */
#define SL_MIRROR 100
static int sl_clip_by_name(const char *v) {
    if (!v) return -9;
    if (!strcmp(v, "own_fwd")) return -1;
    if (!strcmp(v, "own_back")) return -2;
    for (int i = 0; i < SL_NCLIP; i++) if (!strcmp(v, SL_CLIPS[i].name)) return i;
    if (v[0] == 'm') for (int i = 0; i < SL_NCLIP; i++) if (!strcmp(v + 1, SL_CLIPS[i].name)) return SL_MIRROR + i;
    return -9;
}
static void sl_circle(void) {                     /* 8 направлений через 45°: назад (-2048) ... вперёд (0) ... назад (2048) */
    if (s_sl.nc) return;
    static const char *key[9] = { "dir.B", "dir.BL", "dir.L", "dir.FL", "dir.F", "dir.FR", "dir.R", "dir.BR", "dir.B" };
    /* 13.10.2026 (игрок: «в режиме 2 вправо-назад и влево-назад ноги скрещиваются, клипаются; возьми оригинальные анимации набора,
     * подгони только рост и скорость»): все направления - анимации набора как есть, без зеркал (перенос заново, tools/strafe_mocap:
     * стопы как в записи): вперёд-вправо R45, вбок FR / BR, назад-вправо R135; слева L45, FL / BL, L135. Вбок - ДВА варианта:
     * FR/FL (отстающая нога проходит спереди) - в смеси с диагональю вперёд, BR/BL (нога сзади) - с диагональю назад (dir.R_B,
     * dir.L_B). Смесь «нога спереди» с диагональю назад проводила голени друг сквозь друга (замер зазора: FR+R135 - 4..27 ед.,
     * BR+R135 - 119..125; режим 2 с доворотом кладёт «вправо-назад» как раз между ними). */
    static const char *def[9] = { "own_back", "L135", "FL", "L45", "own_fwd", "R45", "FR", "R135", "own_back" };
    for (int i = 0; i < 9; i++) {
        int c = sl_clip_by_name(sl_lv_str(key[i]));
        if (c == -9) c = sl_clip_by_name(def[i]);
        s_sl.dq[i] = -2048 + 512 * i; s_sl.kd[i] = c;
    }
    { int c = sl_clip_by_name(sl_lv_str("dir.R_B")); s_sl.kv[0] = c != -9 ? c : sl_clip_by_name("BR");
      c = sl_clip_by_name(sl_lv_str("dir.L_B"));     s_sl.kv[1] = c != -9 ? c : sl_clip_by_name("BL"); }
    s_sl.nc = 9;
}
static float sl_smooth(float t) { if (t < 0.f) t = 0.f; if (t > 1.f) t = 1.f; return t * t * (3.f - 2.f * t); }
static float sl_wq(float d) { while (d > 2048.f) d -= 4096.f; while (d < -2048.f) d += 4096.f; return d; }
/* пружина с критическим затуханием на углах/величинах: x к цели T, скорость v, жёсткость om, шаг dt (точное решение) */
static void sl_spring(float *x, float *v, float T, float om, float dt, int ang) {
    float e = *x - T; if (ang) e = sl_wq(e);
    const float ex = expf(-om * dt), c = *v + om * e;
    const float en = (e + c * dt) * ex; *v = (*v - om * c * dt) * ex; *x = T + en;
}
void dc_strafe_spd(float k) { extern uint64_t s_frame_count; s_sl.spdk = k; s_sl.spd_frame = (uint32_t)s_frame_count; }
static float sl_spdk_raw(void) { extern uint64_t s_frame_count; return ((uint32_t)s_frame_count - s_sl.spd_frame <= 3u) ? s_sl.spdk : 0.f; }
/* 12.10 поздно (игрок: «на коротких нажатиях нет интерполяции, рывки, анимации сбрасываются»): доля скорости для ног - не
 * прямо от main.cpp (там она обрывалась в 0, когда стрейф кончался, - ноги прыгали в стойку за такт), а сглаженная копия,
 * не быстрее 8 в секунду (разгон и тормоз main.cpp проходят как есть) */
static float sl_spdk(void) { return s_sl.ks; }
static int sl_seg(float th, float *t) {           /* отрезок круга с направлением th и доля в нём (ширина смеси - blend) */
    sl_circle();
    int i = 0; while (i + 2 < s_sl.nc && th >= (float)s_sl.dq[i + 1]) i++;
    float r = (th - (float)s_sl.dq[i]) / 512.f;
    float b = sl_lv_f("blend", 1.f); if (b < 0.05f) b = 0.05f; if (b > 1.f) b = 1.f;
    /* 12.10 ночь: при полной смеси (blend 1) доли - по прямой: смесь клипов идёт ровно по направлению между ними, поворот ног
     * под шаг остаётся постоянным (сглаженные доли расходились с направлением до ±4° - таз качался при вращении стика) */
    { float u = (r - 0.5f) / b + 0.5f; if (u < 0.f) u = 0.f; if (u > 1.f) u = 1.f; *t = b >= 0.999f ? u : sl_smooth(u); }
    return i;
}
static float sl_back_w(float th) { float t; const int i = sl_seg(th, &t); return (s_sl.kd[i] == -2 ? 1.f - t : 0.f) + (s_sl.kd[i + 1] == -2 ? t : 0.f); }
/* поза ног: [0..2] положение узла 0 (смещение корня), [3..5] таз в мире персонажа (углы), [6..23] локальные углы узлов 9..14 */
static void sl_lerp(const float *a, const float *b, float t, float *o) {
    for (int i = 0; i < 3; i++) o[i] = a[i] + (b[i] - a[i]) * t;
    for (int i = 3; i < 24; i++) o[i] = a[i] + sl_wq(b[i] - a[i]) * t;
}
/* 12.10 ночь (игрок: «каждый раз дрыжки - неровная интерполяция в её позы и между каждой анимацией ходьбы; ноги, таз»): смесь
 * РАЗНЫХ поз (клип с клипом, с её ходьбой, со стойкой прицела, с позой игры) - через кватернионы: каждый сустав идёт кратчайшей
 * дугой с ровной скоростью (slerp). Раньше три угла Эйлера смешивались по отдельности - при больших различиях (шаг вбок и стойка
 * с широко расставленными ногами) кость шла кривой дугой, то быстрее, то медленнее. Соседние кадры одного клипа - как было. */
static void sl_eulf(const float *e, float *m) {                 /* углы Эйлера (кванты, дробные) -> матрица, как ao_euler */
    const float cx = cosf(e[0] * AO_ANG), sx = sinf(e[0] * AO_ANG), cy = cosf(e[1] * AO_ANG), sy = sinf(e[1] * AO_ANG);
    const float cz = cosf(e[2] * AO_ANG), sz = sinf(e[2] * AO_ANG);
    const float rx[9] = {1,0,0, 0,cx,-sx, 0,sx,cx}, ry[9] = {cy,0,sy, 0,1,0, -sy,0,cy}, rz[9] = {cz,-sz,0, sz,cz,0, 0,0,1};
    float t[9]; ao_mul(rx, ry, t); ao_mul(t, rz, m);
}
static void sl_decf(const float *m, float *e) {                 /* матрица -> углы Эйлера (кванты, дробные), как ao_decompose */
    float sy = m[2]; if (sy > 1.f) sy = 1.f; if (sy < -1.f) sy = -1.f;
    e[1] = asinf(sy) / AO_ANG;
    if (fabsf(m[2]) < 0.999999f) { e[0] = atan2f(-m[5], m[8]) / AO_ANG; e[2] = atan2f(-m[1], m[0]) / AO_ANG; }
    else { e[0] = atan2f(m[7], m[4]) / AO_ANG; e[2] = 0.f; }
}
static void sl_m2q(const float *m, float *q) {                  /* матрица -> кватернион (w, x, y, z) */
    const float tr = m[0] + m[4] + m[8];
    if (tr > 0.f) { const float s = sqrtf(tr + 1.f) * 2.f; q[0] = 0.25f * s; q[1] = (m[7] - m[5]) / s; q[2] = (m[2] - m[6]) / s; q[3] = (m[3] - m[1]) / s; }
    else if (m[0] > m[4] && m[0] > m[8]) { const float s = sqrtf(1.f + m[0] - m[4] - m[8]) * 2.f; q[0] = (m[7] - m[5]) / s; q[1] = 0.25f * s; q[2] = (m[1] + m[3]) / s; q[3] = (m[2] + m[6]) / s; }
    else if (m[4] > m[8]) { const float s = sqrtf(1.f + m[4] - m[0] - m[8]) * 2.f; q[0] = (m[2] - m[6]) / s; q[1] = (m[1] + m[3]) / s; q[2] = 0.25f * s; q[3] = (m[5] + m[7]) / s; }
    else { const float s = sqrtf(1.f + m[8] - m[0] - m[4]) * 2.f; q[0] = (m[3] - m[1]) / s; q[1] = (m[2] + m[6]) / s; q[2] = (m[5] + m[7]) / s; q[3] = 0.25f * s; }
}
static void sl_q2m(const float *q, float *m) {
    const float w = q[0], x = q[1], y = q[2], z = q[3];
    m[0] = 1.f - 2.f * (y*y + z*z); m[1] = 2.f * (x*y - w*z);       m[2] = 2.f * (x*z + w*y);
    m[3] = 2.f * (x*y + w*z);       m[4] = 1.f - 2.f * (x*x + z*z); m[5] = 2.f * (y*z - w*x);
    m[6] = 2.f * (x*z - w*y);       m[7] = 2.f * (y*z + w*x);       m[8] = 1.f - 2.f * (x*x + y*y);
}
static void sl_blend(const float *a, const float *b, float t, float *o) {   /* поза ног: корень - по прямой, повороты - slerp */
    if (t <= 0.f) { if (o != a) memcpy(o, a, 24 * sizeof(float)); return; }
    if (t >= 1.f) { if (o != b) memcpy(o, b, 24 * sizeof(float)); return; }
    float r[24];
    for (int i = 0; i < 3; i++) r[i] = a[i] + (b[i] - a[i]) * t;
    for (int j = 0; j < 7; j++) {
        const float *ea = a + 3 + 3 * j, *eb = b + 3 + 3 * j;
        float ma[9], mb[9], qa[4], qb[4], q[4], m[9], e[3];
        sl_eulf(ea, ma); sl_eulf(eb, mb); sl_m2q(ma, qa); sl_m2q(mb, qb);
        float d = qa[0]*qb[0] + qa[1]*qb[1] + qa[2]*qb[2] + qa[3]*qb[3];
        if (d < 0.f) { d = -d; for (int k = 0; k < 4; k++) qb[k] = -qb[k]; }
        float wa = 1.f - t, wb = t;
        if (d < 0.9995f) { const float th = acosf(d), s = sinf(th); wa = sinf((1.f - t) * th) / s; wb = sinf(t * th) / s; }
        float n = 0.f; for (int k = 0; k < 4; k++) { q[k] = qa[k] * wa + qb[k] * wb; n += q[k] * q[k]; }
        n = sqrtf(n); if (n < 1e-8f) n = 1.f; for (int k = 0; k < 4; k++) q[k] /= n;
        sl_q2m(q, m); sl_decf(m, e);
        for (int k = 0; k < 3; k++) { const float lin = ea[k] + sl_wq(eb[k] - ea[k]) * t; r[3 + 3 * j + k] = lin + sl_wq(e[k] - lin); }
    }
    memcpy(o, r, sizeof r);
}
/* нормированная фаза (0 - постановка правой, 0.5 - левой) -> кадр клипа с метками tr, tl из nf */
static float sl_ph2frame(float ph, int tr, int tl, int nf) {
    ph -= floorf(ph);
    const float l1 = (float)(((tl - tr) % nf + nf) % nf), l2 = (float)nf - l1;
    float f = ph < 0.5f ? (float)tr + ph * 2.f * l1 : (float)tl + (ph - 0.5f) * 2.f * l2;
    f -= floorf(f / (float)nf) * (float)nf;
    return f;
}
static float sl_frame2ph(float f, int tr, int tl, int nf) {
    const float l1 = (float)(((tl - tr) % nf + nf) % nf), l2 = (float)nf - l1;
    float a = f - (float)tr; a -= floorf(a / (float)nf) * (float)nf;
    return a < l1 ? 0.5f * a / l1 : 0.5f + 0.5f * (a - l1) / l2;
}
/* зеркало позы ног в системе персонажа (x вправо): корень x -> -x, повороты R -> M R M (M = diag(-1,1,1)) = углы (a,-b,-c),
 * правая нога <-> левая (смещения суставов скелета симметричны) */
static void sl_mirror(float *p) {
    p[0] = -p[0]; p[4] = -p[4]; p[5] = -p[5];
    float t[9]; memcpy(t, p + 6, sizeof t); memcpy(p + 6, p + 15, sizeof t); memcpy(p + 15, t, sizeof t);
    for (int k = 0; k < 6; k++) { p[6 + 3 * k + 1] = -p[6 + 3 * k + 1]; p[6 + 3 * k + 2] = -p[6 + 3 * k + 2]; }
}
static void sl_clip_pose(int c, float ph, float *o) {
    const int mir = c >= SL_MIRROR; if (mir) c -= SL_MIRROR;
    const SlClip *C = &SL_CLIPS[c];
    char key[40]; snprintf(key, sizeof key, "phase.%s%s", mir ? "m" : "", C->name);
    /* у зеркала правая стопа - левая исходного: метки постановки меняются местами */
    float f = sl_ph2frame(ph, mir ? C->td_l : C->td_r, mir ? C->td_r : C->td_l, SL_NF) + sl_lv_f(key, 0.f);
    f -= floorf(f / (float)SL_NF) * (float)SL_NF;
    const int i0 = (int)f % SL_NF, i1 = (i0 + 1) % SL_NF; const float t = f - floorf(f);
    float a[24], b[24];
    for (int i = 0; i < 24; i++) { a[i] = (float)C->f[i0][i]; b[i] = (float)C->f[i1][i]; }
    sl_lerp(a, b, t, o);
    if (mir) sl_mirror(o);
}
static void sl_from_frame(const uint8_t *fr, float *o) {       /* кадр моушена (80 байт): корень + 45 углов -> поза ног */
    int ang[45]; ao_unpack45(fr, ang);
    for (int i = 0; i < 3; i++) o[i] = (float)*(const int16_t *)(fr + 2 * i);
    float L0[9], L8[9], W8[9]; int q[3];
    ao_euler(ang[0], ang[1], ang[2], L0); ao_euler(ang[24], ang[25], ang[26], L8); ao_mul(L0, L8, W8); ao_decompose(W8, q);
    for (int i = 0; i < 3; i++) o[3 + i] = (float)q[i];
    for (int i = 0; i < 18; i++) o[6 + i] = (float)ang[27 + i];
}
static int sl_own_pose(uint8_t *ram, int m, int back, float ph, float *o) {
    if (m < 0 || m >= s_ao_nmot || s_ao_mots[m].nf < 16 || s_ao_mots[m].nf > 64) return 0;
    const int nf = s_ao_mots[m].nf;
    const int tr = back ? SL_OWN_TD_BACK : SL_OWN_TD_FWD, tl = back ? SL_OWN_TDL_BACK : SL_OWN_TDL_FWD;
    float f = sl_ph2frame(ph, tr % nf, tl % nf, nf) + sl_lv_f(back ? "phase.own_back" : "phase.own_fwd", 0.f);
    f -= floorf(f / (float)nf) * (float)nf;
    const int i0 = (int)f % nf, i1 = (i0 + 1) % nf; const float t = f - floorf(f);
    float a[24], b[24];
    sl_from_frame(ram + AP_BLOCK + s_ao_mots[m].data + (uint32_t)i0 * 80u, a);
    sl_from_frame(ram + AP_BLOCK + s_ao_mots[m].data + (uint32_t)i1 * 80u, b);
    sl_lerp(a, b, t, o); return 1;
}
/* ноги шире (игрок: «на вперёд-влево и вправо ноги пересекаются, клипаются одна в другую»): бедро поворачивается наружу
 * вокруг оси «вперёд» персонажа на spread.<имя> (или spread) градусов - стопы расходятся, без скольжения (сдвиг постоянный) */
static void sl_spread(float *p, float deg) {
    if (fabsf(deg) < 0.01f) return;
    float W8[9], W8T[9]; ao_euler((int)lroundf(p[3]) & 4095, (int)lroundf(p[4]) & 4095, (int)lroundf(p[5]) & 4095, W8);
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) W8T[r*3+c] = W8[c*3+r];
    static const float fwd[3] = { 0.f, 0.f, 1.f };
    for (int i = 0; i < 2; i++) {                                  /* 0 - правая (+x, наружу - минус по Rz), 1 - левая */
        float Rz[9], L9[9], t1[9], t2[9], t3[9]; int q[3];
        ao_axis_rot(fwd, i == 0 ? -deg : deg, Rz);
        float *a = p + 6 + i * 9;
        ao_euler((int)lroundf(a[0]) & 4095, (int)lroundf(a[1]) & 4095, (int)lroundf(a[2]) & 4095, L9);
        ao_mul(W8, L9, t1); ao_mul(Rz, t1, t2); ao_mul(W8T, t2, t3); ao_decompose(t3, q);
        for (int c = 0; c < 3; c++) { float d = sl_wq((float)q[c] - a[c]); a[c] += d; }
    }
}
/* поворот позы ног (корень и таз; ноги - от таза) вокруг вертикали персонажа на q квантов, + вправо */
static void sl_yaw_pose(float *p, float q) {
    if (fabsf(q) < 0.5f) return;
    const float an = q * AO_ANG, c = cosf(an), s = sinf(an);
    const float x = p[0], z = p[2]; p[0] = c * x + s * z; p[2] = -s * x + c * z;
    float W8[9], Ry[9], W[9]; int qq[3];
    ao_euler((int)lroundf(p[3]) & 4095, (int)lroundf(p[4]) & 4095, (int)lroundf(p[5]) & 4095, W8);
    ao_euler(0, (int)lroundf(q) & 4095, 0, Ry); ao_mul(Ry, W8, W); ao_decompose(W, qq);
    for (int i = 0; i < 3; i++) p[3 + i] += sl_wq((float)qq[i] - p[3 + i]);
}
/* курс таза позы (кванты, + вправо): куда смотрит его ось «вперёд» */
static float sl_pose_yaw(const float *p) {
    float W[9]; ao_euler((int)lroundf(p[3]) & 4095, (int)lroundf(p[4]) & 4095, (int)lroundf(p[5]) & 4095, W);
    return atan2f(W[2], W[8]) / AO_ANG;
}
/* средний курс таза клипа (по 34 кадрам; зеркальный - после отражения), раз на клип */
static float sl_clip_yaw(int kd) {
    static float y[2][SL_NCLIP]; static int ok[2][SL_NCLIP];
    const int mir = kd >= SL_MIRROR, c = mir ? kd - SL_MIRROR : kd;
    if (c < 0 || c >= SL_NCLIP) return 0.f;
    if (!ok[mir][c]) {
        float cs = 0.f, sn = 0.f;
        for (int k = 0; k < SL_NF; k++) { float p[24]; for (int i = 0; i < 24; i++) p[i] = (float)SL_CLIPS[c].f[k][i];
            if (mir) sl_mirror(p);
            const float a = sl_pose_yaw(p) * AO_ANG; cs += cosf(a); sn += sinf(a); }
        y[mir][c] = atan2f(sn, cs) / AO_ANG; ok[mir][c] = 1;
    }
    return y[mir][c];
}
/* ⭐ 15.12.2026 (игрок: «при ходьбе обычной... ноги с пелвисом, они немного под углом, как будто бы я типа в прицеле стою... возьми
 * нормальный локомоушен для обычной ходьбы Регины»; «при ходьбе звук шагов расходится с анимацией шагов»). От первого лица вне
 * прицела узлом «вперёд» круга ног была её ходьба прицела (M11 набора оружия: таз повёрнут к корпусу на ~10°, корень ниже), а фаза
 * ног шла своим ходом: игра в act 1 играет её обычную ходьбу (ядро, 30 кадров, метки звука шага - кадры 8 и 23), и шаги звучали
 * мимо стоп. Теперь от первого лица её ходьба - та, что играет игра (моушен её записи, ключ на кадр - sl_core_walk): узел «вперёд» -
 * её кадр фазы как есть, постановки стоп - по её стопам (FK: кадр после самого дальнего выноса стопы вперёд); фаза идёт с кадром
 * игры и тянется к нему долей DC_FP_WALK_LOCK (0.5 за такт) - постановки клипов всех направлений приходятся на звук шага. Рост
 * клипов, разворот их таза и ровный корпус на шаге вбок - от её ходьбы (а не от M11). Скорость: вперёд - её родная, клипы и шаг
 * назад - под длину их цикла на её частоте шага (fk * 34 / nf). Пока ноги после ходьбы уходят в стойку - от той же ходьбы. Прицел -
 * как было. DC_FP_NORMAL_WALK=0 - как было. */
static struct { int on, lock, ok, nf, tr, tl, fr, pfr, plock; uint32_t dptr, data, sum, wf; float base_yaw, hdy, t0m[3], w; } s_slc;
/* 15.12 (3): s_slc.w - доля её ходьбы против ходьбы прицела набора (1 - её, 0 - прицела); переход - за DC_FP_WALK_BLEND с */
/* средний курс таза её ходьбы с оружием (моушен wm) - от него отсчитывается разворот таза клипов */
static float sl_base_yaw_set(uint8_t *ram, int wm);
static float sl_base_yaw(uint8_t *ram, int wm) {
    const float ob = sl_base_yaw_set(ram, wm);
    if (!s_slc.on) return ob;                                    /* 15.12: от первого лица - её обычная ходьба (доля w) */
    if (ob < -9000.f || s_slc.w >= 0.999f) return s_slc.base_yaw;
    return ob + sl_wq(s_slc.base_yaw - ob) * s_slc.w;
}
static float sl_base_yaw_set(uint8_t *ram, int wm) {
    if (wm < 0 || wm >= s_ao_nmot || s_ao_mots[wm].nf < 16 || s_ao_mots[wm].nf > 64) return -9999.f;
    if (s_sl.base_m != wm || s_sl.base_key != s_ao_ext.key) {
        float cs = 0.f, sn = 0.f;
        for (int k = 0; k < s_ao_mots[wm].nf; k++) { float p[24]; sl_from_frame(ram + AP_BLOCK + s_ao_mots[wm].data + (uint32_t)k * 80u, p);
            const float a = sl_pose_yaw(p) * AO_ANG; cs += cosf(a); sn += sinf(a); }
        s_sl.base_yaw = atan2f(sn, cs) / AO_ANG; s_sl.base_m = wm; s_sl.base_key = s_ao_ext.key;
    }
    return s_sl.base_yaw;
}
/* таз повернуть на dq квантов вокруг вертикали, бёдра - обратно (их поворот в мире прежний: ноги идут туда же, суставы бёдер
 * сдвигаются на постоянную величину - стопы не скользят) */
static void sl_twist(float *p, float dq) {
    if (fabsf(dq) < 0.5f) return;
    float W8[9], Ry[9], W8n[9], W8nT[9], A[9]; int q[3];
    ao_euler((int)lroundf(p[3]) & 4095, (int)lroundf(p[4]) & 4095, (int)lroundf(p[5]) & 4095, W8);
    ao_euler(0, (int)lroundf(dq) & 4095, 0, Ry); ao_mul(Ry, W8, W8n);
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) W8nT[r*3+c] = W8n[c*3+r];
    ao_mul(W8nT, W8, A);
    for (int i = 0; i < 2; i++) {
        float *a = p + 6 + i * 9; float L[9], t1[9];
        ao_euler((int)lroundf(a[0]) & 4095, (int)lroundf(a[1]) & 4095, (int)lroundf(a[2]) & 4095, L);
        ao_mul(A, L, t1); ao_decompose(t1, q);
        for (int c = 0; c < 3; c++) a[c] += sl_wq((float)q[c] - a[c]);
    }
    ao_decompose(W8n, q); for (int c = 0; c < 3; c++) p[3 + c] += sl_wq((float)q[c] - p[3 + c]);
}
/* 13.10.2026: НОГИ - К ЗАДАННЫМ ЛОДЫЖКАМ (двухзвенный IK, система персонажа). Корень и таз позы уже на месте; колено гнётся вокруг
 * оси X бедра (как у её ходьбы и клипов), бедро - наименьшим поворотом к цели, стопа сохраняет поворот в мире. Им держатся стопы
 * клипа на месте, когда таз доворачивается (pelvis_twist - раньше стопы уезжали с бёдрами на ±30 ед.) и когда корень опускается
 * под рост её ходьбы с другим оружием. */
static void sl_leg_points(const float *p, float A[2][3]) {      /* лодыжки позы */
    float W8[9]; sl_eulf(p + 3, W8);
    const float P8[3] = { p[0], p[1] - 7.f, p[2] };
    for (int s = 0; s < 2; s++) {
        const float *o = p + 6 + 9 * s;
        float L9[9], L10[9], W9[9], W10[9], v[3], H[3], K[3];
        sl_eulf(o, L9); sl_eulf(o + 3, L10);
        ao_mv(W8, AO_BONES[9 + 3 * s].off, v); for (int i = 0; i < 3; i++) H[i] = P8[i] + v[i];
        ao_mul(W8, L9, W9); ao_mv(W9, AO_BONES[10 + 3 * s].off, v); for (int i = 0; i < 3; i++) K[i] = H[i] + v[i];
        ao_mul(W9, L10, W10); ao_mv(W10, AO_BONES[11 + 3 * s].off, v); for (int i = 0; i < 3; i++) A[s][i] = K[i] + v[i];
    }
}
static void sl_leg_ik(float *p, const float A[2][3]) {
    float W8[9], W8T[9]; sl_eulf(p + 3, W8); ao_tr(W8, W8T);
    const float P8[3] = { p[0], p[1] - 7.f, p[2] };
    for (int s = 0; s < 2; s++) {
        float *o = p + 6 + 9 * s;
        float L9[9], L10[9], L11[9], W9[9], W10[9], W11[9], v[3], H[3];
        sl_eulf(o, L9); sl_eulf(o + 3, L10); sl_eulf(o + 6, L11);
        ao_mv(W8, AO_BONES[9 + 3 * s].off, v); for (int i = 0; i < 3; i++) H[i] = P8[i] + v[i];
        ao_mul(W8, L9, W9); ao_mul(W9, L10, W10); ao_mul(W10, L11, W11);
        const float *k = AO_BONES[10 + 3 * s].off; float u[3]; ao_mv(L10, AO_BONES[11 + 3 * s].off, u);
        const float dv[3] = { A[s][0] - H[0], A[s][1] - H[1], A[s][2] - H[2] };
        const float d = sqrtf(dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2]); if (d < 1.f) continue;
        /* сгиб колена: |k + Rx(dl) u| = d  ->  a cos(dl) + b sin(dl) = c */
        const float kk = k[0] * k[0] + k[1] * k[1] + k[2] * k[2], uu = u[0] * u[0] + u[1] * u[1] + u[2] * u[2];
        const float c = (d * d - kk - uu) * 0.5f - k[0] * u[0];
        const float a = k[1] * u[1] + k[2] * u[2], b = k[2] * u[1] - k[1] * u[2];
        const float rr = sqrtf(a * a + b * b); if (rr < 1e-3f) continue;
        float cc = c / rr; if (cc > 1.f) cc = 1.f; if (cc < -1.f) cc = -1.f;
        const float ph = atan2f(b, a), al = acosf(cc);
        float d1 = ph + al, d2 = ph - al;
        while (d1 > 3.14159265f) d1 -= 6.2831853f; while (d1 < -3.14159265f) d1 += 6.2831853f;
        while (d2 > 3.14159265f) d2 -= 6.2831853f; while (d2 < -3.14159265f) d2 += 6.2831853f;
        const float dl = fabsf(d1) < fabsf(d2) ? d1 : d2;
        const float cs = cosf(dl), sn = sinf(dl);
        const float Rx[9] = { 1.f, 0.f, 0.f, 0.f, cs, -sn, 0.f, sn, cs };
        float L10n[9], t[3], vw[3]; ao_mul(Rx, L10, L10n);
        ao_mv(L10n, AO_BONES[11 + 3 * s].off, t); for (int i = 0; i < 3; i++) t[i] += k[i];
        ao_mv(W9, t, vw);
        const float nv = sqrtf(vw[0] * vw[0] + vw[1] * vw[1] + vw[2] * vw[2]); if (nv < 1.f) continue;
        const float a1[3] = { vw[0] / nv, vw[1] / nv, vw[2] / nv }, b1[3] = { dv[0] / d, dv[1] / d, dv[2] / d };
        float Rm[9], W9n[9], L9n[9], W10n[9], W10nT[9], L11n[9];
        sf_rmin(a1, b1, Rm); ao_mul(Rm, W9, W9n); ao_mul(W8T, W9n, L9n); ao_mul(W9n, L10n, W10n); ao_tr(W10n, W10nT); ao_mul(W10nT, W11, L11n);
        const float *Ls[3] = { L9n, L10n, L11n };
        for (int j = 0; j < 3; j++) { float e[3]; sl_decf(Ls[j], e); for (int c3 = 0; c3 < 3; c3++) o[3 * j + c3] += sl_wq(e[c3] - o[3 * j + c3]); }
    }
}
/* 13.10.2026 (игрок: «с пистолетом ты подогнал - на чужих анимациях Регина не выше; с дробовиком, гранатомётом, пистолетом в двух
 * руках - привстаёт; выровняй по росту оригинальных, во всех режимах с чужими анимациями»): клипы подогнаны по высоте корня к её
 * ходьбе с пистолетом (SL_REF_Y); с другим оружием её ходьба ниже (дробовик M18: корень -1094 против -1115, стойки -1075) - корень
 * клипа опускается на разницу средних высот корня её ходьбы с этим оружием, ноги - IK к прежним стопам. height_fit 0 - выкл. */
static float sl_height_dy_set(uint8_t *ram, int wm);
static float sl_height_dy(uint8_t *ram, int wm) {
    const float oh = sl_height_dy_set(ram, wm);
    if (!s_slc.on) return oh;                                    /* 15.12: от первого лица - рост её обычной ходьбы (доля w) */
    return oh + (s_slc.hdy * sl_lv_f("height_fit", 1.f) - oh) * s_slc.w;
}
static float sl_height_dy_set(uint8_t *ram, int wm) {
    if (wm < 0 || wm >= s_ao_nmot || s_ao_mots[wm].nf < 16 || s_ao_mots[wm].nf > 64) return 0.f;
    if (!s_sl.hdy_ok || s_sl.hdy_m != wm || s_sl.hdy_key != s_ao_ext.key) {
        float sy = 0.f;
        for (int k = 0; k < s_ao_mots[wm].nf; k++) sy += (float)*(const int16_t *)(ram + AP_BLOCK + s_ao_mots[wm].data + (uint32_t)k * 80u + 2u);
        sy /= (float)s_ao_mots[wm].nf;
        s_sl.hdy = sy - (float)SL_REF_Y; s_sl.hdy_m = wm; s_sl.hdy_key = s_ao_ext.key; s_sl.hdy_ok = 1;
        fprintf(stderr, "aimwalk: strafe legs height - her walk M%02d root %.0f, the set's clips are fitted to %d: %s by %.0f%c",
                wm, sy, SL_REF_Y, s_sl.hdy >= 0.f ? "lowered" : "raised", fabsf(s_sl.hdy), 10);
    }
    return s_sl.hdy * sl_lv_f("height_fit", 1.f);
}
static float sl_core_lockk(void) {
    static float k = -1.f;
    if (k < 0.f) { const char *e = getenv("DC_FP_WALK_LOCK"); k = e ? (float)atof(e) : 0.5f; if (k < 0.f) k = 0.f; if (k > 1.f) k = 1.f; }
    return k;
}
static float sl_core_blend_s(void) {
    static float s = -1.f;
    if (s < 0.f) { const char *e = getenv("DC_FP_WALK_BLEND"); s = e ? (float)atof(e) : 0.25f; if (s < 0.01f) s = 0.01f; }
    return s;
}
static int sl_core_en(void) {
    static int en = -1;
    if (en < 0) { const char *e = getenv("DC_FP_NORMAL_WALK"); en = (e && *e == '0') ? 0 : 1;
                  fprintf(stderr, "first person walk: %s (DC_FP_NORMAL_WALK=%d); the leg phase follows the game's frame, pulled %.2f per "
                                  "tick (DC_FP_WALK_LOCK), to the aim walk and back over %.2f s (DC_FP_WALK_BLEND)%c",
                                  en ? "her own walk that the game plays, the strafe clips around it"
                                  : "the aim walk of her weapon set, as before", en, sl_core_lockk(), sl_core_blend_s(), 10); }
    return en;
}
static uint32_t sl_core_sum(const uint8_t *ram, uint32_t data) { uint32_t s = 0; for (uint32_t i = 0; i < 80u; i++) s = s * 31u + ram[data + i]; return s; }
/* её ходьба, которую игра играет сейчас (act 1): запись моушена проверяется, ходьба изучается раз на моушен; 1 - s_slc.fr = кадр игры.
 * 15.12 (2) (прогон fw_new): в первый такт шага игра ещё играет стойку (20 кадров, обе стопы ставятся в одном кадре), после прицела
 * такт - ходьбу прицела набора (M11): их брало за её ходьбу - перечитывалось и писалось в журнал на каждом старте шага, фаза на такт
 * шла по сломанной разметке. Теперь её ходьба - моушен, где стопы ставятся через полцикла (+-1/6), и не ходьба прицела набора
 * (M wm, wm+1); отвергнутый запоминается (8 записей, причина в журнале один раз), узнанная ходьба остаётся. */
static int sl_core_walk(uint8_t *ram, int wm) {
    const uint32_t dptr = lad_u32(ram, 0xB92FCu), data = dptr & 0x1FFFFFu, keys = lad_u32(ram, 0xB92E4u) & 0x1FFFFFu;
    if (keys < 0x10008u || keys + 0x108u > 0x200000u || data < 0x10000u || data + 64u * 80u > 0x200000u) return 0;
    if (lad_u32(ram, keys - 8u) != dptr) return 0;                       /* заголовок моушена: [данные][число ключей - 1][ключи] */
    const uint32_t cnt = lad_u32(ram, keys - 4u);
    if (cnt < 15u || cnt > 63u) return 0;
    const int nf = (int)cnt + 1;
    const uint32_t cur = lad_u32(ram, 0xB92E0u) & 0x1FFFFFu;
    if (cur < data || (cur - data) % 80u != 0u || (cur - data) / 80u >= (uint32_t)nf) return 0;
    const uint32_t sum = sl_core_sum(ram, data);
    if (!(s_slc.ok == 1 && s_slc.dptr == dptr && s_slc.sum == sum)) {
        static uint32_t rj_d[8], rj_s[8]; static int rj_n = 0;
        for (int i = 0; i < 8; i++) if (rj_d[i] == dptr && rj_s[i] == sum) return 0;
        char why[96]; why[0] = 0;
        for (int i = 0; i < nf && !why[0]; i++) if (ram[keys + 4u * (uint32_t)i + 1u] != (uint8_t)i) snprintf(why, sizeof why, "no key per frame (key %d)", i);
        for (int m = wm; m <= wm + 1 && !why[0]; m++)
            if (m >= 0 && m < s_ao_nmot && ((AP_BLOCK + s_ao_mots[m].data) & 0x1FFFFFu) == data)
                snprintf(why, sizeof why, "the aim walk M%02d of her weapon set", m);
        float zr = -1e9f, zl = -1e9f, cs = 0.f, sn = 0.f, sy = 0.f, tc[3] = { 0.f, 0.f, 0.f }, ts[3] = { 0.f, 0.f, 0.f };
        int kr = 0, kl = 0;
        if (!why[0]) for (int k = 0; k < nf; k++) {
            const uint8_t *f = ram + data + (uint32_t)k * 80u;
            int ang[45]; ao_unpack45(f, ang);
            float W[15][9], P[15][3]; ao_fk(ang, W, P);
            const float rz = (float)*(const int16_t *)(f + 4);
            if (P[11][2] + rz > zr) { zr = P[11][2] + rz; kr = k; }          /* правая стопа дальше всего вперёд */
            if (P[14][2] + rz > zl) { zl = P[14][2] + rz; kl = k; }
            float p[24]; sl_from_frame(f, p); const float a = sl_pose_yaw(p) * AO_ANG; cs += cosf(a); sn += sinf(a);
            sy += (float)*(const int16_t *)(f + 2);
            for (int c = 0; c < 3; c++) { tc[c] += cosf((float)ang[c] * AO_ANG); ts[c] += sinf((float)ang[c] * AO_ANG); }
        }
        const int tr = (kr + 1) % nf, tl = (kl + 1) % nf, dd = ((tl - tr) % nf + nf) % nf;   /* постановка - кадр после выноса */
        if (!why[0] && abs(2 * dd - nf) * 3 > nf) snprintf(why, sizeof why, "not a walk - the feet go down at frames %d and %d", tr, tl);
        if (why[0]) { rj_d[rj_n] = dptr; rj_s[rj_n] = sum; rj_n = (rj_n + 1) & 7;
                      fprintf(stderr, "first person walk: the motion %08X (%d frames) is not her walk - %s%c", dptr, nf, why, 10);
                      return 0; }
        s_slc.dptr = dptr; s_slc.sum = sum; s_slc.data = data; s_slc.nf = nf; s_slc.tr = tr; s_slc.tl = tl;
        s_slc.base_yaw = atan2f(sn, cs) / AO_ANG;
        s_slc.hdy = sy / (float)nf - (float)SL_REF_Y;
        for (int c = 0; c < 3; c++) s_slc.t0m[c] = atan2f(ts[c], tc[c]) / AO_ANG;
        char fl[64]; int nfl = 0; fl[0] = 0;
        for (int i = 0; i < nf && nfl < 56; i++) if (ram[keys + 4u * (uint32_t)i + 3u]) nfl += snprintf(fl + nfl, sizeof fl - (size_t)nfl, " %d", i);
        s_slc.ok = 1;
        fprintf(stderr, "first person walk: her walk %08X, %d frames, feet down at frames %d (right) and %d (left), step sounds at "
                        "frames%s; pelvis %.1f deg, root %.0f (the clips %s by %.0f)%c", dptr, nf, s_slc.tr, s_slc.tl, nfl ? fl : " none",
                s_slc.base_yaw * 360.f / 4096.f, sy / (float)nf, s_slc.hdy >= 0.f ? "lowered" : "raised", fabsf(s_slc.hdy), 10);
    }
    s_slc.fr = (int)((cur - data) / 80u);
    return 1;
}
static int sl_core_pose(uint8_t *ram, float ph, float *o) {      /* её ходьба в кадре фазы (без поворота таза и подгонки роста) */
    const int nf = s_slc.nf;
    float f = sl_ph2frame(ph, s_slc.tr, s_slc.tl, nf);
    const int i0 = (int)f % nf, i1 = (i0 + 1) % nf; const float t = f - floorf(f);
    float a[24], b[24];
    sl_from_frame(ram + s_slc.data + (uint32_t)i0 * 80u, a);
    sl_from_frame(ram + s_slc.data + (uint32_t)i1 * 80u, b);
    sl_lerp(a, b, t, o); return 1;
}
static float sl_own_mean_yaw(uint8_t *ram, int m);
/* 15.12 (2): средняя высота корня моушена набора (Y вниз) */
static float sl_own_mean_root(uint8_t *ram, int m) {
    static float y = 0.f; static int ym = -1; static uint32_t yk = 0;
    if (m < 0 || m >= s_ao_nmot || s_ao_mots[m].nf < 16 || s_ao_mots[m].nf > 64) return -9999.f;
    if (ym != m || yk != s_ao_ext.key) {
        float s = 0.f;
        for (int k = 0; k < s_ao_mots[m].nf; k++) s += (float)*(const int16_t *)(ram + AP_BLOCK + s_ao_mots[m].data + (uint32_t)k * 80u + 2u);
        y = s / (float)s_ao_mots[m].nf; ym = m; yk = s_ao_ext.key;
    }
    return y;
}
static float sl_fwd_w(float th) { float t; const int i = sl_seg(th, &t); return (s_sl.kd[i] == -1 ? 1.f - t : 0.f) + (s_sl.kd[i + 1] == -1 ? t : 0.f); }
static int sl_node_pose(uint8_t *ram, int kd, int wm, float ph, float *o) {
    if (kd >= 0) { sl_clip_pose(kd, ph, o);
                   const int mir = kd >= SL_MIRROR;
                   char key[40]; snprintf(key, sizeof key, "spread.%s%s", mir ? "m" : "", SL_CLIPS[mir ? kd - SL_MIRROR : kd].name);
                   sl_spread(o, sl_lv_f(key, sl_lv_f("spread", 0.f)));
                   float A0[2][3]; sl_leg_points(o, A0);                   /* 13.10: стопы клипа держатся на месте (ниже - IK) */
                   /* 12.10 ночь (игрок: «таз слишком сильно закручиваешь»): свой разворот таза клипа относительно её ходьбы
                    * (у шага вбок набора - до 43°) - долей pelvis_twist (0.4; 1 - как в клипе), качание таза в шаге - как есть */
                   /* 13.10: доля - по анимации (pelvis_twist.<имя>, иначе общая); у BL (влево, нога сзади) доворот таза при стопах на
                    * месте сводит колени (зазор бёдер: как в записи 116, при 0.4 - 48) - у неё таз почти как в записи (0.9: 106) */
                   { char tk[40]; snprintf(tk, sizeof tk, "pelvis_twist.%s%s", mir ? "m" : "", SL_CLIPS[mir ? kd - SL_MIRROR : kd].name);
                     const float twd = (!mir && !strcmp(SL_CLIPS[kd].name, "BL")) ? 0.9f : sl_lv_f("pelvis_twist", 0.4f);
                     const float tw = sl_lv_f(tk, twd), base = sl_base_yaw(ram, wm);
                     if (tw < 0.999f && base > -9000.f) sl_twist(o, -(1.f - tw) * sl_wq(sl_clip_yaw(kd) - base)); }
                   o[1] += sl_height_dy(ram, wm);                         /* 13.10: рост - под ходьбу текущего оружия (Y вниз) */
                   if (sl_lv_f("foot_lock", 1.f) != 0.f) sl_leg_ik(o, A0);
                   return 1; }
    if (kd == -1 && s_slc.on) {                                   /* 15.12: от первого лица вперёд - её обычная ходьба */
        if (s_slc.w >= 0.999f) return sl_core_pose(ram, ph, o);
        float a[24], c[24];                                         /* 15.12 (3): вход в прицел и выход - смесь с ходьбой прицела */
        if (!sl_own_pose(ram, wm, 0, ph, a)) return sl_core_pose(ram, ph, o);
        sl_core_pose(ram, ph, c); sl_blend(a, c, s_slc.w, o); return 1;
    }
    /* 15.12 (2): назад - ходьба прицела набора назад (M12): её таз повёрнут, как в прицеле (прогон fw_new: -18 от корпуса). При её
     * ходьбе таз - к курсу её ходьбы (pelvis_twist.own_back, 0 - полностью), корень - на рост её ходьбы, стопы - на месте (IK), как
     * у клипов */
    if (kd == -2 && s_slc.on) {
        if (!sl_own_pose(ram, wm + 1, 1, ph, o)) return 0;
        float A0[2][3]; sl_leg_points(o, A0);
        const float my = sl_own_mean_yaw(ram, wm + 1), ry = sl_own_mean_root(ram, wm + 1), tw = sl_lv_f("pelvis_twist.own_back", 0.f);
        const float dq = my > -9000.f ? -(1.f - tw) * sl_wq(my - s_slc.base_yaw) : 0.f;
        const float dy = ry > -9000.f ? (s_slc.hdy + (float)SL_REF_Y - ry) * sl_lv_f("height_fit", 1.f) : 0.f;
        if (tw < 0.999f) sl_twist(o, dq * s_slc.w);
        o[1] += dy * s_slc.w;
        if (sl_lv_f("foot_lock", 1.f) != 0.f) sl_leg_ik(o, A0);
        { static uint32_t ld = 0; static int lm = -1; if (ld != s_slc.dptr || lm != wm + 1) { ld = s_slc.dptr; lm = wm + 1;
            fprintf(stderr, "first person walk: the back step M%02d - pelvis turned %.1f deg to her walk's course, root %s by %.0f%c",
                    wm + 1, dq * 360.f / 4096.f, dy >= 0.f ? "lowered" : "raised", fabsf(dy), 10); } }
        return 1;
    }
    return kd == -1 ? sl_own_pose(ram, wm, 0, ph, o) : sl_own_pose(ram, wm + 1, 1, ph, o);
}
/* 13.10 поздний вечер (5): средний курс таза позы узла круга (кванты, система персонажа, + вправо) - как его строит sl_node_pose:
 * у клипа набора - курс её ходьбы плюс доля pelvis_twist его разворота, у её ходьбы вперёд и назад - их собственный средний */
static float sl_own_mean_yaw(uint8_t *ram, int m) {
    static float y = 0.f; static int ym = -1; static uint32_t yk = 0;
    if (m < 0 || m >= s_ao_nmot || s_ao_mots[m].nf < 16 || s_ao_mots[m].nf > 64) return -9999.f;
    if (ym != m || yk != s_ao_ext.key) {
        float cs = 0.f, sn = 0.f;
        for (int k = 0; k < s_ao_mots[m].nf; k++) { float p[24]; sl_from_frame(ram + AP_BLOCK + s_ao_mots[m].data + (uint32_t)k * 80u, p);
            const float a = sl_pose_yaw(p) * AO_ANG; cs += cosf(a); sn += sinf(a); }
        y = atan2f(sn, cs) / AO_ANG; ym = m; yk = s_ao_ext.key;
    }
    return y;
}
static float sl_node_mean_yaw(uint8_t *ram, int kd, int wm) {
    const float base = sl_base_yaw(ram, wm);
    if (base < -9000.f) return 0.f;
    if (kd == -2) { const float yb = sl_own_mean_yaw(ram, wm + 1); return yb < -9000.f ? base : yb; }
    if (kd < 0) return base;
    const int mir = kd >= SL_MIRROR; const char *nm = SL_CLIPS[mir ? kd - SL_MIRROR : kd].name;
    char tk[40]; snprintf(tk, sizeof tk, "pelvis_twist.%s%s", mir ? "m" : "", nm);
    const float tw = sl_lv_f(tk, (!mir && !strcmp(nm, "BL")) ? 0.9f : sl_lv_f("pelvis_twist", 0.4f));
    const float cy = sl_clip_yaw(kd);
    return tw < 0.999f ? base + tw * sl_wq(cy - base) : cy;
}
static void sl_live_pose(const uint8_t *ram, float *o) {       /* как её построила игра (свежие локальные матрицы на входе) */
    const int16_t *rp = (const int16_t *)(ram + LAD_NODE0 + 68u);
    for (int i = 0; i < 3; i++) o[i] = (float)rp[i];
    float L0[9], L8[9], W8[9]; int q[3];
    sf_load((const int16_t *)(ram + AP_NODES), L0); sf_load((const int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * 8u), L8);
    ao_mul(L0, L8, W8); ao_decompose(W8, q); for (int i = 0; i < 3; i++) o[3 + i] = (float)q[i];
    for (int b = 9; b <= 14; b++) { float L[9]; sf_load((const int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)b), L);
        ao_decompose(L, q); for (int i = 0; i < 3; i++) o[6 + (b - 9) * 3 + i] = (float)q[i]; }
}
static void sl_apply(uint8_t *ram, const float *p) {
    int16_t *rp = (int16_t *)(ram + LAD_NODE0 + 68u);
    for (int k = 0; k < 3; k++) s_sf.rsaved[k] = rp[k];
    for (int k = 0; k < 3; k++) rp[k] = (int16_t)lroundf(p[k]);
    for (int k = 0; k < 3; k++) s_sf.rwrote[k] = rp[k];
    s_sf.rapplied = 1;
    float L0[9], L0T[9], W8[9], L8[9];
    sf_load((const int16_t *)(ram + AP_NODES), L0);
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) L0T[r*3+c] = L0[c*3+r];
    ao_euler((int)lroundf(p[3]) & 4095, (int)lroundf(p[4]) & 4095, (int)lroundf(p[5]) & 4095, W8); ao_mul(L0T, W8, L8);
    int16_t *P8 = (int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * 8u);
    memcpy(s_sf.psaved, P8, sizeof s_sf.psaved); sf_store(L8, P8); memcpy(s_sf.pwrote, P8, sizeof s_sf.pwrote); s_sf.papplied = 1;
    for (int i = 0; i < 2; i++) for (int j = 0; j < 3; j++) {
        int16_t *Ln = (int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)(9 + 3 * i + j));
        memcpy(s_sf.gsaved[i][j], Ln, sizeof s_sf.gsaved[i][j]);
        float L[9]; const float *a = p + 6 + (i * 3 + j) * 3;
        ao_euler((int)lroundf(a[0]) & 4095, (int)lroundf(a[1]) & 4095, (int)lroundf(a[2]) & 4095, L); sf_store(L, Ln);
        memcpy(s_sf.gwrote[i][j], Ln, sizeof s_sf.gwrote[i][j]);
    }
    s_sf.gapplied = 1;
}
/* СКОРОСТЬ - ИГРЕ ДО ШАГА (12.10 поздно, рывки в сессии игрока 21:37): поправка шага на отрисовке шла ПОСЛЕ камеры, камера
 * видела шаг игры, а Регина стояла по-нашему - на нажатии/отпускании она прыгала в кадре на 4-10°, на развороте камера уезжала
 * на ~9 см. Теперь шаг игры за такт (0xB92D0 - корень моушена за кадр, его пишет анимация перед шагом) масштабируется в самой
 * записи (memory.c dc_speed_spike): игра делает уже наш шаг - с коллизией, камера и картинка видят одно место. */
int dc_strafe_speed_scale(int v, int *out) {
    extern uint64_t s_frame_count;
    s_sl.v_game = v; s_sl.v_have = 1;                          /* игра пишет скорость не каждый такт - её значение помним */
    if ((uint32_t)s_frame_count - s_sl.k_frame > 4u) return 0;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram || ram[0xB92C8] != 1) return 0;
    *out = (int)lroundf((float)v * s_sl.k); s_sl.v_owned = 1;
    return 1;
}
/* корпус, нарисованный стрейфом (курс на перекрестие), пока стрейф рисуется - для камеры (memory.c): её точка слежения - тело
 * столкновений 0xB93C8, оно на ~36 позади и ~10 левее по курсу ЛОГИКИ; в режиме 1 курс логики - направление шага, и камера
 * уезжала вбок при каждой смене направления (опыт: курс на месте поворачивается - точка обегает Регину) */
/* остановка стрейфа: игра ещё 2-3 такта двигает её шагом остановки (до 90 ед.), уже по курсу на прицел, - место держится
 * (memory.c, до камеры: камера и картинка видят одно место), пока наши ноги стоят в стойке */
int dc_strafe_hold_pos(int *x, int *z) {
    uint8_t *ram = memory_get_ram_ptr();
    if (s_sl.hold <= 0 || !ram || ram[0xB92C8] != 1 || ram[0xB92C9] != 6 || ram[0xB92CA] == 5) return 0;
    *x = s_sl.hold_x; *z = s_sl.hold_z; return 1;
}
int dc_strafe_body_yaw(int *yaw) {
    extern uint64_t s_frame_count;
    if ((uint32_t)s_frame_count - s_sf.frame > 3u) return 0;
    *yaw = s_sf.aim_q & 4095; return 1;
}
static void sl_legs(uint8_t *ram, int fresh) {
    extern uint64_t s_frame_count; const uint32_t fr = (uint32_t)s_frame_count;
    sl_live_poll();
    const int sub = ram[0xB92CA], act = ram[0xB92C9];
    /* 14.12.2026: от первого лица вне прицела (main.cpp, ветка после прицела) её ходьба (act 1) - шаг стрейфа, как походка с
     * оружием (sub 5) в прицеле; бег (act 5) - её ноги */
    extern int dc_fp_active(void);
    const int fpn = dc_fp_active() && act != 6;
    const int step_sub = fpn ? (act == 1) : (sub == 5);
    const float thb = sl_wq((float)(((s_sf.legs_q - s_sf.aim_q + 2048) & 4095) - 2048));   /* движение от корпуса, + вправо */
    /* 12.10 ночь (игрок: «перебираешь направления или крутишь стик - таз бесится, рывки и дрожание»): при узкой смеси (0.5) клип
     * на каждых 45° менялся за 2-3 такта, а поворот ног под шаг прыгал от -12° до +12°. Теперь направление на круге клипов - от
     * «камеры» (корпус минус смещение перекрестия, main.cpp dc_strafe_legs_frame): клавиши попадают ровно в узлы круга - на них
     * чистый клип и при широкой смеси (blend 1), стик меняет клип плавно, ноги довёрнуты на постоянные ~10°. legs_cam 0 - как было */
    const float daim = sl_lv_f("legs_cam", 1.f) != 0.f ? (float)s_sf.lf_q : 0.f;
    const float thq = sl_wq(thb + daim);
    /* 1. её походка в наборе оружия (как у режима 3): моушен ходьбы и фаза по кадру, который играет игра */
    int wm = -1;
    if (m3_pose(ram)) wm = s_m3.learned ? s_m3.walk_m : s_ao_ext.mot[0] - 4;
    /* 15.12.2026: от первого лица её ходьба - та, что играет игра (выше, s_slc): узнана - узел «вперёд», рост, таз и корпус от неё;
     * пока игра играет её (act 1) - фаза за кадром игры */
    s_slc.on = 0; s_slc.lock = 0;
    { int want = 0;                                                  /* 1 - её ходьба, 2 - прицел (к ходьбе прицела), 0 - сразу без неё */
      if (dc_fp_active() && wm >= 0 && sl_core_en()) {
          if (fpn && act == 1 && sl_core_walk(ram, wm)) s_slc.lock = 1;
          if (s_slc.ok == 1 && sl_core_sum(ram, s_slc.data) == s_slc.sum) want = fpn ? 1 : 2; else s_slc.lock = 0;
      }
      /* 15.12 (3) (прогон fw_sg): вход в прицел менял узел «вперёд» с её ходьбы на ходьбу прицела разом - с дробовиком корпус
       * проседал на 6 см за кадр (с пистолетом на 3.4). Теперь доля w идёт к 0 в прицеле и к 1 вне его за DC_FP_WALK_BLEND с */
      if (!want) s_slc.w = 0.f;
      else {
          const float tg = want == 1 ? 1.f : 0.f;
          const uint32_t dfw = s_slc.wf ? fr - s_slc.wf : 2u;
          const float st = (float)(dfw > 8u ? 8u : dfw) / 60.f / sl_core_blend_s();
          if (s_slc.w < tg) { s_slc.w += st; if (s_slc.w > tg) s_slc.w = tg; }
          else if (s_slc.w > tg) { s_slc.w -= st; if (s_slc.w < tg) s_slc.w = tg; }
      }
      s_slc.wf = fr;
      s_slc.on = s_slc.w > 0.001f;
      if (!s_slc.on) s_slc.lock = 0;
    }
    float dt = 0.f;
    if (fr != s_sl.frame) {
        const uint32_t df = s_sl.frame ? fr - s_sl.frame : 2u; s_sl.frame = fr;
        dt = (float)(df > 8u ? 8u : df) / 60.f;
        /* доля скорости ног: пока шаг идёт (main.cpp присылает долю - разгон, торможение перед разворотом) - не быстрее 8 в
         * секунду, ноги успевают за торможением и разворачиваются уже в стойке; шаг кончился - к стойке не быстрее stance_rate
         * (4 - за ~0.25 с, ровно) */
        /* 12.10 ночь (быстрое нажатие в обратную сторону - ноги ещё наполовину шли прежним шагом и прокручивались на 180° через
         * задние клипы уже на ходу, рывки до 26°): разворот направления ног больше 100° - сначала ноги к стойке (доля скорости
         * к нулю, шаг игры тоже), там направление сменяется сразу, потом разгон по новому. */
        const int walking = fresh && step_sub;
        /* 13.10 день (3), режим 3: и когда поза ждёт на боку смены варианта, а направление ушло от бока дальше m3_wait_dip (30°) -
         * ноги тормозят, как на развороте (ниже, в конце позы на круге): ожидание кончается фазой шага или стойкой, поворот ног не
         * растёт (было: назад-влево -> назад ждало до 0.8 с, поворот ног до 90°, таз на 112° от корпуса). Смена варианта вне своей
         * фазы шага (пробовал) проводит голени друг сквозь друга (зазор 0). Тормоз - только пока смена не началась (vwd), направление
         * ног стоит, пока она не кончилась (vw) */
        const int flip = walking && s_sl.init && (fabsf(sl_wq(thq - s_sl.th)) > 1138.f || s_sl.vwd);
        if (walking && s_sl.vwd) s_sl.dipk = 1;
        else if (!walking || s_sl.ks >= sl_lv_f("m3_wait_speed", 0.5f) || fabsf(sl_wq(thq - s_sl.th)) > 1138.f) s_sl.dipk = 0;
        /* 13.10 ночь (игрок: «в 1 быстро перебираешь направления - резкие переходы, анимация сбивается»): разворот ног нырял в
         * стойку за 2 такта, не доходил до неё (смена стороны при 10% шага) и за 2 такта выныривал - рывки 15-25°. Теперь вниз -
         * flip_rate (4 в секунду), сторона меняется в стойке (доля шага 3%), разгон - не быстрее rise_rate (5 в секунду). */
        { const int spd_fresh = (uint32_t)s_frame_count - s_sl.spd_frame <= 3u;
          const float sr = sl_lv_f("stance_rate", 4.f), rr = sl_lv_f("rise_rate", 4.f), fr4 = sl_lv_f("flip_rate", 4.f);
          const float tgt = flip ? 0.f : sl_spdk_raw();
          const float rate = flip ? fr4 : (!spd_fresh ? sr : (tgt > s_sl.ks ? rr : (sr > 8.f ? sr : 8.f)));
          const float lim = dt * rate;
          if (s_sl.ks < tgt - lim) s_sl.ks += lim; else if (s_sl.ks > tgt + lim) s_sl.ks -= lim; else s_sl.ks = tgt; }
        /* фаза - СВОЯ и непрерывная: шагает с долей скорости (стопы не скользят на разгоне и торможении); игра на каждом новом
         * нажатии начинает свою ходьбу с одного кадра - раньше фаза прыгала туда же и анимация «сбрасывалась». К фазе походки
         * игры она лишь мягко подтягивается, когда впереди её родная ходьба (корпус игры в такт ногам). */
        /* 15.12.2026: от первого лица, пока игра играет её ходьбу, - фаза идёт с кадром игры и тянется к нему (звук шага - по
         * меткам её кадров); со стойки (ноги ещё в стойке) - сразу на кадр игры; иначе - как было, своим ходом */
        if (s_slc.lock) {
            const int nfc = s_slc.nf; int dfr = ((s_slc.fr - s_slc.pfr) % nfc + nfc) % nfc;
            const float tph = sl_frame2ph((float)s_slc.fr, s_slc.tr, s_slc.tl, nfc);
            if (!s_sl.init || sl_smooth(s_sl.ks) < 0.1f) s_sl.phi = tph;
            else {
                if (s_slc.plock && dfr <= 3) s_sl.phi += (float)dfr / (float)nfc;
                float e = tph - s_sl.phi; e -= floorf(e + 0.5f);
                s_sl.phi += e * sl_core_lockk();
            }
            s_sl.phi -= floorf(s_sl.phi);
        } else { const float cad = s_slc.on ? s_slc.w / (float)s_slc.nf + (1.f - s_slc.w) / 34.f : 1.f / 34.f;
                 s_sl.phi += dt * 30.f * cad * s_sl.ks; s_sl.phi -= floorf(s_sl.phi); }
        s_slc.pfr = s_slc.fr; s_slc.plock = s_slc.lock;
        { int mm = -1, kk = 0;
          if (!s_slc.lock && wm >= 0 && sub == 5 && ao_last_motion(&mm, &kk) && mm == wm) {
              float tt; const int si0 = sl_seg(thq, &tt);
              const float wown = (s_sl.kd[si0] == -1 ? 1.f - tt : 0.f) + (s_sl.kd[si0 + 1] == -1 ? tt : 0.f);
              float e = sl_frame2ph((float)kk, SL_OWN_TD_FWD, SL_OWN_TDL_FWD, s_ao_mots[wm].nf) - s_sl.phi; e -= floorf(e + 0.5f);
              s_sl.phi += e * 0.12f * wown; s_sl.phi -= floorf(s_sl.phi);
          } }
        /* остановка (шаг игры кончился, она в прицеле): ~0.4 с держим свою стойку, пока игра доигрывает свою остановку */
        if (sub == 1 && s_sl.prev_sub == 5 && s_sl.won > 0.5f && act == 6) {
            s_sl.hold = 12; s_sl.hold_x = *(const int16_t *)(ram + 0xB92ACu); s_sl.hold_z = *(const int16_t *)(ram + 0xB92B0u); }
        if (sub == 5 || act != 6) s_sl.hold = 0; else if (s_sl.hold > 0) s_sl.hold--;
        s_sl.prev_sub = sub;
        const float wt = ((fresh && step_sub) || s_sl.hold > 0) ? 1.f : 0.f;
        { float wtm = sl_lv_f("won_time", 0.25f); if (wtm < 0.05f) wtm = 0.05f;   /* переход ног игры <-> стрейф (12.10 ночь: 0.17 -> 0.25 с, ровнее старт) */
          if (s_sl.won < wt) { s_sl.won += dt / wtm; if (s_sl.won > wt) s_sl.won = wt; }
          else { s_sl.won -= dt / wtm; if (s_sl.won < wt) s_sl.won = wt; } }
        const float widle = 1.f - sl_smooth(sl_spdk());
        /* 12.10 ночь: направление ног ведётся только на шаге; на остановке оно прежнее, пока ноги уходят в стойку (стрейф кончился -
         * курс шага сбрасывался на корпус, направление прыгало «вперёд», и ноги за пару тактов прокручивались через круг клипов) */
        int th_snap = 0;
        if (!s_sl.init || s_sl.won < 0.05f || (walking && (flip ? s_sl.ks <= 0.03f : widle > 0.85f))) { s_sl.th = thq; s_sl.thv = 0.f; s_sl.init = 1; th_snap = 1; }
        else if (walking && !flip && !s_sl.vw) sl_spring(&s_sl.th, &s_sl.thv, thq, sl_lv_f("dir_omega", 40.f), dt, 1);   /* направление ног - пружина без перелёта (на развороте - ждёт стойку) */
        else s_sl.thv = 0.f;
        s_sl.th = sl_wq(s_sl.th);
        /* 13.10: ПОЗА НА КРУГЕ (thp) и вариант бока (lv: 0 - FR/FL, отстающая нога спереди - в смеси с диагональю вперёд; 1 - BR/BL,
         * нога сзади - с диагональю назад). Поза идёт за направлением ног th, но в сектор, где нужен другой вариант бока, не заходит:
         * ждёт ровно на боку (чистый боковой клип; поворот ног под шаг - warp - ведёт стопы по настоящему направлению), там вариант
         * сменяется смесью за lat_xfade (0.2 с), начатой в той части шага, где ноги далеко друг от друга при любых долях (замер: справа
         * фаза 0.64..1.18, слева 0.17..0.68 - зазор голеней не меньше 95 ед.), потом поза догоняет направление (lat_catch квантов в
         * секунду). Несовместимые (нога спереди с диагональю назад и наоборот) не смешиваются вовсе. Вне бока (вперёд, назад), в стойке
         * и на старте - сразу. */
        { const float ath = fabsf(s_sl.th);
          /* 13.10.2026 день (3) (игрок: «режим 3, ходьба назад-влево: туловище с тазом сильно перекручивается, подставь туда влево
           * анимацию»): в 3 корпус назад-влево повёрнут от камеры на 35° влево, шаг - на 135°, ноги идут на -100° от корпуса: смесь
           * 78% BL (влево, нога сзади; таз в записи развёрнут на 43° вправо от её ходьбы и оставлен на 0.9 - иначе сходятся колени) и
           * 22% L135 - таз на ~41° правее корпуса (у её ходьбы +10°, назад-вправо -5°). Теперь в режиме 3 слева, пока ноги не дальше
           * m3_left_hold (30°) за боком, поза стоит на боку с «влево» dir.L (FL, таз к шагу, доля 0.4), остаток до направления шага -
           * поворотом ног (warp), как у «влево» в режиме 1. На старте с места (и после торможения до стойки) корпус ещё поворачивается
           * и ноги сначала на -135..-145° - с самого старта, пока ноги не дальше m3_left_start (60°) и не дольше m3_left_time (0.6 с),
           * так же: без BL и без смены варианта посреди разгона. Дальше назад - как было. */
          const int snap = th_snap || s_sl.won < 0.05f || s_sl.ks < 0.03f;
          s_sl.pm_reset = snap;                                   /* 13.10 поздний вечер (5): курс таза режима 6 - без отставания */
          if (snap) s_sl.t3 = 0.f; else s_sl.t3 += dt;
          const int m3l = dc_aim_walk_mode() == 3;
          int h3 = 0;
          { const float qd = 4096.f / 360.f, hz = sl_lv_f("m3_left_hold", 30.f) * qd, hs = sl_lv_f("m3_left_start", 60.f) * qd;
            /* 13.10 поздний вечер (4) (запись B игрока, S, D, W, A по кругу): и цель шага - куда пойдут ноги, когда корпус
             * довернётся, - в этой же зоне (назад-влево). Ноги лишь проходят её («влево -> назад», корпус ещё поворачивается) - не
             * держится: держалось 0.1-0.2 с, таз с поворотом ног уходил влево на 47° и сразу обратно на 96°. m3_left_goal 0 - как было */
            s_sl.hg = 1;
            if (sl_lv_f("m3_left_goal", 1.f) != 0.f && fr - s_goal_f <= 3u) {
                const float g = sl_wq((float)s_goal_q), ag = fabsf(g);
                s_sl.hg = g < 0.f && ag > 1024.5f && ag < 1024.f + hz + (s_sl.h3 ? 2.f : -2.f) * qd;
            }
            const int lb = m3l && s_sl.hg && s_sl.th < 0.f && ath > 1024.5f;          /* слева за боком (и цель там) */
            const int in_s = lb && hs > 0.f && ath < 1024.f + hs;
            if (snap) s_sl.h3s = in_s;                                                 /* зона старта - только со старта, пока ноги в ней */
            else if (s_sl.h3s && (!in_s || s_sl.t3 >= sl_lv_f("m3_left_time", 0.6f))) s_sl.h3s = 0;
            h3 = lb && ((hz > 0.f && ath < 1024.f + hz + (s_sl.h3 ? 2.f : -2.f) * qd) || s_sl.h3s); }
          const int h3_was = s_sl.h3;
          s_sl.h3 = h3;
          const float tht = h3 ? -1024.f : s_sl.th;               /* куда идёт поза на круге */
          if (snap) {
              s_sl.thp = tht; s_sl.thp_lag = 0; s_sl.lx[0] = s_sl.lx[1] = 0; s_sl.vw = 0; s_sl.vwd = 0; s_sl.h3r = 0;
              if (h3) s_sl.lv[1] = 0.f;
              else if (fabsf(ath - 1024.f) > 0.5f) s_sl.lv[s_sl.th >= 0.f ? 0 : 1] = ath > 1024.f ? 1.f : 0.f;
          } else {
              /* 13.10 поздний вечер (2) (игрок: «мудришь с хождением: идёт вперёд или вперёд-влево - таз с ногами повёрнут на все 90°,
               * будто смотрит назад; таз с ногами - своя ориентация, минимум поворота от торса; вправо - анимация вправо, влево -
               * влево, назад - назад»). Его запись 16:52: влево -> вперёд -> вправо - поза ждала на левом боку смены варианта (thp
               * -90), направление ушло на +90, остаток добирал поворот ног под шаг (до 159°), клэмп держал 90. lat_wait 0 (по
               * умолчанию): поза на круге идёт за направлением сразу, вариант бока - по сектору, где поза (смена - в своей фазе шага,
               * как была); поворот ног под шаг тогда - только постоянное смещение перекрестия от камеры. 1 - как было (ждёт на боку) */
              const int lwait = sl_lv_f("lat_wait", 0.f) != 0.f;
              /* 13.10 поздний вечер (4) (игрок, режим 3, запись B: «перебираю S, D, W, A по кругу - дрыжок, смена угла таза с ногами в
               * один кадр»): поза «влево» (h3) держится на боку, пока ноги не дальше m3_left_hold за боком, остаток - поворотом ног (warp,
               * до 23°); отпустила - поза на круге одним тактом прыгала с -90 на -124° (смесь BL/L135), warp - на 0: таз с ногами за такт
               * на 50° (его запись: 8 раз за 2.5 минуты, каждый раз на «влево -> назад»). Теперь отпускание плавное: поза идёт от бока к
               * направлению ног по smoothstep за m3_left_release (0.3 с), остаток - тем же поворотом ног, направление ног не прыгает.
               * Без h3 прыжка позы не бывает: она идёт за пружиной направления (dir_omega). */
              if (h3_was && !h3) { s_sl.h3r = 1; s_sl.h3r_t = 0.f; s_sl.h3r_from = s_sl.thp; }
              float step = sl_wq(tht - s_sl.thp);
              if (s_sl.h3r && !h3) {
                  const float T = sl_lv_f("m3_left_release", 0.3f);
                  s_sl.h3r_t += dt;
                  if (T <= 0.f || s_sl.h3r_t >= T) s_sl.h3r = 0;
                  else step = sl_wq(s_sl.h3r_from + sl_wq(tht - s_sl.h3r_from) * sl_smooth(s_sl.h3r_t / T) - s_sl.thp);
              } else {
                  s_sl.h3r = 0;
                  if (s_sl.thp_lag || h3) { const float r = sl_lv_f("lat_catch", 2500.f) * dt; if (step > r) step = r; if (step < -r) step = -r; }
              }
              float np = sl_wq(s_sl.thp + step);
              const float ap = fabsf(s_sl.thp), an = fabsf(np);
              const int sd = s_sl.thp >= 0.f ? 0 : 1;
              int blocked = 0;
              if (lwait && (np >= 0.f) == (s_sl.thp >= 0.f) && an > 512.f && an < 1536.f && fabsf(an - 1024.f) > 0.5f) {
                  const float need = an > 1024.f ? 1.f : 0.f;
                  const int cross = (ap - 1024.f) * (an - 1024.f) < 0.f || fabsf(ap - 1024.f) <= 0.5f;
                  if (cross && fabsf(s_sl.lv[sd] - need) > 0.001f) { np = s_sl.thp >= 0.f ? 1024.f : -1024.f; blocked = 1; }
              }
              s_sl.thp = np;
              s_sl.thp_lag = blocked || fabsf(sl_wq(tht - s_sl.thp)) > 2.f;
              { const float qd = 4096.f / 360.f, dg = sl_lv_f("m3_wait_dip", 30.f) * qd;   /* 13.10 день (3): ждёт на боку, направление ушло */
                /* (и когда «влево» ждёт на боку с BL смены на FL - назад -> назад-влево) */
                const int hw = h3 && fabsf(fabsf(s_sl.thp) - 1024.f) <= 0.5f && s_sl.thp < 0.f && s_sl.lv[1] > 0.001f;
                s_sl.vw = m3l && dg > 0.f && ((blocked && fabsf(sl_wq(s_sl.th - s_sl.thp)) > (s_sl.vw ? dg - 10.f * qd : dg)) || hw); }
              const float apn = fabsf(s_sl.thp); const int sp = s_sl.thp >= 0.f ? 0 : 1;
              if (apn <= 512.f || apn >= 1536.f) { s_sl.lv[sp] = apn > 1024.f ? 1.f : 0.f; s_sl.lx[sp] = 0; }   /* бок не в позе - сразу */
              else if (!lwait || fabsf(apn - 1024.f) <= 0.5f) {     /* поза на боку (lat_wait 0 - у бока): вариант - к сектору */
                  const float dd = lwait ? sl_wq(s_sl.th - s_sl.thp) * (s_sl.thp >= 0.f ? 1.f : -1.f) : apn - 1024.f;   /* + - к диагонали назад */
                  const float hy = sl_lv_f("lat_hyst", 2.f) * (4096.f / 360.f);
                  float tg = s_sl.lv[sp];
                  if (h3 && sp == 1) tg = 0.f;                           /* 13.10 день (3): режим 3 слева за боком - «влево» (FL) */
                  /* lat_wait 0: ровно на боку - вариант «нога спереди» (FR/FL: таз ближе к корпусу; у BL таз в анимации до 54°) */
                  else if (dd > hy) tg = 1.f; else if (dd < (lwait ? -hy : 0.5f * hy)) tg = 0.f;
                  if (s_sl.lv[sp] != tg) {
                      float xf = sl_lv_f("lat_xfade", 0.2f); if (xf < 0.02f) xf = 0.02f;
                      if (!s_sl.lx[sp]) {
                          const float w0 = sp == 0 ? 0.64f : 0.17f, wl = sp == 0 ? 0.54f : 0.51f;
                          float in = s_sl.phi - w0; in -= floorf(in);
                          const float cyc = s_slc.lock ? (float)s_slc.nf / 30.f : (34.f / 30.f) / (s_sl.ks > 0.1f ? s_sl.ks : 0.1f);
                          if (in < wl && (wl - in) * cyc >= xf) s_sl.lx[sp] = 1;
                      }
                      if (s_sl.lx[sp]) {
                          const float st = dt / xf;
                          if (s_sl.lv[sp] < tg) { s_sl.lv[sp] += st; if (s_sl.lv[sp] >= tg) { s_sl.lv[sp] = tg; s_sl.lx[sp] = 0; } }
                          else { s_sl.lv[sp] -= st; if (s_sl.lv[sp] <= tg) { s_sl.lv[sp] = tg; s_sl.lx[sp] = 0; } }
                      }
                  } else s_sl.lx[sp] = 0;
              }
              s_sl.vwd = s_sl.vw && !s_sl.lx[sp];                  /* 13.10 день (3): тормоз - пока смена варианта не началась */
          } }
        /* множитель шага на следующий такт (игре - в запись 0xB92D0): назад - её ход назад, вбок/вперёд - side, разгон/тормоз */
        const float bk = sl_lv_f("speed_back", 1140.f / 34.f / 43.f), sk = sl_lv_f("speed_side", 1.f);
        const float wb = sl_back_w(thq);
        /* 13.10 день (3), режим 3: пока ноги ныряют в стойку ради смены варианта бока (и выныривают), шаг игры - не меньше m3_wait_speed
         * её шага (0.5): полная остановка на «назад-влево -> назад» читалась заминкой; стопы чуть скользят, пока ноги в стойке */
        { float kk = sl_spdk(); if (s_sl.dipk) { const float fl = sl_lv_f("m3_wait_speed", 0.5f); if (kk < fl) kk = fl; }
          s_sl.k = s_sl.hold > 0 ? 0.f : (bk * wb + sk * (1.f - wb)) * sl_smooth(kk);
          /* 14.12: от первого лица её ходьба (54 за такт) - со скоростью ходьбы с оружием (43): стопы клипов стрейфа не скользят */
          if (fpn && act == 1) { static float fk = -1.f; if (fk < 0.f) { const char *e = getenv("DC_FP_WALK_K"); fk = e ? (float)atof(e) : 43.f / 54.f; if (fk < 0.05f) fk = 0.05f; }
                                 /* 15.12: её обычная ходьба - вперёд её родной шаг (54), клипы и шаг назад - под длину цикла на её частоте */
                                 const float ko = s_sl.k * fk;
                                 if (s_slc.on) { const float wf = sl_fwd_w(thq), cr = 34.f / (float)s_slc.nf;
                                                 const float kc = s_sl.hold > 0 ? 0.f : (wf + (bk * wb + sk * (1.f - wb - wf)) * fk * cr) * sl_smooth(kk);
                                                 s_sl.k = ko + (kc - ko) * s_slc.w; }
                                 else s_sl.k = ko; } }
        if ((fresh && step_sub) || s_sl.hold > 0) {
            s_sl.k_frame = fr;
            if (s_sl.v_have) {                                   /* шаг следующего такта = скорость игры * наш множитель */
                const int nv = (int)lroundf((float)s_sl.v_game * s_sl.k);
                ram[0xB92D0] = (uint8_t)(nv & 0xFF); ram[0xB92D1] = (uint8_t)((nv >> 8) & 0xFF); s_sl.v_owned = 1;
            }
        } else if (s_sl.v_owned && s_sl.v_have) {               /* стрейф кончился - вернуть игре её скорость */
            ram[0xB92D0] = (uint8_t)(s_sl.v_game & 0xFF); ram[0xB92D1] = (uint8_t)((s_sl.v_game >> 8) & 0xFF); s_sl.v_owned = 0;
        }
    }
    /* 2. поза: смесь двух соседних направлений -> к стойке прицела при малой скорости -> к ногам игры по весу включения */
    float live[24], mv[24], idle[24], pose[24], out[24];
    sl_live_pose(ram, live);
    /* 13.10: смесь клипов - по позе на круге (thp: ждёт на боку, пока вариант бока не тот), поворот ног под шаг - по направлению th */
    const float thp = s_sl.init ? s_sl.thp : s_sl.th;
    float t; const int si = sl_seg(thp, &t);
    float a[24], b[24], te = t; int okp = 0;
    float pmA = 0.f, pmB = 0.f;                                 /* 13.10 поздний вечер (5): средний курс таза концов отрезка */
    if (wm >= 0) {
        const int lat_a = abs(s_sl.dq[si]) == 1024, lat_b = abs(s_sl.dq[si + 1]) == 1024, sd = thp >= 0.f ? 0 : 1;
        if (lat_a || lat_b) {                                   /* 13.10: отрезок с боком - вариант бока и совместимая диагональ */
            const int back = lat_a ? abs(s_sl.dq[si + 1]) > 1024 : abs(s_sl.dq[si]) > 1024;
            float v = s_sl.lv[sd];
            { const float lf = sl_lv_f("lv_force", -1.f); if (lf >= 0.f) v = lf; }   /* 13.10 день (3): отладка - доля варианта бока вручную */
            (void)back;                                             /* (поза ждёт на боку, пока вариант не тот, - смесь всегда совместима) */
            float *N = lat_a ? a : b, *D = lat_a ? b : a, nf[24], nb[24];
            const int kf = s_sl.kd[lat_a ? si : si + 1], kb2 = s_sl.kv[sd];
            int okn;
            if (v <= 0.001f || kb2 < -2) okn = sl_node_pose(ram, kf, wm, s_sl.phi, N);
            else if (v >= 0.999f) okn = sl_node_pose(ram, kb2, wm, s_sl.phi, N);
            else { okn = sl_node_pose(ram, kf, wm, s_sl.phi, nf) && sl_node_pose(ram, kb2, wm, s_sl.phi, nb); if (okn) sl_blend(nf, nb, v, N); }
            okp = okn && sl_node_pose(ram, s_sl.kd[lat_a ? si + 1 : si], wm, s_sl.phi, D);
            if (okp && dc_aim_walk_raw() == 6 && !dc_fp_active()) {
                const float mf = sl_node_mean_yaw(ram, kf, wm);
                const float mn = (v <= 0.001f || kb2 < -2) ? mf : sl_wq(mf + sl_wq(sl_node_mean_yaw(ram, kb2, wm) - mf) * (v >= 0.999f ? 1.f : v));
                const float md = sl_node_mean_yaw(ram, s_sl.kd[lat_a ? si + 1 : si], wm);
                pmA = lat_a ? mn : md; pmB = lat_a ? md : mn;
            }
        } else {
            okp = sl_node_pose(ram, s_sl.kd[si], wm, s_sl.phi, a) && sl_node_pose(ram, s_sl.kd[si + 1], wm, s_sl.phi, b);
            if (okp && dc_aim_walk_raw() == 6 && !dc_fp_active()) { pmA = sl_node_mean_yaw(ram, s_sl.kd[si], wm); pmB = sl_node_mean_yaw(ram, s_sl.kd[si + 1], wm); }
        }
    }
    s_sl.te = te;
    if (okp) {
        sl_blend(a, b, te, mv);
        /* 12.10 поздно: ПОВОРОТ НОГ ПОД ШАГ. Корпус смотрит на перекрестие, а оно правее направления камеры на ~11° (камера за
         * правым плечом) - клавиши давали не 8 направлений круга, а их же минус 11°: «вправо» = 85% вбок + 15% диагонали вперёд
         * (другая походка - ноги в смеси проходили одна сквозь другую), «вперёд-влево» = 85% диагонали + 15% шага вбок, тогда как
         * «влево» и «вперёд-вправо» смешивали похожие. Теперь смесь двух клипов идёт по своему направлению dq + t*512, а таз и
         * ноги поворачиваются на остаток до направления шага (warp, 1 - полностью): стопы идут ровно по шагу, а при узкой смеси
         * (blend 0.5) на клавишах играет чистый клип. Корпус остаётся на перекрестии. */
        const float wk = sl_lv_f("warp", 1.f);
        s_sl.rho = wk != 0.f ? sl_wq(s_sl.th - daim - ((float)s_sl.dq[si] + te * 512.f)) * wk : 0.f;
        sl_yaw_pose(mv, s_sl.rho);
        /* 13.10 поздний вечер (5) (игрок, режим 6, запись B: «перебираю клавиши по кругу - таз дрожит, скачки, рывки; используй
         * наиболее подходящие анимации»): клипы и их смеси - прежние (вбок у «ноги спереди» FL/FR и «ноги сзади» BL/BR свой
         * разворот таза: слева -17 и +38°, справа +11 и -17° от её ходьбы - без смены варианта на боку голени проходят друг
         * сквозь друга, замер blend_gap), но средний курс таза позы (смесь средних клипов + поворот ног под шаг) ведёт пружина
         * m6_pelvis_omega (8; 0 - как было): таз поворачивается к нему, бёдра - обратно, стопы - IK на места клипа. Смена варианта
         * (55° слева за 0.2 с), проход бока и «влево» за боком - таз плавно, качание таза в шаге - как в клипе. Отставание не
         * больше m6_pelvis_max (45°, мягко). Стойка, старт и разворот через стойку - без отставания. Только режим 6. */
        s_sl.pmc = 0.f;
        { const float om = sl_lv_f("m6_pelvis_omega", 8.f);
          if (dc_aim_walk_raw() == 6 && !dc_fp_active() && om > 0.f) {
              const float tgt = sl_wq(pmA + sl_wq(pmB - pmA) * te + s_sl.rho);
              /* старт, стойка, разворот через стойку: пружина - от таза, который нарисован сейчас (на старте - её стойка), а не
               * сразу на цели (старт назад-влево: поза «влево» с поворотом ног до 50° включалась за 0.25 с - таз на -69° от корпуса) */
              if (!s_sl.pm_on || s_sl.pm_reset) { s_sl.pm = (fr - s_sl.py_f <= 4u) ? s_sl.py_last : sl_pose_yaw(live); s_sl.pmv = 0.f; s_sl.pm_on = 1; }
              else if (dt > 0.f) sl_spring(&s_sl.pm, &s_sl.pmv, tgt, om, dt, 1);
              float c = sl_wq(s_sl.pm - tgt);
              const float qd = 4096.f / 360.f, cm = sl_lv_f("m6_pelvis_max", 45.f) * qd, kn = (cm > 15.f * qd ? 15.f * qd : cm);
              if (cm > 0.f && fabsf(c) > cm - kn) {
                  float ac = (cm - kn) + kn * tanhf((fabsf(c) - (cm - kn)) / (kn > 1.f ? kn : 1.f));
                  if (ac > cm) ac = cm;
                  c = c < 0.f ? -ac : ac;
              }
              s_sl.pm = sl_wq(tgt + c); s_sl.pmc = c;
              if (fabsf(c) >= 0.5f) {
                  float A0[2][3]; sl_leg_points(mv, A0);
                  sl_twist(mv, c);
                  if (sl_lv_f("foot_lock", 1.f) != 0.f) sl_leg_ik(mv, A0);
              }
          } else s_sl.pm_on = 0; }
    }
    else { memcpy(mv, live, sizeof mv); s_sl.pm_on = 0; }
    /* 12.10 поздно (игрок: «останавливаешься, начинаешь целиться - вся Регина как-то смещается»): стойка, в которую ноги
     * сходятся на остановке, была всегда «прямо» (M16), а игра стоя показывает стойку по высоте прицела (в его сессии - «вниз»,
     * M17: корень на 30 ед. впереди, ноги почти те же). Через ~0.4 с, когда ноги возвращались игре, таз уезжал на 3 см над
     * стоящими стопами. Теперь цель остановки - стойка, которую рисует игра (её живая поза, когда она стоит в прицеле в одной из
     * стоек набора), до остановки - последняя такая (новый набор оружия - заново), без неё - «прямо». */
    /* 14.12: от первого лица вне прицела - её собственная стойка (strafe_draw_enter запоминает, пока она стоит), без неё - живая поза */
    if (fpn) memcpy(idle, s_sl.fp_idle_ok ? s_sl.fp_idle : live, sizeof idle);
    else { int mm = -1, kk = 0;
      if (s_sl.idle_ok && s_sl.idle_key != s_ao_ext.key) s_sl.idle_ok = 0;
      if (act == 6 && sub == 1 && s_ao_ext.valid && ao_last_motion(&mm, &kk) &&
          (mm == s_ao_ext.mot[0] || mm == s_ao_ext.mot[1] || mm == s_ao_ext.mot[2])) {
          memcpy(idle, live, sizeof idle); memcpy(s_sl.idle_pose, live, sizeof idle); s_sl.idle_ok = 1; s_sl.idle_key = s_ao_ext.key;
      } else if (s_sl.idle_ok) memcpy(idle, s_sl.idle_pose, sizeof idle);
      else if (s_ao_ext.valid) sl_from_frame(ram + AP_BLOCK + s_ao_mots[s_ao_ext.mot[1]].data, idle);   /* стойка прицела «прямо» */
      else memcpy(idle, live, sizeof idle); }
    const float widle = 1.f - sl_smooth(sl_spdk());
    const float won = sl_smooth(s_sl.won);
    sl_blend(mv, idle, widle, pose);
    sl_blend(live, pose, won, out);
    /* 3. КОРПУС: на шаге вбок и по диагонали ровный (среднее по циклу её походки), вперёд и назад - её родной; доля - пружиной */
    float wst = 0.f;
    {
        if (wm >= 0 && (s_sl.t0m_m != wm || s_sl.t0m_key != s_ao_ext.key)) {
            float cs[3] = { 0, 0, 0 }, sn[3] = { 0, 0, 0 };
            for (int k = 0; k < s_ao_mots[wm].nf; k++) { int ang[45]; ao_unpack45(ram + AP_BLOCK + s_ao_mots[wm].data + (uint32_t)k * 80u, ang);
                for (int c = 0; c < 3; c++) { cs[c] += cosf((float)ang[c] * AO_ANG); sn[c] += sinf((float)ang[c] * AO_ANG); } }
            for (int c = 0; c < 3; c++) s_sl.t0m[c] = atan2f(sn[c], cs[c]) / AO_ANG;
            s_sl.t0m_m = wm; s_sl.t0m_key = s_ao_ext.key;
        }
        const float wown = (s_sl.kd[si] < 0 ? 1.f - t : 0.f) + (s_sl.kd[si + 1] < 0 ? t : 0.f);
        wst = (wm >= 0 ? (1.f - wown) : 0.f) * won * (1.f - widle) * sl_lv_f("torso_steady", 1.f);
        if (dt > 0.f) sl_spring(&s_sl.ws, &s_sl.wsv, wst, sl_lv_f("torso_omega", 10.f), dt, 0);
        float wsc = s_sl.ws; if (wsc < 0.f) wsc = 0.f; if (wsc > 1.f) wsc = 1.f;
        if (s_sl.won < 0.005f && wsc < 0.003f && fabsf(s_sl.wsv) < 0.05f) {   /* всё вернулось к игре - отпускаем */
            s_sl.active = 0; s_sl.init = 0; s_sl.ws = 0.f; s_sl.wsv = 0.f; return;
        }
        s_sl.active = 1;
        if (wsc > 0.002f) {
            float L0[9]; int ql[3]; sf_load((const int16_t *)(ram + AP_NODES), L0); ao_decompose(L0, ql);
            float t0mm[3];                                                /* 15.12: от первого лица - корпус её обычной ходьбы (доля w) */
            for (int c = 0; c < 3; c++) t0mm[c] = s_slc.on ? s_sl.t0m[c] + sl_wq(s_slc.t0m[c] - s_sl.t0m[c]) * s_slc.w : s_sl.t0m[c];
            int T0[3]; for (int c = 0; c < 3; c++) T0[c] = (int)lroundf((float)ql[c] + sl_wq(t0mm[c] - (float)ql[c]) * wsc) & 4095;
            float Ln[9]; ao_euler(T0[0], T0[1], T0[2], Ln);
            int16_t *N0 = (int16_t *)(ram + AP_NODES);
            memcpy(s_sf.t0saved, N0, sizeof s_sf.t0saved); sf_store(Ln, N0); memcpy(s_sf.t0wrote, N0, sizeof s_sf.t0wrote); s_sf.t0applied = 1;
        }
    }
    /* 13.10 поздний вечер (игрок: «откати правку по ногам, двигаться как до неё - плавно; но таз с ногами не должен делать полный
     * оборот, максимум 90° от верхнего торса: просто клэмп и бленд по кратчайшему пути, чтобы не было перескакивания»). Нырки в
     * стойку вечера убраны (с ними она останавливалась и дрожала): ноги - как в его сессии 15:10. Здесь, перед выдачей, таз позы
     * от корпуса (кратчайший угол) не дальше tw_max (90°), последние tw_knee (15°) - мягко; за 180° прежняя сторона держится ещё
     * tw_hold (30°), у «прямо назад» таз не мечется; цель прыгнула больше tw_jump (60°) за такт (смена стороны, +90 -> -90) -
     * переход от нарисованного к цели за tw_blend (0.4 с, плавные старт и конец) через «прямо». Поворачивается вся поза ног (в эти
     * мгновения стопы скользят), внутри 75° ноги как были. Его запись 15:10: таз был до 179°, 13 переходов через 180° - стало не
     * дальше 90° и 13 плавных переходов. tw_max 0 - выкл */
    s_sl.tg = 0.f;
    { const float qd = 4096.f / 360.f, tm = sl_lv_f("tw_max", 90.f) * qd;
      if (tm > 0.f) {
          float L0g[9]; sf_load((const int16_t *)(ram + AP_NODES), L0g);
          float d = sl_wq(sl_pose_yaw(out) - atan2f(L0g[2], L0g[8]) / AO_ANG);             /* таз от корпуса, кратчайший угол */
          if (!s_sl.twi || fr - s_sl.twf > 8u) { s_sl.twi = 0; s_sl.twt = -1.f; }             /* ноги стрейфа заново - без истории */
          const float hold = sl_lv_f("tw_hold", 30.f) * qd;
          if (s_sl.twi && s_sl.tws > 0 && d < -2048.f + hold) d += 4096.f;                  /* за 180° - прежняя сторона */
          else if (s_sl.twi && s_sl.tws < 0 && d > 2048.f - hold) d -= 4096.f;
          float kn = sl_lv_f("tw_knee", 15.f) * qd; if (kn > tm) kn = tm;
          const float ad = fabsf(d), k0 = tm - kn;
          float c = (ad <= k0 || kn <= 0.f) ? ad : k0 + kn * tanhf((ad - k0) / kn);         /* мягкий клэмп */
          if (c > tm) c = tm;
          if (d < 0.f) c = -c;
          const float T = sl_lv_f("tw_blend", 0.4f);
          if (!s_sl.twi) { s_sl.twa = s_sl.twc = c; s_sl.twt = -1.f; s_sl.tws = c >= 0.f ? 1 : -1; s_sl.twi = 1; }
          else if (dt > 0.f) {
              if (s_sl.twt >= 0.f) { s_sl.twt += dt; if (T <= 0.f || s_sl.twt >= T) s_sl.twt = -1.f; }
              if (T > 0.f && fabsf(c - s_sl.twc) > sl_lv_f("tw_jump", 60.f) * qd) { s_sl.tw0 = s_sl.twa; s_sl.twt = 0.f; }
              s_sl.tws = c > 0.f ? 1 : (c < 0.f ? -1 : s_sl.tws);
              s_sl.twc = c;
          }
          const float aw = (s_sl.twt >= 0.f && T > 0.f) ? s_sl.tw0 + (c - s_sl.tw0) * sl_smooth(s_sl.twt / T) : c;   /* бленд к цели */
          if (dt > 0.f) s_sl.twa = aw;
          s_sl.twf = fr;
          s_sl.tg = sl_wq(aw - d);
          sl_yaw_pose(out, s_sl.tg);                                                          /* меньше 0.5 кванта - не трогает */
      } else s_sl.twi = 0; }
    s_sl.py_last = sl_pose_yaw(out); s_sl.py_f = fr;                 /* 13.10 поздний вечер (5): курс таза нарисованной позы */
    sl_apply(ram, out);
    { static int dbg4 = -1; if (dbg4 < 0) { const char *e = getenv("DC_STRAFE_DBG"); dbg4 = (e && (*e == '1' || *e == '2')) ? 1 : 0; }
      static float po[24]; static uint32_t pf = 0; float jmp = 0.f, jr = 0.f;
      if (fr - pf <= 4u) { for (int i = 3; i < 24; i++) { const float d = fabsf(sl_wq(out[i] - po[i])) * 360.f / 4096.f; if (d > jmp) jmp = d; }
                           for (int i = 0; i < 3; i++) { const float d = fabsf(out[i] - po[i]); if (d > jr) jr = d; } }
      memcpy(po, out, sizeof po); pf = fr;
      /* 13.10 день (3): tw - таз от корпуса, как нарисованы (градусы, + вправо; у её ходьбы +10) */
      float L0d[9]; sf_load((const int16_t *)(ram + AP_NODES), L0d);
      const float twd = sl_wq(sl_pose_yaw(out) - atan2f(L0d[2], L0d[8]) / AO_ANG) * 360.f / 4096.f;
      if (dbg4) fprintf(stderr, "strafe4: f=%u sub=%d th=%.0f ths=%.0f seg=%d/%d t=%.2f phi=%.3f won=%.2f idle=%.2f spdk=%.2f wm=%d fresh=%d jump=%.1f root=%.0f hold=%d wst=%.2f ws=%.2f k=%.2f rho=%.0f lv=%.2f/%.2f thp=%.0f hdy=%.0f h3=%d hg=%d gq=%d tw=%.1f vw=%d tg=%.1f pc=%.1f%c",
                        fr, sub, thq, s_sl.th, s_sl.kd[si], s_sl.kd[si + 1], t, s_sl.phi, s_sl.won, widle, sl_spdk(), wm, fresh, jmp, jr, s_sl.hold,
                        wst, s_sl.ws, s_sl.k, s_sl.rho, s_sl.lv[0], s_sl.lv[1], s_sl.thp, s_sl.hdy, s_sl.h3, s_sl.hg, fr - s_goal_f <= 3u ? s_goal_q : 9999, twd, s_sl.vw, s_sl.tg * 360.f / 4096.f, s_sl.pmc * 360.f / 4096.f, 10);
      { static int dbgp = -1; if (dbgp < 0) { const char *e = getenv("DC_STRAFE_DBG"); dbgp = (e && *e == '2') ? 1 : 0; }   /* 2: итоговая поза ног */
        if (dbgp) { fprintf(stderr, "strafe4p: f=%u", fr); for (int i = 0; i < 24; i++) fprintf(stderr, " %.1f", out[i]); fprintf(stderr, "%c", 10); } } }
    if (s_slc.on) { static int dbgc = -1; if (dbgc < 0) { const char *e = getenv("DC_STRAFE_DBG"); dbgc = (e && (*e == '1' || *e == '2')) ? 1 : 0; }
      if (dbgc) fprintf(stderr, "fpwalk: f=%u act=%d lock=%d game frame %d (feet %d/%d of %d) phase %.3f game phase %.3f k=%.3f won=%.2f ks=%.2f w=%.2f%c",
                        fr, act, s_slc.lock, s_slc.fr, s_slc.tr, s_slc.tl, s_slc.nf, s_sl.phi,
                        s_slc.lock ? sl_frame2ph((float)s_slc.fr, s_slc.tr, s_slc.tl, s_slc.nf) : -1.f, s_sl.k, s_sl.won, s_sl.ks, s_slc.w, 10); }
    { static long n = 0; if (++n <= 3 || (n % 1800) == 0)
        fprintf(stderr, "aimwalk: strafe legs from the player's set (legs 4) - direction %.0f deg, walk motion M%02d, phase %.2f%c",
                s_sl.th * 360.f / 4096.f, wm, s_sl.phi, 10); }
}
/* ⭐ 14.12.2026 ночь, последнее: от первого лица на бегу (act 5) всё тело повёрнуто в камеру (курс прохода), а бежит она по курсу
 * логики - вперёд-влево и вперёд-вправо до DC_FP_RUN_DEG (50°) от вида. Ноги бега - ноги игры, по корпусу: таз (узел 8) здесь
 * поворачивается обратно к направлению бега вокруг её вертикали (R8' = R0^T * Ry(c) * R0 * R8), ноги идут за тазом - стопы бегут
 * туда, куда она бежит, корпус и руки смотрят в камеру. Доля - за DC_FP_RUN_PELVIS_S (0.1 с) к цели и обратно к нулю (шаг, стойка,
 * прицел); поворот больше 100° не делается. DC_FP_RUN_PELVIS=0 - всё тело в камеру и на бегу. */
static float s_fpp_c = 0.f; static uint32_t s_fpp_f = 0;
static void fp_run_pelvis(uint8_t *ram, int on, int dqs) {
    extern uint64_t s_frame_count; const uint32_t fr = (uint32_t)s_frame_count;
    static int en = -1; static float tau = 0.1f;
    if (en < 0) { const char *e = getenv("DC_FP_RUN_PELVIS"); en = (e && *e == '0') ? 0 : 1;
                  const char *t = getenv("DC_FP_RUN_PELVIS_S"); if (t) tau = (float)atof(t); if (tau < 0.f) tau = 0.f;
                  fprintf(stderr, "first person run: %s (DC_FP_RUN_PELVIS=%d, blend %.2f s)%c",
                          en ? "the pelvis and legs turn back to the run direction, the torso faces the camera" : "off, the whole body faces the camera", en, tau, 10); }
    if (!en) { s_fpp_c = 0.f; return; }
    const uint32_t df = s_fpp_f ? fr - s_fpp_f : 99u; s_fpp_f = fr;
    if (df > 4u) s_fpp_c = 0.f;                                                /* перерыв - заново */
    const int run = on && ram[0xB92C9] == 5 && abs(dqs) <= 1138;
    const float tgt = run ? -(float)dqs : 0.f;
    if (df >= 1u && df <= 4u) {
        float e = tgt - s_fpp_c; while (e > 2048.f) e -= 4096.f; while (e < -2048.f) e += 4096.f;
        const float k = tau > 0.f ? 1.f - expf(-((float)df / 60.f) / tau) : 1.f;
        s_fpp_c += e * k;
        if (fabsf(tgt - s_fpp_c) < 0.5f) s_fpp_c = tgt;
    }
    const int ci = (int)lroundf(s_fpp_c);
    if (ci == 0) return;
    float L0[9], L0T[9], L8[9], W8[9], Rc[9], W8n[9], L8n[9];
    sf_load((const int16_t *)(ram + AP_NODES), L0);
    int16_t *P8 = (int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * 8u);
    sf_load(P8, L8);
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) L0T[r*3+c] = L0[c*3+r];
    ao_mul(L0, L8, W8); ao_euler(0, ci, 0, Rc); ao_mul(Rc, W8, W8n); ao_mul(L0T, W8n, L8n);
    for (int i = 0; i < 9; i++) if (fabsf(L8n[i]) > 7.9f) return;              /* не матрица поворота - не трогаем */
    if (!s_sf.papplied) { memcpy(s_sf.psaved, P8, sizeof s_sf.psaved); s_sf.papplied = 1; }   /* стрейф таз не писал - вернуть игре её */
    sf_store(L8n, P8); memcpy(s_sf.pwrote, P8, sizeof s_sf.pwrote);
}
static int s_fp_vf = 0;   /* 16.12 (3): эта отрисовка повернула её ровно на курс камеры прохода (fpv) - для глаза (fp_head_note) */
static void strafe_draw_enter(void) {
    extern uint64_t s_frame_count;
    s_fp_vf = 0;
    s_sf.applied = 0; s_sf.papplied = 0; s_sf.gapplied = 0; s_sf.rapplied = 0; s_sf.t0applied = 0;
    s_qsb.turn_now = 0;                                                        /* 12.11 (C2): доворот этой отрисовки - для смены оружия */
    { static int dbg = -1;                                                     /* DC_STRAFE_DBG=1: курс каждой отрисовки в прицеле */
      if (dbg < 0) { const char *e = getenv("DC_STRAFE_DBG"); dbg = (e && (*e == '1' || *e == '2')) ? 1 : 0; }
      uint8_t *rd = memory_get_ram_ptr();
      if (dbg && rd && rd[0xB92C9] == 6) {
          const int16_t *Md = (const int16_t *)(rd + 0xB928Cu);
          const int yrd = (int)lroundf(atan2f((float)Md[2], (float)Md[0]) / AO_ANG) & 4095;
          const int ry = *(const int16_t *)(rd + 0xB92B6u) & 4095;
          fprintf(stderr, "strafedbg: f=%u sub=%d ramyaw=%d matyaw=%d R4=%.3f aim=%d fresh=%d%c", (uint32_t)s_frame_count, rd[0xB92CA], ry, yrd,
                  (float)Md[4] / 4096.f, s_sf.aim_q, (uint32_t)s_frame_count - s_sf.frame <= 3u, 10);
      } }
    const int fresh = (uint32_t)s_frame_count - s_sf.frame <= 3u;
    /* 14.12: от первого лица - стойка, пока она стоит без прицела (цель ног на остановке её ходьбы, sl_legs) */
    extern int dc_fp_active(void);
    const int fpa = dc_fp_active();
    if (fpa) { uint8_t *rs = memory_get_ram_ptr();
               if (rs && rs[0xB92C8] == 1 && rs[0xB92C9] == 0 && (lad_u32(rs, LAD_NODE0 + 56u) & 0x1FFFFFu) == 0xB928Cu) {
                   sl_live_pose(rs, s_sl.fp_idle); s_sl.fp_idle_ok = 1; } }
    if (!fresh && !s_sl.active) return;                                      /* ноги после стрейфа ещё возвращаются к ногам игры */
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    /* только мир и прицел; 14.12: от первого лица - и стоя, на ходу и на бегу без прицела (main.cpp, ветка после прицела) */
    const int fp_ok = fpa && (ram[0xB92C9] == 0 || ram[0xB92C9] == 1 || ram[0xB92C9] == 5);
    if (ram[0xB92C8] != 1 || (fresh && ram[0xB92C9] != 6 && !fp_ok)) return;
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return;       /* корень скелета - узел игрока */
    /* ⭐ 14.12.2026 ночь, последнее: от первого лица вне прицела (main.cpp просила, dc_strafe_draw_fp) курс тела - курс камеры прохода
     * (memory.c dc_nots_view_q): камера прохода посчитана до её отрисовки, а кадры между тактами держат её с камерой - тело смотрит
     * ровно туда же, куда камера, в каждом кадре. Направление ног (legs_q) сдвигается на ту же разницу: шаг от тела тот же */
    const int fpv = fresh && fp_ok && (uint32_t)s_frame_count - s_sf.fpv <= 3u;
    if (fpv) { extern int dc_nots_view_q(int *q); int vq = 0;
               if (dc_nots_view_q(&vq)) { const int dv = ((vq - s_sf.aim_q + 2048) & 4095) - 2048;
                                          s_sf.aim_q = vq; s_sf.legs_q = (s_sf.legs_q + dv) & 4095; s_fp_vf = 1; } }
    static float sgn = 0.f;
    if (sgn == 0.f) { const char *e = getenv("DC_STRAFE_SIGN"); sgn = (e && atoi(e) < 0) ? -1.f : 1.f; }
    int16_t *M = (int16_t *)(ram + 0xB928Cu);
    float R[9], Ry[9], Rn[9]; sf_load(M, R);
    /* 12.10.2026 вечер (игрок: «стрейф не работает вообще, Регина моментально поворачивается туда, куда жму»): здесь стояла
     * проверка «R - чистый поворот вокруг вертикали» (R[4] = 1). Но 0xB928C - матрица ВИДА: камера зоны игры x поворот
     * Регины (замер на копии слота 0: R4 != 1, курс матрицы - курс RAM + 1576, в ST403 было -164 и R4 ~ 1 - потому тест
     * там проходил). Под любым наклоном камеры зоны проверка молча выключала разворот. Поворот справа R*Ry - вокруг её
     * собственной вертикали, он верен при любой камере зоны; проверка убрана. */
    /* поворот = курс прицела минус ЖИВОЙ курс логики из RAM (замер DC_STRAFE_DBG: матрица строится из него в том же кадре, но
     * со своим постоянным сдвигом ~ -164 кванта - потому поворот «на разницу», а не «на абсолютный курс»: сдвиг сохраняется,
     * и стрейф рисуется ровно как стойка прицела) */
    const int ry = *(const int16_t *)(ram + 0xB92B6u) & 4095;
    const int dqs = fresh ? (int)lroundf(sgn * (float)(((s_sf.aim_q - ry + 2048) & 4095) - 2048)) : 0;
    if (dqs != 0) {
        ao_euler(0, dqs, 0, Ry); ao_mul(R, Ry, Rn);
        memcpy(s_sf.saved, M, sizeof s_sf.saved); sf_store(Rn, M); memcpy(s_sf.wrote, M, sizeof s_sf.wrote);
        s_sf.applied = 1;
        s_qsb.turn_now = dqs;
    }
    { static int dbg2 = -1; if (dbg2 < 0) { const char *e = getenv("DC_STRAFE_DBG"); dbg2 = (e && (*e == '1' || *e == '2')) ? 1 : 0; }
      if (dbg2) fprintf(stderr, "strafedbg:   drawn matyaw=%d (turned %d) legs %d%c", (int)lroundf(atan2f((float)M[2], (float)M[0]) / AO_ANG) & 4095,
                        dqs, s_sf.legs_q, 10); }
    sl_legs(ram, fresh);                                                    /* ноги - из набора стрейфов игрока */
    fp_run_pelvis(ram, fpv, dqs);                                           /* 14.12 ночь: от первого лица на бегу таз и ноги - по бегу */
}
/* 14.12.2026 ночь, последнее: DC_FP_TURN_DBG=1 - от первого лица каждая отрисовка: курс камеры прохода (view), курс логики (ram),
 * нарисованный курс (курс логики + поворот стрейфа) и его отставание от камеры (lag), курс матрицы актёра после всех правок (в нём
 * ещё камера зоны игры - смотреть на постоянство mat-view), доля поворота таза на бегу */
static void fp_turn_log(void) {
    static int en = -1; if (en < 0) { const char *e = getenv("DC_FP_TURN_DBG"); en = (e && *e == '1') ? 1 : 0; }
    if (!en) return;
    extern int dc_fp_active(void); if (!dc_fp_active()) return;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram || ram[0xB92C8] != 1) return;
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return;
    extern int dc_nots_view_q(int *q); int vq = 0; if (!dc_nots_view_q(&vq)) return;
    extern uint64_t s_frame_count;
    const int ry = *(const int16_t *)(ram + 0xB92B6u) & 4095, dr = (ry + s_qsb.turn_now) & 4095;
    const int16_t *M = (const int16_t *)(ram + 0xB928Cu);
    const int my = (int)lroundf(atan2f((float)M[2], (float)M[0]) / AO_ANG) & 4095;
    fprintf(stderr, "fpturn: f=%u act=%d sub=%d view=%d ram=%d drawn=%d lag=%d mat=%d mat-view=%d pelvis=%.0f%c", (uint32_t)s_frame_count,
            ram[0xB92C9], ram[0xB92CA], vq, ry, dr, ((dr - vq + 2048) & 4095) - 2048, my, ((my - vq + 2048) & 4095) - 2048, s_fpp_c, 10);
}
static void strafe_draw_exit(void) {
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) { s_sf.applied = s_sf.papplied = s_sf.gapplied = s_sf.rapplied = 0; return; }
    if (s_sf.rapplied) {                                                       /* качание таза - вернуть смещение корня */
        s_sf.rapplied = 0;
        int16_t *rp = (int16_t *)(ram + LAD_NODE0 + 68u);
        if (rp[0] == s_sf.rwrote[0] && rp[1] == s_sf.rwrote[1] && rp[2] == s_sf.rwrote[2]) for (int k = 0; k < 3; k++) rp[k] = s_sf.rsaved[k];
    }
    if (ram[0xB92C8] == 1 && ram[0xB92C9] == 6 && (lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) == 0xB928Cu) gait_offsets_capture(ram);
    if (s_sf.t0applied) {                                                      /* корпус (узел 0) - как его построила игра */
        s_sf.t0applied = 0;
        int16_t *N0 = (int16_t *)(ram + AP_NODES);
        if (!memcmp(N0, s_sf.t0wrote, sizeof s_sf.t0wrote)) memcpy(N0, s_sf.t0saved, sizeof s_sf.t0saved);
    }
    if (s_sf.gapplied) {                                                       /* ноги шага вбок - как их построила игра */
        s_sf.gapplied = 0;
        static const int legs[2] = { 9, 12 };
        for (int i = 0; i < 2; i++) for (int j = 0; j < 3; j++) {
            int16_t *Ln = (int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)(legs[i] + j));
            if (!memcmp(Ln, s_sf.gwrote[i][j], sizeof s_sf.gwrote[i][j])) memcpy(Ln, s_sf.gsaved[i][j], sizeof s_sf.gsaved[i][j]);
        }
    }
    if (s_sf.papplied) {                                                       /* таз - вернуть локальную матрицу, как её построила игра */
        s_sf.papplied = 0;
        int16_t *P8 = (int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * 8u);
        if (!memcmp(P8, s_sf.pwrote, sizeof s_sf.pwrote)) memcpy(P8, s_sf.psaved, sizeof s_sf.psaved);
    }
    if (!s_sf.applied) return;
    s_sf.applied = 0;
    int16_t *M = (int16_t *)(ram + 0xB928Cu);
    if (!memcmp(M, s_sf.wrote, sizeof s_sf.wrote)) memcpy(M, s_sf.saved, sizeof s_sf.saved);
}
/* 13.10 поздний вечер (3): DC_POSE_LOG=1 - нарисованная поза Регины на входе в её отрисовку, после всех наших правок (руки и
 * голова - ao, ноги и корпус - стрейф): углы локальных матриц узлов 0 (корпус), 7 (голова), 8 (таз), смещение корня и курс
 * нарисованной матрицы самой Регины (0xB928C). Кольцо узлов порта (node_ring) пишет углы игры, без наших правок, - для поиска
 * дрожи нарисованного оно не годится */
static void pose_log(void) {
    static int en = -1; if (en < 0) { const char *e = getenv("DC_POSE_LOG"); en = (e && *e == '1') ? 1 : 0; }
    if (!en) return;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return;       /* корень скелета - узел игрока */
    extern uint64_t s_frame_count;
    static const int nodes[3] = { 0, 7, 8 };
    int q[4][3]; float L[9];
    for (int i = 0; i < 3; i++) { sf_load((const int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)nodes[i]), L); ao_decompose(L, q[i]); }
    sf_load((const int16_t *)(ram + 0xB928Cu), L); ao_decompose(L, q[3]);
    /* 21.10: wy - нарисованный курс в мире (матрица её отрисовки без камеры зоны 0xBF9F4: Rc^T * M), его можно сравнивать с yaw */
    float C[9], W0[3]; sf_load((const int16_t *)(ram + 0xBF9F4u), C);
    for (int j = 0; j < 3; j++) W0[j] = C[0] * L[j] + C[3] * L[3 + j] + C[6] * L[6 + j];
    const int wyq = (int)lroundf(atan2f(W0[2], W0[0]) / AO_ANG) & 4095;
    const int16_t *rp = (const int16_t *)(ram + LAD_NODE0 + 68u);
    fprintf(stderr, "poselog: f=%u aw=%d act=%d sub=%d n0=%d,%d,%d n7=%d,%d,%d n8=%d,%d,%d m=%d,%d,%d root=%d,%d,%d yaw=%d wy=%d%c",
            (uint32_t)s_frame_count, dc_aim_walk_mode(), ram[0xB92C9], ram[0xB92CA], q[0][0], q[0][1], q[0][2], q[1][0], q[1][1], q[1][2],
            q[2][0], q[2][1], q[2][2], q[3][0], q[3][1], q[3][2], rp[0], rp[1], rp[2], (int)*(const int16_t *)(ram + 0xB92B6u), wyq, 10);
}
/* 12.11.2026 вечер (C2): смена оружия быстрым слотом - то же на отрисовке (вход func_80073F10, после стрейфа). В прицеле
 * стрейф рисует всю модель довёрнутой к перекрестию (поворот матрицы 0xB928C на «курс прицела - курс логики»), а после смены
 * она уже не в прицеле - доворот пропадал в один кадр (замер, прицел со смены: мировой курс тот же, вся модель скачком
 * поворачивалась). Теперь доворот и смещение корня скелета (узел 0, +68), как они нарисованы до загрузки, уходят к живым тем же
 * весом, что и углы костей (ao_qs_blend_post). Выход - qsb_draw_exit (матрицу возвращает strafe_draw_exit). */
static int s_qsb_dq_now = 0;   /* 15.12 ночь: доворот модели этой отрисовки от смены оружия - курс нарисованной модели (fp_head_note) */
static void qsb_draw_enter(void) {
    extern uint64_t s_frame_count; const uint64_t fr = s_frame_count;
    s_qsb.rapplied = 0; s_qsb_dq_now = 0;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return;       /* корень скелета - узел игрока */
    int16_t *rp = (int16_t *)(ram + LAD_NODE0 + 68u);
    float s = -1.f;
    if (s_qsb.on && fr >= s_qsb.f1 && s_qsb.nt > 0) {
        const float t = (float)(fr - s_qsb.f1) / (2.f * (float)s_qsb.nt);
        if (t < 1.f) s = t * t * (3.f - 2.f * t);
    }
    if (s < 0.f) {                                                             /* перехода нет - запомнить нарисованное */
        const int n = dc_qslot_pose_switch(NULL, NULL);
        if (n < 0 || n != s_qsb.seen_n) return;                                /* идёт смена или её ещё не принял проход костей */
        s_qsb.turn_last = s_qsb.turn_now; s_qsb.draw_f = fr; s_qsb.droot_ok = 1;
        for (int k = 0; k < 3; k++) s_qsb.droot_last[k] = rp[k];
        return;
    }
    if (ram[0xB92C9] == 6) return;                                             /* снова в прицеле - доворот ведёт стрейф */
    const int dq = (int)lroundf((float)s_qsb.src_turn * (1.f - s));
    if (dq && !s_sf.applied) {
        int16_t *M = (int16_t *)(ram + 0xB928Cu);
        float R[9], Ry[9], Rn[9]; sf_load(M, R);
        ao_euler(0, dq, 0, Ry); ao_mul(R, Ry, Rn);
        memcpy(s_sf.saved, M, sizeof s_sf.saved); sf_store(Rn, M); memcpy(s_sf.wrote, M, sizeof s_sf.wrote);
        s_sf.applied = 1;                                                      /* матрицу вернёт strafe_draw_exit */
        s_qsb_dq_now = dq;
    }
    if (s_qsb.src_root_ok) {
        for (int k = 0; k < 3; k++) {
            s_qsb.rsaved[k] = rp[k];
            rp[k] = (int16_t)lroundf((float)rp[k] + (float)(s_qsb.src_droot[k] - rp[k]) * (1.f - s));
            s_qsb.rwrote[k] = rp[k];
        }
        s_qsb.rapplied = 1;
    }
}
static void qsb_draw_exit(void) {
    if (!s_qsb.rapplied) return;
    s_qsb.rapplied = 0;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    int16_t *rp = (int16_t *)(ram + LAD_NODE0 + 68u);
    if (rp[0] == s_qsb.rwrote[0] && rp[1] == s_qsb.rwrote[1] && rp[2] == s_qsb.rwrote[2]) for (int k = 0; k < 3; k++) rp[k] = s_qsb.rsaved[k];
}
/* 14.11.2026 (сборка Dev_Kick): удар ногой - корень скелета (узел 0, +68, в системе Регины) на время отрисовки идёт к корню
 * кадра удара тем же весом, что и углы костей (ao_kick_post): прыжок, вынос вперёд, низкая стойка. Выход возвращает корень
 * игры - её место, столкновения и камера сдвига не видят. */
static void kick_draw_enter(void) {
    s_kk.rapplied = 0;
    int ang[45], root[3];
    const float w = dc_kick_pose(ang, root);
    if (w <= 0.f) return;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return;       /* корень скелета - узел игрока */
    int16_t *rp = (int16_t *)(ram + LAD_NODE0 + 68u);
    for (int k = 0; k < 3; k++) {
        s_kk.rsaved[k] = rp[k];
        rp[k] = (int16_t)lroundf((float)rp[k] + ((float)root[k] - (float)rp[k]) * w);
        s_kk.rwrote[k] = rp[k];
    }
    s_kk.rapplied = 1;
}
static void kick_draw_exit(void) {
    if (!s_kk.rapplied) return;
    s_kk.rapplied = 0;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    int16_t *rp = (int16_t *)(ram + LAD_NODE0 + 68u);
    if (rp[0] == s_kk.rwrote[0] && rp[1] == s_kk.rwrote[1] && rp[2] == s_kk.rwrote[2]) for (int k = 0; k < 3; k++) rp[k] = s_kk.rsaved[k];
}
/* ⭐ 20.11.2026 ночь (игрок, слот 17, ST109: «Идешь вправо-влево и через ступеньку... это выглядит не гладко... чтобы она просто
 * плавно там за полсекунды или секунду... на высоту этой ступеньки поднималась, когда заходит на нее и когда сходит, опускалась»;
 * «дрыкается... как будто подпрыгивает»). Игра ставит её высоту на ступеньке за один такт (его запись: 100 за такт в режиме 1).
 * Нарисованная высота теперь идёт за высотой игры пружиной без перелёта (DC_STEP_SMOOTH мс до 95 %, умолч. 500): на ступеньке
 * сдвиг корня скелета (узел 0, +68) берёт разницу на себя и гаснет. Ту же разницу берёт точка слежения нашей камеры (memory.c,
 * dc_step_off) - камера и модель поднимаются вместе. Логика игры, столкновения и прицел - как у игры. DC_STEP_SMOOTH=0 - как было.
 * Ступенька - одиночный скачок высоты 30..400 в режиме 1 после такта без скачка; больше 400, другая комната, загрузка - сброс. */
static struct { int have, room, dprev, dcur; int16_t y; float off, vel; unsigned long long tick; } s_step;
static struct { int applied; int16_t saved[3], wrote[3]; } s_stepd;
static float step_w(void) {
    static float w = -1.f;
    if (w < 0.f) { const char *e = getenv("DC_STEP_SMOOTH"); const float ms = e ? (float)atof(e) : 500.f;
                   w = ms > 0.f ? 4.74f / (ms / 1000.f) : 0.f;
                   fprintf(stderr, "step: Regina's drawn height follows a floor step in %.0f ms (DC_STEP_SMOOTH, 0 off)%c", ms > 0.f ? ms : 0.f, 10); }
    return w;
}
static int step_log(void) { static int v = -1; if (v < 0) { const char *e = getenv("DC_STEP_LOG"); v = (e && *e == '1') ? 1 : 0; } return v; }
float dc_step_off(void) {
    const float w = step_w(); if (w <= 0.f) return 0.f;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return 0.f;
    extern uint64_t gpu_flip_seq(void); extern int dc_room_current(void);
    const unsigned long long q = (unsigned long long)gpu_flip_seq();
    const int16_t y = lad_s16(ram, 0xB92AEu);
    const int room = dc_room_current();
    if (!s_step.have || room != s_step.room || q < s_step.tick || q > s_step.tick + 10u) {
        if (s_step.have && fabsf(s_step.off) >= 0.5f && step_log())
            fprintf(stderr, "step: reset (room %d -> %d, tick %llu -> %llu), offset %.1f dropped%c", s_step.room, room, s_step.tick, q, s_step.off, 10);
        s_step.have = 1; s_step.room = room; s_step.y = y; s_step.off = s_step.vel = 0.f; s_step.tick = q; s_step.dprev = s_step.dcur = 0;
        return 0.f;
    }
    if (q != s_step.tick) {                                                    /* новый такт: пружина к нулю (точное решение) */
        const float wt = w / 30.f, ex = expf(-wt);
        for (unsigned long long i = s_step.tick; i < q; i++) {
            const float k = s_step.vel + wt * s_step.off;
            s_step.off = (s_step.off + k) * ex; s_step.vel = (s_step.vel - wt * k) * ex;
            s_step.dprev = s_step.dcur; s_step.dcur = 0;
        }
        if (fabsf(s_step.off) < 0.05f && fabsf(s_step.vel) < 0.05f) s_step.off = s_step.vel = 0.f;
        s_step.tick = q;
        if (step_log() && s_step.off != 0.f)
            fprintf(stderr, "step: tick %llu y %d offset %.1f speed %.1f%c", q, (int)y, s_step.off, s_step.vel, 10);
    }
    if (y != s_step.y) {
        const int d = (int)y - (int)s_step.y;
        s_step.y = y; s_step.dcur += d;
        if (ram[0xB92C8] == 1 && abs(d) >= 30 && abs(d) <= 400 && abs(s_step.dprev) < 20) {
            s_step.off -= (float)d;                                            /* нарисованная высота не скачет */
            if (step_log()) fprintf(stderr, "step: tick %llu floor step %d -> %d (%+d), drawn offset now %.1f%c", q, (int)y - d, (int)y, d, s_step.off, 10);
        } else if (abs(d) > 400) { s_step.off = s_step.vel = 0.f; }
    }
    return s_step.off;
}
static void step_draw_enter(void) {
    s_stepd.applied = 0;
    const int di = (int)lroundf(dc_step_off()); if (!di) return;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return;       /* корень скелета - узел игрока */
    int16_t *rp = (int16_t *)(ram + LAD_NODE0 + 68u);
    for (int k = 0; k < 3; k++) s_stepd.saved[k] = rp[k];
    rp[1] = (int16_t)(rp[1] + di);
    for (int k = 0; k < 3; k++) s_stepd.wrote[k] = rp[k];
    s_stepd.applied = 1;
}
static void step_draw_exit(void) {
    if (!s_stepd.applied) return;
    s_stepd.applied = 0;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    int16_t *rp = (int16_t *)(ram + LAD_NODE0 + 68u);
    if (step_log()) fprintf(stderr, "step: drawn root y %d (game %d), node 0 world y %d, her y %d%c", rp[1], s_stepd.saved[1],
                            (int)(int32_t)lad_u32(ram, 0xB9504u), (int)lad_s16(ram, 0xB92AEu), 10);
    if (rp[0] == s_stepd.wrote[0] && rp[1] == s_stepd.wrote[1] && rp[2] == s_stepd.wrote[2]) for (int k = 0; k < 3; k++) rp[k] = s_stepd.saved[k];
}
/* ===== ОТ ПЕРВОГО ЛИЦА: «ВИРТУАЛЬНАЯ КОСТЬ КОРПУСА» (14.12.2026, CAMERA -> First Person, memory.c dc_fp_active) ===============
 * Игрок: «камера жёстко констрейнена к корпусу... он не дёргается анимацией своей, он стабилен полностью. Не шатается, не
 * офсетится», «все анимации стрельбы с руками трогать не надо. Именно условная виртуальная кость корпуса, мы ею крутим. Мувмент ног
 * остается такой же, как при прицеливании». func_80073F10 сцепляет узлы на месте: узел 0 (корпус) - от матрицы актёра M
 * (0xB928C, вид камеры игры), остальные - от родителей; затем по ним проецирует (GTE, переприцел в нашу камеру: вид' = D вид + T,
 * memory.c dc_nots_get_delta). На входе в неё (здесь, после всех прочих правок отрисовки) ЛОКАЛЬНЫЕ узлы переписываются так:
 *  - корпус (узел 0): в нашем виде - постоянный поворот (система камеры) и место (0, U, -F) от глаза (глаз ставит memory.c: пояс
 *    + Np^T (0,-U,F)). В виде игры это D^-1 (Rv, tv - T), локально - M^-1 от того: ни шага, ни качания, ни наклона анимации;
 *  - руки (узлы 1 и 4): с 14.12 ночи по умолчанию (DC_FP_ARMS=0) - от неподвижного корпуса как есть (поворот корпуса игры у них
 *    пропадает, плечи на месте - в беге иначе отрывались). DC_FP_ARMS=1 - прежнее: как их ставит игра относительно её системы
 *    (поворот корпуса игры R0 на руку), только эта система - камера;
 *  - таз (узел 8): мировой поворот - как у игры (ноги идут, как она их ведёт, и стрейф прицела), место - от пояса, как у игры
 *    (DC_FP_LEGS=0); DC_FP_LEGS=1 - таз на месте, где его ставит игра;
 *  - голова (узел 7) - от неподвижного корпуса; её не видно (растр).
 * На выходе - вернуть то, что сцепка не переписала (повороты она заменяет сцепленными - так и у игры). */
static struct { uint32_t mask; int16_t s[16][12], w[16][12]; } s_fpd;
static int fp_inv3(const float *m, float *o) {
    const float c0 = m[4]*m[8] - m[5]*m[7], c1 = m[5]*m[6] - m[3]*m[8], c2 = m[3]*m[7] - m[4]*m[6];
    const float det = m[0]*c0 + m[1]*c1 + m[2]*c2;
    if (fabsf(det) < 1e-6f) return 0;
    const float k = 1.f / det;
    o[0] = c0*k; o[1] = (m[2]*m[7] - m[1]*m[8])*k; o[2] = (m[1]*m[5] - m[2]*m[4])*k;
    o[3] = c1*k; o[4] = (m[0]*m[8] - m[2]*m[6])*k; o[5] = (m[2]*m[3] - m[0]*m[5])*k;
    o[6] = c2*k; o[7] = (m[1]*m[6] - m[0]*m[7])*k; o[8] = (m[0]*m[4] - m[1]*m[3])*k;
    return 1;
}
static int16_t fp_s16(float v) { if (v > 32767.f) v = 32767.f; if (v < -32768.f) v = -32768.f; return (int16_t)lroundf(v); }
static void fp_node_put(uint8_t *ram, int f, const float *R, const float *t) {     /* сохранить игровое, записать своё */
    int16_t *N = (int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)f);
    for (int i = 0; i < 9; i++) s_fpd.s[f][i] = N[i];
    for (int i = 0; i < 3; i++) s_fpd.s[f][9 + i] = N[34 + i];
    if (R) sf_store(R, N);
    if (t) for (int i = 0; i < 3; i++) N[34 + i] = fp_s16(t[i]);
    for (int i = 0; i < 9; i++) s_fpd.w[f][i] = N[i];
    for (int i = 0; i < 3; i++) s_fpd.w[f][9 + i] = N[34 + i];
    s_fpd.mask |= 1u << f;
}
static float s_fp_aimw = -1.f;                 /* 14.12 поздний вечер: доля тела прицела (0 - от первого лица, 1 - тело игры), < 0 - заново */
static void ft_slerp(const float *ma, const float *mb, float t, float *m);   /* ниже (стопы в кат-сценах) */
static void fp_draw_enter(void) {
    s_fpd.mask = 0;
    extern int dc_fp_active(void);
    if (!dc_fp_active()) { s_fp_aimw = -1.f; return; }
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return;       /* корень скелета - узел игрока */
    /* 14.12 поздний вечер (игрок: «Анимацию рук пока менять не надо. Вот как они были в камере из-за плеча при прицеливании, так они
     * ... и оставь их. То есть корпус с руками особо не анимируется дополнительно... Просто есть слой поворота торса с шеей, с головой,
     * в зависимости от наклона... в камере из-за плеча было то же самое в прицеливании»). Прогон t4 (s49): в прицеле корпус игры
     * повёрнут на 36 градусов и наклонён вперёд на 18-34 (стойка, байт высоты рук), а здесь он рисовался ровным в системе камеры -
     * руки (они от корпуса игры) отрывались от плеч: левое плечо выходило на 167 вперёд и вставало рядом с глазом (большая рука
     * слева в кадре на прицеле вниз), пояс был на 96 выше пояса стойки (ноги над полом). Теперь в прицеле (действие 6) тело - тело
     * прицела из-за плеча целиком: здесь ничего не переписывается (стойка, руки, байт высоты рук и доворот - на весь взгляд, main.cpp),
     * камера - на своём ровном месте (memory.c). Вход и выход - смесь за DC_FP_AIM_BLEND тактов (6): корпус и руки - по кратчайшей
     * дуге, места - по прямой, таз с ногами - от пояса. DC_FP_AIM_GAME=0 - как было (memory.c dc_fp_aim_game). */
    extern int dc_fp_aim_game(void);
    static int nstep = -1;
    if (nstep < 0) { const char *e = getenv("DC_FP_AIM_BLEND"); nstep = e ? atoi(e) : 6; if (nstep < 0) nstep = 0;
                     fprintf(stderr, "first person: into and out of the aim the body blends over %d tick(s) (DC_FP_AIM_BLEND)%c", nstep, 10); }
    /* ⭐ 14.12.2026 ночь (игрок: «мне нравится, как она перемещается, ну, и её тело, в том числе с торсом, перемещаются при
     * прицеливании. А вне прицеливания корпус просто залочен, и анимации выглядят очень странно. Ты можешь вернуть, ну, нормальное
     * поведение корпуса?» - «Ну, с камеры от первого лица, да»): и вне прицела тело - тело игры как есть, как в прицеле: здесь ничего
     * не переписывается (стоит, идёт, бежит - корпус и руки по её анимации, таз и ноги - как их ставит стрейф, sl_legs). Камера - на
     * своём ровном месте, как в прицеле (memory.c): анимация корпуса её не качает. DC_FP_BODY_GAME=0 - как было: вне прицела корпус
     * неподвижен в системе камеры (ниже), в прицел и из него - смесь. При DC_FP_AIM_GAME=0 - как было везде. */
    static int bodyg = -1;
    if (bodyg < 0) { const char *e = getenv("DC_FP_BODY_GAME"); bodyg = (e && *e == '0') ? 0 : 1;
                     fprintf(stderr, "first person: outside the aim the body is %s (DC_FP_BODY_GAME=%d)%c",
                             bodyg ? "the game's body as it is, as in the aim" : "held in the camera's view, the torso fixed", bodyg, 10); }
    { const float to = (dc_fp_aim_game() && (bodyg || ram[0xB92C9] == 6)) ? 1.f : 0.f;
      if (s_fp_aimw < 0.f || nstep == 0) s_fp_aimw = to;
      else if (s_fp_aimw < to) { s_fp_aimw += 1.f / (float)nstep; if (s_fp_aimw > to) s_fp_aimw = to; }
      else if (s_fp_aimw > to) { s_fp_aimw -= 1.f / (float)nstep; if (s_fp_aimw < to) s_fp_aimw = to; } }
    const float aw = s_fp_aimw;
    if (aw >= 1.f) return;                                                      /* прицел: тело - как у камеры из-за плеча */
    extern int dc_nots_get_delta(float D[9], float T[3]);
    float D[9], T[3], Di[9]; if (!dc_nots_get_delta(D, T) || !fp_inv3(D, Di)) return;
    static int arms = -1, legs = -1;
    /* 14.12.2026 ночь (игрок: «При беге руки отваливаются от тела. Они прям совсем с телом рассинхронятся»): в беге (действие 5)
     * корпус игры наклонён на 27-36 градусов и повёрнут до 32 (прогоны ra_cur, ra_sgcur), а руки брали этот поворот поверх
     * неподвижного корпуса - плечи уходили на ~145 вперёд и вверх, к глазу. Прицел давно рисуется телом игры целиком (выше), так что
     * поворот корпуса игры на руках больше не нужен: по умолчанию руки - от неподвижного корпуса как есть (анимация рук игры
     * относительно корпуса, плечи на месте). DC_FP_ARMS=1 - как было. */
    if (arms < 0) { const char *e = getenv("DC_FP_ARMS"); arms = (e && *e == '1') ? 1 : 0;
                    e = getenv("DC_FP_LEGS"); legs = (e && *e == '1') ? 1 : 0;
                    fprintf(stderr, "first person: the torso is fixed in the camera's view; the arms %s; the pelvis %s (DC_FP_ARMS=%d, DC_FP_LEGS=%d)%c",
                            arms ? "as the game places them around her, around the camera" : "from the fixed torso as they are",
                            legs ? "where the game puts it" : "hangs from the waist as in the game", arms, legs, 10); }
    float Mr[9], Mi[9]; sf_load((const int16_t *)(ram + 0xB928Cu), Mr);
    if (!fp_inv3(Mr, Mi)) return;
    const int32_t Mt[3] = { (int32_t)lad_u32(ram, 0xB92A0u), (int32_t)lad_u32(ram, 0xB92A4u), (int32_t)lad_u32(ram, 0xB92A8u) };
    int16_t *N0 = (int16_t *)(ram + AP_NODES);
    float R0[9]; sf_load(N0, R0);
    const float t0[3] = { (float)N0[34], (float)N0[35], (float)N0[36] };
    /* корпус: в нашем виде - поворот Rv и место от глаза. 14.12 вечер (игрок: «меньше наклоняй торс, больше наклоняй саму голову с
     * шеей»): корпус наклонён на долю взгляда (memory.c dc_fp_lean), камера (голова) - на весь; в системе камеры корпус повёрнут
     * вокруг оси «вправо» на rel = наклон корпуса - взгляд (dc_fp_rel_pitch, по базису камеры этой D): Rv = Rx(rel) - вектор
     * системы корпуса (0, y, z) -> (0, y c + z s, -y s + z c). Пояс от глаза - минус (Rv n + e): n = (0, -NU, -NB) - основание шеи
     * от пояса в системе корпуса, e = (0, -(U-NU), F+NB) - глаз от основания шеи в системе головы. При rel = 0 - прежние Rv = 1
     * и (0, U, -F).
     * 14.12 ночь (его рисунок: торс, шея, голова): пояс от глаза - по той же цепочке из трёх суставов, что ставит глаз камеры
     * (memory.c dc_fp_eye_rel через dc_fp_waist_view); при цепочке из двух - ровно прежнее место. Корпус повёрнут как было (Rv). */
    float rel = 0.f; { extern float dc_fp_rel_pitch(void); rel = dc_fp_rel_pitch(); }
    const float rc = cosf(rel), rs = sinf(rel);
    const float Rv[9] = { 1.f, 0.f, 0.f,  0.f, rc, rs,  0.f, -rs, rc };
    float wc[3]; { extern void dc_fp_waist_view(float o[3]); dc_fp_waist_view(wc); }      /* пояс от глаза в нашем виде */
    const float tv[3] = { wc[0] - T[0], wc[1] - T[1], wc[2] - T[2] };
    float tg[3]; ao_mv(Di, tv, tg);                                            /* место в виде игры */
    float MDi[9]; ao_mul(Mi, Di, MDi);
    float R0n[9]; ao_mul(MDi, Rv, R0n);                                        /* M R0n = D^-1 Rv */
    const float dt[3] = { tg[0] - (float)Mt[0], tg[1] - (float)Mt[1], tg[2] - (float)Mt[2] };
    float t0n[3]; ao_mv(Mi, dt, t0n);
    float R0ni[9]; if (!fp_inv3(R0n, R0ni)) return;
    float A[9]; ao_mul(R0ni, R0, A);                                           /* поворот корпуса игры от неподвижного */
    /* таз и ноги: мировой поворот игры; место - от пояса, как у игры (или на месте игры) */
    int16_t *N8 = (int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * 8u);
    float R8[9], R8n[9], t8n[3]; sf_load(N8, R8); ao_mul(A, R8, R8n);
    { float t8[3] = { (float)N8[34], (float)N8[35], (float)N8[36] };
      if (legs) { float q[3], r8[3]; ao_mv(R0, t8, r8); for (int i = 0; i < 3; i++) q[i] = r8[i] + t0[i] - t0n[i]; ao_mv(R0ni, q, t8n); }
      else ao_mv(A, t8, t8n); }
    float Ra[2][9], ta[2][3];                                                  /* руки: поворот корпуса игры на них */
    static const int an[2] = { 1, 4 };
    /* 14.12: вне прицела руки - от корпуса её ходьбы, как его построила игра: ровный корпус стрейфа (sl_legs, среднее походки с
     * оружием) держит только таз и ноги; в прицеле - от ровного (оружие не качается) */
    float R0a[9]; memcpy(R0a, R0, sizeof R0a);
    if (s_sf.t0applied && ram[0xB92C9] != 6 && !memcmp(N0, s_sf.t0wrote, sizeof s_sf.t0wrote)) sf_load(s_sf.t0saved, R0a);
    if (arms) for (int k = 0; k < 2; k++) {
        int16_t *Nk = (int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)an[k]);
        float Rk[9]; sf_load(Nk, Rk); ao_mul(R0a, Rk, Ra[k]);
        const float tk[3] = { (float)Nk[34], (float)Nk[35], (float)Nk[36] }; ao_mv(R0a, tk, ta[k]);
    }
    if (aw > 0.f) {   /* 14.12 поздний вечер: к телу игры (прицел) и от него - в системе актёра M: повороты дугой, места по прямой */
        float R0b[9], t0b[3], R0bi[9];
        ft_slerp(R0n, R0, aw, R0b);
        for (int i = 0; i < 3; i++) t0b[i] = t0n[i] + (t0[i] - t0n[i]) * aw;
        if (!fp_inv3(R0b, R0bi)) return;
        { float W8[9], o[3], pf[3], pg[3], q[3];                                /* таз: мировой поворот - игры в обоих */
          const float t8g[3] = { (float)N8[34], (float)N8[35], (float)N8[36] };
          ao_mul(R0, R8, W8);
          ao_mv(R0n, t8n, o); for (int i = 0; i < 3; i++) pf[i] = t0n[i] + o[i];
          ao_mv(R0, t8g, o);  for (int i = 0; i < 3; i++) pg[i] = t0[i] + o[i];
          for (int i = 0; i < 3; i++) q[i] = pf[i] + (pg[i] - pf[i]) * aw - t0b[i];
          ao_mul(R0bi, W8, R8n); ao_mv(R0bi, q, t8n); }
        if (arms) for (int k = 0; k < 2; k++) {                                 /* руки: от первого лица -> как у игры */
            int16_t *Nk = (int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)an[k]);
            float Rk[9], Wf[9], Wg[9], Wb[9], o[3], pf[3], pg[3], q[3]; sf_load(Nk, Rk);
            const float tk[3] = { (float)Nk[34], (float)Nk[35], (float)Nk[36] };
            ao_mul(R0n, Ra[k], Wf); ao_mul(R0, Rk, Wg); ft_slerp(Wf, Wg, aw, Wb);
            ao_mv(R0n, ta[k], o); for (int i = 0; i < 3; i++) pf[i] = t0n[i] + o[i];
            ao_mv(R0, tk, o);     for (int i = 0; i < 3; i++) pg[i] = t0[i] + o[i];
            for (int i = 0; i < 3; i++) q[i] = pf[i] + (pg[i] - pf[i]) * aw - t0b[i];
            ao_mul(R0bi, Wb, Ra[k]); ao_mv(R0bi, q, ta[k]);
        }
        memcpy(R0n, R0b, sizeof R0b); memcpy(t0n, t0b, sizeof t0b);
    }
    for (int i = 0; i < 9; i++) if (fabsf(R0n[i]) > 7.9f || fabsf(R8n[i]) > 7.9f) return;   /* вне 4.12 - не трогаем */
    fp_node_put(ram, 0, R0n, t0n);
    fp_node_put(ram, 8, R8n, t8n);
    if (arms) for (int k = 0; k < 2; k++) fp_node_put(ram, an[k], Ra[k], ta[k]);
    { static int dbg = -1; static long n = 0;
      if (dbg < 0) { const char *e = getenv("DC_FP_DBG"); dbg = (e && *e == '1') ? 1 : 0; }
      if (++n <= 3 || (dbg && (n % 15) == 0)) {
          int qg[3], qa[3]; ao_decompose(R0, qg); ao_decompose(A, qa);
          fprintf(stderr, "first person: draw #%ld torso local game (%d,%d,%d) -> drawn %.0f,%.0f,%.0f (game %.0f,%.0f,%.0f), "
                          "torso of the game against the fixed one (%d,%d,%d), the torso %.3f against the view, the aim body %.2f, act %d sub %d%c",
                  n, qg[0], qg[1], qg[2], t0n[0], t0n[1], t0n[2], t0[0], t0[1], t0[2], qa[0], qa[1], qa[2], rel, aw,
                  ram[0xB92C9], ram[0xB92CA], 10);
      } }
}
static void fp_draw_exit(void) {
    if (!s_fpd.mask) return;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) { s_fpd.mask = 0; return; }
    for (int f = 0; f < 16; f++) {
        if (!(s_fpd.mask & (1u << f))) continue;
        int16_t *N = (int16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)f);
        if (!memcmp(N, s_fpd.w[f], 9 * sizeof(int16_t))) memcpy(N, s_fpd.s[f], 9 * sizeof(int16_t));   /* не сцеплен - вернуть */
        if (!memcmp(N + 34, s_fpd.w[f] + 9, 3 * sizeof(int16_t))) memcpy(N + 34, s_fpd.s[f] + 9, 3 * sizeof(int16_t));
    }
    s_fpd.mask = 0;
}
/* ⭐ 15.12.2026 (игрок: «когда Регина бежит, вот эта вот точка камеры с фиксированной головой у нее, да, она съезжает назад, то есть
 * она расходится с анимацией... нужно немножечко сблендить с основной анимацией именно трансформ головы, именно локацию. А поворот
 * оставить как есть... сделай это регулируемым параметром»): основание шеи (узел головы 7) нарисованной позы в системе Регины
 * (x вправо, y вниз, z вперёд) - в конце входа отрисовки, после всех правок позы (стрейф, ступенька, лестница). Камера первого лица
 * (memory.c) сдвигается на долю его отхода от места шеи в стойке, где стоит глаз. Замер 15.12 (walk_feet.py): её обычная ходьба -
 * шея до ~3 см вперёд и до ~4 см вниз, бег - ~13-16 см вперёд и ~4-10 см вниз. */
static struct { float p[3]; int act, sub; uint32_t f; int ok; float yaw; uint32_t mot; int fi, nf, bok; float bob[3];
                float pg[3], dp[3]; int pg_ok, lyaw_q, dturn_q;
                /* 16.12 (2): правка отрисовки - жёсткое преобразование узла 0 (Re, te), поза у камеры (pc - игры, pcf - с правкой),
                 * шея камеры в мире (cn), сверка отрисовки с камерой того же такта (ck_*) */
                float pgR[9], pgt[3], Re[9], te[3], pc[3], pcf[3], pc_yaw, cn[3], ck_g[3], ck_f[3], ck_w[3], ck_y;
                int pc_new, cn_ok, ck_ok, ck_gok, ck_wok;
                int vf, vf_dq, vq, vq_have; } s_fph;      /* 16.12 (3): отрисовка по курсу камеры, курс камеры этого такта */
/* ⭐ 15.12.2026 ночь, общее правило головы (игрок: «общее правило для головы сделай, чтобы она не расходилась с телом вообще, в
 * любых ситуациях»): своё покачивание зацикленного моушена - по его кадрам, как она его играет. Для каждого моушена (запись
 * 0xB92FC, кадр 0xB92E0, заголовок ключей 0xB92E4 - как у ходьбы, sl_core_walk) - шея нарисованной позы на каждом его кадре; когда
 * моушен дошёл до конца и пошёл заново (цикл; назад - тоже), покачивание кадра = шея этого кадра минус среднее по циклу. Разовые
 * моушены (выстрел и отдача, вход в прицел, толкание с места) цикла не проходят - покачивания у них нет, глаз идёт за шеей целиком
 * (memory.c). 16 моушенов, до 128 кадров; один и тот же адрес с другими данными (смена комнаты) - сумма первого кадра. */
#define FPB_NM 16
#define FPB_NF 128
typedef struct { uint32_t mot, sum, use; int nf, nseen, loops, last_fi; uint8_t seen[FPB_NF]; float t[FPB_NF][3]; } fpb_t;
static fpb_t s_fpb[FPB_NM];
static uint32_t s_fpb_use = 0, s_fpb_prev = 0;
static void fpb_note(uint8_t *ram) {
    s_fph.mot = 0; s_fph.fi = -1; s_fph.nf = 0; s_fph.bok = 0; s_fph.bob[0] = s_fph.bob[1] = s_fph.bob[2] = 0.f;
    const uint32_t dptr = lad_u32(ram, 0xB92FCu), data = dptr & 0x1FFFFFu, keys = lad_u32(ram, 0xB92E4u) & 0x1FFFFFu;
    if (keys < 0x10008u || keys >= 0x200000u || data < 0x10000u || lad_u32(ram, keys - 8u) != dptr) { s_fpb_prev = 0; return; }
    const uint32_t cnt = lad_u32(ram, keys - 4u);
    if (cnt < 1u || cnt >= (uint32_t)FPB_NF) { s_fpb_prev = 0; return; }
    const int nf = (int)cnt + 1;
    const uint32_t cur = lad_u32(ram, 0xB92E0u) & 0x1FFFFFu;
    if (data + 80u * (uint32_t)nf > 0x200000u || cur < data || (cur - data) % 80u != 0u || (cur - data) / 80u >= (uint32_t)nf) { s_fpb_prev = 0; return; }
    const int fi = (int)((cur - data) / 80u);
    const uint32_t sum = sl_core_sum(ram, data);
    int k = -1;
    for (int i = 0; i < FPB_NM; i++) if (s_fpb[i].use && s_fpb[i].mot == dptr && s_fpb[i].sum == sum && s_fpb[i].nf == nf) { k = i; break; }
    if (k < 0) {
        k = 0; for (int i = 1; i < FPB_NM; i++) if (s_fpb[i].use < s_fpb[k].use) k = i;
        memset(&s_fpb[k], 0, sizeof s_fpb[k]); s_fpb[k].mot = dptr; s_fpb[k].sum = sum; s_fpb[k].nf = nf; s_fpb[k].last_fi = -1;
    }
    fpb_t *b = &s_fpb[k]; b->use = ++s_fpb_use;
    if (s_fpb_prev == dptr && nf >= 8 && b->last_fi >= 0 &&
        ((b->last_fi >= nf - 3 && fi <= 2 && fi < b->last_fi) || (b->last_fi <= 2 && fi >= nf - 3 && fi > b->last_fi))) b->loops++;
    if (!b->seen[fi]) { b->seen[fi] = 1; b->nseen++; for (int c = 0; c < 3; c++) b->t[fi][c] = s_fph.p[c]; }
    else for (int c = 0; c < 3; c++) b->t[fi][c] += (s_fph.p[c] - b->t[fi][c]) * 0.5f;
    b->last_fi = fi; s_fpb_prev = dptr;
    s_fph.mot = dptr; s_fph.fi = fi; s_fph.nf = nf;
    if (b->loops >= 2 || (b->loops >= 1 && b->nseen >= nf)) {
        float m[3] = { 0.f, 0.f, 0.f }; int n = 0;
        for (int j = 0; j < nf; j++) if (b->seen[j]) { for (int c = 0; c < 3; c++) m[c] += b->t[j][c]; n++; }
        if (n > 0) { for (int c = 0; c < 3; c++) s_fph.bob[c] = b->t[fi][c] - m[c] / (float)n; s_fph.bok = 1; }
    }
}
/* ⭐ 16.12.2026 (прогон на exe 2A87308A, runs_h2_root_out.txt): камера первого лица считается ДО отрисовки Регины этого такта -
 * поза fp_head_note (конец входа отрисовки) у камеры такта N - поза отрисовки N-1, на такт позже. На быстрых движениях глаз
 * отставал от шеи: в начале толкания ящика шея падает на 6-9 см за такт - глаз был над ней на 9-12 см (такт опоздания и
 * сглаживание), узел головы скелета игры (0xB9500 + 7*172) на камере уже этого такта. Теперь у камеры - поза игры этого такта
 * (fp_head_pose, как fp_head_note), к ней - сдвиг правок самой отрисовки (стрейф, шаг назад, ступенька: поза после них минус поза
 * до них, fp_head_pre в начале входа отрисовки) с прошлой отрисовки; курс - логики этого такта с доворотом прошлой отрисовки
 * (скачок курса логики больше 256 за такт - разворот шага назад, его доворот приходит с отрисовкой - курс прошлой отрисовки);
 * покачивание - кадра моушена этого такта (fpb_look, без обучения). memory.c dc_fp_head_live, DC_FP_HEAD_LIVE=0 - как было. */
/* ⭐ 16.12.2026 (4) (игрок: «при получении урона, обычного урона, камера из Регины вылетать не должна. Она должна держаться.
 * От первого лица оставаться. При захватах и нокдауне, да, камера переходит в режим захвата и нокдауна»): правило головы
 * шло только в её обычном режиме (1). Обычный удар (режим 2, акты 0-2) первое лицо держит с 14.12 (DC_FP_HIT_KEEP),
 * а глаз на нём отпускал шею и вставал на прежнее место над поясом, пока анимация удара гнула тело. Теперь
 * правило головы - в любом её режиме, пока действует первое лицо (dc_fp_active: захват, нокдаун, сцены и смерть
 * забирают камеру, как было). Покачивание шага (доля Head Motion Blend) - только в режиме 1 (memory.c). DC_FP_HEAD_HIT=0 -
 * только режим 1, как exe 2FBCCE46 */
static int fp_head_mode_ok(const uint8_t *ram) {
    static int en = -1;
    if (en < 0) { const char *e = getenv("DC_FP_HEAD_HIT"); en = (e && *e == '0') ? 0 : 1;
                  fprintf(stderr, "first person: the head rule holds %s (DC_FP_HEAD_HIT=%d, 0 - in her normal mode only)%c",
                          en ? "in every state that keeps the view, an ordinary hit too" : "in her normal mode only", en, 10); }
    if (ram[0xB92C8] == 1) return 1;
    if (!en) return 0;
    extern int dc_fp_view(void);
    return dc_fp_view();                         /* 16.12 (8): и в сцене под нашей камерой (memory.c dc_fp_view) */
}
static int fp_head_pose(const uint8_t *ram, float *p, float *R, float *t) {   /* матрица узла 0 - только на входе отрисовки */
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu || !fp_head_mode_ok(ram)) return 0;   /* 16.12 (4) */
    const int16_t *N0 = (const int16_t *)(ram + AP_NODES);
    float R0[9], o[3]; sf_load(N0, R0); ao_mv(R0, AO_BONES[AO_HEAD].off, o);
    for (int i = 0; i < 3; i++) p[i] = (float)N0[34 + i] + o[i];
    if (R) memcpy(R, R0, sizeof R0);
    if (t) for (int i = 0; i < 3; i++) t[i] = (float)N0[34 + i];
    return 1;
}
/* ⭐ 16.12.2026 (2) (прогон на exe 12E3D720, runs_h2_live_out.txt): у камеры матрица узла 0 (+0) - НЕ локальная этого такта (её
 * переписывает сцепка отрисовки игры, func_80073F10, на месте): стоя шея выходила (-61, -1465, -24) вместо (24, -1465, -61), в
 * толкании глаз уходил от шеи на 18 см. Мировое место узла головы скелета игры (+20, int32) у камеры уже этого такта (сверка
 * прогона 2A87308A: отход глаза от него = шаг позы за такт). Шея позы игры этого такта у камеры - этот узел в её системе: от её места
 * (0xB92AC/AE/B0), повёрнут назад курсом логики (0xB92B6). Узел головы - дочерний узла 0 со смещением AO_HEAD, как в fp_head_pose */
static int fp_head_pose_n7(const uint8_t *ram, float *p) {
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu || !fp_head_mode_ok(ram)) return 0;   /* 16.12 (4) */
    int32_t n7[3]; memcpy(n7, ram + AP_NODES + 20u + 7u * AP_NODE_STRIDE, sizeof n7);
    const float hx = (float)lad_s16(ram, 0xB92ACu), hy = (float)lad_s16(ram, 0xB92AEu), hz = (float)lad_s16(ram, 0xB92B0u);
    const float a = (float)(*(const int16_t *)(ram + 0xB92B6u) & 4095) * AO_ANG, c = cosf(a), s = sinf(a);
    const float vx = (float)n7[0] - hx, vz = (float)n7[2] - hz;
    p[0] = c * vx - s * vz; p[1] = (float)n7[1] - hy; p[2] = s * vx + c * vz;
    return 1;
}
static void fp_head_pre(void) {
    extern int dc_fp_view(void);
    s_fph.pg_ok = 0;
    if (!dc_fp_view()) return;                   /* 16.12 (8): и в сцене под нашей камерой */
    const uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    s_fph.pg_ok = fp_head_pose(ram, s_fph.pg, s_fph.pgR, s_fph.pgt);
}
/* 16.12 (2): в конце входа отрисовки (fp_head_note) - (1) сверка с камерой этого такта: поза игры на входе отрисовки (матрица узла 0)
 * против позы камеры (узел головы), поза с правками, курс, шея в мире (её место + курс отрисовки x поза) против шеи, на которой
 * камера поставила глаз (memory.c dc_fp_head_cam_neck); (2) правки отрисовки (стрейф корпуса, корень смены оружия, удар,
 * лестница, ступенька) - как жёсткое преобразование узла 0: R0 после = Re R0 до, t0 после = Re t0 до + te; шея с правками
 * = Re шея + te (поворот правки сдвиг не теряет). Не поворот (определитель не 1) - сдвиг, как было */
static void fp_head_edit(const uint8_t *ram, const float *R0) {
    if (s_fph.pc_new) {
        s_fph.pc_new = 0;
        for (int i = 0; i < 3; i++) { s_fph.ck_g[i] = s_fph.pg_ok ? s_fph.pg[i] - s_fph.pc[i] : 0.f; s_fph.ck_f[i] = s_fph.p[i] - s_fph.pcf[i]; }
        float dy = s_fph.yaw - s_fph.pc_yaw;
        while (dy > 3.14159265f) dy -= 6.2831853f; while (dy < -3.14159265f) dy += 6.2831853f;
        s_fph.ck_y = dy / AO_ANG; s_fph.ck_gok = s_fph.pg_ok; s_fph.ck_wok = 0;
        if (s_fph.cn_ok) {
            const float hx = (float)lad_s16(ram, 0xB92ACu), hy = (float)lad_s16(ram, 0xB92AEu), hz = (float)lad_s16(ram, 0xB92B0u);
            const float c = cosf(s_fph.yaw), s = sinf(s_fph.yaw);
            const float w[3] = { hx + c * s_fph.p[0] + s * s_fph.p[2] - s_fph.cn[0], hy + s_fph.p[1] - s_fph.cn[1],
                                 hz - s * s_fph.p[0] + c * s_fph.p[2] - s_fph.cn[2] };
            s_fph.ck_w[0] = c * w[0] - s * w[2]; s_fph.ck_w[1] = w[1]; s_fph.ck_w[2] = s * w[0] + c * w[2]; s_fph.ck_wok = 1;
        }
        s_fph.ck_ok = 1;
    }
    s_fph.cn_ok = 0;
    int ok = 0; float Ri[9];
    if (s_fph.pg_ok && fp_inv3(s_fph.pgR, Ri)) {
        float E[9]; ao_mul(R0, Ri, E);
        const float det = E[0] * (E[4] * E[8] - E[5] * E[7]) - E[1] * (E[3] * E[8] - E[5] * E[6]) + E[2] * (E[3] * E[7] - E[4] * E[6]);
        if (fabsf(det - 1.f) < 0.2f) {
            const int16_t *N0 = (const int16_t *)(ram + AP_NODES);
            float et[3]; ao_mv(E, s_fph.pgt, et);
            memcpy(s_fph.Re, E, sizeof E);
            for (int i = 0; i < 3; i++) s_fph.te[i] = (float)N0[34 + i] - et[i];
            ok = 1;
        }
    }
    if (!ok) { for (int i = 0; i < 9; i++) s_fph.Re[i] = (i % 4 == 0) ? 1.f : 0.f; for (int i = 0; i < 3; i++) s_fph.te[i] = s_fph.dp[i]; }
}
static void fpb_look(const uint8_t *ram, float *bob, int *bok, uint32_t *mot, int *fi, int *nf) {
    *bok = 0; bob[0] = bob[1] = bob[2] = 0.f; *mot = 0; *fi = -1; *nf = 0;
    const uint32_t dptr = lad_u32(ram, 0xB92FCu), data = dptr & 0x1FFFFFu, keys = lad_u32(ram, 0xB92E4u) & 0x1FFFFFu;
    if (keys < 0x10008u || keys >= 0x200000u || data < 0x10000u || lad_u32(ram, keys - 8u) != dptr) return;
    const uint32_t cnt = lad_u32(ram, keys - 4u);
    if (cnt < 1u || cnt >= (uint32_t)FPB_NF) return;
    const int n = (int)cnt + 1;
    const uint32_t cur = lad_u32(ram, 0xB92E0u) & 0x1FFFFFu;
    if (data + 80u * (uint32_t)n > 0x200000u || cur < data || (cur - data) % 80u != 0u || (cur - data) / 80u >= (uint32_t)n) return;
    const int f = (int)((cur - data) / 80u);
    *mot = dptr; *fi = f; *nf = n;
    const uint32_t sum = sl_core_sum(ram, data);
    for (int i = 0; i < FPB_NM; i++) if (s_fpb[i].use && s_fpb[i].mot == dptr && s_fpb[i].sum == sum && s_fpb[i].nf == n) {
        const fpb_t *b = &s_fpb[i];
        if (!(b->loops >= 2 || (b->loops >= 1 && b->nseen >= n)) || !b->seen[f]) return;
        float m[3] = { 0.f, 0.f, 0.f }; int k = 0;
        for (int j = 0; j < n; j++) if (b->seen[j]) { for (int c = 0; c < 3; c++) m[c] += b->t[j][c]; k++; }
        if (k > 0) { for (int c = 0; c < 3; c++) bob[c] = b->t[f][c] - m[c] / (float)k; *bok = 1; }
        return;
    }
}
static void fp_head_note(void) {
    extern int dc_fp_view(void); extern uint64_t s_frame_count;
    if (!dc_fp_view()) { s_fph.ok = 0; return; } /* 16.12 (8): и в сцене под нашей камерой */
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return;       /* корень скелета - узел игрока */
    if (!fp_head_mode_ok(ram)) { s_fph.ok = 0; return; }                         /* 16.12 (4): и обычный удар */
    const int16_t *N0 = (const int16_t *)(ram + AP_NODES);
    float R0[9], o[3]; sf_load(N0, R0); ao_mv(R0, AO_BONES[AO_HEAD].off, o);
    for (int i = 0; i < 3; i++) s_fph.p[i] = (float)N0[34 + i] + o[i];
    /* 15.12 ночь, общее правило: курс нарисованной модели - курс логики (0xB92B6) и доворот этой отрисовки (стрейф к перекрестию,
     * смена оружия). Матрица 0xB928C для этого не годится - в ней ещё камера зоны игры (в толкании ящика в ST10D глаз от неё уходил
     * на 16 см вбок) */
    s_fph.yaw = (float)((*(const int16_t *)(ram + 0xB92B6u) + s_qsb.turn_now + s_qsb_dq_now) & 4095) * AO_ANG;
    s_fph.act = ram[0xB92C9]; s_fph.sub = ram[0xB92CA]; s_fph.f = (uint32_t)s_frame_count; s_fph.ok = 1;
    s_fph.lyaw_q = *(const int16_t *)(ram + 0xB92B6u) & 4095; s_fph.dturn_q = s_qsb.turn_now + s_qsb_dq_now;   /* 16.12 */
    s_fph.vf = s_fp_vf; s_fph.vf_dq = s_qsb_dq_now;                                                            /* 16.12 (3) */
    for (int i = 0; i < 3; i++) s_fph.dp[i] = s_fph.pg_ok ? s_fph.p[i] - s_fph.pg[i] : 0.f;
    fp_head_edit(ram, R0);                                                     /* 16.12 (2) */
    fpb_note(ram);
}
int dc_fp_head_anim(float *p, int *act) {
    extern uint64_t s_frame_count;
    if (!s_fph.ok || (uint32_t)s_frame_count - s_fph.f > 6u) return 0;
    for (int i = 0; i < 3; i++) p[i] = s_fph.p[i];
    if (act) *act = s_fph.act;
    return 1;
}
/* 15.12.2026 ночь, общее правило: того же рисунка, что место шеи dc_fp_head_anim - курс нарисованной модели (радианы, как курс
 * вида: из её системы, x вправо и z вперёд, в мир - x = c x + s z, z = -s x + c z), подсостояние, своё покачивание зацикленного
 * моушена на этом кадре (её система; *bok = 1 - моушен уже прошёл цикл), моушен и кадр - для журнала (memory.c) */
int dc_fp_head_frame(float *yaw, int *sub, float *bob, int *bok, uint32_t *mot, int *fi, int *nf) {
    extern uint64_t s_frame_count;
    if (!s_fph.ok || (uint32_t)s_frame_count - s_fph.f > 6u) return 0;
    *yaw = s_fph.yaw; *sub = s_fph.sub; *bok = s_fph.bok; *mot = s_fph.mot; *fi = s_fph.fi; *nf = s_fph.nf;
    for (int i = 0; i < 3; i++) bob[i] = s_fph.bob[i];
    return 1;
}
/* 16.12.2026: то же у камеры этого такта (memory.c, DC_FP_HEAD_LIVE) - шея позы игры этого такта (16.12 (2): узел головы скелета
 * игры, fp_head_pose_n7) с правкой прошлой отрисовки (жёсткое преобразование узла 0), курс логики этого такта с доворотом прошлой
 * отрисовки, действие и подсостояние этого такта, покачивание кадра этого такта. 0 - нет позы (не первое лицо, сцена, прошлая
 * отрисовка старше 6 кадров) */
/* ⭐ 16.12.2026 (5) (прогон fph_hit.py на exe 4C2C0E61): на возврате первого лица после захвата или нокдауна (конец передачи
 * камеры) отрисовка разом поворачивает её на курс камеры (fpv, 69-110 градусов), а прошлая отрисовка шла по курсу
 * логики - глаз на этот такт брал курс логики: шея в мире расходилась с отрисовкой на 4.5-6.5 см. Курс камеры теперь
 * берётся, если отрисовка этого прохода пойдёт по нему (то же условие, что fpv в strafe_draw_enter: просьба main.cpp
 * этого такта идёт до камеры), а не только если шла прошлая. DC_FP_HEAD_VIEW_NOW=0 - по прошлой отрисовке, как exe 4C2C0E61 */
static int fp_view_follow_now(const uint8_t *ram) {
    extern uint64_t s_frame_count; extern int dc_fp_active(void);
    const int a = ram[0xB92C9];
    if (ram[0xB92C8] != 1 || !(a == 0 || a == 1 || a == 5)) return 0;
    if ((uint32_t)s_frame_count - s_sf.frame > 3u || (uint32_t)s_frame_count - s_sf.fpv > 3u) return 0;
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return 0;
    return dc_fp_active();
}
int dc_fp_head_live(float *p, int *act, float *yaw, int *sub, float *bob, int *bok, uint32_t *mot, int *fi, int *nf) {
    extern uint64_t s_frame_count;
    if (!s_fph.ok || (uint32_t)s_frame_count - s_fph.f > 6u) return 0;
    const uint8_t *ram = memory_get_ram_ptr(); if (!ram) return 0;
    float pl[3]; if (!fp_head_pose_n7(ram, pl)) return 0;
    ao_mv(s_fph.Re, pl, p);
    for (int i = 0; i < 3; i++) { p[i] += s_fph.te[i]; s_fph.pc[i] = pl[i]; s_fph.pcf[i] = p[i]; }
    const int ly = *(const int16_t *)(ram + 0xB92B6u) & 4095;
    int dl = (ly - s_fph.lyaw_q) & 4095; if (dl > 2048) dl -= 4096;
    *yaw = (dl > 256 || dl < -256) ? s_fph.yaw : (float)((ly + s_fph.dturn_q) & 4095) * AO_ANG;
    /* ⭐ 16.12.2026 (3) (прогон на exe 6294AA05, runs_h2_n7_out.txt): от первого лица вне прицела отрисовка поворачивает её ровно на
     * курс камеры прохода (strafe_draw_enter, fpv: dc_nots_view_q), а курс логики догоняет его тактом позже - курс логики с доворотом
     * прошлой отрисовки отставал на поворот камеры за такт: на рывке мышью на 180 градусов глаз на один такт стоял от шеи на 8 см.
     * Если прошлая отрисовка шла по курсу камеры, а действие то же (стоит, идёт, бежит), курс - курс камеры этого такта, который
     * опубликует солвер (memory.c dc_fp_head_view). DC_FP_HEAD_VIEW=0 - как exe 6294AA05 */
    { static int hv = -1;
      if (hv < 0) { const char *e = getenv("DC_FP_HEAD_VIEW"); hv = (e && *e == '0') ? 0 : 1;
                    fprintf(stderr, "first person: the eye turns the neck by the course the draw takes - the camera's own course of this "
                                    "pass while she follows it (DC_FP_HEAD_VIEW=%d, 0 - the logic course with the last draw's turn)%c", hv, 10); }
      static int hn = -1;
      if (hn < 0) { const char *e = getenv("DC_FP_HEAD_VIEW_NOW"); hn = (e && *e == '0') ? 0 : 1;
                    fprintf(stderr, "first person: the eye takes the camera's course %s (DC_FP_HEAD_VIEW_NOW=%d, 0 - only after a draw "
                                    "that followed it)%c", hn ? "when this pass's draw will follow it" : "only after a draw that followed it", hn, 10); }
      const int a = ram[0xB92C9], vf = hn ? fp_view_follow_now(ram) : s_fph.vf;      /* 16.12 (5) */
      if (hv && s_fph.vq_have && vf && ram[0xB92C8] == 1 && (a == 0 || a == 1 || a == 5)) *yaw = (float)((s_fph.vq + s_fph.vf_dq) & 4095) * AO_ANG; }
    s_fph.vq_have = 0;
    s_fph.pc_yaw = *yaw; s_fph.pc_new = 1; s_fph.cn_ok = 0;
    if (act) *act = ram[0xB92C9];
    *sub = ram[0xB92CA];
    fpb_look(ram, bob, bok, mot, fi, nf);
    return 1;
}
/* 16.12: для замера в журнале (memory.c) - правка прошлой отрисовки (жёсткое преобразование узла 0, её система) и курс логики этого
 * такта (радианы) */
void dc_fp_head_mods(float *Re, float *te, float *lyaw) {
    const uint8_t *ram = memory_get_ram_ptr();
    for (int i = 0; i < 9; i++) Re[i] = s_fph.ok ? s_fph.Re[i] : ((i % 4 == 0) ? 1.f : 0.f);
    for (int i = 0; i < 3; i++) te[i] = s_fph.ok ? s_fph.te[i] : 0.f;
    *lyaw = ram ? (float)(*(const int16_t *)(ram + 0xB92B6u) & 4095) * AO_ANG : 0.f;
}
/* 16.12 (3): курс камеры этого такта (кванты курса логики), как его опубликует солвер для отрисовки (dc_nots_view_q) */
void dc_fp_head_view(int q) { s_fph.vq = q & 4095; s_fph.vq_have = 1; }
/* 16.12 (2): шея в мире, на которой камера этого такта поставила глаз (memory.c), - для сверки с отрисовкой (fp_head_edit) */
void dc_fp_head_cam_neck(const float *w) { for (int i = 0; i < 3; i++) s_fph.cn[i] = w[i]; s_fph.cn_ok = s_fph.pc_new; }
/* 16.12 (2): сверка прошлой отрисовки с камерой того же такта (её система: вправо, вниз, вперёд): шея в мире, поза с правками,
 * поза игры, курс (кванты 4096). 0 - сверки не было; прочитанная сверка гаснет */
int dc_fp_head_check(float *dg, float *df, float *dw, float *dy, int *gok, int *wok) {
    if (!s_fph.ck_ok) return 0;
    s_fph.ck_ok = 0;
    for (int i = 0; i < 3; i++) { dg[i] = s_fph.ck_g[i]; df[i] = s_fph.ck_f[i]; dw[i] = s_fph.ck_w[i]; }
    *dy = s_fph.ck_y; *gok = s_fph.ck_gok; *wok = s_fph.ck_wok;
    return 1;
}
static void lad_draw_enter_core(void);
void dc_ladder_draw_enter(CPUState *cpu) {
    (void)cpu;
    fp_head_pre();                             /* 16.12: от первого лица - поза игры до правок отрисовки (для глаза) */
    strafe_draw_enter();                       /* 12.10: стрейф в прицеле (выше) */
    qsb_draw_enter();                          /* 12.11 вечер (C2): после смены оружия - доворот и корень плавно */
    kick_draw_enter();                         /* 14.11 (Dev_Kick): удар ногой - корень кадра удара */
    pose_log();                                /* 13.10 поздний вечер (3): DC_POSE_LOG - нарисованная поза */
    lad_draw_enter_core();                     /* лестница (сдвиг от лестницы) */
    step_draw_enter();                         /* 20.11 ночь: ступенька - последней, её выход первым */
    fp_draw_enter();                           /* 14.12: от первого лица - поверх всего (корпус в системе камеры), выход первым */
    fp_turn_log();                             /* 14.12 ночь: DC_FP_TURN_DBG - курс тела от первого лица против камеры прохода */
    fp_head_note();                            /* 15.12: от первого лица - место шеи нарисованной позы для глаза (memory.c) */
}
/* 22.11.2026 (slot 28, ST408, the player: «Регина сейчас на левой стороне лестницы, а должна идти по правой... Она правой рукой
 * держится за вертикально вот этот бок лестницы, а левой рукой поднимается по ступенькам и ногами. Так же, как в слоте 29»).
 * The climb motion is the same in ST408 and ST30C (slot 29, which looks right): it was made for her standing with the ladder's
 * right rail 58 to her right and the rails' plane 296 ahead (ST30C, the console's own spot). The ST408 script puts her 310 left
 * of that rail and 52 from the plane (the rungs through her body on the console too). General rule for a script-led climb UP:
 * find the ladder in the live room - two tall thin posts (taller than 800, at most 120 across) of the room table's pieces,
 * 300..800 apart across her, in one plane ahead of her - and draw her where the climb was made for (the root offset in her own
 * frame: +x her right, +z ahead; the draw only, as the back shift above). No ladder found - the back shift as before.
 * Once per climb motion and spot. DC_LADDER_SIDE=0 - as before (DC_LADDER_SHIFT_UP back only);
 * DC_LADDER_SIDE_RAIL (58) and DC_LADDER_SIDE_AHEAD (296) - the relation. */
extern uint8_t *memory_get_scratchpad_ptr(void);
static int lad_side_cfg(int which) {
    static int en = -1, rail = 58, ahead = 296;
    if (en < 0) {
        const char *e = getenv("DC_LADDER_SIDE"); en = (e && *e == '0') ? 0 : 1;
        if ((e = getenv("DC_LADDER_SIDE_RAIL")) != NULL) rail = atoi(e);
        if ((e = getenv("DC_LADDER_SIDE_AHEAD")) != NULL) ahead = atoi(e);
        fprintf(stderr, "ladder side: a script-led climb up is drawn where the climb was made for - the ladder's right rail %d to her right, "
                        "the rails' plane %d ahead (the ladder found in the room table; none found - the back shift) - %s (DC_LADDER_SIDE)%c",
                rail, ahead, en ? "on" : "off, the back shift only, as before", 10);
    }
    return which == 1 ? rail : which == 2 ? ahead : en;
}
/* 08.12.2026 (слот 16): *foot - она в нижней половине стоек (у подножия: дальше подъём), а не у их верха (там спуск);
 * quiet - без строки «лестницы нет» (проба до подъёма идёт на каждом месте, где скрипт держит её стоящей) */
static int lad_side_find(const uint8_t *ram, int *mv_right, int *mv_fwd, int *foot, int quiet) {
    static uint32_t ck = 0; static int cx0 = 0, cz0 = 0, cy0 = 0, cyaw = 0, cok = 0, cr = 0, cf = 0, cfoot = 0;
    const int px = lad_s16(ram, 0xB92ACu), pz = lad_s16(ram, 0xB92B0u), yaw = lad_s16(ram, 0xB92B6u) & 4095;
    const int py = lad_s16(ram, 0xB92AEu);
    if (ck == s_lad_key && cx0 == px && cz0 == pz && cy0 == py && cyaw == yaw) { *mv_right = cr; *mv_fwd = cf; *foot = cfoot; return cok; }
    ck = s_lad_key; cx0 = px; cz0 = pz; cy0 = py; cyaw = yaw; cok = 0; cr = cf = 0; cfoot = 0; *foot = 0;
    const uint8_t *sp = memory_get_scratchpad_ptr(); if (!sp) return 0;
    const uint32_t S = ((uint32_t)sp[0] | ((uint32_t)sp[1] << 8) | ((uint32_t)sp[2] << 16) | ((uint32_t)sp[3] << 24)) & 0x1FFFFFu;
    if (S < 0x10000u || S + 0x7CDCu + 136u * 36u >= 0x200000u) return 0;
    const float th = (float)yaw * (6.2831853f / 4096.f);
    const float fx = sinf(th), fz = cosf(th), rx = cosf(th), rz = -sinf(th);   /* ahead and her right on the ground plan */
    float bx0[16], bx1[16], bz0[16], bz1[16], by0[16], by1[16]; int bn[16]; uint32_t bg[16]; int np = 0;
    uint32_t dgp[36]; int dpl[36][6], nd = 0;
    for (uint32_t k = 0; k < 36u; k++) {
        const uint32_t e = S + 0x7CDCu + 136u * k;
        const uint32_t gp = lad_u32(ram, e + 60u) & 0x1FFFFFu;
        if (gp < 0x100000u || gp + 12u > 0x200000u) continue;
        const uint32_t par = lad_u32(ram, e + 64u) & 0x1FFFFFFFu;
        if (par != 0u && par != ((S + 180u) & 0x1FFFFFFFu)) continue;
        int pl[6]; for (int c = 0; c < 6; c++) pl[c] = lad_s16(ram, e + 32u + (uint32_t)c * 2u + (c >= 3 ? 2u : 0u));
        int dup = 0;
        for (int i = 0; i < nd && !dup; i++) if (dgp[i] == gp && !memcmp(dpl[i], pl, sizeof pl)) dup = 1;
        if (dup) continue;
        dgp[nd] = gp; memcpy(dpl[nd], pl, sizeof pl); nd++;
        const float kk = 6.2831853f / 4096.f, ax = (float)pl[3] * kk, ay = (float)pl[4] * kk, az = (float)pl[5] * kk;
        const float c1 = cosf(ax), s1 = sinf(ax), c2 = cosf(ay), s2 = sinf(ay), c3 = cosf(az), s3 = sinf(az);
        const float M[9] = { c2 * c3, -c2 * s3, s2,                                   /* Rx*Ry*Rz, as the game (rb_tick) */
                             s1 * s2 * c3 + c1 * s3, -s1 * s2 * s3 + c1 * c3, -s1 * c2,
                             -c1 * s2 * c3 + s1 * s3, c1 * s2 * s3 + s1 * c3, c1 * c2 };
        const uint32_t tri = lad_u32(ram, gp) & 0x1FFFFFu, quad = lad_u32(ram, gp + 4u) & 0x1FFFFFu;
        const int nt = ram[gp + 8u] | (ram[gp + 9u] << 8), nq = ram[gp + 10u] | (ram[gp + 11u] << 8);
        for (int pass = 0; pass < 2; pass++) {
            const uint32_t base = pass ? quad : tri, size = pass ? 52u : 40u; const int n = pass ? nq : nt, nv = pass ? 4 : 3;
            if (n <= 0 || n > 8192 || base < 0x10000u || base + (uint32_t)n * size > 0x200000u) continue;
            for (int i = 0; i < n; i++) {
                float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
                for (int v = 0; v < nv; v++) {
                    const uint32_t a = base + (uint32_t)i * size + (uint32_t)v * 8u;
                    const float l0 = (float)lad_s16(ram, a), l1 = (float)lad_s16(ram, a + 2u), l2 = (float)lad_s16(ram, a + 4u);
                    for (int r = 0; r < 3; r++) {
                        const float w = M[r * 3] * l0 + M[r * 3 + 1] * l1 + M[r * 3 + 2] * l2 + (float)pl[r];
                        if (w < lo[r]) lo[r] = w;
                        if (w > hi[r]) hi[r] = w;
                    }
                }
                if (hi[1] - lo[1] < 800.f || hi[0] - lo[0] > 120.f || hi[2] - lo[2] > 120.f) continue;   /* a post: tall, thin */
                const float cx = 0.5f * (lo[0] + hi[0]), cz = 0.5f * (lo[2] + hi[2]);
                if (fabsf(cx - (float)px) > 900.f || fabsf(cz - (float)pz) > 900.f) continue;
                int j = 0;
                for (; j < np; j++)
                    if (fabsf(0.5f * (bx0[j] + bx1[j]) - cx) < 60.f && fabsf(0.5f * (bz0[j] + bz1[j]) - cz) < 60.f) break;
                if (j == np) { if (np >= 16) continue; np++; bx0[j] = lo[0]; bx1[j] = hi[0]; bz0[j] = lo[2]; bz1[j] = hi[2];
                               by0[j] = lo[1]; by1[j] = hi[1]; bn[j] = 0; bg[j] = gp; }
                if (lo[0] < bx0[j]) bx0[j] = lo[0]; if (hi[0] > bx1[j]) bx1[j] = hi[0];
                if (lo[2] < bz0[j]) bz0[j] = lo[2]; if (hi[2] > bz1[j]) bz1[j] = hi[2];
                if (lo[1] < by0[j]) by0[j] = lo[1]; if (hi[1] > by1[j]) by1[j] = hi[1];
                bn[j]++;
            }
        }
    }
    float lat[16], fwd[16];
    for (int j = 0; j < np; j++) {
        const float ox = 0.5f * (bx0[j] + bx1[j]) - (float)px, oz = 0.5f * (bz0[j] + bz1[j]) - (float)pz;
        lat[j] = ox * rx + oz * rz; fwd[j] = ox * fx + oz * fz;
    }
    int bi = -1, bj = -1; float best = 1e9f;
    for (int i = 0; i < np; i++) for (int j = i + 1; j < np; j++) {
        const float sep = fabsf(lat[i] - lat[j]), ahead = 0.5f * (fwd[i] + fwd[j]);
        if (sep < 300.f || sep > 800.f || fabsf(fwd[i] - fwd[j]) > 120.f || ahead < -150.f || ahead > 700.f) continue;
        const float sc = fabsf(0.5f * (lat[i] + lat[j])) + 0.25f * fabsf(ahead);
        if (sc < best) { best = sc; bi = i; bj = j; }
    }
    if (bi < 0) {
        if (!quiet)
            fprintf(stderr, "ladder side: no ladder (two posts across her, one plane ahead) in the room table near %d,%d (%d posts) - the back shift%c",
                    px, pz, np, 10);
        return 0;
    }
    const int ri = lat[bi] > lat[bj] ? bi : bj;
    const float ahead = 0.5f * (fwd[bi] + fwd[bj]);
    const float ytop = by0[bi] < by0[bj] ? by0[bi] : by0[bj], ybot = by1[bi] > by1[bj] ? by1[bi] : by1[bj];   /* y вниз */
    cr = (int)lroundf(lat[ri] - (float)lad_side_cfg(1));
    cf = (int)lroundf(ahead - (float)lad_side_cfg(2));
    cfoot = (float)py > 0.5f * (ytop + ybot);
    cok = 1;
    fprintf(stderr, "ladder side: posts %.0f,%.0f and %.0f,%.0f (piece %06X, %d+%d polygons, y %.0f..%.0f) - from her spot %d,%d (y %d, %s, yaw %d) "
                    "the right rail %+.0f to her right, the ladder's middle %+.0f, the plane %.0f ahead: drawn %+d to her right, %+d ahead%c",
            0.5f * (bx0[bi] + bx1[bi]), 0.5f * (bz0[bi] + bz1[bi]), 0.5f * (bx0[bj] + bx1[bj]), 0.5f * (bz0[bj] + bz1[bj]),
            (unsigned)bg[ri], bn[bi], bn[bj], ytop, ybot, px, pz, py, cfoot ? "at its foot" : "at its top", yaw,
            lat[ri], 0.5f * (lat[bi] + lat[bj]), ahead, cr, cf, 10);
    *mv_right = cr; *mv_fwd = cf; *foot = cfoot;
    return 1;
}
/* ⭐ 08.12.2026 (слот 16, ST408, игрок: «видно, что Регина подъезжает криво к лестнице, когда начинает взбираться на нее...
 * Надо, чтобы она не подъезжала, а, собственно, сразу же включалась анимация, и анимация была правильной относительно лестницы»).
 * Замер (кольцо кадров, копия слота): скрипт ставит её к лестнице (оп 36) и берёт себе (оп 2A: +338 = 2) - в тот же такт сцена
 * режет камеру на свой ракурс; 8 тактов она стоит (режим 1), потом подъём (режим 4) - и только с его первого такта сдвиг
 * «ladder side» выше ставил её туда, для чего сделан подъём (+252 вправо, 244 назад, ~350 ед.). В сцене кадры между тактами
 * строят пары кусков, и этот прыжок растягивался на такт - «подъезд». Общее правило: скрипт взял её стоящей (режим 1, +338 = 2,
 * стоит на месте), а перед ней лестница (две стойки, то же соотношение) и она у подножия, не у верха (там спуск) - рисовать её
 * на месте подъёма сразу, с того такта, где скрипт её поставил (его скрытый сменой ракурса перенос), а не с первого такта подъёма.
 * Подъём начинается с того же места - прыгать нечему. Логика игры сдвига не видит (как и у сдвига подъёма).
 * DC_LADDER_SIDE_EARLY=0 - как было (с первого такта подъёма). */
static int lad_side_early_cfg(void) {
    static int en = -1;
    if (en < 0) { const char *e = getenv("DC_LADDER_SIDE_EARLY"); en = (e && *e == '0') ? 0 : 1;
                  fprintf(stderr, "ladder side early: the script took her over standing at the foot of a ladder - drawn where the climb was "
                                  "made for from that tick, not from the climb's first one - %s (DC_LADDER_SIDE_EARLY)%c", en ? "on" : "off, as before", 10); }
    return en;
}
/* ===== 23.12.2026 (DC_LADDER_FIT; the player, slot 15, ST408: "roll back the edits about this very ladder ... the original place and animation, and from
 * that fit her climb ... her hands and feet about on the rungs ... on the way down in the last frames she jerks to a side") =================================
 * The four ladder motions of the disc (up, down; a light, a heavy weapon - the same in all six rooms with ladders) carry their own ladder: the soles rest at
 * 556, 890, 1220 above the floor she started from, one plane ahead of her (336 light, 478 heavy), the right foot by the right rail. Here the motion is run
 * through her skeleton and the rests of the feet are read off it; the rails and rungs are read off the room table; the script's PLACE (op 36, pt_renderer.c)
 * puts her where the two meet - under the cut of the way up, under the black of the way down. The few units between this ladder's rungs and the motion's come
 * in while the first foot goes to its rung and go out before a foot is back on the floor. While the script leads her there she stays on that spot and the
 * walls do not push (main.cpp dc_script_lead_nowall). DC_LADDER_FIT=0 - the drawn offsets above, as before. */
typedef struct { int ok, up, seen, by_place; uint32_t frames, nf; float tx, tz, ty, dy, w0, w1; int yaw; } LadFit;
static LadFit s_lft; static uint32_t s_lft_tried = 0;
static int lad_fit_cfg(void) {
    static int en = -1;
    if (en < 0) { const char *e = getenv("DC_LADDER_FIT"); en = (e && *e == '0') ? 0 : 1;
                  fprintf(stderr, "ladder fit: a ladder the script leads her on - she is placed where her feet and hands come to rest on its rungs (the rests read off the "
                                  "motion, the rungs off the room), stays there, ends there - %s (DC_LADDER_FIT)%c", en ? "on" : "off, the drawn offsets as before", 10); }
    return en;
}
/* both feet over a motion of frames 80 bytes each, in her own frame (x her right, y down from where she stands, z ahead): the ball of the foot on the sole */
static int lad_feet(const uint8_t *ram, uint32_t frames, uint32_t n, float (*o)[2][3]) {
    static const int leg[2][4] = { { 8, 9, 10, 11 }, { 8, 12, 13, 14 } };             /* pelvis, thigh, shin, foot - right, left */
    static const float ball[2][3] = { { 10.f, 111.f, 120.f }, { -10.f, 111.f, 120.f } };
    float off[15][3];
    for (uint32_t k = 0; k < 15u; k++) for (uint32_t c = 0; c < 3u; c++) off[k][c] = (float)lad_s16(ram, LAD_NODE0 + 172u * k + 68u + 2u * c);
    for (int s = 0; s < 2; s++) for (int j = 0; j < 4; j++) {                        /* the skeleton is hers: foot - shin - thigh - pelvis - root */
        const uint32_t want = LAD_NODE0 + 172u * (uint32_t)(j ? leg[s][j - 1] : 0);
        if ((lad_u32(ram, LAD_NODE0 + 172u * (uint32_t)leg[s][j] + 56u) & 0x1FFFFFu) != want) return 0; }
    for (uint32_t f = 0; f < n; f++) {
        const uint32_t a = frames + 80u * f; int q[45]; float W0[9];
        for (uint32_t i = 0; i < 45u; i++) { const uint32_t b = a + 12u + (12u * i >> 3); q[i] = (i & 1u) ? (ram[b] >> 4) | (ram[b + 1] << 4) : ram[b] | ((ram[b + 1] & 15) << 8); }
        ao_euler(q[0], q[1], q[2], W0);
        for (int s = 0; s < 2; s++) {
            float P[3] = { (float)lad_s16(ram, a), (float)lad_s16(ram, a + 2u), (float)lad_s16(ram, a + 4u) }, W[9]; memcpy(W, W0, sizeof W);
            for (int j = 0; j < 4; j++) {
                const int k = leg[s][j]; float E[9], T[9];
                for (int r = 0; r < 3; r++) P[r] += W[r * 3] * off[k][0] + W[r * 3 + 1] * off[k][1] + W[r * 3 + 2] * off[k][2];
                ao_euler(q[3 * k], q[3 * k + 1], q[3 * k + 2], E); ao_mul(W, E, T); memcpy(W, T, sizeof W);
            }
            for (int r = 0; r < 3; r++) o[f][s][r] = P[r] + W[r * 3] * ball[s][0] + W[r * 3 + 1] * ball[s][1] + W[r * 3 + 2] * ball[s][2];
        }
    }
    return 1;
}
/* the ladder by a spot: two rails across her in one plane, 300..800 apart, and the tops of the rungs between them (the room, y down) */
typedef struct { float left, right, plane, top[64]; int n; uint32_t gp; float fx, fz, rx, rz; } LadGeo;
static int lad_geo(const uint8_t *ram, int px, int pz, int yaw, LadGeo *g) {
    typedef struct { float la, ah, lo, hi, tall; uint32_t gp; } Bar;
    static Bar po[48], ru[400]; int np = 0, nr = 0;
    const uint8_t *sp = memory_get_scratchpad_ptr(); if (!sp) return 0;
    const uint32_t S = lad_u32(sp, 0) & 0x1FFFFFu;
    if (S < 0x10000u || S + 0x7CDCu + 136u * 36u >= 0x200000u) return 0;
    const float th = (float)yaw * (6.2831853f / 4096.f);
    g->fx = sinf(th); g->fz = cosf(th); g->rx = cosf(th); g->rz = -sinf(th);
    uint32_t dgp[36]; int dpl[36][6], nd = 0;
    for (uint32_t k = 0; k < 36u; k++) {
        const uint32_t e = S + 0x7CDCu + 136u * k, gp = lad_u32(ram, e + 60u) & 0x1FFFFFu, par = lad_u32(ram, e + 64u) & 0x1FFFFFFFu;
        if (gp < 0x100000u || gp + 12u > 0x200000u || (par != 0u && par != ((S + 180u) & 0x1FFFFFFFu))) continue;
        int pl[6]; for (int c = 0; c < 6; c++) pl[c] = lad_s16(ram, e + 32u + (uint32_t)c * 2u + (c >= 3 ? 2u : 0u));
        int dup = 0; for (int i = 0; i < nd && !dup; i++) if (dgp[i] == gp && !memcmp(dpl[i], pl, sizeof pl)) dup = 1;
        if (dup) continue;
        dgp[nd] = gp; memcpy(dpl[nd], pl, sizeof pl); nd++;
        float M[9]; ao_euler(pl[3], pl[4], pl[5], M);
        const uint32_t tri = lad_u32(ram, gp) & 0x1FFFFFu, quad = lad_u32(ram, gp + 4u) & 0x1FFFFFu;
        const int nt = ram[gp + 8u] | (ram[gp + 9u] << 8), nq = ram[gp + 10u] | (ram[gp + 11u] << 8);
        for (int pass = 0; pass < 2; pass++) {
            const uint32_t base = pass ? quad : tri, size = pass ? 52u : 40u; const int n = pass ? nq : nt, nv = pass ? 4 : 3;
            if (n <= 0 || n > 8192 || base < 0x10000u || base + (uint32_t)n * size > 0x200000u) continue;
            for (int i = 0; i < n; i++) {
                float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
                for (int v = 0; v < nv; v++) {
                    const uint32_t a = base + (uint32_t)i * size + (uint32_t)v * 8u;
                    const float l0 = (float)lad_s16(ram, a), l1 = (float)lad_s16(ram, a + 2u), l2 = (float)lad_s16(ram, a + 4u);
                    for (int r = 0; r < 3; r++) { const float w = M[r * 3] * l0 + M[r * 3 + 1] * l1 + M[r * 3 + 2] * l2 + (float)pl[r]; if (w < lo[r]) lo[r] = w; if (w > hi[r]) hi[r] = w; }
                }
                const float ox = 0.5f * (lo[0] + hi[0]) - (float)px, oz = 0.5f * (lo[2] + hi[2]) - (float)pz, dx = hi[0] - lo[0], dy = hi[1] - lo[1], dz = hi[2] - lo[2];
                if (fabsf(ox) > 1000.f || fabsf(oz) > 1000.f) continue;
                const float la = ox * g->rx + oz * g->rz, ah = ox * g->fx + oz * g->fz;
                if (dy >= 200.f && dx <= 120.f && dz <= 120.f) {                           /* a length of a rail */
                    int j = 0; for (; j < np; j++) if (fabsf(po[j].la - la) < 60.f && fabsf(po[j].ah - ah) < 60.f) break;
                    if (j == np) { if (np >= 48) continue; np++; po[j].la = la; po[j].ah = ah; po[j].lo = lo[1]; po[j].hi = hi[1]; po[j].tall = 1.f; po[j].gp = gp; }
                    else { po[j].la = (po[j].la * po[j].tall + la) / (po[j].tall + 1.f); po[j].ah = (po[j].ah * po[j].tall + ah) / (po[j].tall + 1.f); po[j].tall += 1.f;
                           if (lo[1] < po[j].lo) po[j].lo = lo[1]; if (hi[1] > po[j].hi) po[j].hi = hi[1]; }
                } else if (dy <= 90.f && (dx > dz ? dx : dz) >= 200.f && (dx > dz ? dx : dz) <= 900.f && (dx > dz ? dz : dx) <= 80.f && nr < 400) {
                    ru[nr].la = la; ru[nr].ah = ah; ru[nr].lo = lo[1]; ru[nr].hi = hi[1]; ru[nr].tall = 0.f; ru[nr].gp = gp; nr++;   /* a side of a rung */
                }
            }
        }
    }
    int bi = -1, bj = -1; float best = 1e9f;
    for (int i = 0; i < np; i++) for (int j = 0; j < np; j++) {
        const float sep = po[j].la - po[i].la, ahead = 0.5f * (po[i].ah + po[j].ah);
        if (sep < 300.f || sep > 800.f || fabsf(po[i].ah - po[j].ah) > 60.f || ahead < -250.f || ahead > 800.f || po[i].hi - po[i].lo < 800.f || po[j].hi - po[j].lo < 800.f) continue;
        const float sc = fabsf(0.5f * (po[i].la + po[j].la)) + 0.25f * fabsf(ahead);
        if (sc < best) { best = sc; bi = i; bj = j; }
    }
    if (bi < 0) return 0;
    g->left = po[bi].la; g->right = po[bj].la; g->plane = 0.5f * (po[bi].ah + po[bj].ah); g->gp = po[bj].gp; g->n = 0;
    float at = -1e9f;                                                                     /* upward from the top of the ladder: each rung once, its upper side */
    for (;;) {
        float lo = 1e9f, hi = 0.f;
        for (int i = 0; i < nr; i++) if (ru[i].lo > at && fabsf(ru[i].ah - g->plane) <= 45.f && ru[i].la > g->left - 40.f && ru[i].la < g->right + 40.f && ru[i].lo < lo) { lo = ru[i].lo; hi = ru[i].hi; }
        if (lo > 1e8f || g->n >= 64) break;
        for (int more = 1; more;) { more = 0;                                              /* the sides of one bar touch */
            for (int i = 0; i < nr; i++) if (ru[i].lo >= lo && ru[i].lo <= hi + 6.f && ru[i].hi > hi && fabsf(ru[i].ah - g->plane) <= 45.f && ru[i].la > g->left - 40.f && ru[i].la < g->right + 40.f) { hi = ru[i].hi; more = 1; } }
        g->top[g->n++] = lo; at = hi + 6.f;
    }
    return g->n >= 3;
}
/* where she has to stand on the ladder by px,pz (heading yaw) for the motion at `hdr`, on the floor base_y */
static int lad_fit_make(const uint8_t *ram, int px, int pz, int yaw, int base_y, uint32_t hdr, LadFit *F) {
    memset(F, 0, sizeof *F);
    if (hdr < 0x10000u || hdr + 8u > 0x200000u) return 0;
    const uint32_t frames = lad_u32(ram, hdr) & 0x1FFFFFu, n = lad_u32(ram, hdr + 4u) + 1u;
    if (n < 16u || n > 160u || frames < 0x10000u || frames + 80u * n > 0x200000u) return 0;
    int ymin = 32767, ymax = -32768, hmax = 0;                                           /* the ladder test of the drawn offset above */
    for (uint32_t k = 0; k < n; k++) { const int x = lad_s16(ram, frames + 80u * k), y = lad_s16(ram, frames + 80u * k + 2u), z = lad_s16(ram, frames + 80u * k + 4u);
        if (y < ymin) ymin = y; if (y > ymax) ymax = y; if (abs(x) > hmax) hmax = abs(x); if (abs(z) > hmax) hmax = abs(z); }
    if (!(ymin <= -1179 - 500 && ymax - ymin >= 600 && hmax <= 250)) return 0;
    F->up = lad_s16(ram, frames + 80u * (n - 1u) + 2u) < lad_s16(ram, frames + 2u) - 300;
    static float pt[160][2][3];
    if (!lad_feet(ram, frames, n, pt)) return 0;
    float cy[16], cz = 0.f, rfx = -1e9f; int nc = 0, first = -1, ground = -1;            /* the rests: 4 frames and more under 9 a frame */
    for (int s = 0; s < 2; s++) for (uint32_t f = 0; f < n; ) {
        uint32_t e = f; float m[3] = { 0.f, 0.f, 0.f };
        for (; e < n; e++) { const uint32_t a = e ? e - 1u : 0u, b = e + 1u < n ? e + 1u : n - 1u; float d2 = 0.f;
            for (int c = 0; c < 3; c++) { const float d = 0.5f * (pt[b][s][c] - pt[a][s][c]); d2 += d * d; }
            if (d2 >= 81.f) break;
            for (int c = 0; c < 3; c++) m[c] += pt[e][s][c]; }
        const uint32_t len = e - f;
        if (len >= 4u) {
            for (int c = 0; c < 3; c++) m[c] /= (float)len;
            if (m[1] < -250.f && nc < 16) { cy[nc++] = m[1]; cz += m[2]; if (s == 0 && m[0] > rfx) rfx = m[0]; if (first < 0 || (int)f < first) first = (int)f; }
            else if (fabsf(m[1]) < 60.f && !F->up && f > 0u && (ground < 0 || (int)f < ground)) ground = (int)f;
        }
        f = len ? e : f + 1u;
    }
    LadGeo g;
    if (nc < 2 || rfx < -1e8f || !lad_geo(ram, px, pz, yaw, &g)) return 0;
    cz /= (float)nc;
    /* up or down by how much: the shift that brings all the rests to rungs, the least of them over the rungs about */
    float bd = 0.f, bs = 1e18f;
    for (int k = 0; k < g.n; k++) {
        float d = g.top[k] - ((float)base_y + cy[0]), s2 = 0.f; if (fabsf(d) > 170.f) continue;
        for (int it = 0; it < 2; it++) { float sum = 0.f; s2 = 0.f;
            for (int c = 0; c < nc; c++) { float r = 1e9f; for (int j = 0; j < g.n; j++) { const float q = g.top[j] - ((float)base_y + cy[c] + d); if (fabsf(q) < fabsf(r)) r = q; } sum += r; s2 += r * r; }
            if (!it) d += sum / (float)nc; }
        s2 = s2 / (float)nc + 0.02f * d * d;
        if (s2 < bs) { bs = s2; bd = d; }
    }
    if (bs > 1e17f || bs > 60.f * 60.f + 0.02f * 170.f * 170.f) return 0;
    const float mr = g.right - (rfx + 58.f), mf = g.plane - (cz - 18.f);                  /* the right foot inside the right rail; a rung just behind the ball of the foot */
    if (mr * mr + mf * mf > 500.f * 500.f) return 0;
    F->tx = (float)px + g.rx * mr + g.fx * mf; F->tz = (float)pz + g.rz * mr + g.fz * mf; F->ty = (float)base_y; F->dy = bd; F->yaw = yaw; F->frames = frames; F->nf = n;
    if (F->up) { F->w0 = (float)(first - 4); F->w1 = (float)(first + 4); }                /* in: as the first foot comes to its rung */
    else { if (ground < 0) ground = (int)n - 1; F->w0 = (float)(ground - 7); F->w1 = (float)(ground + 1); }   /* out: before a foot is on the floor */
    F->ok = 1;
    { static int nl = 0; if (++nl <= 30)
        fprintf(stderr, "ladder fit: the way %s %06X (%u frames, %d rests of the feet on rungs, %.0f ahead) on the ladder %06X (rails %.0f and %.0f to her right, %.0f ahead of %d,%d; "
                        "%d rungs, the lowest %.0f): she stands at %.0f,%.0f,%.0f, the body %+.0f lower for the rungs over frames %.0f..%.0f%c", F->up ? "up" : "down", frames, n, nc, cz,
                g.gp, g.left, g.right, g.plane, px, pz, g.n, g.top[g.n - 1], F->tx, F->ty, F->tz, bd, F->w0, F->w1, 10); }
    return 1;
}
/* the script's PLACE of her (pt_renderer.c, op 36) before a ladder motion it leads her through: where to put her instead. q - x, y, z of the script, in and out */
int dc_ladder_place(int16_t *q, int yaw, uint32_t hdr) {
    s_lft.ok = 0;
    if (!lad_fit_cfg()) return 0;
    const uint8_t *ram = memory_get_ram_ptr(); if (!ram) return 0;
    const int y0 = lad_s16(ram, 0xB92AEu), base = (ram[0xB92C8] == 1 && abs(y0 - q[1]) <= 330) ? y0 : q[1];   /* the way up: the floor she walked in on */
    LadFit F;
    if (!lad_fit_make(ram, q[0], q[2], yaw & 4095, base, hdr, &F)) return 0;
    s_lft = F; s_lft.by_place = 1;
    q[0] = (int16_t)lroundf(F.tx); q[1] = (int16_t)lroundf(F.ty); q[2] = (int16_t)lroundf(F.tz);
    return 1;
}
/* her update (main.cpp dc_script_lead_nowall): while the script leads her on the ladder she stays on the fitted spot. 1 - she is held, no walls */
int dc_ladder_hold(void) {
    if (!s_lft.ok || !s_lft.by_place) return 0;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return 0;
    const int lead = lad_s16(ram, 0xB93DEu), mode = ram[0xB92C8];
    if (lead != 2 || (mode != 1 && mode != 4)) { if (s_lft.seen || ++s_lft.by_place > 4) s_lft.ok = 0; return 0; }
    s_lft.seen = 1;
    const int16_t x = (int16_t)lroundf(s_lft.tx), z = (int16_t)lroundf(s_lft.tz);
    *(int16_t *)(ram + 0xB92ACu) = x; *(int16_t *)(ram + 0xB92B0u) = z; *(int16_t *)(ram + 0xB92C0u) = x; *(int16_t *)(ram + 0xB92C4u) = z;
    return 1;
}
/* the way down is over: this tick has another motion than the last one (the pose of the stance comes over a few ticks - ao_qs_blend_post) */
static int lad_fit_down_ended(const uint8_t *ram) {
    static uint32_t was = 0;
    const uint32_t m = lad_u32(ram, 0xB92FCu) & 0x1FFFFFu, w = was; was = m;
    return s_lft.ok && !s_lft.up && w == s_lft.frames && m != w;
}
static int lad_fit_draw(uint8_t *ram) {
    if (lad_s16(ram, 0xB93DEu) != 2) { s_lft_tried = 0; if (!s_lft.by_place) s_lft.ok = 0; return 0; }
    const int mode = ram[0xB92C8]; if (mode != 1 && mode != 4) return 0;
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return 0;                /* the root of the skeleton is the player's node */
    const uint32_t frames = lad_u32(ram, 0xB92FCu) & 0x1FFFFFu, hp8 = lad_u32(ram, 0xB9300u) & 0x1FFFFFu;
    const int px = lad_s16(ram, 0xB92ACu), py = lad_s16(ram, 0xB92AEu), pz = lad_s16(ram, 0xB92B0u);
    if (!s_lft.ok && mode == 4 && hp8 >= 0x10008u && frames != s_lft_tried) {             /* no PLACE seen (a save loaded on the ladder): from where she is */
        s_lft_tried = frames;
        LadFit F; if (lad_fit_make(ram, px, pz, lad_s16(ram, 0xB92B6u) & 4095, py, hp8 - 8u, &F)) s_lft = F;
    }
    if (!s_lft.ok) return 0;
    float s = 0.f;
    if (frames == s_lft.frames) {
        const uint32_t cur = lad_u32(ram, 0xB92E0u) & 0x1FFFFFu; const float f = (cur >= frames && cur < frames + 80u * s_lft.nf) ? (float)((cur - frames) / 80u) : 0.f;
        float t = (f - s_lft.w0) / (s_lft.w1 - s_lft.w0); if (t < 0.f) t = 0.f; if (t > 1.f) t = 1.f; t = t * t * (3.f - 2.f * t);
        s = s_lft.up ? t : 1.f - t;
    }
    const float th = (float)s_lft.yaw * (6.2831853f / 4096.f), ox = s_lft.tx - (float)px, oz = s_lft.tz - (float)pz;
    const int mr = (int)lroundf(ox * cosf(th) - oz * sinf(th)), mf = (int)lroundf(ox * sinf(th) + oz * cosf(th)), md = (int)lroundf(s_lft.ty - (float)py + s_lft.dy * s);
    if (!mr && !mf && !md) return 1;
    int16_t *p = (int16_t *)(ram + LAD_NODE0 + 68u);
    for (int i = 0; i < 3; i++) s_lad_saved[i] = p[i];
    p[0] = (int16_t)(p[0] + mr); p[1] = (int16_t)(p[1] + md); p[2] = (int16_t)(p[2] + mf);
    for (int i = 0; i < 3; i++) s_lad_wrote[i] = p[i];
    s_lad_applied = 1;
    return 1;
}
static void lad_draw_enter_core(void) {
    s_lad_applied = 0;
    if (lad_fit_cfg()) { uint8_t *rf = memory_get_ram_ptr(); if (rf && lad_fit_draw(rf)) return; }   /* 23.12: the fitted ladder; none - the offsets below */
    const int d = lad_shift_cfg(); if (!d) return;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    if (ram[0xB92C8] == 1 && lad_s16(ram, 0xB93DE) == 2 && lad_side_cfg(0) && lad_side_early_cfg()
        && (lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) == 0xB928Cu
        && lad_s16(ram, 0xB92ACu) == lad_s16(ram, 0xB92C0u) && lad_s16(ram, 0xB92B0u) == lad_s16(ram, 0xB92C4u)) {
        /* 08.12 (слот 16): скрипт держит её стоящей у подножия лестницы - на месте подъёма уже сейчас (правило выше) */
        int mr = 0, mf = 0, foot = 0;
        if (!lad_side_find(ram, &mr, &mf, &foot, 1) || !foot || (!mr && !mf)) return;
        { static int lx = 0x7FFFFFFF, lz = 0, n = 0;
          const int px = lad_s16(ram, 0xB92ACu), pz = lad_s16(ram, 0xB92B0u);
          if ((px != lx || pz != lz) && ++n <= 20) {
              fprintf(stderr, "ladder side early: the script holds her standing at the ladder's foot (%d,%d) - drawn %+d to her right, %+d ahead "
                              "already, as the climb will be%c", px, pz, mr, mf, 10);
              lx = px; lz = pz; } }
        int16_t *p = (int16_t *)(ram + LAD_NODE0 + 68u);
        for (int i = 0; i < 3; i++) s_lad_saved[i] = p[i];
        p[0] = (int16_t)(p[0] + mr);
        p[2] = (int16_t)(p[2] + mf);
        for (int i = 0; i < 3; i++) s_lad_wrote[i] = p[i];
        s_lad_applied = 1;
        return;
    }
    if (ram[0xB92C8] != 4 || lad_s16(ram, 0xB93DE) != 2) return;              /* скриптовое движение Регины */
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return;       /* корень скелета — узел игрока */
    const uint32_t frames = lad_u32(ram, 0xB92FCu) & 0x1FFFFFu, hp8 = lad_u32(ram, 0xB9300u) & 0x1FFFFFu;
    if (frames < 0x10000u || hp8 < 0x10008u || hp8 >= 0x200000u) return;
    const uint32_t nf = lad_u32(ram, hp8 - 4u);
    if ((lad_u32(ram, hp8 - 8u) & 0x1FFFFFu) != frames || nf < 8u || nf > 400u || frames + 80u * nf > 0x200000u) return;
    const uint32_t key = frames ^ (nf << 23) ^ lad_u32(ram, frames + 12u) ^ lad_u32(ram, frames + 80u * (nf - 1u) + 2u);
    if (key != s_lad_key) {
        s_lad_key = key;
        int ymin = 32767, ymax = -32768, hmax = 0;
        for (uint32_t k = 0; k < nf; k++) {
            const uint32_t f = frames + 80u * k;
            const int x = lad_s16(ram, f), y = lad_s16(ram, f + 2u), z = lad_s16(ram, f + 4u);
            if (y < ymin) ymin = y; if (y > ymax) ymax = y;
            if (abs(x) > hmax) hmax = abs(x); if (abs(z) > hmax) hmax = abs(z);
        }
        s_lad_is = (ymin <= -1179 - 500 && ymax - ymin >= 600 && hmax <= 250);
        s_lad_endfloor = abs(lad_s16(ram, frames + 80u * (nf - 1u) + 2u) + 1179) < 200;
        s_lad_up = lad_s16(ram, frames + 80u * (nf - 1u) + 2u) < lad_s16(ram, frames + 2u) - 300;   /* 28.09 (3): корень уходит вверх */
        fprintf(stderr, "ladder: Regina's scripted motion %06X (%u frames): root y %d..%d, sideways/forward up to %d - %s%s%c",
                frames, nf, ymin, ymax, hmax, s_lad_is ? (s_lad_up ? "a ladder climb UP, drawn moved back from the ladder by DC_LADDER_SHIFT_UP"
                                                                   : "a ladder climb, drawn moved back from the ladder by DC_LADDER_SHIFT") : "not a ladder",
                s_lad_is ? (s_lad_endfloor ? " (it ends on the floor: the last frames bring it back)" : "") : "", 10);
    }
    if (!s_lad_is) return;
    float t = 1.f;
    if (s_lad_endfloor) {                                                      /* спуск: к последнему кадру сдвиг уходит в ноль */
        const uint32_t cur = lad_u32(ram, 0xB92E0u) & 0x1FFFFFu;
        if (cur >= frames && cur < frames + 80u * nf) { const float left = (float)(nf - 1u - (cur - frames) / 80u);
            t = left / 12.f; if (t > 1.f) t = 1.f; if (t < 0.f) t = 0.f; }
    }
    const int dd = (s_lad_up && lad_shift_up_cfg()) ? lad_shift_up_cfg() : d;   /* 28.09 (3): подъём — своя величина */
    int dx = 0, dz = (int)lroundf((float)dd * t);
    { int mr = 0, mf = 0, foot = 0;                                             /* 22.11: the climb up - where it was made for */
      if (s_lad_up && lad_side_cfg(0) && lad_side_find(ram, &mr, &mf, &foot, 0)) { dx = (int)lroundf((float)mr * t); dz = (int)lroundf((float)-mf * t); } }
    if (!dz && !dx) return;
    int16_t *p = (int16_t *)(ram + LAD_NODE0 + 68u);
    for (int i = 0; i < 3; i++) s_lad_saved[i] = p[i];
    p[0] = (int16_t)(p[0] + dx);                                               /* 22.11: +x - её право */
    p[2] = (int16_t)(p[2] - dz);                                               /* лицом к лестнице — +z; назад — минус */
    for (int i = 0; i < 3; i++) s_lad_wrote[i] = p[i];
    s_lad_applied = 1;
}
void dc_ladder_draw_exit(CPUState *cpu) {
    (void)cpu;
    fp_draw_exit();                            /* 14.12: от первого лица (вход последним - выход первым) */
    step_draw_exit();                          /* 20.11 ночь: ступенька (вход последним - выход первым) */
    kick_draw_exit();                          /* 14.11 (Dev_Kick): корень удара ногой - до смены оружия (обратный порядок) */
    qsb_draw_exit();                         /* 12.11 вечер (C2): корень после смены оружия - до стрейфа (обратный порядок) */
    strafe_draw_exit();                        /* 12.10: стрейф в прицеле */
    if (!s_lad_applied) return;
    s_lad_applied = 0;
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return;
    int16_t *p = (int16_t *)(ram + LAD_NODE0 + 68u);
    if (p[0] == s_lad_wrote[0] && p[1] == s_lad_wrote[1] && p[2] == s_lad_wrote[2]) { for (int i = 0; i < 3; i++) p[i] = s_lad_saved[i]; }
    else { static int n = 0; if (++n <= 5) fprintf(stderr, "ladder: the root offset changed during the draw - left as the game wrote it%c", 10); }
}
/* 22.11.2026 (slot 28, ST408): the same ladder test as lad_draw_enter_core above, for the wall gate of the script-led ladder
 * (main.cpp dc_script_lead_nowall) - it runs in her update, before any draw of the motion. Regina's scripted motion in RAM:
 * -1 none or not readable yet, 0 not a ladder, 1 a ladder (up or down). Its own cache - the draw's log and state stay as they were. */
int dc_ladder_motion_kind(void) {
    uint8_t *ram = memory_get_ram_ptr(); if (!ram) return -1;
    if (ram[0xB92C8] != 4 || lad_s16(ram, 0xB93DE) != 2) return -1;
    const uint32_t frames = lad_u32(ram, 0xB92FCu) & 0x1FFFFFu, hp8 = lad_u32(ram, 0xB9300u) & 0x1FFFFFu;
    if (frames < 0x10000u || hp8 < 0x10008u || hp8 >= 0x200000u) return -1;
    const uint32_t nf = lad_u32(ram, hp8 - 4u);
    if ((lad_u32(ram, hp8 - 8u) & 0x1FFFFFu) != frames || nf < 8u || nf > 400u || frames + 80u * nf > 0x200000u) return -1;
    static uint32_t key0 = 0; static int is0 = 0;
    const uint32_t key = frames ^ (nf << 23) ^ lad_u32(ram, frames + 12u) ^ lad_u32(ram, frames + 80u * (nf - 1u) + 2u);
    if (key != key0) {
        int ymin = 32767, ymax = -32768, hmax = 0;
        for (uint32_t k = 0; k < nf; k++) {
            const uint32_t f = frames + 80u * k;
            const int x = lad_s16(ram, f), y = lad_s16(ram, f + 2u), z = lad_s16(ram, f + 4u);
            if (y < ymin) ymin = y; if (y > ymax) ymax = y;
            if (abs(x) > hmax) hmax = abs(x); if (abs(z) > hmax) hmax = abs(z);
        }
        is0 = (ymin <= -1179 - 500 && ymax - ymin >= 600 && hmax <= 250);
        key0 = key;
    }
    return is0;
}
int dc_aimoff_status(float *elev, float *target, float *theta, float *e_up, float *e_level, float *e_down, int *pistol, long *applied) {
    ao_cfg();
    *elev = s_ao.elev; *target = s_ao.target; *theta = s_ao.theta; *applied = s_ao.applied;
    { static long n = 0; if (++n <= 50) fprintf(stderr, "aimoff status: reason %d seen %ld applied %ld last_actor %05X want %d target %.1f\n", s_ao.reason, s_ao.seen, s_ao.applied, s_ao.last_actor, s_ao_want, s_ao_target_deg); }
    *e_up = s_ao_ext.e_up; *e_level = s_ao_ext.e_level; *e_down = s_ao_ext.e_down; *pistol = s_ao_ext.pistol;
    { static long n = 0; extern uint64_t s_frame_count; if (++n <= 40) fprintf(stderr, "aimoff byte: want %d last %d writes %ld calls %ld age %u frames\n", s_ao_byte, s_ao_byte_last, s_ao_byte_writes, s_ao_byte_calls, (uint32_t)s_frame_count - s_ao_byte_frame); }
    return s_ao_on && s_ao_ext.valid;
}
/* ⭐ 11.12.2026 ночь - СТОПЫ НА ПОЛУ В КАТ-СЦЕНАХ (игрок: «во всех кат-сценах, где они просто стоят и какие-то позы принимают,
 * у них ноги разъезжаются, съезжают с поверхности... ноги слайдятся во время жестикуляции, съезжают вместе с пелвисом. А должно
 * быть как IK: ноги строго на поверхности, а пелвис наклоняется, как по анимации»). Замер (первая кат-сцена, ST112, сейв в её
 * начале; суставы по углам узлов +40 и смещениям +0x44 - FK сходится с мировыми узлами игры в 95-98 % снимков): у Гейла корень
 * стоит 29 с, таз сдвигается на 1 ед., а правая лодыжка уезжает до 144 ед., левая до 92; у Регины до 84. Это сама анимация
 * (ноги качаются от таза, стопы едут по полу), у консоли так же - игрок просит IK.
 * Правило (только картинка): на входе func_80072C84 (игра строит из углов узлов матрицы отрисовки всех актёров 0..10, Регина -
 * 10) у каждого человека (тип актёра +0x27 0 или 1, 15 узлов, схема родителей Регины, масштаб 1) в кат-сцене (режим Регины 4, не Original), пока его
 * корень стоит и не поворачивается, а таз спокоен 6 вызовов подряд (за вызов меньше 3 ед.): стопа у пола (лодыжка не выше
 * корня + DC_CUT_FEET_LOW, 300) и без маха (сдвиг за вызов меньше 25) запоминается - место лодыжки и поворот стопы. Дальше
 * колено сгибается вокруг оси бедра (как sl_leg_ik), бедро доворачивается к запомненному месту, стопа держит запомненный
 * поворот; таз и всё выше - как в анимации. Отпуск (за DC_CUT_FEET_FADE вызовов, 8): конец сцены; корень сдвинулся или
 * повернулся; шаг - лодыжка анимации ушла от места дальше DC_CUT_FEET_REL (250) или отход вырос больше DC_CUT_FEET_STEP (130)
 * за 6 вызовов; лодыжка поднялась выше DC_CUT_FEET_LIFT (45); таз ушёл от места при фиксации дальше DC_CUT_FEET_PELVIS (50).
 * Замер первой сцены: при жестах таз сдвигается до 9 ед. за всю фиксацию, лодыжка поднимается до 28, отход растёт до 85 за
 * 6 вызовов; у шагов и у входа в дверь - таз 77..950, подъём от 53, рост 185..255. Углы узлов ног на выходе функции
 * возвращаются (pt_anim_aimoff_exit), если игра их за это время не переписала сама. Логика игры этих углов не видит: трасса
 * чтений 11.12 - после правки их читают только сама сборка (RotMatrix) и рисование модели (func_80073F10). DC_CUT_FEET=0 -
 * как было; DC_CUT_FEET_DBG=1 - строка на каждую фиксацию и отпуск. */
#define FT_NACT 11
static const int8_t FT_REF[15] = { -1, 0, 1, 2, 0, 4, 5, 0, 0, 8, 9, 10, 8, 12, 13 };
typedef struct { uint32_t model, sig; int load, room, have; int16_t pos[3]; int16_t yaw[3];
                 int lock[2]; float w[2], A[2][3], Rf[2][9], last[2][3]; int last_ok[2]; long nlock;
                 float mdev[2], mknee[2]; long ncall[2]; uint32_t mdev_f[2], lock_f[2]; float mvmax[2], mrise[2], hring[2][6], mgrow[2], P0[2][3], mpel[2], plast[3], drop, dpk, mdrop[2], mshort[2], bprev[2], mjump[2]; int hpos[2], plast_ok, calm, bprev_ok[2]; } FtAct;   /* за фиксацию: дальше всего от анимации, сильнее всего колено */
static FtAct s_ft[FT_NACT];
static struct { int n; uint32_t node[FT_NACT * 6]; uint16_t ang[FT_NACT * 6][3], put[FT_NACT * 6][3]; } s_ft_sv;   /* углы до правки и наши - вернуть на выходе */
static long s_ft_log = 0;
static struct { int n; uint32_t ad[FT_NACT]; uint16_t old[FT_NACT], put[FT_NACT]; } s_ft_rt;   /* высота корня до опускания таза */

static int ft_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_CUT_FEET"); v = (e && *e == '0') ? 0 : 1;
                 fprintf(stderr, "cut feet: in a cutscene a standing human's feet stay where they were planted - the knee bends and the thigh turns "
                                 "(two-bone IK), the pelvis and all above as the animation: %s (DC_CUT_FEET)%c", v ? "on" : "off - as before", 10); }
    return v;
}
static float ft_cfg(const char *name, float def) { const char *e = getenv(name); return (e && *e) ? (float)atof(e) : def; }
static int ft_dbg(void) { static int v = -1; if (v < 0) { const char *e = getenv("DC_CUT_FEET_DBG"); v = (e && *e == '1') ? 1 : 0; } return v; }
static uint32_t ft_u32(const uint8_t *r, uint32_t a) { return (uint32_t)r[a] | ((uint32_t)r[a + 1] << 8) | ((uint32_t)r[a + 2] << 16) | ((uint32_t)r[a + 3] << 24); }
static int16_t ft_s16(const uint8_t *r, uint32_t a) { return (int16_t)(r[a] | (r[a + 1] << 8)); }
static int ft_ang(const uint8_t *r, uint32_t a) { return (r[a] | (r[a + 1] << 8)) & 0xFFF; }
static void ft_slerp(const float *ma, const float *mb, float t, float *m) {   /* поворот: a -> b на долю t */
    float qa[4], qb[4], q[4]; sl_m2q(ma, qa); sl_m2q(mb, qb);
    float dt = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
    if (dt < 0.f) { for (int i = 0; i < 4; i++) qb[i] = -qb[i]; dt = -dt; }
    float wa = 1.f - t, wb = t;
    if (dt < 0.9995f) { const float th = acosf(dt), s = sinf(th); wa = sinf((1.f - t) * th) / s; wb = sinf(t * th) / s; }
    float n = 0.f; for (int i = 0; i < 4; i++) { q[i] = wa * qa[i] + wb * qb[i]; n += q[i] * q[i]; }
    n = sqrtf(n); if (n < 1e-6f) { memcpy(m, ma, 9 * sizeof(float)); return; }
    for (int i = 0; i < 4; i++) q[i] /= n;
    sl_q2m(q, m);
}
/* колено: голень u = L10 o11 в системе бедра, сгиб вокруг оси x бедра. |k + Rx(dl) u|^2 = base + 2 rr cos(beta), где beta = ph - dl -
 * сгиб колена от прямой ноги, beta > 0 - вперёд (замер 11.12: у Гейла и Рика в анимации 8..95 градусов, у Регины 0.1..13 - всегда > 0). */
typedef struct { float u[3], base, rr, ph; } FtKnee;
static int ft_knee(const float *L10, const float *k, const float *o11, FtKnee *q) {
    ao_mv(L10, o11, q->u);
    const float *u = q->u;
    const float kk = k[0] * k[0] + k[1] * k[1] + k[2] * k[2], uu = u[0] * u[0] + u[1] * u[1] + u[2] * u[2];
    const float a = k[1] * u[1] + k[2] * u[2], b = k[2] * u[1] - k[1] * u[2];
    q->rr = sqrtf(a * a + b * b); if (q->rr < 1e-3f) return 0;
    q->base = kk + uu + 2.f * k[0] * u[0]; q->ph = atan2f(b, a);
    return 1;
}
static float ft_reach(const FtKnee *q, float beta) { const float r2 = q->base + 2.f * q->rr * cosf(beta); return sqrtf(r2 > 1.f ? r2 : 1.f); }
/* нога: W8 - мир таза, H - сустав бедра, L9/L10 - локальные бедра и голени, k - колено в бедре, o11 - лодыжка в голени, At -
 * куда поставить лодыжку, Rft - мировой поворот стопы, BS/BM - мягкий предел сгиба (рад): нужный сгиб меньше BS уходит к BM
 * плавно (soft IK) - колено не выпрямляется до конца и не щёлкает; сгиб всегда вперёд. Выход - новые локальные бедра, голени,
 * стопы, сдвиг сгиба от анимации и насколько лодыжка не дотянулась. 0 - не решается. */
static int ft_leg(const float *W8, const float *H, const float *L9, const float *L10, const float *k, const float *o11,
                  const float *At, const float *Rft, float BS, float BM, float *L9n, float *L10n, float *L11n, float *dl_out, float *short_out) {
    FtKnee q; if (!ft_knee(L10, k, o11, &q)) return 0;
    float W9[9]; ao_mul(W8, L9, W9);
    const float dv[3] = { At[0] - H[0], At[1] - H[1], At[2] - H[2] };
    const float d = sqrtf(dv[0] * dv[0] + dv[1] * dv[1] + dv[2] * dv[2]); if (d < 1.f) return 0;
    float cb = (d * d - q.base) / (2.f * q.rr); if (cb > 1.f) cb = 1.f; if (cb < -1.f) cb = -1.f;
    const float breq = acosf(cb);                                     /* нужный сгиб: 0 - прямая (или не дотянуться) */
    float beta = breq;
    if (BS > BM && breq < BS) beta = BM + (BS - BM) * expf((breq - BS) / (BS - BM));
    float dl = q.ph - beta;
    while (dl > 3.14159265f) dl -= 6.2831853f; while (dl < -3.14159265f) dl += 6.2831853f;
    *dl_out = dl;
    { const float r = ft_reach(&q, beta); *short_out = d > r ? d - r : 0.f; }
    const float cs = cosf(dl), sn = sinf(dl);
    const float Rx[9] = { 1.f, 0.f, 0.f, 0.f, cs, -sn, 0.f, sn, cs };
    ao_mul(Rx, L10, L10n);
    float t[3], vw[3]; ao_mv(L10n, o11, t); for (int i = 0; i < 3; i++) t[i] += k[i];
    ao_mv(W9, t, vw);
    const float nv = sqrtf(vw[0] * vw[0] + vw[1] * vw[1] + vw[2] * vw[2]); if (nv < 1.f) return 0;
    const float a1[3] = { vw[0] / nv, vw[1] / nv, vw[2] / nv }, b1[3] = { dv[0] / d, dv[1] / d, dv[2] / d };
    float Rm[9], W9n[9], W8T[9], W10n[9], W10nT[9]; sf_rmin(a1, b1, Rm); ao_mul(Rm, W9, W9n);
    ao_tr(W8, W8T); ao_mul(W8T, W9n, L9n); ao_mul(W9n, L10n, W10n); ao_tr(W10n, W10nT); ao_mul(W10nT, Rft, L11n);
    return 1;
}
static void ft_draw_enter(uint8_t *ram) {
    s_ft_sv.n = 0; s_ft_rt.n = 0;
    if (!ram || !ft_on()) return;
    extern int dc_orig_pure(void); extern int g_savestate_loads; extern int dc_room_current(void);
    const int cut = ram[0xB92C8] == 4 && !dc_orig_pure();
    const int load = g_savestate_loads, room = dc_room_current();
    static float LOW = -1.f, REL, FADE, STEP, PEL;
    if (LOW < 0.f) { LOW = ft_cfg("DC_CUT_FEET_LOW", 300.f); REL = ft_cfg("DC_CUT_FEET_REL", 250.f); FADE = ft_cfg("DC_CUT_FEET_FADE", 8.f);
                     STEP = ft_cfg("DC_CUT_FEET_STEP", 130.f); PEL = ft_cfg("DC_CUT_FEET_PELVIS", 50.f);
                     if (FADE < 1.f) FADE = 1.f; }
    static float LIFT = -1.f; if (LIFT < 0.f) LIFT = ft_cfg("DC_CUT_FEET_LIFT", 45.f);   /* при жестах лодыжка поднимается до 28, при шаге - от 53 */
    static float BS = -1.f, BM, DMAX; static int DROP_ON;
    /* 11.12 утро (игрок: «колени все еще стреляют»): мягкая зона с 15 градусов, предел 6 (было 10 и 4). Замер по вызовам первой
     * сцены (DC_CUT_FEET_TRACE): почти прямое колено усиливает покачивание таза - таз поднялся на 4 ед., колено за вызов с 14 до
     * 10 градусов; с 15 рывков больше 2 градусов за вызов у левой Гейла 20 -> 10, у правой Рика 52 -> 40, таз ниже на 14 ед. (1.4 см) */
    if (BS < 0.f) { BS = ft_cfg("DC_CUT_FEET_KNEE_SOFT", 15.f) * 0.01745329f; BM = ft_cfg("DC_CUT_FEET_KNEE_MIN", 6.f) * 0.01745329f;
                    DMAX = ft_cfg("DC_CUT_FEET_DROP_MAX", 45.f); DROP_ON = ft_cfg("DC_CUT_FEET_DROP", 1.f) != 0.f;
                    if (BM > BS) BM = BS; if (DMAX < 0.f) DMAX = 0.f;
                    fprintf(stderr, "cut feet: the knee bends forward only and softly stops at %.0f deg from straight (soft from %.0f); the pelvis "
                                    "goes down up to %.0f by the lack of leg length: %s (DC_CUT_FEET_DROP)%c", BM * 57.29578f, BS * 57.29578f, DMAX,
                            DROP_ON ? "on" : "off", 10); }
    const float VEL = 25.f;
    /* ⭐ 11.12 утро: склейка - по рабочей камере отрисовки игры (структура ctx+0xB4, ctx - слово 0x1F800000: R +0, глаз +0x20; её
     * берёт эта же сборка func_80072C84 - камера кадра стоит до сборки людей). Пара комнаты (memory.c g_cut_event) видит смену на
     * такт позже (прогон слота 86: перестановка Гейла на f=2308, cut #2 на f=2310) - отпуск по ней дал бы рывок на втором кадре
     * нового шота. Склейка: ось «вперёд» повернулась больше DC_CUT_FEET_CAM_TURN (10 градусов) или глаз прыгнул дальше
     * DC_CUT_FEET_CAM_EYE (400) за вызов - пороги склейки управления (main.cpp DC_FIXCAM_CUT 0.17 рад, DC_FIXCAM_CUT_EYE 400).
     * Окно склейки: сцена переставляет людей и через такт после склейки (вступление, ST112: Рик f=1270 при склейке 1268, Регина
     * f=2636 и f=3636 - стопа доезжала 47-73 по новому шоту), поэтому отпуск в такт склейки и DC_CUT_FEET_CAM_CALLS (2)
     * следующих - сразу; обычный шаг в начале шота - с 10-11 такта, плавно. */
    int cutcam = 0;
    static int s_cut_age = 1000, CW = -1;                                /* вызовов с последней склейки */
    {
        static int have = 0; static float pf[3], pe[3], CT = -2.f, CE;
        if (CT < -1.f) { CT = cosf(ft_cfg("DC_CUT_FEET_CAM_TURN", 10.f) * 0.01745329f); CE = ft_cfg("DC_CUT_FEET_CAM_EYE", 400.f);
                         CW = (int)ft_cfg("DC_CUT_FEET_CAM_CALLS", 2.f); }
        extern uint8_t *memory_get_scratchpad_ptr(void);
        const uint8_t *sp = memory_get_scratchpad_ptr();
        const uint32_t ctx = sp ? (((uint32_t)sp[0] | ((uint32_t)sp[1] << 8) | ((uint32_t)sp[2] << 16) | ((uint32_t)sp[3] << 24)) & 0x1FFFFFu) : 0u;
        if (ctx >= 0x1000u && ctx + 0xB4u + 0x40u < 0x200000u) {
            const uint32_t c = ctx + 0xB4u;
            float f[3], e[3];
            for (int i = 0; i < 3; i++) { f[i] = (float)ft_s16(ram, c + 12u + 2u * (uint32_t)i) / 4096.f; e[i] = (float)ft_s16(ram, c + 0x20u + 2u * (uint32_t)i); }
            const float fl = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
            if (fl > 0.9f && fl < 1.1f) {                              /* строка «вперёд» R - единичная (не посреди записи) */
                float dt = 1.f, de = 0.f;
                if (have) { dt = (f[0] * pf[0] + f[1] * pf[1] + f[2] * pf[2]) / fl;
                            de = sqrtf((e[0] - pe[0]) * (e[0] - pe[0]) + (e[1] - pe[1]) * (e[1] - pe[1]) + (e[2] - pe[2]) * (e[2] - pe[2]));
                            cutcam = dt < CT || de > CE; }
                if (cutcam && ft_dbg()) { extern uint64_t s_frame_count;
                    fprintf(stderr, "cut feet: the game camera cut at f=%llu - turned %.1f deg, the eye moved %.0f%c", (unsigned long long)s_frame_count,
                            acosf(dt > 1.f ? 1.f : dt < -1.f ? -1.f : dt) * 57.29578f, de, 10); }
                for (int i = 0; i < 3; i++) { pf[i] = f[i] / fl; pe[i] = e[i]; }
                have = 1;
            }
        }
        if (cutcam) s_cut_age = 0; else if (s_cut_age < 1000) s_cut_age++;
    }
    {   /* только для журнала: пара комнаты - на такт позже */
        extern long g_cut_event; static long seen = -1;
        if (seen >= 0 && g_cut_event != seen && ft_dbg()) { extern uint64_t s_frame_count;
            fprintf(stderr, "cut feet: the room pair's cut at f=%llu (cut #%ld)%c", (unsigned long long)s_frame_count, g_cut_event, 10); }
        seen = g_cut_event;
    }
    for (int k = 0; k < FT_NACT; k++) {
        FtAct *st = &s_ft[k];
        const uint32_t a = 0xB7ACCu + 608u * (uint32_t)k;
        const uint32_t model = ft_u32(ram, a + 0x9Cu);
        const int nn = (int)ft_u32(ram, a + 0x50u);
        uint32_t nodes[15]; uint32_t sig = 2166136261u;
        int ok = model != 0 && nn == 15 && ram[a + 0x27u] <= 1u;       /* тип актёра: 0 - Регина, 1 - люди (раптор - 2, 21 узел) */
        if (ok) {
            uint32_t n = ft_u32(ram, a + 0x4Cu) & 0x1FFFFFu;
            for (int i = 0; i < 15 && ok; i++) {
                if (n < 0x10000u || n + 172u > 0x200000u) { ok = 0; break; }   /* узлы в памяти модов - мимо */
                nodes[i] = n; sig = (sig ^ n) * 16777619u;
                const uint32_t p = ft_u32(ram, n + 0x38u) & 0x1FFFFFu;
                int pi = -2; if (p == a) pi = -1; else for (int j = 0; j < i; j++) if (nodes[j] == p) { pi = j; break; }
                if (pi != FT_REF[i]) ok = 0;
                n = ft_u32(ram, n + 0x34u) & 0x1FFFFFu;
            }
        }
        if (ok) for (int c = 0; c < 3; c++) if ((int32_t)ft_u32(ram, a + 0xA4u + 4u * (uint32_t)c) != 4096) ok = 0;
        if (!ok || st->model != model || st->sig != sig || st->load != load || st->room != room) {
            memset(st, 0, sizeof *st); st->model = model; st->sig = sig; st->load = load; st->room = room;
        }
        if (!ok) continue;
        int16_t pos[3], yaw[3];
        for (int c = 0; c < 3; c++) { pos[c] = ft_s16(ram, a + 32u + 2u * (uint32_t)c); yaw[c] = (int16_t)ft_ang(ram, a + 40u + 2u * (uint32_t)c); }
        int16_t ppos[3], pyaw[3]; const int had = st->have;                /* 11.12: прошлый вызов - для скачков */
        memcpy(ppos, st->pos, sizeof ppos); memcpy(pyaw, st->yaw, sizeof pyaw);
        const int still = st->have && !memcmp(pos, st->pos, sizeof pos) && !memcmp(yaw, st->yaw, sizeof yaw);
        memcpy(st->pos, pos, sizeof pos); memcpy(st->yaw, yaw, sizeof yaw); st->have = 1;
        if (!cut && !st->lock[0] && !st->lock[1] && st->w[0] <= 0.f && st->w[1] <= 0.f && st->drop <= 0.f) { st->last_ok[0] = st->last_ok[1] = 0; st->plast_ok = 0; st->calm = 0; continue; }
        /* FK: корень актёра, позвоночник 0, таз 8, ноги 9..14 (поворот X*Y*Z, как RotMatrix игры) */
        float Ra[9]; ao_euler(yaw[0], yaw[1], yaw[2], Ra);
        const float Ta[3] = { (float)pos[0], (float)pos[1], (float)pos[2] };
        float Rl[15][9], Rw[15][9], Tw[15][3], off[15][3];
        static const int need[8] = { 0, 8, 9, 10, 11, 12, 13, 14 };
        for (int q = 0; q < 8; q++) {
            const int j = need[q], p = FT_REF[j]; const uint32_t n = nodes[j];
            ao_euler(ft_ang(ram, n + 40u), ft_ang(ram, n + 42u), ft_ang(ram, n + 44u), Rl[j]);
            for (int c = 0; c < 3; c++) off[j][c] = (float)ft_s16(ram, n + 68u + 2u * (uint32_t)c);
            const float *Rp = p < 0 ? Ra : Rw[p], *Tp = p < 0 ? Ta : Tw[p];
            float v[3]; ao_mul(Rp, Rl[j], Rw[j]); ao_mv(Rp, off[j], v); for (int c = 0; c < 3; c++) Tw[j][c] = Tp[c] + v[c];
        }
        {   /* таз спокоен: за вызов сдвинулся меньше 3 ед. (при жестах таз почти не ходит - до 9 ед. за всю фиксацию) */
            float pv = 1e9f;
            if (st->plast_ok) { const float qx = Tw[8][0] - st->plast[0], qy = Tw[8][1] - st->plast[1], qz = Tw[8][2] - st->plast[2];
                                pv = sqrtf(qx * qx + qy * qy + qz * qz); }
            memcpy(st->plast, Tw[8], sizeof st->plast); st->plast_ok = 1;
            st->calm = (pv < 3.f) ? st->calm + 1 : 0;
        }
        /* ⭐ 11.12 утро (игрок, слот 86: «бежишь вперед, начинается сцена, и когда Гейл входит, самое начало его шота - ноги у
         * него откуда-то приплывают за несколько кадров... и во второй кат-сцене в начале игры... пофиксить глобально»; «после
         * того, как нам выдадут карточку доступа, все трое собираются, и тоже в шоте у них у всех троих ноги прилетают»).
         * Журнал его копии: на смене шота сцена переставляет людей одним тактом - лодыжка анимации за вызов 857 и 1198 (Гейл),
         * 4789 (Регина), 1239 и 650 (Регина во дворе ST10D); корень «поехал» - отпуск, и стопа 8 вызовов плавно ехала от
         * старой точки на полу к новому месту через полкадра (тянулась к ней прямая нога). Теперь общее правило: скачок
         * (корень за вызов дальше DC_CUT_FEET_JUMP_ROOT 150, поворот больше DC_CUT_FEET_JUMP_YAW 25 градусов или лодыжка
         * анимации дальше DC_CUT_FEET_JUMP_ANKLE 250 - шаг и бег дают до 140) отпускает стопы сразу, без плавного хода, таз -
         * сразу на месте; на склейке (камера отрисовки игры, выше) плавный отпуск заканчивается сразу, стоящая стопа, от которой
         * анимация ушла дальше половины DC_CUT_FEET_JUMP_ANKLE, отпускается сразу (новая поза нового шота), и любой отпуск в такт
         * склейки - сразу (слот 86, f=9510: на смене шота сцена сдвинула Гейла на 149 - ниже порога скачка, и стопа поехала бы
         * через новый шот со 147) - на смене кадра скачка не видно. Обычный шаг и начало ходьбы - плавно, как прежде.
         * DC_CUT_FEET_JUMP=0 - как было. */
        int snap = 0, cutnow = 0;
        {
            static int JON = -1; static float JR, JY, JA;
            if (JON < 0) { JON = ft_cfg("DC_CUT_FEET_JUMP", 1.f) != 0.f; JR = ft_cfg("DC_CUT_FEET_JUMP_ROOT", 150.f);
                           JY = ft_cfg("DC_CUT_FEET_JUMP_YAW", 25.f); JA = ft_cfg("DC_CUT_FEET_JUMP_ANKLE", 250.f);
                           fprintf(stderr, "cut feet: a jump (the root over %.0f or turned over %.0f deg, the animation's ankle over %.0f in a "
                                           "call) lets the feet go at once and puts the pelvis back at once; on the game camera's cut (the "
                                           "draw camera ctx+0xB4 turned over %.0f deg or its eye moved over %.0f in a call) the slide out "
                                           "ends at once, a planted foot the animation left over %.0f away and any foot let go in that call "
                                           "or the next %d go at once - no slide from the old place across the shot: %s (DC_CUT_FEET_JUMP)%c",
                                   JR, JY, JA, ft_cfg("DC_CUT_FEET_CAM_TURN", 10.f), ft_cfg("DC_CUT_FEET_CAM_EYE", 400.f), JA * 0.5f, CW,
                                   JON ? "on" : "off", 10); }
            cutnow = JON && s_cut_age <= CW;                         /* такт склейки и CW следующих */
            if (JON && had) {
                const float rx = (float)(pos[0] - ppos[0]), ry = (float)(pos[1] - ppos[1]), rz = (float)(pos[2] - ppos[2]);
                const float rj = sqrtf(rx * rx + ry * ry + rz * rz);
                int yj = 0;
                for (int c = 0; c < 3; c++) { int d = (yaw[c] - pyaw[c]) & 0xFFF; if (d > 2048) d = 4096 - d; if (d > yj) yj = d; }
                const float yd = (float)yj * (360.f / 4096.f);
                float aj = 0.f;
                for (int s = 0; s < 2; s++) if (st->last_ok[s]) {
                    const float *A = Tw[11 + 3 * s];
                    const float dx = A[0] - st->last[s][0], dy = A[1] - st->last[s][1], dz = A[2] - st->last[s][2];
                    const float m = sqrtf(dx * dx + dy * dy + dz * dz); if (m > aj) aj = m;
                }
                const int disc = rj > JR || yd > JY || aj > JA;
                if (disc || cutcam) {
                    for (int s = 0; s < 2; s++) {
                        if (!st->lock[s] && st->w[s] <= 0.f) continue;
                        const float *A = Tw[11 + 3 * s];
                        const float ex = A[0] - st->A[s][0], ey = A[1] - st->A[s][1], ez = A[2] - st->A[s][2];
                        const float dev = sqrtf(ex * ex + ey * ey + ez * ez);
                        if (!disc && st->lock[s] && dev <= JA * 0.5f) continue;   /* та же поза через смену кадра - стопа стоит */
                        if (ft_dbg() || s_ft_log < 60) { s_ft_log++; extern uint64_t s_frame_count;
                            fprintf(stderr, "cut feet: room %d actor %d %s foot let go at once (%s) at f=%llu, %s - the root moved %.0f, turned "
                                            "%.0f deg, the animation's ankle moved %.0f in a call, it was %.0f off the animation, lowered %.0f%c",
                                    room, k, s ? "left" : "right", disc && cutcam ? "a jump on the camera's cut" : disc ? "a jump" : "the camera's cut",
                                    (unsigned long long)s_frame_count, st->lock[s] ? "planted" : "sliding out", rj, yd, aj, dev, st->drop, 10); }
                        st->lock[s] = 0; st->w[s] = 0.f;
                    }
                    snap = 1;
                    if (disc) { st->calm = 0; st->dpk = 0.f; }
                }
            }
        }
        /* ⭐ 11.12 днём (игрок, слот 42, спуск на B3: «смотри также на IK ноги Регины. Она в начале, когда лифт вниз едет, в начале
         * второго шота... приседает... у нее прям сдвигаются ноги. И это, вероятно, не у нее одной... Такие приседания не нужны»).
         * Трасса DC_CUT_FEET_TRACE=10R (o42t_r): платформа на крыше (комната 48) пошла вниз, корень Регины едет на ~9 ед. за вызов;
         * в первый же вызов отпуск «корень сдвинулся», и 7 вызовов отпуска цель шла от СТАРОЙ точки на полу (y -1109, -1105 ... -1050),
         * а лодыжка анимации уже ехала с полом (-1101 ... -1041): цель выше лодыжки на 8..36 ед., нога сжималась - колено 20..28 градусов
         * при 13..14 в анимации, присед на полсекунды. Общее правило (все люди, все сцены): ход корня по вертикали за вызов (пол, лифт,
         * платформа) переносит точку стоящей и отпускаемой стопы на ту же высоту - стопа едет с полом; ход по горизонтали - как прежде
         * (стопа стоит на месте и отпускается плавно). Скачок (DC_CUT_FEET_JUMP) - как прежде, сразу. DC_CUT_FEET_LIFT_CARRY=0 - как было. */
        {
            static int LC = -1;
            if (LC < 0) { LC = ft_cfg("DC_CUT_FEET_LIFT_CARRY", 1.f) != 0.f;
                          fprintf(stderr, "cut feet: the root's vertical move in a call (a floor or a lift going) carries the planted and the sliding "
                                          "foot's point by the same height - the foot rides with the floor, no squat; a horizontal move as before: "
                                          "%s (DC_CUT_FEET_LIFT_CARRY)%c", LC ? "on" : "off", 10); }
            if (LC && had && !snap && pos[1] != ppos[1]) {
                const float dy = (float)(pos[1] - ppos[1]);
                for (int s = 0; s < 2; s++) if (st->lock[s] || st->w[s] > 0.f) st->A[s][1] += dy;
            }
        }
        /* фаза 1: фиксация и отпуск, цели ног */
        float At2[2][3], Rft2[2][9], Aa[2][3]; int act[2] = { 0, 0 };
        for (int s = 0; s < 2; s++) {
            const int ja = 11 + 3 * s;
            const float *A = Tw[ja];
            memcpy(Aa[s], A, sizeof Aa[s]);
            float mv = 1e9f;
            if (st->last_ok[s]) { const float dx = A[0] - st->last[s][0], dy = A[1] - st->last[s][1], dz = A[2] - st->last[s][2]; mv = sqrtf(dx * dx + dy * dy + dz * dz); }
            memcpy(st->last[s], A, sizeof st->last[s]); st->last_ok[s] = 1;
            const int low = A[1] > (float)pos[1] - LOW;                  /* y вниз: лодыжка не выше корня + LOW */
            if (st->lock[s]) {
                if (mv < 1e8f && mv > st->mvmax[s]) st->mvmax[s] = mv;
                if (st->A[s][1] - A[1] > st->mrise[s]) st->mrise[s] = st->A[s][1] - A[1];   /* y вниз: подъём лодыжки над местом */
                const float dx = A[0] - st->A[s][0], dz = A[2] - st->A[s][2], hd = sqrtf(dx * dx + dz * dz);
                float mn = hd;                                                  /* рост отхода за последние 6 вызовов */
                for (int q = 0; q < 6 && q < st->hpos[s]; q++) if (st->hring[s][q] < mn) mn = st->hring[s][q];
                const float grow = hd - mn;
                st->hring[s][st->hpos[s] % 6] = hd; st->hpos[s]++;
                const float px = Tw[8][0] - st->P0[s][0], pz = Tw[8][2] - st->P0[s][2], pd = sqrtf(px * px + pz * pz);   /* сдвиг таза */
                const int why = !cut ? 1 : !still ? 2 : (hd > REL || grow > STEP) ? 3 : (A[1] < st->A[s][1] - LIFT) ? 4 : (pd > PEL) ? 5 : 0;
                if (!why && grow > st->mgrow[s]) st->mgrow[s] = grow;
                if (!why && pd > st->mpel[s]) st->mpel[s] = pd;
                if (why) {
                    st->lock[s] = 0;
                    if (cutnow) st->w[s] = 0.f;                                /* 11.12: склейка - без плавного хода */
                    if (ft_dbg() || s_ft_log < 60) { s_ft_log++; extern uint64_t s_frame_count;
                        fprintf(stderr, "cut feet: room %d actor %d %s foot let go (%s, %s %.0f off) at f=%llu, planted at f=%u, %ld calls - held up to %.0f from the animation "
                                        "(f=%u), knee up to %.1f deg, its ankle up to %.0f per call, now %.0f, rose up to %.0f, grew up to %.0f in 6 calls, pelvis moved up to %.0f, lowered up to %.0f, short up to %.1f, knee jump up to %.1f deg a call%c", room, k, s ? "left" : "right", why == 1 ? "scene over" :
                                        why == 2 ? "the root moved" : why == 3 ? "a step" : why == 4 ? "lifted" : "the body moved",
                                        !cutnow ? "slides out from" : s_cut_age == 0 ? "on the camera's cut - at once from" : "right after the camera's cut - at once from",
                                        sqrtf((A[0] - st->A[s][0]) * (A[0] - st->A[s][0]) + (A[1] - st->A[s][1]) * (A[1] - st->A[s][1]) + (A[2] - st->A[s][2]) * (A[2] - st->A[s][2])),
                                        (unsigned long long)s_frame_count, st->lock_f[s],
                                        st->ncall[s], st->mdev[s], st->mdev_f[s], st->mknee[s], st->mvmax[s], mv < 1e8f ? mv : -1.f, st->mrise[s], st->mgrow[s], st->mpel[s], st->mdrop[s], st->mshort[s], st->mjump[s], 10); }
                }
            } else if (cut && still && low && mv < VEL && st->w[s] <= 0.f && st->calm >= 6) {
                st->lock[s] = 1; st->w[s] = 1.f; memcpy(st->A[s], A, sizeof st->A[s]); memcpy(st->Rf[s], Rw[ja], sizeof st->Rf[s]); st->nlock++;
                st->mdev[s] = 0.f; st->mknee[s] = 0.f; st->ncall[s] = 0; st->mvmax[s] = 0.f; st->mrise[s] = 0.f; st->mgrow[s] = 0.f; st->hpos[s] = 0; st->mpel[s] = 0.f; st->mdrop[s] = 0.f; st->mshort[s] = 0.f; st->mjump[s] = 0.f; st->bprev_ok[s] = 0; memcpy(st->P0[s], Tw[8], sizeof st->P0[s]); { extern uint64_t s_frame_count; st->lock_f[s] = (uint32_t)s_frame_count; st->mdev_f[s] = st->lock_f[s]; }
                if (ft_dbg() || (st->nlock == 1 && s_ft_log < 40)) { s_ft_log++;
                    fprintf(stderr, "cut feet: room %d actor %d (model %06X) %s foot planted at (%.0f, %.0f, %.0f), root (%d, %d, %d)%c", room, k,
                            (unsigned)(model & 0xFFFFFFu), s ? "left" : "right", A[0], A[1], A[2], pos[0], pos[1], pos[2], 10); }
            }
            if (!st->lock[s]) { st->w[s] -= 1.f / FADE; if (st->w[s] < 0.f) st->w[s] = 0.f; }
            const float w = st->w[s];
            if (w <= 0.f) continue;
            act[s] = 1;
            for (int c = 0; c < 3; c++) At2[s][c] = A[c] + (st->A[s][c] - A[c]) * w;
            ft_slerp(Rw[ja], st->Rf[s], w, Rft2[s]);
        }
        /* фаза 2 (игрок 11.12: «пелвис немножечко поднимается и опускается... натягивает constraint максимально, нога стреляет,
         * выпрямляясь»; «чуть ниже опустить пелвис... главное, чтобы не на полуприседе»): таз ниже ровно на столько, на сколько
         * стоящей ноге не хватает длины при сгибе колена DC_CUT_FEET_KNEE_SOFT; пик держится и медленно спадает (0.25 ед. за вызов) -
         * покачивание таза из анимации остаётся, колени пружинят; не ниже DC_CUT_FEET_DROP_MAX. */
        {
            float need = 0.f;
            if (cut && DROP_ON) for (int s = 0; s < 2; s++) if (st->lock[s]) {   /* только стоящие стопы: на отпуске (шаг, корень поехал) таз не ныряет */
                const int jh = 9 + 3 * s, jk = 10 + 3 * s, ja = 11 + 3 * s;
                FtKnee q; if (!ft_knee(Rl[jk], off[jk], off[ja], &q)) continue;
                const float dlim = ft_reach(&q, BS);
                const float dx = At2[s][0] - Tw[jh][0], dy = At2[s][1] - Tw[jh][1], dz = At2[s][2] - Tw[jh][2];
                const float hz = dlim * dlim - dx * dx - dz * dz;
                const float h = hz > 0.f ? dy - sqrtf(hz) : DMAX;
                if (h > need) need = h;
            }
            if (need > DMAX) need = DMAX;
            st->dpk -= 0.25f; if (need > st->dpk) st->dpk = need; if (st->dpk < 0.f) st->dpk = 0.f;
            const int anylock = st->lock[0] || st->lock[1];
            if (!anylock) st->dpk = 0.f;                                 /* стопы отпущены - таз сразу возвращается (3 ед. за вызов) */
            const float tgt = cut ? st->dpk : 0.f;
            if (snap) st->drop = tgt;                                    /* 11.12: скачок или смена кадра - таз сразу на месте */
            else if (tgt > st->drop) { st->drop += 3.f; if (st->drop > tgt) st->drop = tgt; }
            else { st->drop -= anylock ? 1.f : 3.f; if (st->drop < tgt) st->drop = tgt; }
            if (!anylock && !act[0] && !act[1] && st->drop < 0.5f) { st->drop = 0.f; st->dpk = 0.f; }
            for (int s = 0; s < 2; s++) if (st->lock[s] && st->drop > st->mdrop[s]) st->mdrop[s] = st->drop;
        }
        const float drop = (float)(int)lroundf(st->drop);
        /* фаза 3: ноги - стоящая к своему месту, свободная при опущенном тазе - к своей же лодыжке из анимации */
        int saved = 0;
        for (int s = 0; s < 2; s++) {
            if (!act[s] && drop == 0.f) continue;
            const int jh = 9 + 3 * s, jk = 10 + 3 * s, ja = 11 + 3 * s;
            const float *T = act[s] ? At2[s] : Aa[s]; const float *Rt = act[s] ? Rft2[s] : Rw[ja];
            const float Hd[3] = { Tw[jh][0], Tw[jh][1] + drop, Tw[jh][2] };
            float L9n[9], L10n[9], L11n[9], dl = 0.f, sh = 0.f;
            if (!ft_leg(Rw[8], Hd, Rl[jh], Rl[jk], off[jk], off[ja], T, Rt, BS, BM, L9n, L10n, L11n, &dl, &sh)) continue;
            if (act[s]) { const float ex = T[0] - Aa[s][0], ey = T[1] - Aa[s][1], ez = T[2] - Aa[s][2], dv = sqrtf(ex * ex + ey * ey + ez * ez);
              if (dv > st->mdev[s]) { extern uint64_t s_frame_count; st->mdev[s] = dv; st->mdev_f[s] = (uint32_t)s_frame_count; }
              if (fabsf(dl) * 57.29578f > st->mknee[s]) st->mknee[s] = fabsf(dl) * 57.29578f;
              if (sh > st->mshort[s]) st->mshort[s] = sh;
              { FtKnee q0; if (ft_knee(Rl[jk], off[jk], off[ja], &q0)) {            /* рывок сгиба колена за вызов (щелчок) */
                  float bk = q0.ph - dl; while (bk > 3.14159265f) bk -= 6.2831853f; while (bk < -3.14159265f) bk += 6.2831853f;
                  if (st->bprev_ok[s] && fabsf(bk - st->bprev[s]) * 57.29578f > st->mjump[s]) st->mjump[s] = fabsf(bk - st->bprev[s]) * 57.29578f;
                  st->bprev[s] = bk; st->bprev_ok[s] = 1; } }
              st->ncall[s]++; }
            if (!saved) {                                                   /* углы ног актёра до правки - вернуть на выходе */
                for (int j = 9; j < 15 && s_ft_sv.n < FT_NACT * 6; j++) {
                    s_ft_sv.node[s_ft_sv.n] = nodes[j];
                    for (int c = 0; c < 3; c++) s_ft_sv.ang[s_ft_sv.n][c] = s_ft_sv.put[s_ft_sv.n][c] =
                        (uint16_t)(ram[nodes[j] + 40u + 2u * (uint32_t)c] | (ram[nodes[j] + 41u + 2u * (uint32_t)c] << 8));
                    s_ft_sv.n++;
                }
                saved = 1;
            }
            const float *Ls[3] = { L9n, L10n, L11n }; const int js[3] = { jh, jk, ja };
            for (int t2 = 0; t2 < 3; t2++) {
                float e[3]; sl_decf(Ls[t2], e);
                for (int c = 0; c < 3; c++) {
                    const uint32_t ad = nodes[js[t2]] + 40u + 2u * (uint32_t)c;
                    const uint16_t old = (uint16_t)(ram[ad] | (ram[ad + 1] << 8));
                    const uint16_t nw = (uint16_t)((old & ~0xFFFu) | ((unsigned)(int)lroundf(e[c]) & 0xFFFu));
                    ram[ad] = (uint8_t)(nw & 0xFF); ram[ad + 1] = (uint8_t)(nw >> 8);
                    for (int q = 0; q < s_ft_sv.n; q++) if (s_ft_sv.node[q] == nodes[js[t2]]) s_ft_sv.put[q][c] = nw;
                }
            }
            { static int tr = -2; if (tr == -2) { const char *e = getenv("DC_CUT_FEET_TRACE"); tr = (e && *e) ? atoi(e) * 2 + ((strchr(e, 'L') || strchr(e, 'l')) ? 1 : 0) : -1; }
              if (tr == k * 2 + s) { FtKnee q1; if (ft_knee(Rl[jk], off[jk], off[ja], &q1)) { extern uint64_t s_frame_count;   /* покадрово одна нога */
                const float dxa = Aa[s][0] - Tw[jh][0], dya = Aa[s][1] - Tw[jh][1], dza = Aa[s][2] - Tw[jh][2];
                fprintf(stderr, "cut feet trace: f=%llu actor %d %s %s anim knee %.2f ik knee %.2f lowered %.0f hip y %.0f anim ankle y %.0f "
                                "target y %.0f d %.1f anim d %.1f soft reach %.1f short %.2f%c", (unsigned long long)s_frame_count, k,
                        s ? "left" : "right", act[s] ? "planted" : "free", q1.ph * 57.29578f, (q1.ph - dl) * 57.29578f, drop, Tw[jh][1],
                        Aa[s][1], T[1], sqrtf((T[0] - Hd[0]) * (T[0] - Hd[0]) + (T[1] - Hd[1]) * (T[1] - Hd[1]) + (T[2] - Hd[2]) * (T[2] - Hd[2])),
                        sqrtf(dxa * dxa + dya * dya + dza * dza), ft_reach(&q1, BS), sh, 10); } } }
            if (ft_dbg()) { static long nd = 0; if (++nd <= 400 || nd % 300 == 0)
                fprintf(stderr, "cut feet: actor %d %s %s - the animation's ankle (%.0f, %.0f, %.0f) put at (%.0f, %.0f, %.0f), pelvis lowered %.0f, "
                        "knee %+.1f deg, short by %.1f%c", k, s ? "left" : "right", act[s] ? "planted" : "free", Aa[s][0], Aa[s][1], Aa[s][2],
                        T[0], T[1], T[2], drop, dl * 57.29578f, sh, 10); }
        }
        if (drop != 0.f && s_ft_rt.n < FT_NACT) {   /* корень ниже на drop только на время сборки: её матрицы - рисованию, логике - старое */
            const uint32_t ad = a + 34u;
            const uint16_t nw = (uint16_t)(int16_t)((int)pos[1] + (int)drop);
            s_ft_rt.ad[s_ft_rt.n] = ad; s_ft_rt.old[s_ft_rt.n] = (uint16_t)(ram[ad] | (ram[ad + 1] << 8)); s_ft_rt.put[s_ft_rt.n] = nw;
            ram[ad] = (uint8_t)(nw & 0xFF); ram[ad + 1] = (uint8_t)(nw >> 8); s_ft_rt.n++;
        }
    }
}
static void ft_draw_exit(uint8_t *ram) {
    for (int i = 0; i < s_ft_rt.n; i++) {                                /* высота корня - как была, если игра её не меняла */
        const uint32_t ad = s_ft_rt.ad[i];
        if ((uint16_t)(ram[ad] | (ram[ad + 1] << 8)) == s_ft_rt.put[i]) { ram[ad] = (uint8_t)(s_ft_rt.old[i] & 0xFF); ram[ad + 1] = (uint8_t)(s_ft_rt.old[i] >> 8); }
    }
    s_ft_rt.n = 0;
    for (int i = 0; i < s_ft_sv.n; i++) {
        int mine = 1;                                                     /* угол всё ещё наш? игра могла записать свой (прерывание) */
        for (int c = 0; c < 3; c++) { const uint32_t ad = s_ft_sv.node[i] + 40u + 2u * (uint32_t)c;
                                      if ((uint16_t)(ram[ad] | (ram[ad + 1] << 8)) != s_ft_sv.put[i][c]) mine = 0; }
        if (!mine) { static long said = 0; if (said++ < 40) { extern volatile uint32_t g_dc_fn_ring[32]; extern volatile uint32_t g_dc_fn_pos;
                         extern uint64_t s_frame_count; const uint32_t p = g_dc_fn_pos;
                         fprintf(stderr, "cut feet: f=%llu node %06X angles were rewritten by the game while drawn (%04X %04X %04X -> %04X %04X %04X) - "
                                         "kept the game's; entries %08X %08X %08X %08X%c", (unsigned long long)s_frame_count, (unsigned)s_ft_sv.node[i],
                                 s_ft_sv.put[i][0], s_ft_sv.put[i][1], s_ft_sv.put[i][2], ram[s_ft_sv.node[i] + 40u] | (ram[s_ft_sv.node[i] + 41u] << 8),
                                 ram[s_ft_sv.node[i] + 42u] | (ram[s_ft_sv.node[i] + 43u] << 8), ram[s_ft_sv.node[i] + 44u] | (ram[s_ft_sv.node[i] + 45u] << 8),
                                 g_dc_fn_ring[(p - 1u) & 31], g_dc_fn_ring[(p - 2u) & 31], g_dc_fn_ring[(p - 3u) & 31], g_dc_fn_ring[(p - 4u) & 31], 10); }
                     continue; }
        for (int c = 0; c < 3; c++) {
            const uint32_t ad = s_ft_sv.node[i] + 40u + 2u * (uint32_t)c;
            ram[ad] = (uint8_t)(s_ft_sv.ang[i][c] & 0xFF); ram[ad + 1] = (uint8_t)(s_ft_sv.ang[i][c] >> 8);
        }
    }
    s_ft_sv.n = 0;
}

/* ⭐ 14.12.2026 - ШАГ ИЗ УДАРА (игрок: «Регина из окончания своей анимации интерполейтится в дефолтную стойку... делает это
 * криво, у нее ноги едут сейчас»). Со смесью поворотов по кратчайшей дуге (DC_KICK_SLERP) размах стоп вбок ушёл (замер f0 -> f1:
 * ~300 -> 30..70 ед.), но стопы всё ещё ехали по полу от места конца удара к месту стойки: левая 108 ед., правая 67 за 15 тактов
 * выхода. Теперь на выходе (только картинка: вход func_80072C84 после позы удара, углы вернёт pt_anim_aimoff_exit) стопы стоят,
 * где их поставил конец удара, и переступают к местам стойки по очереди (дальняя первой), с подъёмом; колено и бедро - IK ноги
 * (ft_leg, как стопы кат-сцен, без мягкого предела колена), стопа поворачивается от поворота конца удара к повороту стойки;
 * таз и всё выше - как смесь удара и стойки. Корень скелета - как поставит kick_draw_enter. Стопа, которой идти меньше
 * DC_KICK_FEET_MIN (30), не шагает - доезжает за вторую половину выхода. Шаг - DC_KICK_FEET_STEP (0.43 выхода), подъём -
 * DC_KICK_FEET_LIFT (0.3 пути, 10..50). К концу выхода (последняя десятая) правка сходит на нет - стойка без рывка. Она пошла
 * (корень сдвинулся или повернулся - управление вернулось) - стопы за 4 такта отдаются анимации. DC_KICK_FEET=0 - как было
 * (стопы едут с позой); DC_KICK_FEET_DBG=1 - строка на каждый такт выхода. */
float dc_kick_exit_u(void);                                         /* dc_kick.c: доля выхода (0..1), -1 - не выход */
static const int8_t KF_REF[15] = { -1, 0, 1, 2, 0, 4, 5, 0, 0, 8, 9, 10, 8, 12, 13 };
static int kf_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("DC_KICK_FEET"); v = (e && *e == '0') ? 0 : 1;
                 fprintf(stderr, "kick: on the way out of the kick her feet stay where the kick put them and step to the stance's places one "
                                 "by one, lifted (two-bone IK of the leg); the pelvis and all above as the blend: %s (DC_KICK_FEET)%c",
                         v ? "on" : "off - the feet slide with the pose, as before", 10); }
    return v;
}
static float kf_cfg(const char *n, float d) { const char *e = getenv(n); return (e && *e) ? (float)atof(e) : d; }
static int kf_dbg(void) { static int v = -1; if (v < 0) { const char *e = getenv("DC_KICK_FEET_DBG"); v = (e && *e == '1') ? 1 : 0; } return v; }
static int16_t kf_s16(const uint8_t *r, uint32_t a) { return (int16_t)(r[a] | (r[a + 1] << 8)); }
static int kf_ang(const uint8_t *r, uint32_t a) { return (r[a] | (r[a + 1] << 8)) & 0xFFF; }
static float kf_smooth(float u) { u = u < 0.f ? 0.f : u > 1.f ? 1.f : u; return u * u * (3.f - 2.f * u); }
/* FK ног Регины (поворот X*Y*Z, как RotMatrix игры): углы ang (45, 12 бит), смещение корня off0 (узел 0, в её системе) */
static void kf_fk(const uint8_t *ram, const int *ang, const float *off0, float Rl[15][9], float Rw[15][9], float Tw[15][3], float off[15][3]) {
    const uint32_t a = 0xB928Cu;
    float Ra[9], Ta[3];
    for (int c = 0; c < 3; c++) Ta[c] = (float)kf_s16(ram, a + 32u + 2u * (uint32_t)c);
    ao_euler(kf_ang(ram, a + 40u), kf_ang(ram, a + 42u), kf_ang(ram, a + 44u), Ra);
    static const int need[8] = { 0, 8, 9, 10, 11, 12, 13, 14 };
    for (int q = 0; q < 8; q++) {
        const int j = need[q], p = KF_REF[j];
        ao_euler(ang[3 * j], ang[3 * j + 1], ang[3 * j + 2], Rl[j]);
        for (int c = 0; c < 3; c++) off[j][c] = j == 0 ? off0[c] : (float)kf_s16(ram, AP_NODES + AP_NODE_STRIDE * (uint32_t)j + 68u + 2u * (uint32_t)c);
        const float *Rp = p < 0 ? Ra : Rw[p], *Tp = p < 0 ? Ta : Tw[p];
        float v[3]; ao_mul(Rp, Rl[j], Rw[j]); ao_mv(Rp, off[j], v);
        for (int c = 0; c < 3; c++) Tw[j][c] = Tp[c] + v[c];
    }
}
static struct { int end_ok, planned, rel; float relw, P0[2][3], R0[2][9], D[2], lift[2], ua[2], ub[2];
                int16_t pos[3]; int yaw; float mshort[2], mknee[2]; long nkick; } s_kfs;
static void kick_feet_draw(uint8_t *ram) {
    const int live_ok = s_kk_live_ok; s_kk_live_ok = 0;
    if (!ram || !kf_on()) return;
    int ang[45], root[3];
    const float w = dc_kick_pose(ang, root);
    if (w <= 0.f || !live_ok) {
        if (s_kfs.planned && (s_kfs.nkick <= 20 || kf_dbg()))
            fprintf(stderr, "kick feet: out of the kick - the right foot short of its place up to %.1f, the knee off the blend up to %.1f deg; "
                            "the left %.1f, %.1f deg%c", s_kfs.mshort[0], s_kfs.mknee[0], s_kfs.mshort[1], s_kfs.mknee[1], 10);
        s_kfs.end_ok = 0; s_kfs.planned = 0; return;
    }
    if ((lad_u32(ram, LAD_NODE0 + 56u) & 0x1FFFFFu) != 0xB928Cu) return;       /* корень скелета - узел игрока */
    const float u = dc_kick_exit_u();
    int cur[45];
    for (int i = 0; i < 45; i++) cur[i] = kf_ang(ram, AP_NODES + AP_NODE_STRIDE * (uint32_t)(i / 3) + AP_NODE_ANG + 2u * (uint32_t)(i % 3));
    float rp[3], off0[3];
    for (int c = 0; c < 3; c++) { rp[c] = (float)kf_s16(ram, LAD_NODE0 + 68u + 2u * (uint32_t)c);
                                  off0[c] = (float)(int16_t)lroundf(rp[c] + ((float)root[c] - rp[c]) * w); }   /* как поставит kick_draw_enter */
    float Rl[15][9], Rw[15][9], Tw[15][3], off[15][3];
    kf_fk(ram, cur, off0, Rl, Rw, Tw, off);
    int16_t pos[3]; for (int c = 0; c < 3; c++) pos[c] = kf_s16(ram, 0xB928Cu + 32u + 2u * (uint32_t)c);
    const int yaw = kf_ang(ram, 0xB928Cu + 42u);
    if (u < 0.f) {                                                      /* сам удар: где стоят лодыжки в его конце */
        for (int s = 0; s < 2; s++) { memcpy(s_kfs.P0[s], Tw[11 + 3 * s], sizeof s_kfs.P0[s]); memcpy(s_kfs.R0[s], Rw[11 + 3 * s], sizeof s_kfs.R0[s]); }
        memcpy(s_kfs.pos, pos, sizeof pos); s_kfs.yaw = yaw;
        s_kfs.end_ok = 1; s_kfs.planned = 0; s_kfs.rel = 0; s_kfs.relw = 1.f;
        return;
    }
    if (!s_kfs.end_ok) return;                                          /* выход без конца удара (загрузка посреди) - как анимация */
    {   /* пошла: корень сдвинулся или повернулся - стопы отдаются анимации за 4 такта */
        int dy = abs(yaw - s_kfs.yaw); if (dy > 2048) dy = 4096 - dy;
        const float mx = (float)(pos[0] - s_kfs.pos[0]), mz = (float)(pos[2] - s_kfs.pos[2]);
        if (!s_kfs.rel && (mx * mx + mz * mz > 4.f || dy > 4)) {
            s_kfs.rel = 1;
            if (s_kfs.nkick <= 20 || kf_dbg()) fprintf(stderr, "kick feet: she moves at %.2f of the way out (root %.0f, turned %d) - the feet go "
                                                       "back to the animation in 4 ticks%c", u, sqrtf(mx * mx + mz * mz), dy, 10);
        }
        if (s_kfs.rel) { s_kfs.relw -= 0.25f; if (s_kfs.relw <= 0.f) { s_kfs.end_ok = 0; return; } }
    }
    float Rl1[15][9], Rw1[15][9], Tw1[15][3], off1[15][3];             /* её стойка: куда встанут лодыжки */
    kf_fk(ram, s_kk_live, rp, Rl1, Rw1, Tw1, off1);
    static float MIN = -1.f, LEN, LK, LMIN, LMAX;
    if (MIN < 0.f) { MIN = kf_cfg("DC_KICK_FEET_MIN", 30.f); LEN = kf_cfg("DC_KICK_FEET_STEP", 0.43f); LK = kf_cfg("DC_KICK_FEET_LIFT", 0.3f);
                     LMIN = 10.f; LMAX = 50.f; if (LEN < 0.05f) LEN = 0.05f; if (LEN > 0.45f) LEN = 0.45f; }
    if (!s_kfs.planned) {
        for (int s = 0; s < 2; s++) { const float dx = Tw1[11 + 3 * s][0] - s_kfs.P0[s][0], dz = Tw1[11 + 3 * s][2] - s_kfs.P0[s][2];
                                      s_kfs.D[s] = sqrtf(dx * dx + dz * dz); s_kfs.mshort[s] = 0.f; s_kfs.mknee[s] = 0.f; }
        const int first = s_kfs.D[1] > s_kfs.D[0] ? 1 : 0;
        int k = 0;
        for (int q = 0; q < 2; q++) {
            const int s = q == 0 ? first : 1 - first;
            if (s_kfs.D[s] < MIN) { s_kfs.ua[s] = 0.2f; s_kfs.ub[s] = 0.9f; s_kfs.lift[s] = 0.f; continue; }
            s_kfs.ua[s] = 0.05f + LEN * (float)k; s_kfs.ub[s] = s_kfs.ua[s] + LEN; k++;
            float l = s_kfs.D[s] * LK; if (l < LMIN) l = LMIN; if (l > LMAX) l = LMAX; s_kfs.lift[s] = l;
        }
        s_kfs.planned = 1; s_kfs.nkick++;
        if (s_kfs.nkick <= 20 || kf_dbg())
            fprintf(stderr, "kick feet: out of the kick (%.2f) - the right foot goes %.0f to its place (%s, lifted %.0f, %.2f..%.2f of the way), "
                            "the left %.0f (%s, lifted %.0f, %.2f..%.2f)%c", u, s_kfs.D[0], s_kfs.lift[0] > 0.f ? "a step" : "slides in", s_kfs.lift[0],
                    s_kfs.ua[0], s_kfs.ub[0], s_kfs.D[1], s_kfs.lift[1] > 0.f ? "a step" : "slides in", s_kfs.lift[1], s_kfs.ua[1], s_kfs.ub[1], 10);
    }
    const float g = (u > 0.9f ? 1.f - kf_smooth((u - 0.9f) / 0.1f) : 1.f) * s_kfs.relw;   /* к концу и при отпуске - к анимации */
    for (int s = 0; s < 2; s++) {
        const int jh = 9 + 3 * s, jk = 10 + 3 * s, ja = 11 + 3 * s;
        const float e = kf_smooth((u - s_kfs.ua[s]) / (s_kfs.ub[s] - s_kfs.ua[s]));
        float T[3], Rt[9];
        for (int c = 0; c < 3; c++) T[c] = s_kfs.P0[s][c] + (Tw1[ja][c] - s_kfs.P0[s][c]) * e;
        T[1] -= s_kfs.lift[s] * sinf(3.14159265f * e);                  /* y вниз: подъём стопы в шаге */
        ft_slerp(s_kfs.R0[s], Rw1[ja], e, Rt);
        if (g < 1.f) { for (int c = 0; c < 3; c++) T[c] = Tw[ja][c] + (T[c] - Tw[ja][c]) * g;
                       float R2[9]; ft_slerp(Rw[ja], Rt, g, R2); memcpy(Rt, R2, sizeof Rt); }
        float L9n[9], L10n[9], L11n[9], dl = 0.f, sh = 0.f;
        if (!ft_leg(Rw[8], Tw[jh], Rl[jh], Rl[jk], off[jk], off[ja], T, Rt, 0.f, 0.f, L9n, L10n, L11n, &dl, &sh)) continue;
        if (sh > s_kfs.mshort[s]) s_kfs.mshort[s] = sh;
        if (fabsf(dl) * 57.29578f > s_kfs.mknee[s]) s_kfs.mknee[s] = fabsf(dl) * 57.29578f;
        const float *Ls[3] = { L9n, L10n, L11n }; const int js[3] = { jh, jk, ja };
        for (int t2 = 0; t2 < 3; t2++) {
            float e3[3]; sl_decf(Ls[t2], e3);
            for (int c = 0; c < 3; c++) {
                uint16_t *pp = (uint16_t *)(ram + AP_NODES + AP_NODE_STRIDE * (uint32_t)js[t2] + AP_NODE_ANG + 2u * (uint32_t)c);
                *pp = (uint16_t)((*pp & ~0xFFFu) | ((unsigned)(int)lroundf(e3[c]) & 0xFFFu));
            }
        }
        if (kf_dbg()) fprintf(stderr, "kick feet: u %.3f w %.3f %s e %.2f g %.2f - the blend's ankle (%.0f, %.0f, %.0f) put at (%.0f, %.0f, %.0f), "
                                      "the stance's (%.0f, %.0f, %.0f), short %.1f, knee %+.1f deg%c", u, w, s ? "left" : "right", e, g,
                              Tw[ja][0], Tw[ja][1], Tw[ja][2], T[0], T[1], T[2], Tw1[ja][0], Tw1[ja][1], Tw1[ja][2], sh, dl * 57.29578f, 10);
    }
    s_ao.saved_all_valid = 1; s_ao.active = 1;                          /* углы ног вернёт выход (снимок входа - углы игры) */
}
