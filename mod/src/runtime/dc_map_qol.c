/* ===== КАРТА ИНВЕНТАРЯ: ГДЕ РЕГИНА И НАВЕДЕНИЕ НА КОМНАТУ (03.11.2026) =================================================
 * GitHub #20: «1. the map would show exactly where you are 2. you could navigate the map with the mouse, highlighting each room
 * which would display their name».
 * МЕТКА. Комнату Регины игра и так красит синим; теперь в ней стрелка - где Регина стоит и куда смотрит (как стрелка компаса
 * игры). Карта игры - схема, не в масштабе (0107: плашка 2.08:1, комната 1.35:1), поэтому комната ложится на свою плашку через
 * двери: зона двери из скрипта комнаты на диске - её отметка на плашке; по каждой оси кусочно-линейно, края комнаты (ptr2 +
 * 0x114) - края плашки; оси повёрнуты, как их поворачивает компас игры (func_8006D328). Таблица - dc_map_calib.inc
 * (map_calib.py, WORK_2026-11-03_QOL\tools). Точка вне плашки (комната буквой Г) - на ближний край и на 2 точки внутрь.
 * Когда: вход в func_8006D848 (комнаты этажа; её зовёт только func_8006D690 - экран MAP и карта задания). Куда: слой 1 списка
 * инвентаря (*(0xB56F8) + 0x70 + 4) - там синяя комната Регины, её контур и двери; их добавят после нас и нарисуют раньше
 * (в слоте свежие пакеты идут первыми), стрелка ляжет сверху; слой 0 (окна сообщений) - над ней.
 * НАВЕДЕНИЕ. Комната под курсором светлеет: её плашки и контур - пакеты самой игры, их цвет правится после func_8006D848 (вход
 * в func_80067534(4) из func_8006CF90, ra 0x8006D0E0 - комнаты этажа уже в списке; обход слоёв 3..0). Имя комнаты (func_8006E8A0:
 * сообщение 0x117 + байт таблицы комнат) - строкой внизу по центру, буквами игры, как имя этажа (func_80067D2C, пропорционально),
 * в слое 0. Курсор - мышь (системный курсор) или правый стик (свой указатель - белая стрелка, начинает с метки Регины);
 * dc_map_input зовёт main.cpp каждый кадр.
 * Только USA v1.1 (сверка кода). Откаты - DC_MAP_MARKER=0, DC_MAP_HOVER=0; строки меню GAME - g_dc_map_marker, g_dc_map_hover. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "cpu_state.h"

extern uint8_t *memory_get_ram_ptr(void);
extern uint8_t *memory_get_scratchpad_ptr(void);
extern uint32_t psx_read_word(uint32_t addr);
extern void psx_write_word(uint32_t addr, uint32_t val);
extern uint16_t gpu_vram_peek(int x, int y);
extern int dcvk_enabled(void);                              /* растр (gpu_vk_raster.cpp): узкая стрелка - в его поток */
extern void dcvk_push_tri(const float *v, int semi_mode, int ztest);
extern void dcvk_set_prim_clip(int on, int x1, int y1, int x2, int y2);
extern int g_dcvk_ui2d;
extern void gpu_get_draw_offset(int *ox, int *oy);
extern uint64_t gpu_flip_seq(void);

typedef struct { uint8_t floor, q, flag, nx, ny; uint16_t key, ix, iy; } MapCal;
#include "dc_map_calib.inc"

/* поля игры (v1.1). ⭐ 12.12.2026: адреса в exe (кода и его таблиц) - полные: tools\make_version.py переносит их на другие
 * диски картой кода, пятизначные - только картой данных (было: на любом диске, кроме USA v1.1, карта молча без метки и имён);
 * ширины букв - таблица gpu.c (DCF_WIDTH_TABLE - её уже переносят правки профилей версий: RU, PL, JP) */
extern uint32_t dc_font_width_table(void);
#define MQ_ORIGIN   (0x8001953Cu & 0x1FFFFFu)   /* начала этажей: s16 x, y */
#define MQ_RECS     0xA821Cu                    /* u32 на этаж: записи комнат по 16 байт - +0 вершины, +4 команды (0 треугольник,
                                                 * 1 четырёхугольник, 3 контур), +8 бит банка 12, +9 этап, +10 комната, +11 вид */
#define MQ_COUNT    0xA8238u                    /* число записей этажа */
#define MQ_FLAGS    0x9CB48u                    /* банки флагов: u32 - адрес битов банка, через 8 байт */
#define MQ_GS       0xB7850u                    /* G = *(0x1F800000) */
#define MQ_REGINA   (0xB7ACCu + 10u * 608u)     /* Регина: +0x20 x, +0x24 z, +0x2A поворот (компас берёт G+0x1A66 - то же место) */
#define MQ_OTBUF    0xB56F8u                    /* u32: буфер списка инвентаря, слоты слоёв с +0x70 */
#define MQ_ROOMTAB  0x9DED0u                    /* этапы по 24 байта: +0xC - комнаты по 24 байта, +1 - номер имени (func_8006E8A0) */
#define MQ_MSGOFS   0x9E7F0u                    /* u32 на сообщение: смещение строки в u16 от MQ_MSGTXT (func_80067584) */
#define MQ_MSGTXT   0x9EF1Cu
#define MQ_GLYPHW   dc_font_width_table()       /* ширина буквы (func_80067D2C) */

/* сверка кода: адреса полные (карта кода другого диска), слово - как eqv() make_version.py (у j/jal - код операции, у команд с
 * полем-числом - верхние 16 бит); записи этажа 0 - адрес и указатель в карте данных, как было */
static const struct { uint32_t a, w; } s_mq_sig[] = {
    { 0x8006D690u, 0x27BDFFB8u }, { 0x8006D694u, 0xAFB1003Cu },   /* func_8006D690 - этаж на экране MAP */
    { 0x8006D848u, 0x27BDFF88u }, { 0x8006D84Cu, 0x3C028002u },   /* func_8006D848 - его комнаты */
    { 0x8006D328u, 0x27BDFF80u }, { 0x8006D32Cu, 0x3C02800Bu },   /* func_8006D328 - компас */
    { 0x8006D0D0u, 0x0C01B5A4u }, { 0x8006D0D8u, 0x0C019D4Du },   /* func_8006CF90: jal 8006D690, jal 80067534 (ra 8006D0E0) */
    { 0x8006E8A0u, 0x27BDFFE8u }, { 0x8006E8A4u, 0x3C02800Au },   /* func_8006E8A0 - имя комнаты */
    { 0xA821Cu, 0x800A7C1Cu },                                    /* записи этажа 0 */
};
/* 12.12.2026: буквы игры (func_80067D2C) - только для нашей строки имени (mh_text повторяет её пакеты); арабский перевод эту
 * функцию переписал (карта кода: 4 из 9 команд) - там метка, подсветка и имя в строке самой игры, без нашей строки */
static const struct { uint32_t a, w; } s_mq_sig_glyph[] = {
    { 0x80067D2Cu, 0x27BDFFF8u }, { 0x80067D30u, 0x00804021u },   /* func_80067D2C - буквы */
};
static int s_mq_glyph = 0;                      /* 1 - буквы игры те, наша строка имени возможна */
static int mq_sig_eqv(uint32_t got, uint32_t want) {               /* как eqv() в make_version.py */
    if (got == want) return 1;
    const uint32_t op = want >> 26;
    if (op != got >> 26) return 0;
    if (op == 2u || op == 3u) return 1;
    if ((op >= 0x08u && op <= 0x0Fu) || (op >= 0x20u && op <= 0x2Eu) || (op >= 0x30u && op <= 0x3Bu)) return (got >> 16) == (want >> 16);
    return 0;
}

int g_dc_map_marker = 1;                        /* строки меню GAME (main.cpp) */
int g_dc_map_hover = 1;
static int s_mq_on = -1;                        /* сверка кода; 0 - не та версия */
static int s_mq_mark = 1, s_mq_hover = 1;       /* DC_MAP_MARKER, DC_MAP_HOVER */

static uint32_t rd32(const uint8_t *r, uint32_t a) {
    return (uint32_t)r[a] | ((uint32_t)r[a + 1] << 8) | ((uint32_t)r[a + 2] << 16) | ((uint32_t)r[a + 3] << 24);
}
static int rd16(const uint8_t *r, uint32_t a) { return (int16_t)(r[a] | (r[a + 1] << 8)); }

static int mq_flag(const uint8_t *r, int bank, int bit) {     /* как func_8004A8D4 */
    const uint32_t b = rd32(r, MQ_FLAGS + 8u * (uint32_t)bank) & 0x1FFFFFu;
    if (b < 0x1000u || b + 32u >= 0x200000u) return 0;
    return (r[b + ((uint32_t)bit >> 3)] >> (bit & 7)) & 1;
}

static int mq_ready(const uint8_t *r) {
    if (s_mq_on < 0) {
        const char *e = getenv("DC_MAP_MARKER"), *h = getenv("DC_MAP_HOVER");
        s_mq_mark = !(e && *e == '0');
        s_mq_hover = !(h && *h == '0');
        s_mq_on = 1;
        for (unsigned k = 0; k < sizeof s_mq_sig / sizeof s_mq_sig[0]; k++)
            if (!mq_sig_eqv(rd32(r, s_mq_sig[k].a & 0x1FFFFFu), s_mq_sig[k].w)) {
                if (s_mq_on) fprintf(stderr, "map: the code at %08X is not the one known (%08X, USA v1.1 %08X)\n",
                                     (unsigned)(s_mq_sig[k].a | 0x80000000u), (unsigned)rd32(r, s_mq_sig[k].a & 0x1FFFFFu),
                                     (unsigned)s_mq_sig[k].w);
                s_mq_on = 0;
            }
        s_mq_glyph = 1;
        for (unsigned k = 0; k < sizeof s_mq_sig_glyph / sizeof s_mq_sig_glyph[0]; k++)
            if (!mq_sig_eqv(rd32(r, s_mq_sig_glyph[k].a & 0x1FFFFFu), s_mq_sig_glyph[k].w)) s_mq_glyph = 0;
        if (!s_mq_on) fprintf(stderr, "map: Regina marker and room hover off - the game's code is not the one known\n");
        else fprintf(stderr, "map: Regina marker %s, room hover %s; the game's letters routine %s\n",
                     s_mq_mark ? "on (DC_MAP_MARKER=0 - off)" : "off (DC_MAP_MARKER=0)",
                     s_mq_hover ? "on (DC_MAP_HOVER=0 - off)" : "off (DC_MAP_HOVER=0)",
                     s_mq_glyph ? "known - the hovered name in our line of its letters, unless the game writes it itself"
                                : "is another one - the hovered name only where the game writes the room name itself");
    }
    return s_mq_on;
}

static void mq_rot(int q, float x, float z, float *rt, float *up) {     /* мир (x, z) -> (вправо, вверх) на плашке */
    switch (q & 3) {
    case 0:  *rt = x;  *up = z;  break;
    case 1:  *rt = -z; *up = x;  break;
    case 2:  *rt = -x; *up = -z; break;
    default: *rt = z;  *up = -x; break;
    }
}

static float mq_axis(const MapCal *c, int y, float w) {            /* мир -> карта по оси (x из 320, y из 480 строк) */
    const int16_t (*p)[2] = s_mapc_bp + (y ? c->iy : c->ix);
    const int n = y ? c->ny : c->nx;
    if (w <= p[0][0]) return p[0][1] * 0.25f;
    for (int i = 1; i < n; i++)
        if (w <= p[i][0])
            return (p[i - 1][1] + (p[i][1] - p[i - 1][1]) * (w - p[i - 1][0]) / (float)(p[i][0] - p[i - 1][0])) * 0.25f;
    return p[n - 1][1] * 0.25f;
}

typedef struct { int n; float x[4], y[4]; } MqPoly;                 /* плашка: y - в квадратных точках (половина строки) */

static int mq_polys(const uint8_t *r, uint32_t rec, int floor, MqPoly *out, int max) {
    static const uint8_t tri[3] = { 4, 5, 6 }, quad[4] = { 4, 5, 7, 6 };
    const int ox = rd16(r, MQ_ORIGIN + 4u * (uint32_t)floor), oy = rd16(r, MQ_ORIGIN + 4u * (uint32_t)floor + 2u);
    const uint32_t vp = rd32(r, rec) & 0x1FFFFFu, cp = rd32(r, rec + 4u) & 0x1FFFFFu;
    if (vp < 0x10000u || cp < 0x10000u || vp >= 0x1FF000u || cp >= 0x1FF000u) return 0;
    int n = 0;
    for (int k = 0, cnt = r[cp + 1]; k < cnt && n < max; k++) {
        const uint32_t c = cp + 8u * (uint32_t)k;
        const uint8_t *ix = r[c] == 0 ? tri : r[c] == 1 ? quad : NULL;
        if (!ix) continue;
        MqPoly *p = &out[n++];
        p->n = r[c] == 0 ? 3 : 4;
        for (int j = 0; j < p->n; j++) {
            const uint32_t w = rd32(r, vp + 4u * r[c + ix[j]]);
            p->x[j] = (float)((int16_t)(w & 0xFFFFu) + ox);
            p->y[j] = (float)((int16_t)(w >> 16) + oy) * 0.5f;
        }
    }
    return n;
}

static int mq_inside(const MqPoly *p, float x, float y) {          /* выпуклая, обход любой */
    int pos = 0, neg = 0;
    for (int j = 0; j < p->n; j++) {
        const int k = (j + 1) % p->n;
        const float c = (p->x[k] - p->x[j]) * (y - p->y[j]) - (p->y[k] - p->y[j]) * (x - p->x[j]);
        if (c > 0.0f) pos = 1; else if (c < 0.0f) neg = 1;
    }
    return !(pos && neg);
}

static int mq_clamp(const MqPoly *ps, int n, float *x, float *y) { /* 1 - точку пришлось сдвинуть на плашку */
    float bd = 1e30f, bx = *x, by = *y;
    int bi = -1;
    for (int i = 0; i < n; i++) if (mq_inside(&ps[i], *x, *y)) return 0;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < ps[i].n; j++) {
            const int k = (j + 1) % ps[i].n;
            const float ax = ps[i].x[j], ay = ps[i].y[j], dx = ps[i].x[k] - ax, dy = ps[i].y[k] - ay;
            const float L = dx * dx + dy * dy;
            float t = L > 0.0f ? ((*x - ax) * dx + (*y - ay) * dy) / L : 0.0f;
            t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
            const float qx = ax + t * dx, qy = ay + t * dy, d = (qx - *x) * (qx - *x) + (qy - *y) * (qy - *y);
            if (d < bd) { bd = d; bx = qx; by = qy; bi = i; }
        }
    if (bi < 0) return 0;
    float cx = 0.0f, cy = 0.0f;
    for (int j = 0; j < ps[bi].n; j++) { cx += ps[bi].x[j]; cy += ps[bi].y[j]; }
    cx /= (float)ps[bi].n; cy /= (float)ps[bi].n;
    const float dx = cx - bx, dy = cy - by, d = sqrtf(dx * dx + dy * dy);
    const float s = d > 4.0f ? 2.0f / d : 0.5f;                    /* на 2 точки внутрь; узкая плашка - к середине */
    *x = bx + dx * s; *y = by + dy * s;
    return 1;
}

/* func_8006D848 рисует эту запись? (её пропуски: вид 1 - только пока Регина в ней; вид 2 - цель задания или бит банка 12;
 * дальше - бит банка 12, карта этажа (банк 11, этаж + 0x24) или цель) */
static int mq_drawn(const uint8_t *r, uint32_t rec, uint32_t map, uint32_t ctx) {
    const uint8_t st = r[rec + 9], rm = r[rec + 10], kind = r[rec + 11];
    if (kind == 1) return r[MQ_GS + 0x9AA1u] == st && r[MQ_GS + 0x9AA0u] == rm;
    const int seen = mq_flag(r, 12, r[rec + 8]);
    if (kind == 2 && !seen && !((r[ctx + 0xFFu] & 4) && r[map + 4] == st && r[map + 5] == rm)) return 0;
    if (seen || mq_flag(r, 11, r[map] + 0x24)) return 1;
    return (r[map + 3] & 1) && r[map + 4] == st && r[map + 5] == rm;
}

/* треугольник GP0 0x20 в голову слота; пакет - из памяти пакетов игры (*(0x1F800004)), как у func_8006D848 */
static void mq_tri(uint32_t slot, uint32_t bgr, const float *xy) {
    const uint32_t p = psx_read_word(0x1F800004u);
    if (!p || (p & 0x1FFFFFFFu) >= 0x01000000u) return;
    psx_write_word(p + 4u, 0x20000000u | (bgr & 0xFFFFFFu));
    for (int j = 0; j < 3; j++) {
        const int x = (int)lrintf(xy[2 * j]), y = (int)lrintf(xy[2 * j + 1] * 2.0f);
        psx_write_word(p + 8u + 4u * (uint32_t)j, ((uint32_t)(y & 0xFFFF) << 16) | (uint32_t)(x & 0xFFFF));
    }
    psx_write_word(p, (psx_read_word(slot) & 0xFFFFFFu) | (4u << 24));
    psx_write_word(slot, p & 0xFFFFFFu);
    psx_write_word(0x1F800004u, p + 20u);
}

/* стрелка: вперёд (fx, fy) в квадратных точках; u - вперёд, v - влево; заливка сверху - её добавить первой */
static const float s_mq_wide[2][4][2] = {                                          /* первый вариант (03.11) */
    { { 3.8f, 0.0f }, { -2.6f, 2.8f }, { -1.1f, 0.0f }, { -2.6f, -2.8f } },         /* заливка: нос, левый хвост, вырез, правый */
    { { 5.5f, 0.0f }, { -3.9f, 3.9f }, { -2.1f, 0.0f }, { -3.9f, -3.9f } },         /* чёрная кайма */
};
static const float s_mq_narrow[2][4][2] = {                                        /* 05.11: уже и мельче */
    { { 3.6f, 0.0f }, { -2.8f, 1.5f }, { -1.3f, 0.0f }, { -2.8f, -1.5f } },
    { { 4.9f, 0.0f }, { -3.6f, 2.2f }, { -2.2f, 0.0f }, { -3.6f, -2.2f } },
};
static void mq_arrow(uint32_t slot, float cx, float cy, float fx, float fy, uint32_t fill, const float (*shape)[4][2]) {
    for (int s = 0; s < 2; s++) {
        float pt[4][2];
        for (int j = 0; j < 4; j++) {
            const float u = shape[s][j][0], v = shape[s][j][1];
            pt[j][0] = cx + u * fx + v * fy;
            pt[j][1] = cy + u * fy - v * fx;
        }
        const float t0[6] = { pt[0][0], pt[0][1], pt[1][0], pt[1][1], pt[2][0], pt[2][1] };
        const float t1[6] = { pt[0][0], pt[0][1], pt[2][0], pt[2][1], pt[3][0], pt[3][1] };
        const uint32_t col = s ? 0u : fill;
        mq_tri(slot, col, t0);
        mq_tri(slot, col, t1);
    }
}

/* ⭐ 04.11.2026 вечер (игрок, слот 3: «обозначение нас из чего-то, что уже есть в игре, ... более пиксельным и в стиле игры; сейчас
 * слишком высокополигонально и странновато»). Метка теперь - знак самой игры: треугольник 7x7 со страницы интерфейса 0x3D (4 бита,
 * CLUT 0x7D79), её стрелка смены этажа под картой (▼ u 240, v 168; рядом ▲ u 112). Пакет 0x2C, как у игры: точка текстуры = точка
 * экрана (7 точек на 14 строк), точки не поворачиваются - четыре направления: ▲ и ▼ как есть, влево и вправо - они же с осями
 * местами (столбцы экрана - v, строки - u; обратного хода текстуры нет). Направление - ближнее к взгляду Регины (точный взгляд -
 * у компаса игры). Мерцание - как у стрелок страниц инвентаря: 0x60..0xD0 по счётчику кадров GS+4 (в ускоренном инвентаре он
 * идёт в обычном темпе - inv_blink_x1 в main.cpp). Знак берём из VRAM, только если он там (сверка обоих 7x7 и CLUT); нет - метки
 * нет, строка в журнале. Пробы: probe_mapmark5.py (страницы VRAM и кадр карты), WORK_2026-11-03_QOL\tools.
 * DC_MAP_MARKER_PIXEL=0 - прежняя гладкая стрелка (mq_arrow). */
#define MQ_GLYPH_TPAGE 0x003Du
#define MQ_GLYPH_CLUT  0x7D79u                  /* x 912, y 501 */

static int mq_glyph_ok(void) {                  /* FNV-1a: ▲ (x 860-861) и ▼ (x 892-893) в строках 424-430, CLUT 16 цветов */
    uint32_t h = 0x811C9DC5u;
    for (int g = 0; g < 3; g++) {
        const int n = g < 2 ? 14 : 16;
        for (int i = 0; i < n; i++) {
            const uint16_t p = g < 2 ? gpu_vram_peek((g ? 892 : 860) + (i & 1), 424 + (i >> 1)) : gpu_vram_peek(912 + i, 501);
            h = (h ^ (p & 0xFFu)) * 0x01000193u;
            h = (h ^ (uint32_t)(p >> 8)) * 0x01000193u;
        }
    }
    return h == 0xF3F494A2u;
}

/* знак игры в голову слота: вершины TL, TR, BL, BR (как у её пакетов), uv - (u, v) вершин */
static void mq_quad(uint32_t slot, uint32_t bgr, int x0, int y0, int w, int h, const uint8_t (*uv)[2]) {
    const uint32_t p = psx_read_word(0x1F800004u);
    if (!p || (p & 0x1FFFFFFFu) >= 0x01000000u) return;
    const int xy[4][2] = { { x0, y0 }, { x0 + w, y0 }, { x0, y0 + h }, { x0 + w, y0 + h } };
    psx_write_word(p + 4u, 0x2C000000u | (bgr & 0xFFFFFFu));
    for (int j = 0; j < 4; j++) {
        const uint32_t hi = j == 0 ? MQ_GLYPH_CLUT << 16 : j == 1 ? MQ_GLYPH_TPAGE << 16 : 0u;
        psx_write_word(p + 8u + 8u * (uint32_t)j, ((uint32_t)(xy[j][1] & 0xFFFF) << 16) | (uint32_t)(xy[j][0] & 0xFFFF));
        psx_write_word(p + 12u + 8u * (uint32_t)j, hi | (uint32_t)uv[j][1] << 8 | uv[j][0]);
    }
    psx_write_word(p, (psx_read_word(slot) & 0xFFFFFFu) | (9u << 24));
    psx_write_word(slot, p & 0xFFFFFFu);
    psx_write_word(0x1F800004u, p + 40u);
}

/* метка-знак: (cx, cy) - в квадратных точках, (fx, fy) - вперёд на экране (y вниз); 1 - нарисована */
static int mq_glyph(const uint8_t *r, uint32_t slot, float cx, float cy, float fx, float fy) {
    static const uint8_t uv[4][4][2] = {
        { { 112, 168 }, { 119, 168 }, { 112, 175 }, { 119, 175 } },     /* ▲ вверх */
        { { 240, 168 }, { 247, 168 }, { 240, 175 }, { 247, 175 } },     /* ▼ вниз */
        { { 112, 168 }, { 112, 175 }, { 119, 168 }, { 119, 175 } },     /* ◀ - ▲ с осями местами */
        { { 240, 168 }, { 240, 175 }, { 247, 168 }, { 247, 175 } },     /* ▶ - ▼ с осями местами */
    };
    static int s_bad = -1;
    const int ok = mq_glyph_ok();
    if (ok != s_bad) {
        if (!ok) fprintf(stderr, "map: the game's arrow glyph is not in VRAM (page 0x3D) - no Regina marker\n");
        else if (s_bad >= 0) fprintf(stderr, "map: the game's arrow glyph is back in VRAM\n");
        s_bad = ok;
    }
    if (!ok) return 0;
    const int d = fabsf(fx) > fabsf(fy) ? (fx > 0.0f ? 3 : 2) : (fy < 0.0f ? 0 : 1);
    const uint32_t t = rd32(r, MQ_GS + 4u) & 31u, b = 0x60u + 7u * (t <= 16u ? t : 32u - t);
    mq_quad(slot, b << 16 | b << 8 | b, (int)lrintf(cx) - 3, (int)lrintf(cy * 2.0f) - 7, 7, 14, uv[d]);
    return 1;
}

/* ⭐ 05.11.2026 (игрок, карта: «сделай стрелку такой узкой, острой... более пикселизированный, чем первый твой вариант... лучше
 * желтый»; потом «разрешение где-то в 1,5-2 раза больше», «у тебя был первый вариант... просто сузь, сделай узкой... может,
 * помельче», «чтобы стрелка в определенных ракурсах не выглядела так рубленно, ты бери полутона... по краю», затем «еще в два
 * раза повысить разрешение этой иконки. Она выглядит мыльной на фоне карты»). Метка - стрелка
 * первого варианта, уже и мельче (s_mq_narrow: заливка 6.4 x 3 точки карты против 6.4 x 5.6), жёлтая с тем же лёгким
 * мерцанием и с тёмной каймой (DC_MAP_MARKER_EDGE, 0.6 точки; 0 - без каймы), разложенная на квадраты вчетверо мельче точки
 * карты (DC_MAP_MARKER_GRID, 4; 1 - точки карты, 2 - вдвое мельче, как первая проба 05.11). Полутона: 16 проб на квадрат - заливка, кайма (не дальше EDGE от
 * заливки) или фон; цвет квадрата - смесь жёлтого и каймы по их долям (ступенями по четверти), край к фону - половинной
 * прозрачностью (режим 0 видеочипа: доля 5/16..11/16), меньше - пусто. Квадрат - доля точки, в пакет GP0 (целые координаты)
 * такой не ляжет, поэтому квадраты идут прямо в поток растра (dcvk_push_tri, как полоса быстрых слотов), но на месте прежних
 * пакетов метки в списке: в слот слоя 1 кладётся узел (заголовок + слово GP0 00 с меткой MQ_NM_MAGIC - для видеочипа это
 * пропуск), dma.c на этом узле зовёт dc_map_marker_dma_at. Списков у инвентаря два (пока строится один, уходит другой) -
 * узлов помнится четыре, у каждого свои место и взгляд. Квадраты - отрезками строк одного цвета. Интерфейсом (g_dcvk_ui2d): в
 * 16:9 метка сжимается с плашками карты. Без растра (софт) - гладкая стрелка той же узкой формы в пакетах игры. Центр - на сетке
 * квадратов (метка не дрожит краем, пока Регина идёт). DC_MAP_MARKER_NARROW=0 - как 04.11 (знак игры; DC_MAP_MARKER_PIXEL=0 -
 * стрелка первого варианта); DC_MAP_MARKER_HALFTONE=0 - без полутонов (квадрат - заливка, если в нём половина проб). */
#define MQ_NM_MAGIC 0x00DC4D4Bu
#define MQ_NM_N 4
uint32_t g_dc_mapmk_pkt[MQ_NM_N] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };   /* dma.c: узлы метки (физ.) */
static struct { float cx, cy, fx, fy, r, g, b; uint64_t flip; } s_nm[MQ_NM_N];
static unsigned s_nm_i;
static int s_nm_grid = 4, s_nm_half = 1;
static float s_nm_edge = 0.6f;

/* узел метки в голову слота (свежие пакеты слота идут первыми - плашки игры, добавленные после, лягут под метку) */
static void mq_narrow_arm(uint32_t slot, float cx, float cy, float fx, float fy, float cr, float cg, float cb) {
    const uint32_t p = psx_read_word(0x1F800004u);
    if (!p || (p & 0x1FFFFFFFu) >= 0x01000000u) return;
    psx_write_word(p + 4u, MQ_NM_MAGIC);
    psx_write_word(p, (psx_read_word(slot) & 0xFFFFFFu) | (1u << 24));
    psx_write_word(slot, p & 0xFFFFFFu);
    psx_write_word(0x1F800004u, p + 8u);
    const unsigned i = s_nm_i++ % MQ_NM_N;
    s_nm[i].cx = cx; s_nm[i].cy = cy; s_nm[i].fx = fx; s_nm[i].fy = fy; s_nm[i].r = cr; s_nm[i].g = cg; s_nm[i].b = cb;
    s_nm[i].flip = gpu_flip_seq();
    g_dc_mapmk_pkt[i] = p & 0x00FFFFFCu;                            /* как адрес узла в обходе dma.c (арена - выше 2 МБ) */
    { static int dbg = -1; static long n = 0;
      if (dbg < 0) { const char *e = getenv("DC_MAP_MARKER_DBG"); dbg = (e && *e == '1') ? 1 : 0; }
      if (dbg && n++ < 12) fprintf(stderr, "mapmk: arm %u node %06X slot %08X head %08X flip %llu\n", i, p & 0x1FFFFFu, slot,
                                   psx_read_word(p) & 0xFFFFFFu, (unsigned long long)s_nm[i].flip); }
}

static int nm_in(float x, float y, const float (*P)[2]) {          /* стрелка - два треугольника: нос-хвост-вырез, нос-вырез-хвост */
    for (int t = 0; t < 2; t++) {
        const float *a = P[0], *b = P[t ? 2 : 1], *c = P[t ? 3 : 2];
        const float d1 = (x - b[0]) * (a[1] - b[1]) - (a[0] - b[0]) * (y - b[1]);
        const float d2 = (x - c[0]) * (b[1] - c[1]) - (b[0] - c[0]) * (y - c[1]);
        const float d3 = (x - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (y - a[1]);
        if (!((d1 < 0.f || d2 < 0.f || d3 < 0.f) && (d1 > 0.f || d2 > 0.f || d3 > 0.f))) return 1;
    }
    return 0;
}

static float nm_dist2(float x, float y, const float (*P)[2]) {      /* квадрат расстояния до контура стрелки */
    float best = 1e9f;
    for (int e = 0; e < 4; e++) {
        const float *a = P[e], *b = P[(e + 1) & 3];
        const float ex = b[0] - a[0], ey = b[1] - a[1], l2 = ex * ex + ey * ey;
        float t = l2 > 1e-8f ? ((x - a[0]) * ex + (y - a[1]) * ey) / l2 : 0.f;
        if (t < 0.f) t = 0.f; else if (t > 1.f) t = 1.f;
        const float dx = x - a[0] - t * ex, dy = y - a[1] - t * ey, d2 = dx * dx + dy * dy;
        if (d2 < best) best = d2;
    }
    return best;
}

static void nm_quad(float x0, float y0, float x1, float y1, float cr, float cg, float cb, int semi) {
    float q[4][13];
    const float xs[4] = { x0, x1, x0, x1 }, ys[4] = { y0, y0, y1, y1 };
    memset(q, 0, sizeof q);
    for (int i = 0; i < 4; i++) {
        q[i][0] = xs[i]; q[i][1] = ys[i]; q[i][4] = cr; q[i][5] = cg; q[i][6] = cb;
        q[i][11] = semi >= 0 ? 2.f : 0.f;                             /* ровный цвет; 2 - полупрозрачный */
        q[i][12] = 1.f;                                               /* без глубины */
    }
    float t[3 * 13];
    memcpy(t, q[0], sizeof q[0]); memcpy(t + 13, q[1], sizeof q[1]); memcpy(t + 26, q[2], sizeof q[2]);
    dcvk_push_tri(t, semi, 0);
    memcpy(t, q[1], sizeof q[1]); memcpy(t + 13, q[3], sizeof q[3]); memcpy(t + 26, q[2], sizeof q[2]);
    dcvk_push_tri(t, semi, 0);
}

/* dma.c: обход списка дошёл до узла метки */
void dc_map_marker_dma_at(uint32_t addr) {
    const uint32_t a = addr & 0x00FFFFFCu;
    int k = -1;
    for (int i = 0; i < MQ_NM_N; i++) if (g_dc_mapmk_pkt[i] == a) { k = i; g_dc_mapmk_pkt[i] = 0xFFFFFFFFu; }   /* один раз */
    if (k < 0) return;
    { static int dbg = -1; static long n = 0;
      if (dbg < 0) { const char *e = getenv("DC_MAP_MARKER_DBG"); dbg = (e && *e == '1') ? 1 : 0; }
      if (dbg && n++ < 12) fprintf(stderr, "mapmk: walk node %06X w0 %08X w1 %08X age %llu vk %d\n", a, psx_read_word(a),
                                   psx_read_word(a + 4u), (unsigned long long)(gpu_flip_seq() - s_nm[k].flip), dcvk_enabled()); }
    if (psx_read_word(a + 4u) != MQ_NM_MAGIC || (psx_read_word(a) >> 24) != 1u) return;
    if (gpu_flip_seq() - s_nm[k].flip > 3u || !dcvk_enabled()) return;
    enum { NM_R = 7, NM_MAX = 2 * NM_R * 4 };
    const int G = s_nm_grid, N = 2 * NM_R * G, h = N / 2;
    const float inv = 1.0f / (float)G;
    float fx = s_nm[k].fx, fy = s_nm[k].fy;
    const float fl = sqrtf(fx * fx + fy * fy);
    if (fl < 1e-4f) return;
    fx /= fl; fy /= fl;
    float P[4][2];
    for (int j = 0; j < 4; j++) {
        const float u = s_mq_narrow[0][j][0], v = s_mq_narrow[0][j][1];
        P[j][0] = u * fx + v * fy;
        P[j][1] = u * fy - v * fx;
    }
    /* клетка: 0 - пусто; иначе код цвета 1..5 (доля жёлтого 0, 1/4 .. 1) и режим: +8 - половинная прозрачность */
    static uint8_t m[NM_MAX][NM_MAX];
    const float e2 = s_nm_edge * s_nm_edge;
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
            int nf = 0, no = 0;
            for (int sj = 0; sj < 4; sj++)
                for (int si = 0; si < 4; si++) {
                    const float x = ((float)(i - h) + ((float)si + 0.5f) * 0.25f) * inv;
                    const float y = ((float)(j - h) + ((float)sj + 0.5f) * 0.25f) * inv;
                    if (nm_in(x, y, P)) nf++;
                    else if (e2 > 0.f && nm_dist2(x, y, P) <= e2) no++;
                }
            uint8_t c = 0;
            if (!s_nm_half) {
                if (2 * nf >= 16) c = 5;
                else if (2 * (nf + no) >= 16) c = 1;
            } else {
                const int cov = nf + no;
                if (cov >= 5) {
                    const int t4 = (nf * 4 + cov / 2) / cov;              /* доля жёлтого, четвертями */
                    c = (uint8_t)(1 + t4);
                    if (cov < 11) c |= 8;
                }
            }
            m[j][i] = c;
        }
    int ox = 0, oy = 0;
    gpu_get_draw_offset(&ox, &oy);
    const float cxs = floorf(s_nm[k].cx * (float)G + 0.5f) * inv, cys = floorf(s_nm[k].cy * (float)G + 0.5f) * inv;
    g_dcvk_ui2d = 1;
    dcvk_set_prim_clip(0, 0, 0, 0, 0);
    int nq = 0;
    const float K = 12.f;                                             /* кайма - почти чёрная */
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
            const uint8_t c = m[j][i];
            if (!c) continue;
            int i1 = i;
            while (i1 + 1 < N && m[j][i1 + 1] == c) i1++;
            const float t = (float)((c & 7) - 1) * 0.25f;
            const float cr = K + (s_nm[k].r - K) * t, cg = K + (s_nm[k].g - K) * t, cb = K + (s_nm[k].b - K) * t;
            const float y0 = (float)oy + 2.f * (cys + (float)(j - h) * inv), y1 = y0 + 2.f * inv;
            nm_quad((float)ox + cxs + (float)(i - h) * inv, y0, (float)ox + cxs + (float)(i1 + 1 - h) * inv, y1, cr, cg, cb,
                    (c & 8) ? 0 : -1);
            nq++;
            i = i1;
        }
    g_dcvk_ui2d = 0;
    { static int said = 0;
      if (!said++) fprintf(stderr, "map: narrow Regina marker drawn into the raster stream (%d strips, grid %d per map point, offset %d,%d)\n",
                           nq, G, ox, oy); }
}

/* ---- наведение ---------------------------------------------------------------------------------------------------- */
static int s_src = 0;                           /* курсор: 0 - нет, 1 - мышь, 2 - правый стик (свой указатель) */
static float s_cx = 160.0f, s_cy = 120.0f;      /* в родных 320x240 */
static int s_lmx = -1, s_lmy = -1, s_shown = 0; /* прошлая мышь и системный курсор */
static int s_live = 0;                          /* ставит хук комнат: карта на экране */
static float s_gone = 1.0f;                     /* секунд без карты */
static int s_mark_ok = 0;                       /* метка Регины на показанном этаже - отсюда начинает указатель стика */
static float s_mark_x, s_mark_y;

/* наведённая комната: найдена на входе func_8006D848, перекрашена и подписана после неё */
static int s_hv = 0, s_hv_np = 0, s_hv_nl = 0;
static unsigned s_hv_key = 0;
static uint8_t s_hv_pn[16];                     /* вершин у плашки: 3 или 4 */
static uint32_t s_hv_pw[16][4], s_hv_lw[16][4]; /* слова вершин плашек и контуров - как в пакетах (y << 16 | x, 480 строк) */
static uint16_t s_hv_txt[64];                   /* имя - коды букв игры */
static int s_hv_len = 0, s_hv_w = 0;            /* букв и ширина в точках */
static int s_game_names = 0;                    /* 12.12: экран этажа этой версии сам пишет имя комнаты (dc_map_name_hook) */

/* main.cpp, каждый кадр: in - мышь в кадре игры (mx, my - родные 320x240), shown - системный курсор виден, (sx, sy) - правый
 * стик за мёртвой зоной (-1..1), dt - секунды кадра */
void dc_map_input(int in, int shown, int mx, int my, float sx, float sy, float dt) {
    if (s_live) { s_live = 0; s_gone = 0.0f; }
    else if (s_gone < 1.0f) s_gone += dt;
    const int moved = in && (mx != s_lmx || my != s_lmy);
    if (in) { s_lmx = mx; s_lmy = my; }
    const int hid = s_shown && !shown;                              /* курсор спрятали - взялись за геймпад */
    s_shown = shown;
    if (s_gone > 0.3f || !g_dc_map_hover || s_mq_on != 1 || !s_mq_hover) { s_src = 0; return; }
    float m = sqrtf(sx * sx + sy * sy);
    if (m > 0.0f) {
        if (m > 1.0f) { sx /= m; sy /= m; m = 1.0f; }
        if (s_src != 2) {                                           /* указатель стика: с мыши, с метки или с середины */
            if (s_src == 1) {}
            else if (s_mark_ok) { s_cx = s_mark_x; s_cy = s_mark_y; }
            else { s_cx = 160.0f; s_cy = 120.0f; }
            s_src = 2;
        }
        const float k = 200.0f * sqrtf(m) * (dt > 0.1f ? 0.1f : dt); /* точек в секунду: 200 при полном отклонении */
        s_cx += sx * k; s_cy += sy * k;
        s_cx = s_cx < 1.0f ? 1.0f : s_cx > 319.0f ? 319.0f : s_cx;
        s_cy = s_cy < 1.0f ? 1.0f : s_cy > 239.0f ? 239.0f : s_cy;
    } else if (in && (moved || (shown && s_src == 0))) s_src = 1;
    if (s_src == 1) {
        if (!in || hid) s_src = 0;
        else { s_cx = (float)mx + 0.5f; s_cy = (float)my + 0.5f; }
    }
}

static uint32_t mh_vword(const uint8_t *r, uint32_t vp, int idx, int ox, int oy) {    /* вершина пакета: как lhu + addu + sh */
    const uint32_t w = rd32(r, vp + 4u * (uint32_t)idx);
    return ((((w >> 16) + (uint32_t)oy) & 0xFFFFu) << 16) | (((w & 0xFFFFu) + (uint32_t)ox) & 0xFFFFu);
}

/* комната под курсором среди нарисованных; при наложении - верхняя (меньший слой: Регина и цель 1, бит банка 12 - 2, прочие 3) */
static void mh_pick(const uint8_t *r, uint32_t recs, int cnt, int floor, uint32_t map, uint32_t ctx) {
    uint32_t best = 0;
    int best_l = 9;
    for (int i = 0; i < cnt; i++) {
        const uint32_t a = recs + 16u * (uint32_t)i;
        if (!mq_drawn(r, a, map, ctx)) continue;
        MqPoly ps[16];
        const int n = mq_polys(r, a, floor, ps, 16);
        int in = 0;
        for (int j = 0; j < n && !in; j++) in = mq_inside(&ps[j], s_cx, s_cy);
        if (!in) continue;
        const uint8_t st = r[a + 9], rm = r[a + 10];
        const int l = ((st == r[map + 1] && rm == r[map + 2]) || ((r[map + 3] & 1) && st == r[map + 4] && rm == r[map + 5])) ? 1
                    : mq_flag(r, 12, r[a + 8]) ? 2 : 3;
        if (l < best_l) { best = a; best_l = l; }
    }
    if (!best) return;
    const int ox = rd16(r, MQ_ORIGIN + 4u * (uint32_t)floor), oy = rd16(r, MQ_ORIGIN + 4u * (uint32_t)floor + 2u);
    const uint32_t vp = rd32(r, best) & 0x1FFFFFu, cp = rd32(r, best + 4u) & 0x1FFFFFu;
    s_hv_np = s_hv_nl = 0;
    for (int k = 0, cnt2 = r[cp + 1]; k < cnt2; k++) {              /* вершины - в порядке команды (4, 5, 6, 7), как у пакета */
        const uint32_t c = cp + 8u * (uint32_t)k;
        const int t = r[c], nv = t == 0 ? 3 : 4;
        if (t == 0 || t == 1) {
            if (s_hv_np >= 16) continue;
            s_hv_pn[s_hv_np] = (uint8_t)nv;
            for (int j = 0; j < nv; j++) s_hv_pw[s_hv_np][j] = mh_vword(r, vp, r[c + 4u + (uint32_t)j], ox, oy);
            s_hv_np++;
        } else if (t == 3 && s_hv_nl < 16) {
            for (int j = 0; j < 4; j++) s_hv_lw[s_hv_nl][j] = mh_vword(r, vp, r[c + 4u + (uint32_t)j], ox, oy);
            s_hv_nl++;
        }
    }
    const uint8_t st = r[best + 9], rm = r[best + 10];
    s_hv_key = (unsigned)st << 8 | rm;
    s_hv_len = s_hv_w = 0;
    const uint32_t rt = rd32(r, MQ_ROOMTAB + 24u * st + 0xCu) & 0x1FFFFFu;
    if (rt >= 0x10000u && rt + 24u * rm + 2u < 0x200000u) {
        const uint32_t s = MQ_MSGTXT + 2u * rd32(r, MQ_MSGOFS + 4u * (0x117u + r[rt + 24u * rm + 1u]));
        if (s >= 0x10000u && s + 128u < 0x200000u)
            for (int i = 0; i < 63; i++) {
                const unsigned ch = (unsigned)(r[s + 2u * (uint32_t)i] | r[s + 2u * (uint32_t)i + 1u] << 8);
                if (ch == 0xA000u || !(ch & 0x8000u)) break;
                s_hv_txt[s_hv_len++] = (uint16_t)ch;
                s_hv_w += r[MQ_GLYPHW + ((ch & 0x3FFu) >> 1)];
            }
    }
    s_hv = 1;
}

static int mh_same(uint32_t a, const uint32_t *w, int n) {
    for (int k = 0; k < n; k++) if (psx_read_word(a + 4u * (uint32_t)k) != w[k]) return 0;
    return 1;
}

static uint32_t mh_lift(uint32_t w, unsigned add) {                /* каждый канал цвета + add, код пакета тот же */
    uint32_t o = w & 0xFF000000u;
    for (int s = 0; s < 24; s += 8) {
        const unsigned c = ((w >> s) & 0xFFu) + add;
        o |= (uint32_t)(c > 0xFFu ? 0xFFu : c) << s;
    }
    return o;
}

/* строка буквами игры в голову слота - пакет 0x2C, как у func_80067D2C (пропорционально: x += ширина буквы, перенос строки -
 * бит 0x4000 - не нужен, имя в одну строку) */
static void mh_text(uint32_t slot, int x, int y, uint32_t bgr, const uint16_t *s, int n, const uint8_t *r) {
    for (int i = 0; i < n; i++) {
        const uint32_t p = psx_read_word(0x1F800004u);
        if (!p || (p & 0x1FFFFFFFu) >= 0x01000000u) return;
        const unsigned a1 = s[i] & 0x3FFu, g = a1 >> 1;
        const unsigned u = (g & 0xFu) << 4, v = ((a1 >> 5) << 4) & 0xFFu;
        const unsigned clut = (a1 & 1u) ? 0x7E31u : 0x7E30u, tp = (a1 & 0x200u) ? 0x3Cu : 0x2Cu;
        const uint32_t x0 = (uint32_t)x & 0xFFFFu, x1 = (uint32_t)(x + 15) & 0xFFFFu;
        const uint32_t y0 = ((uint32_t)y & 0xFFFFu) << 16, y1 = ((uint32_t)(y + 15) & 0xFFFFu) << 16;
        psx_write_word(p + 4u, 0x2C000000u | (bgr & 0xFFFFFFu));
        psx_write_word(p + 8u, y0 | x0);
        psx_write_word(p + 12u, clut << 16 | v << 8 | u);
        psx_write_word(p + 16u, y0 | x1);
        psx_write_word(p + 20u, tp << 16 | v << 8 | (u + 15u));
        psx_write_word(p + 24u, y1 | x0);
        psx_write_word(p + 28u, (v + 15u) << 8 | u);
        psx_write_word(p + 32u, y1 | x1);
        psx_write_word(p + 36u, (v + 15u) << 8 | (u + 15u));
        psx_write_word(p, (psx_read_word(slot) & 0xFFFFFFu) | (9u << 24));
        psx_write_word(slot, p & 0xFFFFFFu);
        psx_write_word(0x1F800004u, p + 0x28u);
        x += r[MQ_GLYPHW + g];
    }
}

static void mh_ascii(char *o, int n) {                             /* имя для журнала */
    int k = 0;
    for (int i = 0; i < s_hv_len && k < n - 1; i++) {
        const unsigned g = (s_hv_txt[i] & 0x3FFu) >> 1;
        o[k++] = g == 0 ? ' ' : g <= 26 ? (char)('A' + g - 1) : g <= 52 ? (char)('a' + g - 27) : g <= 62 ? (char)('0' + g - 53)
               : g == 0x4Du ? '.' : g == 0x4Fu ? '\'' : '?';
    }
    o[k] = 0;
}

/* ⭐ 06.11.2026 (игрок: «На карте, когда геймпадом играешь, значок мышки отображается вот так вот. Он должен отображаться как
 * стандартная компьютерная мышь... мы брали ее из ролика... Поставь обычный курсор мыши, который мы для игры сделали»).
 * Указатель правого стика - та же стрелка 8x8, что системный курсор игры (main.cpp, dc_game_cursor_apply: стрелка терминала
 * брифинга, AARRGGBB), тексель = точка кадра 320x240 (на карте - точка на 2 строки), остриё - левый верхний тексель в (cx, cy).
 * Отрезки строки одного цвета - прямоугольники GP0 0x60 в голову слота. DC_MAP_PAD_GAMEARROW=0 - прежняя белая стрелка. */
static const uint32_t s_mq_game_arrow[8][8] = {
    { 0xFF7C93A3, 0xFF2087C7, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000 },
    { 0xFF284C78, 0xFFB7BFC7, 0xFF748B9B, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000 },
    { 0x00000000, 0xFF587897, 0xFFB3BBC3, 0xFFD3D3D3, 0xFF607F9F, 0x00000000, 0x00000000, 0x00000000 },
    { 0x00000000, 0x00000000, 0xFFD3D3D3, 0xFFDBDBDB, 0xFFD3D3D3, 0xFFDBDBDB, 0xFF2083C3, 0x00000000 },
    { 0x00000000, 0x00000000, 0xFF5C7C9B, 0xFFD3D3D3, 0xFFDBDBDB, 0xFFD3D3D3, 0xFFDBDBDB, 0xFFABB3BB },
    { 0x00000000, 0x00000000, 0x00000000, 0xFFDBDBDB, 0xFFD3D3D3, 0x00000000, 0x00000000, 0x00000000 },
    { 0x00000000, 0x00000000, 0x00000000, 0xFF1C83C3, 0xFFDBDBDB, 0x00000000, 0x00000000, 0x00000000 },
    { 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xFFABB3BB, 0x00000000, 0x00000000, 0x00000000 },
};
static void mq_rect(uint32_t slot, uint32_t bgr, int x, int y, int w, int h) {
    const uint32_t p = psx_read_word(0x1F800004u);
    if (!p || (p & 0x1FFFFFFFu) >= 0x01000000u) return;
    psx_write_word(p + 4u, 0x60000000u | (bgr & 0xFFFFFFu));
    psx_write_word(p + 8u, ((uint32_t)(y & 0xFFFF) << 16) | (uint32_t)(x & 0xFFFF));
    psx_write_word(p + 12u, ((uint32_t)(h & 0xFFFF) << 16) | (uint32_t)(w & 0xFFFF));
    psx_write_word(p, (psx_read_word(slot) & 0xFFFFFFu) | (3u << 24));
    psx_write_word(slot, p & 0xFFFFFFu);
    psx_write_word(0x1F800004u, p + 16u);
}
static void mq_pad_arrow(uint32_t slot, float cx, float cy) {
    const int x0 = (int)floorf(cx), y0 = 2 * (int)floorf(cy);
    for (int j = 0; j < 8; j++)
        for (int i = 0; i < 8; i++) {
            const uint32_t c = s_mq_game_arrow[j][i];
            if (!(c >> 24)) continue;
            int i1 = i;
            while (i1 + 1 < 8 && s_mq_game_arrow[j][i1 + 1] == c) i1++;
            mq_rect(slot, (c & 0xFFu) << 16 | (c & 0xFF00u) | ((c >> 16) & 0xFFu), x0 + i, y0 + 2 * j, i1 + 1 - i, 2);
            i = i1;
        }
}

/* вход в func_80067534 из func_8006CF90 (ra 0x8006D0E0): комнаты этажа уже в списке инвентаря */
void dc_map_after_hook(CPUState *cpu) {
    uint8_t *r = memory_get_ram_ptr();
    (void)cpu;
    if (!r || s_mq_on != 1 || !g_dc_map_hover || !s_mq_hover || (!s_hv && s_src != 2)) return;
    const uint32_t ot = rd32(r, MQ_OTBUF);
    if ((ot & 0x1FFFFFu) < 0x10000u || (ot & 0x1FFFFFu) + 0x84u >= 0x200000u) return;
    if (s_hv) {                                                     /* плашки светлее на 0x30, контур почти белый */
        int np = 0, nl = 0;
        uint32_t a = (ot + 0x7Cu) & 0xFFFFFFu;                      /* слот слоя 3, за ним по цепочке слои 2, 1, 0 */
        for (int it = 0; it < 8192 && a != 0xFFFFFFu; it++) {
            const uint32_t tag = psx_read_word(a), len = tag >> 24;
            if (len >= 4u && len <= 6u) {
                const uint32_t w1 = psx_read_word(a + 4u), code = w1 >> 24;
                if (((code & 0xFCu) == 0x20u && len == 4u) || ((code & 0xFCu) == 0x28u && len == 5u)) {
                    for (int k = 0; k < s_hv_np; k++)
                        if (s_hv_pn[k] == len - 1u && mh_same(a + 8u, s_hv_pw[k], (int)len - 1)) {
                            psx_write_word(a + 4u, mh_lift(w1, 0x30u)); np++; break;
                        }
                } else if ((code & 0xF8u) == 0x48u && len == 6u) {
                    for (int k = 0; k < s_hv_nl; k++)
                        if (mh_same(a + 8u, s_hv_lw[k], 4)) { psx_write_word(a + 4u, (w1 & 0xFF000000u) | 0xD0D0D0u); nl++; break; }
                }
            }
            a = tag & 0xFFFFFFu;
        }
        static unsigned s_last = 0xFFFFFFFFu;
        if (s_hv_key != s_last) {
            char nm[72];
            s_last = s_hv_key;
            mh_ascii(nm, sizeof nm);
            fprintf(stderr, "map: hover room %04X \"%s\" width %d, plates %d/%d, outlines %d/%d recoloured\n",
                    s_hv_key, nm, s_hv_w, np, s_hv_np, nl, s_hv_nl);
        }
    }
    const uint32_t slot0 = ot + 0x70u;                              /* слой 0; первым добавленное рисуется последним */
    if (s_src == 2) {                                               /* указатель стика, над именем */
        static int s_garrow = -1;
        if (s_garrow < 0) {
            const char *e = getenv("DC_MAP_PAD_GAMEARROW");
            s_garrow = (e && *e == '0') ? 0 : 1;
            fprintf(stderr, "map: right stick pointer - %s\n", s_garrow ? "the game's own 8x8 mouse arrow (DC_MAP_PAD_GAMEARROW=0 - the white triangle)"
                                                                       : "the white triangle (DC_MAP_PAD_GAMEARROW=0)");
        }
        if (s_garrow) mq_pad_arrow(slot0, s_cx, s_cy);
        else {                                                      /* прежняя белая стрелка в чёрной кайме */
            const float x = s_cx, y = s_cy;
            const float fill[6] = { x, y, x, y + 7.0f, x + 5.0f, y + 5.0f };
            const float edge[6] = { x - 0.9f, y - 2.2f, x - 0.9f, y + 8.5f, x + 6.7f, y + 5.4f };
            mq_tri(slot0, 0xFFFFFFu, fill);
            mq_tri(slot0, 0x000000u, edge);
        }
    }
    if (s_hv && s_hv_len && !s_game_names && s_mq_glyph) mh_text(slot0, 160 - s_hv_w / 2, 446, 0x808080u, s_hv_txt, s_hv_len, r);
}

/* ⭐ 12.12.2026 (игрок, арабская версия: «не показываются имена на карте интерактивно»; «Во всех версиях, помимо английской,
 * должно все работать так же, как и в английской»). Японская игра (и переводы на ней - арабский, SRU) сама пишет на экране MAP
 * имя комнаты: её экран этажа (func_8006D690, у неё 668 байт против 440 у USA) зовёт func_8006E8A0(этап, комната) с байтами
 * +1/+2 записи этажа (текущая комната, серым; пара +4/+5 - под флагом, красным) и рисует строку своими буквами (арабский
 * перевод - своим кодом и шрифтом со страниц 896,256 и 960,256). Наведённое имя идёт в ЕЁ строку: правка генкода этих версий
 * (EXTRA_HOOK_OPS спеки jp, после загрузки a1 для вызова с +1/+2) отдаёт сюда ключ (этап << 8 | комната) и берёт назад ключ
 * наведённой комнаты. Не на входе функции имени: генкод копирует a0/a1 в свои переменные ДО хука входа, запись в cpu->gpr там
 * телу не видна (первый заход так и не менял строку). Нашей строки буквами игры (для этих версий - не тот шрифт) тогда нет.
 * Экран этажа USA и PAL имени не пишет - строка буквами игры, как было. DC_MAP_NAME_GAME=0 - как было (только наша строка). */
uint32_t dc_map_name_key(uint32_t key) {
    static int en = -1;
    if (en < 0) { const char *e = getenv("DC_MAP_NAME_GAME"); en = (e && *e == '0') ? 0 : 1; }
    if (!en || s_mq_on != 1) return key;
    if (!s_game_names) {
        s_game_names = 1;
        fprintf(stderr, "map: this game's MAP screen writes the room name itself - the hovered room goes into its line "
                        "(DC_MAP_NAME_GAME=0 - our line of the game's letters)\n");
    }
    /* экран этажа зовёт имя РАНЬШЕ функции комнат (там dc_map_rooms_hook ставит s_live и s_hv), а dc_map_input в начале кадра
     * снимает s_live: наведённая комната - с прошлого кадра, если карта была на экране в последние 0.1 с */
    if (!(s_live || s_gone < 0.1f) || !s_hv || !g_dc_map_hover || !s_mq_hover) return key;
    return s_hv_key & 0xFFFFu;
}

void dc_map_rooms_hook(CPUState *cpu) {
    uint8_t *r = memory_get_ram_ptr();
    s_hv = 0;
    if (!r || !cpu || !mq_ready(r)) return;
    const int mark = g_dc_map_marker && s_mq_mark, hover = g_dc_map_hover && s_mq_hover;
    if (!mark && !hover) return;
    s_live = 1;
    s_mark_ok = 0;
    const uint32_t ctx = cpu->gpr[4] & 0x1FFFFFu, map = cpu->gpr[5] & 0x1FFFFFu;
    if (map < 0x10000u || map + 8u >= 0x200000u || ctx < 0x10000u || ctx + 0x100u >= 0x200000u) return;
    const int floor = r[map];
    if (floor > 6) return;
    const uint8_t st = r[map + 1], rm = r[map + 2];
    const unsigned key = (unsigned)st << 8 | rm;
    const uint32_t recs = rd32(r, MQ_RECS + 4u * (uint32_t)floor) & 0x1FFFFFu;
    if (recs < 0x10000u || recs >= 0x1FF000u) return;
    const int cnt = r[MQ_COUNT + (uint32_t)floor];
    if (hover && s_src) mh_pick(r, recs, cnt, floor, map, ctx);
    /* запись комнаты Регины на показанном этаже - если игра её рисует */
    uint32_t rec = 0;
    for (int i = 0; i < cnt; i++) {
        const uint32_t a = recs + 16u * (uint32_t)i;
        if (r[a + 9] == st && r[a + 10] == rm && mq_drawn(r, a, map, ctx)) { rec = a; break; }
    }
    if (!rec) return;
    const int fl = (key == 0x0611u || key == 0x0614u) && mq_flag(r, 3, 0x3F);   /* компас этих комнат зависит от флага */
    const MapCal *c = NULL;
    for (unsigned i = 0; i < sizeof s_mapc / sizeof s_mapc[0]; i++)
        if (s_mapc[i].floor == floor && s_mapc[i].key == key && s_mapc[i].flag == fl) { c = &s_mapc[i]; break; }
    if (!c) return;
    const int wx = rd16(r, MQ_REGINA + 0x20u), wz = rd16(r, MQ_REGINA + 0x24u);
    const int turn = (r[MQ_REGINA + 0x2Au] | (r[MQ_REGINA + 0x2Bu] << 8)) & 0xFFF;
    float rt, up, fr, fu;
    mq_rot(c->q, (float)wx, (float)wz, &rt, &up);
    float mx = mq_axis(c, 0, rt), my = mq_axis(c, 1, up) * 0.5f;
    MqPoly ps[16];
    const int moved = mq_clamp(ps, mq_polys(r, rec, floor, ps, 16), &mx, &my);
    s_mark_ok = 1; s_mark_x = mx; s_mark_y = my;
    if (!mark) return;
    const float a = (float)turn * (6.2831853f / 4096.0f);
    mq_rot(c->q, sinf(a), cosf(a), &fr, &fu);                       /* вперёд Регины на плашке; на экране y вниз */
    {
        static unsigned s_last = 0xFFFFFFFFu;
        const unsigned k = (unsigned)floor << 28 ^ key << 12 ^ (unsigned)(wx & 0xFFF0) << 8 ^ (unsigned)(wz & 0xFFF0);
        if (k != s_last) {
            s_last = k;
            fprintf(stderr, "map: marker room %04X floor %d at (%d, %d) turn %d -> map (%.1f, %.1f)%s\n",
                    key, floor, wx, wz, turn, mx, my * 2.0f, moved ? " moved onto the plate" : "");
        }
    }
    const uint32_t ot = rd32(r, MQ_OTBUF);
    if ((ot & 0x1FFFFFu) < 0x10000u || (ot & 0x1FFFFFu) + 0x80u >= 0x200000u) return;
    static int s_narrow = -1;                                       /* 05.11: узкая стрелка (выше mq_narrow_arm) */
    if (s_narrow < 0) {
        const char *e = getenv("DC_MAP_MARKER_NARROW");
        s_narrow = !(e && *e == '0');
        e = getenv("DC_MAP_MARKER_GRID");
        if (e && atoi(e) >= 1 && atoi(e) <= 4) s_nm_grid = atoi(e);
        e = getenv("DC_MAP_MARKER_EDGE");
        if (e && atof(e) >= 0.0 && atof(e) <= 2.0) s_nm_edge = (float)atof(e);
        e = getenv("DC_MAP_MARKER_HALFTONE");
        s_nm_half = !(e && *e == '0');
        if (s_narrow) fprintf(stderr, "map: Regina marker - the narrow yellow arrow, %d squares per map point, edge %.2f, half-tones %s (DC_MAP_MARKER_NARROW=0 - 04.11)\n",
                              s_nm_grid, s_nm_edge, s_nm_half ? "on" : "off");
    }
    if (s_narrow) {
        static unsigned s_ntick = 0;                                /* лёгкое мерцание, как у первого варианта */
        const float k = (float)(s_ntick & 63u) / 32.0f, w = k < 1.0f ? k : 2.0f - k;
        s_ntick++;
        const float R = 255.f, G = 200.f + 44.f * w, B = 24.f + 72.f * w;
        if (dcvk_enabled()) mq_narrow_arm(ot + 0x70u + 4u, mx, my, fr, -fu, R, G, B);
        else mq_arrow(ot + 0x70u + 4u, mx, my, fr, -fu, (uint32_t)B << 16 | (uint32_t)G << 8 | (uint32_t)R, s_mq_narrow);
        return;
    }
    static int s_pixel = -1;                                        /* 04.11: знак игры (mq_glyph); DC_MAP_MARKER_PIXEL=0 - стрелка */
    if (s_pixel < 0) {
        const char *e = getenv("DC_MAP_MARKER_PIXEL");
        s_pixel = !(e && *e == '0');
        fprintf(stderr, "map: Regina marker - %s\n", s_pixel ? "the game's own 7x7 arrow (DC_MAP_MARKER_PIXEL=0 - the smooth arrow)"
                                                            : "the smooth arrow (DC_MAP_MARKER_PIXEL=0)");
    }
    if (s_pixel) { mq_glyph(r, ot + 0x70u + 4u, mx, my, fr, -fu); return; }
    static unsigned s_tick = 0;                                     /* лёгкое мерцание, как у цели задания */
    const float k = (float)(s_tick & 63u) / 32.0f, w = k < 1.0f ? k : 2.0f - k;
    s_tick++;
    const unsigned R = 0xFF, G = 0xC8 + (unsigned)(0x2C * w), B = 0x20 + (unsigned)(0x80 * w);
    mq_arrow(ot + 0x70u + 4u, mx, my, fr, -fu, B << 16 | G << 8 | R, s_mq_wide);
}
