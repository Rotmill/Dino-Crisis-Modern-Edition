/* dc_modes.c - GAME MODES, THE GAME SIDE (13.12.2026); what a mode is - the header dc_modes.h.
 * Here: the modes found (the "mode" block of mod.json in his modes folder and in the switched-on packages of mods), which disc
 * runs (sha256 of the game's PS-X EXE against the table of mod\versions), the active mode: its mode.cfg, its start.json, the
 * player's changes in it (saves\<id>\mode_user.cfg) and its layers for the view of mods (dc_mods.c). */
#include "dc_modes.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dc_platform.h"
#include "dc_mods.h"

extern int dc_file_finish(FILE *f);
extern int dc_replace_file(const char *tmp, const char *dst);

#ifdef _WIN32
#define MSEP "\\"
#else
#define MSEP "/"
#endif

#define MODES_MAX 32
#define KV_MAX    1024

static int env_on(const char *k, int def)
{
    const char *e = getenv(k);
    return e ? (*e != '0') : def;
}

int dc_modes_enabled(void)
{
    static int on = -1;
    if (on < 0) on = env_on("DC_MODES", 1);
    return on;
}

/* ======================================================================================================================
 * JSON (mod.json, start.json): a small reader - nodes in one array, strings in one pool (UTF-8, \u and pairs decoded)
 * ====================================================================================================================== */
enum { J_NULL, J_FALSE, J_TRUE, J_NUM, J_STR, J_ARR, J_OBJ };
typedef struct { int t, s, k, kid, last, next, cnt; double n; } JN;
typedef struct { JN *v; int nv, cv; char *sp; size_t ns, cs; const char *p, *e; int err; } JP;

static void j_free(JP *j) { free(j->v); free(j->sp); j->v = NULL; j->sp = NULL; j->nv = j->cv = 0; j->ns = j->cs = 0; }

static int jn_new(JP *j, int t)
{
    if (j->nv == j->cv) {
        const int nc = j->cv ? j->cv * 2 : 64;
        if (nc > 262144) { j->err = 1; return -1; }
        JN *nv = (JN *)realloc(j->v, (size_t)nc * sizeof *nv);
        if (!nv) { j->err = 1; return -1; }
        j->v = nv; j->cv = nc;
    }
    JN *n = &j->v[j->nv];
    memset(n, 0, sizeof *n);
    n->t = t; n->s = n->k = n->kid = n->last = n->next = -1;
    return j->nv++;
}

static void js_put(JP *j, int c)
{
    if (j->ns == j->cs) {
        const size_t nc = j->cs ? j->cs * 2 : 256;
        if (nc > ((size_t)1 << 24)) { j->err = 1; return; }
        char *np = (char *)realloc(j->sp, nc);
        if (!np) { j->err = 1; return; }
        j->sp = np; j->cs = nc;
    }
    j->sp[j->ns++] = (char)c;
}

static void js_utf8(JP *j, unsigned c)
{
    if (c < 0x80) js_put(j, (int)c);
    else if (c < 0x800) { js_put(j, 0xC0 | (int)(c >> 6)); js_put(j, 0x80 | (int)(c & 0x3F)); }
    else if (c < 0x10000) {
        js_put(j, 0xE0 | (int)(c >> 12)); js_put(j, 0x80 | (int)((c >> 6) & 0x3F)); js_put(j, 0x80 | (int)(c & 0x3F));
    } else {
        js_put(j, 0xF0 | (int)(c >> 18)); js_put(j, 0x80 | (int)((c >> 12) & 0x3F));
        js_put(j, 0x80 | (int)((c >> 6) & 0x3F)); js_put(j, 0x80 | (int)(c & 0x3F));
    }
}

static int hex4(const char *p, unsigned *out)
{
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        const char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}

static void j_ws(JP *j)
{
    while (j->p < j->e && (*j->p == ' ' || *j->p == '\t' || *j->p == '\r' || *j->p == '\n')) j->p++;
}

static int j_str(JP *j)                            /* at the opening quote; the string's offset in the pool or -1 */
{
    if (j->p >= j->e || *j->p != '"') { j->err = 1; return -1; }
    j->p++;
    const size_t at = j->ns;
    while (j->p < j->e && *j->p != '"') {
        unsigned c = (unsigned char)*j->p++;
        if (c < 0x20) { j->err = 1; return -1; }
        if (c != '\\') { js_put(j, (int)c); continue; }
        if (j->p >= j->e) { j->err = 1; return -1; }
        c = (unsigned char)*j->p++;
        switch (c) {
        case '"': case '\\': case '/': js_put(j, (int)c); break;
        case 'b': js_put(j, '\b'); break;
        case 'f': js_put(j, '\f'); break;
        case 'n': js_put(j, '\n'); break;
        case 'r': js_put(j, '\r'); break;
        case 't': js_put(j, '\t'); break;
        case 'u': {
            unsigned u, lo;
            if (j->e - j->p < 4 || !hex4(j->p, &u)) { j->err = 1; return -1; }
            j->p += 4;
            if (u >= 0xD800 && u < 0xDC00) {
                if (j->e - j->p >= 6 && j->p[0] == '\\' && j->p[1] == 'u' && hex4(j->p + 2, &lo) && lo >= 0xDC00 && lo < 0xE000) {
                    j->p += 6;
                    u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                } else u = 0xFFFD;
            } else if (u >= 0xDC00 && u < 0xE000) u = 0xFFFD;
            js_utf8(j, u);
            break;
        }
        default: j->err = 1; return -1;
        }
    }
    if (j->p >= j->e) { j->err = 1; return -1; }
    j->p++;
    js_put(j, 0);
    return j->err ? -1 : (int)at;
}

static int j_num(JP *j, double *out)               /* by hand: strtod follows the locale's decimal point */
{
    const char *p = j->p;
    int neg = 0;
    if (p < j->e && *p == '-') { neg = 1; p++; }
    if (p >= j->e || *p < '0' || *p > '9') return 0;
    double v = 0;
    while (p < j->e && *p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    if (p < j->e && *p == '.') {
        p++;
        if (p >= j->e || *p < '0' || *p > '9') return 0;
        double f = 0.1;
        while (p < j->e && *p >= '0' && *p <= '9') { v += (*p++ - '0') * f; f *= 0.1; }
    }
    if (p < j->e && (*p == 'e' || *p == 'E')) {
        p++;
        int es = 1, ex = 0;
        if (p < j->e && (*p == '+' || *p == '-')) { if (*p == '-') es = -1; p++; }
        if (p >= j->e || *p < '0' || *p > '9') return 0;
        while (p < j->e && *p >= '0' && *p <= '9') { if (ex < 400) ex = ex * 10 + (*p - '0'); p++; }
        while (ex-- > 0) v = es > 0 ? v * 10 : v / 10;
    }
    *out = neg ? -v : v;
    j->p = p;
    return 1;
}

static int j_val(JP *j, int depth)
{
    j_ws(j);
    if (j->err || j->p >= j->e || depth > 32) { j->err = 1; return -1; }
    const char c = *j->p;
    if (c == '{' || c == '[') {
        const int obj = c == '{';
        const char close = obj ? '}' : ']';
        const int me = jn_new(j, obj ? J_OBJ : J_ARR);
        if (me < 0) return -1;
        j->p++;
        j_ws(j);
        if (j->p < j->e && *j->p == close) { j->p++; return me; }
        for (;;) {
            int key = -1;
            if (obj) {
                j_ws(j);
                key = j_str(j);
                if (key < 0) return -1;
                j_ws(j);
                if (j->p >= j->e || *j->p != ':') { j->err = 1; return -1; }
                j->p++;
            }
            const int kid = j_val(j, depth + 1);
            if (kid < 0) return -1;
            j->v[kid].k = key;
            if (j->v[me].last < 0) j->v[me].kid = kid;
            else j->v[j->v[me].last].next = kid;
            j->v[me].last = kid;
            j->v[me].cnt++;
            j_ws(j);
            if (j->p >= j->e) { j->err = 1; return -1; }
            if (*j->p == ',') { j->p++; continue; }
            if (*j->p == close) { j->p++; return me; }
            j->err = 1;
            return -1;
        }
    }
    if (c == '"') {
        const int s = j_str(j);
        if (s < 0) return -1;
        const int me = jn_new(j, J_STR);
        if (me >= 0) j->v[me].s = s;
        return me;
    }
    if (j->e - j->p >= 4 && !memcmp(j->p, "true", 4)) { j->p += 4; return jn_new(j, J_TRUE); }
    if (j->e - j->p >= 5 && !memcmp(j->p, "false", 5)) { j->p += 5; return jn_new(j, J_FALSE); }
    if (j->e - j->p >= 4 && !memcmp(j->p, "null", 4)) { j->p += 4; return jn_new(j, J_NULL); }
    double d;
    if (j_num(j, &d)) {
        const int me = jn_new(j, J_NUM);
        if (me >= 0) j->v[me].n = d;
        return me;
    }
    j->err = 1;
    return -1;
}

static int j_parse(JP *j, const char *text, size_t n)   /* the root node or -1 (nothing to free then) */
{
    memset(j, 0, sizeof *j);
    j->p = text; j->e = text + n;
    if (n >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) j->p += 3;
    const int root = j_val(j, 0);
    if (root < 0 || j->err) { j_free(j); return -1; }
    return root;
}

static int jget(const JP *j, int obj, const char *key)  /* the last member of that name (as the studio's reader) or -1 */
{
    if (obj < 0 || j->v[obj].t != J_OBJ) return -1;
    int found = -1;
    for (int k = j->v[obj].kid; k >= 0; k = j->v[k].next)
        if (j->v[k].k >= 0 && !strcmp(j->sp + j->v[k].k, key)) found = k;
    return found;
}

static const char *jstr(const JP *j, int v) { return (v >= 0 && j->v[v].t == J_STR) ? j->sp + j->v[v].s : NULL; }

static int jint(const JP *j, int v, int *out)
{
    if (v < 0 || j->v[v].t != J_NUM) return 0;
    double d = j->v[v].n;
    if (d > 2e9) d = 2e9;
    if (d < -2e9) d = -2e9;
    *out = (int)(d < 0 ? d - 0.5 : d + 0.5);
    return 1;
}

static int jkid(const JP *j, int arr, int i)            /* the i-th element of an array or -1 */
{
    if (arr < 0 || j->v[arr].t != J_ARR) return -1;
    int k = j->v[arr].kid;
    while (k >= 0 && i-- > 0) k = j->v[k].next;
    return k;
}

/* ======================================================================================================================
 * WHICH DISC: sha256 of the game's PS-X EXE (the table of WORKS\WORK_2026-12-12_VERSIONS_ALL, mod\versions)
 * ====================================================================================================================== */
typedef struct { uint32_t h[8]; uint64_t len; uint8_t b[64]; size_t n; } Sha;
static const uint32_t kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };
#define ROR(x, r) (((x) >> (r)) | ((x) << (32 - (r))))

static void sha_block(Sha *s, const uint8_t *p)
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) | p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        const uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4], f = s->h[5], g = s->h[6], h = s->h[7];
    for (int i = 0; i < 64; i++) {
        const uint32_t t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + kK[i] + w[i];
        const uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void sha_init(Sha *s)
{
    static const uint32_t h0[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(s->h, h0, sizeof h0);
    s->len = 0; s->n = 0;
}

static void sha_add(Sha *s, const uint8_t *p, size_t n)
{
    s->len += n;
    while (n) {
        size_t k = 64 - s->n;
        if (k > n) k = n;
        memcpy(s->b + s->n, p, k);
        s->n += k; p += k; n -= k;
        if (s->n == 64) { sha_block(s, s->b); s->n = 0; }
    }
}

static void sha_hex(Sha *s, char out[65])
{
    const uint64_t bits = s->len * 8;
    uint8_t pad = 0x80;
    sha_add(s, &pad, 1);
    pad = 0;
    while (s->n != 56) sha_add(s, &pad, 1);
    uint8_t L[8];
    for (int i = 0; i < 8; i++) L[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha_add(s, L, 8);
    for (int i = 0; i < 8; i++) snprintf(out + 8 * i, 9, "%08x", s->h[i]);
    out[64] = 0;
}

static const struct { const char *id, *sha; } kDisc[] = {
    { "usa11",         "a0c35982487f4b433aa2432248a98ebc99d4985c8764aa4d713efe652c9fd21d" },
    { "usa10",         "19365634499a73b39099acfd68b1e52666ce32b679540bcbfb9c2bea0c10dac7" },
    { "ar",            "ba6cfce0f67a4e1569aa71f0ba1a06d6be79f6cae04318bdf6d659a6775fa10e" },
    { "de_pal",        "b7eacaab1f2f8f0a77ff909c6d17a2b1985ee97642455745d824cc6a8455dfa9" },
    { "es_pal",        "e9fc4f360c3c178eb76f14a8d196ef6df8050c57a69fb17bd2a0657c44c090f0" },
    { "es_pal2",       "38afa410a16e38f1157ebfbf2649d20b0e923719d08048aaae89a0e97c5ebb5c" },
    { "es_pal3",       "dc678655609157f2a5a2b2c1d9a6aff9ebc679c7ee798ad28b818fbe95b47345" },
    { "eu_pal",        "0a8d4ac26a49188debd0eeb8263689d98eea5cf46302080bf9668721c14cfdf1" },
    { "fr_pal",        "7bc256619442cfc7d3f7ac7e82d0f4de4fed2201430d1178237dbd9877f3a14c" },
    { "it_pal",        "133a86e01c4850747d8d204a7cacaab83b7707c3cdaeb50baec9e6e3d7422cd9" },
    { "jp",            "8c7fede91e293d85735ae165a6b8ad6912ff0fb50f7f51d9ff2958a062501e09" },
    { "jp_sru",        "8c7fede91e293d85735ae165a6b8ad6912ff0fb50f7f51d9ff2958a062501e09" },
    { "pl",            "b8beb42fdf78b4035d2662d5c68f54f4f1cd3c12e7a2689db10dd3f451687783" },
    { "pt_br",         "11abe8e0cee59c9ee5558cb85d91cac0ddb452c817a868aba1f77a3a8d6bbccb" },
    { "ru_akella",     "81fc5aac4405c45dffe3f0183b954e6f1284ce11bb67993f44a01255b64898f1" },
    { "ru_enterity",   "471ac4c09e20903f55e0325377fd33990adc1f100ce3dd14e179194d2563cc38" },
    { "ru_goldenleon", "f56e68fd1269f8fa7ec67877947b859d2ead6db6c62cd500fde3587e9b504ee3" },
    { "ru_paradox",    "38a37eeac075183618a13b4f511d060e19cf581371fcb5c61800f6e1431e3533" },
    { "ru_rgr",        "f81df35bf245456fe3a64a18ebd63b7d35ec27e5f0979fa943b1ab5b49d101e5" },
    { "ru_vector",     "b62e61f0b336760606992768b7e0dfe64356db74d9827e64266a6e74cd4d9ace" },
    { "ru_vit",        "a5ba1efbb58e79f3cf2f2dcaeed014a9179bd64ca1b15772e1e952f36e457f58" },
    { "ru_vit2",       "a3fc5d878fd74b4e172bc6a47f4617b833c3019eed1ec7b8ac06bbcc4fc4412b" },
    { "ru_vit3",       "6d381239e017b291e7c2a32d6f199657ea7086f9a23d5ad49e57b7d266bd94ee" },
    /* 14.12.2026 (stage 4): a disc whose exe is packed keeps the unpacked program in data\SLUS_009.22 (setup: exe_unpack,
       exe_unpacked_sha256 of mod\versions\<id>\version.txt) - the game reads that one */
    { "ar",            "43f53cd11287046534d3877f6cc5fe81db6bf13f13a036907e3ee4c22e15e4dc" },
    { "pl",            "c87a7e73ce56d791645d6357663df2410bd6e9d39465d180a12490fba2bb5c03" },
    { "pt_br",         "a8d9c361417b2e67466aa1a1216c90370c722166084f97233077b5a16bf3ef47" },
};
#define NDISC ((int)(sizeof kDisc / sizeof kDisc[0]))
static char s_exe_sha[65];                         /* "" - not read */
static const char *s_disc = "unknown";

void dc_modes_set_exe(const char *path)
{
    s_exe_sha[0] = 0;
    s_disc = "unknown";
    if (!path || !*path) return;
    FILE *fp = dc_fopen(path, "rb");
    if (!fp) { fprintf(stderr, "modes: the game's program could not be read - the disc is unknown\n"); return; }
    Sha s;
    sha_init(&s);
    uint8_t buf[16384];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, fp)) > 0) sha_add(&s, buf, n);
    fclose(fp);
    sha_hex(&s, s_exe_sha);
    for (int i = 0; i < NDISC; i++)
        if (!strcmp(kDisc[i].sha, s_exe_sha)) { s_disc = kDisc[i].id; break; }
    if (!strcmp(s_disc, "unknown"))                 /* 14.12: which program it was - for the table above */
        fprintf(stderr, "modes: disc unknown (its program %.16s...) - the modes with a disc list are left out\n", s_exe_sha);
    else
        fprintf(stderr, "modes: disc %s\n", s_disc);
}

const char *dc_modes_disc(void) { return s_disc; }

static int disc_is(const char *id)                 /* this disc id is the running one */
{
    if (!s_exe_sha[0]) return 0;
    for (int i = 0; i < NDISC; i++)                /* an id can have two programs (the disc's and the unpacked one) */
        if (!strcmp(kDisc[i].id, id) && !strcmp(kDisc[i].sha, s_exe_sha)) return 1;
    return 0;
}

/* ======================================================================================================================
 * FILES
 * ====================================================================================================================== */
static char *read_u8(const char *path, size_t *n)  /* a whole file by a UTF-8 path */
{
    WCHAR w[1100];
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1100) <= 0) return NULL;
    FILE *fp = _wfopen(w, L"rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    const long L = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    char *b = (L >= 0 && L < (16L << 20)) ? (char *)malloc((size_t)L + 1) : NULL;
    if (b && fread(b, 1, (size_t)L, fp) != (size_t)L) { free(b); b = NULL; }
    fclose(fp);
    if (b) { b[L] = 0; if (n) *n = (size_t)L; }
    return b;
}

static void his_root(char *out, size_t cap)        /* DC_MODES_DIR (the dev bat: DevMod\modes), else modes (the release: data\) */
{
    const char *e = getenv("DC_MODES_DIR");
    char a[1024];
    snprintf(a, sizeof a, "%s", (e && *e) ? e : "modes");
    size_t L = strlen(a);
    while (L > 1 && (a[L - 1] == '\\' || a[L - 1] == '/')) a[--L] = 0;
    WCHAR w[1024];
    if (MultiByteToWideChar(CP_ACP, 0, a, -1, w, 1024) <= 0 || WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL) <= 0)
        snprintf(out, cap, "modes");
}

/* key=value text (dc_cheats.cfg format): "version" and comments skipped */
typedef struct { char k[64], v[64]; } KV;
typedef struct { KV *e; int n, cap, dirty; } KVMap;

static void kv_clear(KVMap *m) { free(m->e); m->e = NULL; m->n = m->cap = 0; m->dirty = 0; }

static int kv_find(const KVMap *m, const char *k)
{
    for (int i = 0; i < m->n; i++) if (!strcmp(m->e[i].k, k)) return i;
    return -1;
}

static void kv_put(KVMap *m, const char *k, const char *v)
{
    if (strlen(k) >= sizeof m->e[0].k || strlen(v) >= sizeof m->e[0].v || !*k) return;
    int i = kv_find(m, k);
    if (i >= 0) {
        if (strcmp(m->e[i].v, v)) { snprintf(m->e[i].v, sizeof m->e[i].v, "%s", v); m->dirty = 1; }
        return;
    }
    if (m->n >= KV_MAX) return;
    if (m->n == m->cap) {
        const int nc = m->cap ? m->cap * 2 : 64;
        KV *ne = (KV *)realloc(m->e, (size_t)nc * sizeof *ne);
        if (!ne) return;
        m->e = ne; m->cap = nc;
    }
    snprintf(m->e[m->n].k, sizeof m->e[m->n].k, "%s", k);
    snprintf(m->e[m->n].v, sizeof m->e[m->n].v, "%s", v);
    m->n++;
    m->dirty = 1;
}

static void kv_del(KVMap *m, const char *k)
{
    const int i = kv_find(m, k);
    if (i < 0) return;
    memmove(&m->e[i], &m->e[i + 1], (size_t)(m->n - i - 1) * sizeof m->e[0]);
    m->n--;
    m->dirty = 1;
}

static void kv_parse(KVMap *m, char *t)
{
    for (char *s = t; *s; ) {
        char *e = s;
        while (*e && *e != '\n') e++;
        const char save = *e;
        *e = 0;
        char *b = s;
        while (*b == ' ' || *b == '\t' || (unsigned char)*b == 0xEF || (unsigned char)*b == 0xBB || (unsigned char)*b == 0xBF) b++;
        char *q = strchr(b, '=');
        if (q && *b != '#' && *b != ';') {
            char *ke = q;
            while (ke > b && (ke[-1] == ' ' || ke[-1] == '\t')) ke--;
            *ke = 0;
            char *v = q + 1;
            while (*v == ' ' || *v == '\t') v++;
            size_t L = strlen(v);
            while (L && (v[L - 1] == '\r' || v[L - 1] == ' ' || v[L - 1] == '\t')) v[--L] = 0;
            if (*b && strcmp(b, "version") != 0) kv_put(m, b, v);
        }
        *e = save;
        s = *e ? e + 1 : e;
    }
    m->dirty = 0;
}

/* ======================================================================================================================
 * THE MODES FOUND
 * ====================================================================================================================== */
typedef struct {
    char id[25], title[17], about[168];
    char ver[24];                                  /* 14.12: mod.json "version" (top level; a number as text), "" - none */
    char folder[200];                              /* its folder name (UTF-8) */
    char dir[600];                                 /* its folder (UTF-8) */
    char pack[96];                                 /* a user mode: its package folder in mods; "" - his mode */
    int  his, order, base_easy, player_cheats;
    char start[64], settings[64];                  /* "" - the default name, if that file is there */
    int  nuses;
    char uses[DC_MODES_USES][96];                  /* "name" of the packages' mod.json */
} Mode;

static Mode  s_m[MODES_MAX];
static int   s_nm;
static char  s_log[8192], s_log_was[8192];         /* the scan's report: written when it differs from the last */
static size_t s_logn;

static void slog(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (s_logn < sizeof s_log - 1) {
        const int w = vsnprintf(s_log + s_logn, sizeof s_log - s_logn, fmt, ap);
        if (w > 0) s_logn += (size_t)w;
        if (s_logn > sizeof s_log - 1) s_logn = sizeof s_log - 1;
    }
    va_end(ap);
}

static int id_ok(const char *s)
{
    const size_t L = strlen(s);
    if (L < 1 || L > 24) return 0;
    for (size_t i = 0; i < L; i++)
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_')) return 0;
    return 1;
}

static int title_char_ok(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '!' ||
           c == '?' || c == '.';
}

static int fname_ok(const char *s)                 /* a plain file name inside the mode's folder */
{
    const size_t L = strlen(s);
    if (L < 1 || L > 63 || strstr(s, "..")) return 0;
    for (size_t i = 0; i < L; i++)
        if (s[i] == '/' || s[i] == '\\' || s[i] == ':' || (unsigned char)s[i] < 0x20) return 0;
    return 1;
}

static int icmp_ascii(const char *a, const char *b)
{
    for (;; a++, b++) {
        int x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y || !x) return x - y;
    }
}

/* a mode block of one mod.json; 1 - taken into s_m */
static int cand(const char *folder, const char *dir, const char *pack, const char *json, size_t n, int his)
{
    const char *lbl = his ? "modes" : "mods";
    JP j;
    const int r = j_parse(&j, json, n);
    if (r < 0) { slog("modes: skipped %s\\%s: mod.json is not JSON\n", lbl, folder); return 0; }
    const int mb = jget(&j, r, "mode");
    int ok = 0;
    Mode m;
    memset(&m, 0, sizeof m);
    if (mb < 0 || j.v[mb].t != J_OBJ) { if (his) slog("modes: skipped %s\\%s: no mode block\n", lbl, folder); goto out; }
    {
        const char *id = jstr(&j, jget(&j, mb, "id"));
        if (!id || !id_ok(id)) { slog("modes: skipped %s\\%s: %s\n", lbl, folder, id ? "bad id" : "no id"); goto out; }
        snprintf(m.id, sizeof m.id, "%s", id);
        /* 14.12 (stage 4): the disc first - a mode of another disc says only that (its other lines would be noise; a mode
           made for each disc under one id is skipped as of another disc, not as a duplicate) */
        const int dl = jget(&j, mb, "disc");
        if (dl >= 0 && j.v[dl].t == J_ARR && j.v[dl].cnt > 0) {
            int match = 0;
            const char *first = NULL;
            for (int k = jkid(&j, dl, 0); k >= 0; k = j.v[k].next) {
                const char *d = jstr(&j, k);
                if (!d) continue;
                if (!first) first = d;
                if (disc_is(d)) match = 1;
            }
            if (!match) { slog("modes: skipped %s\\%s: disc %s, the mode is for %s\n", lbl, folder, s_disc, first ? first : "?"); goto out; }
        }
        for (int i = 0; i < s_nm; i++)
            if (!strcmp(s_m[i].id, id)) { slog("modes: skipped %s\\%s: duplicate id %s\n", lbl, folder, id); goto out; }
        const char *t = jstr(&j, jget(&j, mb, "title"));
        if (!t || !*t) { slog("modes: skipped %s\\%s: no title\n", lbl, folder); goto out; }
        for (const char *p = t; *p; p++)
            if (!title_char_ok(*p)) { slog("modes: skipped %s\\%s: bad title (letters, digits, space and - ! ? . only)\n", lbl, folder); goto out; }
        if (strlen(t) > 16) slog("modes: %s: the title is cut to 16 characters\n", id);
        snprintf(m.title, sizeof m.title, "%.16s", t);
        const char *b = jstr(&j, jget(&j, mb, "base"));
        if (!b || (strcmp(b, "easy") && strcmp(b, "normal"))) { slog("modes: skipped %s\\%s: bad base\n", lbl, folder); goto out; }
        m.base_easy = !strcmp(b, "easy");
        const char *ab = jstr(&j, jget(&j, mb, "about"));
        if (ab) {
            int cps = 0;
            size_t k = 0;
            while (ab[k] && k < sizeof m.about - 5) {
                if (((unsigned char)ab[k] & 0xC0) != 0x80) { if (cps == 40) break; cps++; }
                k++;
            }
            while (ab[k] && ((unsigned char)ab[k] & 0xC0) == 0x80 && k < sizeof m.about - 1) k++;
            memcpy(m.about, ab, k);
            m.about[k] = 0;
            if (ab[k]) slog("modes: %s: about is cut to 40 characters\n", id);
        }
        if (!jint(&j, jget(&j, mb, "order"), &m.order)) m.order = 0;
        {   /* 14.12 (stage 3): the version of the mode - mod.json "version" at the top level, for its saves (mode.txt, the
             * quicksave's 'DCMO'): a string as it is (printable ASCII, up to 23), a number as text */
            const int vv = jget(&j, r, "version");
            const char *vs = jstr(&j, vv);
            char vb[32] = "";
            if (vs) snprintf(vb, sizeof vb, "%s", vs);
            else if (vv >= 0 && j.v[vv].t == J_NUM) {
                const double d = j.v[vv].n;
                if (d == (double)(long)d && d > -1e9 && d < 1e9) snprintf(vb, sizeof vb, "%ld", (long)d);
                else snprintf(vb, sizeof vb, "%g", d);
            }
            size_t o = 0;
            for (const char *q = vb; *q && o < sizeof m.ver - 1; q++)
                if (*q >= 0x20 && *q < 0x7F) m.ver[o++] = *q;
            m.ver[o] = 0;
        }
        const int pc = jget(&j, mb, "player_cheats");
        m.player_cheats = !(pc >= 0 && j.v[pc].t == J_FALSE);
        const int us = jget(&j, mb, "uses");
        for (int k = jkid(&j, us, 0); k >= 0; k = j.v[k].next) {
            const char *u = jstr(&j, k);
            if (!u || !*u || strlen(u) >= sizeof m.uses[0]) continue;
            if (m.nuses == DC_MODES_USES) { slog("modes: %s: uses past %d packages left out\n", id, DC_MODES_USES); break; }
            snprintf(m.uses[m.nuses++], sizeof m.uses[0], "%s", u);
        }
        const char *st = jstr(&j, jget(&j, mb, "start"));
        if (st && *st) {
            if (!fname_ok(st)) { slog("modes: skipped %s\\%s: bad start file name\n", lbl, folder); goto out; }
            snprintf(m.start, sizeof m.start, "%s", st);
        }
        const char *se = jstr(&j, jget(&j, mb, "settings"));
        if (se && *se) {
            if (!fname_ok(se)) { slog("modes: skipped %s\\%s: bad settings file name\n", lbl, folder); goto out; }
            snprintf(m.settings, sizeof m.settings, "%s", se);
        }
        if (s_nm >= MODES_MAX) { slog("modes: skipped %s\\%s: more than %d modes\n", lbl, folder, MODES_MAX); goto out; }
        snprintf(m.folder, sizeof m.folder, "%s", folder);
        snprintf(m.dir, sizeof m.dir, "%s", dir);
        snprintf(m.pack, sizeof m.pack, "%s", pack ? pack : "");
        m.his = his;
        s_m[s_nm++] = m;
        ok = 1;
    }
out:
    j_free(&j);
    return ok;
}

static void pack_cb(const char *folder, const char *path, const char *json, size_t n, int on, void *ud)
{
    (void)ud;
    if (!on || !dc_modes_json_is_mode(json, n)) return;   /* a switched-off package is not offered */
    cand(folder, path, folder, json, n, 0);
}

static int mode_cmp(const void *pa, const void *pb)
{
    const Mode *a = (const Mode *)pa, *b = (const Mode *)pb;
    if (a->his != b->his) return b->his - a->his;
    if (a->order != b->order) return a->order < b->order ? -1 : 1;
    const int t = icmp_ascii(a->title, b->title);
    return t ? t : strcmp(a->id, b->id);
}

static int name_cmp(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

int dc_modes_scan(void)
{
    s_nm = 0;
    s_logn = 0;
    s_log[0] = 0;
    if (!dc_modes_enabled()) return 0;
    /* his modes: every folder of the modes root, by name */
    char root[1024];
    his_root(root, sizeof root);
    {
        WCHAR wr[1024], pat[1100];
        if (MultiByteToWideChar(CP_UTF8, 0, root, -1, wr, 1024) > 0) {
            _snwprintf(pat, 1100, L"%ls\\*", wr); pat[1099] = 0;
            static char names[64][200];
            int nn = 0;
            WIN32_FIND_DATAW fd;
            HANDLE h = FindFirstFileW(pat, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
                    if (nn < 64 && WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, names[nn], 200, NULL, NULL) > 0) nn++;
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
            qsort(names, (size_t)nn, sizeof names[0], name_cmp);
            for (int i = 0; i < nn; i++) {
                char dir[1300], mj[1400];
                snprintf(dir, sizeof dir, "%s" MSEP "%s", root, names[i]);
                snprintf(mj, sizeof mj, "%s" MSEP "mod.json", dir);
                size_t n = 0;
                char *t = read_u8(mj, &n);
                if (!t) { slog("modes: skipped modes\\%s: no mod.json\n", names[i]); continue; }
                if (strlen(dir) < sizeof s_m[0].dir) cand(names[i], dir, NULL, t, n, 1);
                free(t);
            }
        }
    }
    /* user modes: the switched-on packages of mods with the mode block, in their load order */
    dc_mods_each_pack(pack_cb, NULL);
    qsort(s_m, (size_t)s_nm, sizeof s_m[0], mode_cmp);
    {
        char a[1024] = "", b[1024] = "";
        for (int i = 0; i < s_nm; i++) {
            char *d = s_m[i].his ? a : b;
            const size_t L = strlen(d);
            snprintf(d + L, 1024 - L, "%s%s", L ? ", " : "", s_m[i].id);
        }
        slog("modes: %d found (modes: %s; mods: %s)\n", s_nm, a[0] ? a : "-", b[0] ? b : "-");
    }
    if (strcmp(s_log, s_log_was) != 0) {
        fputs(s_log, stderr);
        memcpy(s_log_was, s_log, sizeof s_log);
    }
    return s_nm;
}

int dc_modes_count(void) { return s_nm; }
const char *dc_modes_id(int i) { return (i >= 0 && i < s_nm) ? s_m[i].id : ""; }
const char *dc_modes_title(int i) { return (i >= 0 && i < s_nm) ? s_m[i].title : ""; }
const char *dc_modes_about(int i) { return (i >= 0 && i < s_nm) ? s_m[i].about : ""; }
const char *dc_modes_version(int i) { return (i >= 0 && i < s_nm) ? s_m[i].ver : ""; }

int dc_modes_find(const char *id)
{
    if (!id) return -1;
    for (int i = 0; i < s_nm; i++) if (!strcmp(s_m[i].id, id)) return i;
    return -1;
}

int dc_modes_json_is_mode(const char *text, size_t n)
{
    if (!text || !n) return 0;
    {   /* most packages have no word "mode" in quotes at all */
        int any = 0;
        for (size_t i = 0; i + 6 <= n; i++)
            if (text[i] == '"' && !memcmp(text + i, "\"mode\"", 6)) { any = 1; break; }
        if (!any) return 0;
    }
    JP j;
    const int r = j_parse(&j, text, n);
    if (r < 0) return 0;
    const int mb = jget(&j, r, "mode");
    const int is = mb >= 0 && j.v[mb].t == J_OBJ;
    j_free(&j);
    return is;
}

/* ======================================================================================================================
 * THE ACTIVE MODE
 * ====================================================================================================================== */
static Mode         s_cur;
static int          s_on;
static KVMap        s_cfg, s_user;
static DcModeStart  s_start;
static int          s_has_start;
static DcModeLayers s_lay;
static volatile LONG s_lay_lock;
static char         s_set_name[64], s_start_name[64];

static void lay_lock(void) { while (InterlockedCompareExchange(&s_lay_lock, 1, 0) != 0) { } }
static void lay_unlock(void) { InterlockedExchange(&s_lay_lock, 0); }

int  dc_modes_active(void) { return s_on; }
const char *dc_modes_active_id(void) { return s_on ? s_cur.id : ""; }
int  dc_modes_base_easy(void) { return s_on && s_cur.base_easy; }
int  dc_modes_player_cheats(void) { return !s_on || s_cur.player_cheats; }
int  dc_modes_his(void) { return s_on && s_cur.his; }
const char *dc_modes_active_title(void) { return s_on ? s_cur.title : ""; }
const char *dc_modes_active_version(void) { return s_on ? s_cur.ver : ""; }

static int room_ok(const char *r, DcModeStart *s)
{
    if (strlen(r) != 5 || (r[0] != 'S' && r[0] != 's') || (r[1] != 'T' && r[1] != 't')) return 0;
    int v[3];
    for (int i = 0; i < 3; i++) {
        const char c = r[2 + i];
        if (c >= '0' && c <= '9') v[i] = c - '0';
        else if (c >= 'a' && c <= 'f') v[i] = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v[i] = c - 'A' + 10;
        else return 0;
    }
    s->stage = v[0];
    s->room_no = v[1] * 16 + v[2];
    snprintf(s->room, sizeof s->room, "ST%c%c%c", r[2], r[3], r[4]);
    for (int i = 2; i < 5; i++) if (s->room[i] >= 'a' && s->room[i] <= 'f') s->room[i] -= 32;
    return 1;
}

/* start.json (MODES_SPEC 3, the studio's mode_start_write); NULL - read, else why not */
static const char *start_parse(const char *t, size_t n, DcModeStart *s)
{
    memset(s, 0, sizeof *s);
    JP j;
    const int r = j_parse(&j, t, n);
    if (r < 0) return "not JSON";
    const char *why = NULL;
    if (j.v[r].t != J_OBJ) { why = "not an object"; goto out; }
    {
        int ver = 1;
        if (jint(&j, jget(&j, r, "version"), &ver) && ver > 1) fprintf(stderr, "modes: start.json version %d - reading what this game knows\n", ver);
        const char *room = jstr(&j, jget(&j, r, "room"));
        if (!room) { why = "no room"; goto out; }
        if (!room_ok(room, s)) { why = "bad room"; goto out; }
        const int at = jget(&j, r, "at");
        if (at >= 0) {
            int v[4], k = 0;
            for (int e = jkid(&j, at, 0); e >= 0 && k < 4; e = j.v[e].next) if (jint(&j, e, &v[k])) k++;
            if (k == 4) {
                s->has_at = 1;
                for (int i = 0; i < 4; i++) s->at[i] = v[i] < -32768 ? -32768 : v[i] > 32767 ? 32767 : v[i];
            } else fprintf(stderr, "modes: start.json \"at\" is not 4 numbers - the room's own entry\n");
        }
        int sc = 0;
        if (jint(&j, jget(&j, r, "scene"), &sc) && sc >= 0 && sc < 256) s->scene = sc;
        const int bag = jget(&j, r, "bag");
        if (bag >= 0 && j.v[bag].t == J_ARR) {
            s->has_bag = 1;
            for (int e = jkid(&j, bag, 0); e >= 0; e = j.v[e].next) {
                int id = 0, cnt = 0;
                if (!jint(&j, jkid(&j, e, 0), &id) || !jint(&j, jkid(&j, e, 1), &cnt)) continue;
                if (id < 1 || id > 255 || cnt < 1) continue;
                if (s->nbag == 32) break;
                s->bag[s->nbag][0] = (unsigned char)id;
                s->bag[s->nbag][1] = (unsigned char)(cnt > 255 ? 255 : cnt);
                s->nbag++;
            }
        }
        const int wp = jget(&j, r, "weapons");
        if (wp >= 0 && j.v[wp].t == J_ARR) {
            s->has_weapons = 1;
            for (int e = jkid(&j, wp, 0); e >= 0; e = j.v[e].next) {
                int w = 0;
                if (jint(&j, e, &w) && w >= 1 && w <= 10) s->weapons |= 1 << w;
            }
        }
        const int fl = jget(&j, r, "flags");
        for (int e = jkid(&j, fl, 0); e >= 0; e = j.v[e].next) {
            int bk = 0, bit = 0, on = 0;
            if (!jint(&j, jkid(&j, e, 0), &bk) || !jint(&j, jkid(&j, e, 1), &bit) || !jint(&j, jkid(&j, e, 2), &on)) continue;
            if (bk < 0 || bk > 15 || bit < 0 || bit > 4095) continue;
            if (s->nflags == DC_MODES_FLAGS) { fprintf(stderr, "modes: start.json - flags past %d left out\n", DC_MODES_FLAGS); break; }
            s->flags[s->nflags].bank = (short)bk;
            s->flags[s->nflags].bit = (short)bit;
            s->flags[s->nflags].on = (unsigned char)(on != 0);
            s->nflags++;
        }
    }
out:
    j_free(&j);
    return why;
}

static void user_path(const char *id, char *out, size_t cap) { snprintf(out, cap, "saves" MSEP "%s" MSEP "mode_user.cfg", id); }

static void user_load(const char *id)
{
    kv_clear(&s_user);
    char p[128];
    user_path(id, p, sizeof p);
    FILE *fp = dc_fopen(p, "rb");
    if (!fp) return;
    fseek(fp, 0, SEEK_END);
    const long L = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    char *t = (L >= 0 && L < (1L << 20)) ? (char *)malloc((size_t)L + 1) : NULL;
    if (t && fread(t, 1, (size_t)L, fp) == (size_t)L) { t[L] = 0; kv_parse(&s_user, t); }
    free(t);
    fclose(fp);
}

void dc_modes_user_flush(void)
{
    if (!s_on || !s_user.dirty) return;
    char d[64], p[128], tmp[140];
    CreateDirectoryA("saves", NULL);
    snprintf(d, sizeof d, "saves" MSEP "%s", s_cur.id);
    CreateDirectoryA(d, NULL);
    user_path(s_cur.id, p, sizeof p);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *fp = dc_fopen(tmp, "wb");
    if (!fp) { fprintf(stderr, "modes: %s - the player's settings of the mode could not be written\n", s_cur.id); return; }
    fprintf(fp, "version=1\r\n");
    for (int i = 0; i < s_user.n; i++) fprintf(fp, "%s=%s\r\n", s_user.e[i].k, s_user.e[i].v);
    if (dc_file_finish(fp) && dc_replace_file(tmp, p)) s_user.dirty = 0;
    else fprintf(stderr, "modes: %s - the player's settings of the mode could not be written\n", s_cur.id);
}

/* ======================================================================================================================
 * THE SAVES OF A MODE (14.12.2026, stage 3 - MODES_SPEC.md 7): saves\<id>\ next to dc_user.cfg - its memory cards (card1.mcd,
 * card2.mcd: main.cpp switches the cards there while the mode is on), its quicksaves (savestate.c) and mode.txt - the id, the
 * version and the title of the mode that used the folder last (a PS1 card file has no room for a mark of its own).
 * ====================================================================================================================== */
void dc_modes_saves_dir(const char *id, char *out, size_t cap) { snprintf(out, cap, "saves" MSEP "%s", id ? id : ""); }

int dc_modes_saves_prepare(void)
{
    if (!s_on) return 0;
    char d[64], p[96], tmp[110], want[160], had[160];
    CreateDirectoryA("saves", NULL);
    dc_modes_saves_dir(s_cur.id, d, sizeof d);
    CreateDirectoryA(d, NULL);
    const DWORD at = GetFileAttributesA(d);
    if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_DIRECTORY)) {
        fprintf(stderr, "modes: %s - its saves folder %s could not be made\n", s_cur.id, d);
        return 0;
    }
    snprintf(p, sizeof p, "%s" MSEP "mode.txt", d);
    snprintf(want, sizeof want, "id=%s\r\nversion=%s\r\ntitle=%s\r\n", s_cur.id, s_cur.ver, s_cur.title);
    size_t n = 0;
    FILE *fp = fopen(p, "rb");
    if (fp) { n = fread(had, 1, sizeof had - 1, fp); fclose(fp); }
    had[n] = 0;
    if (!strcmp(had, want)) return 1;
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    fp = fopen(tmp, "wb");
    if (!fp || fputs(want, fp) < 0 || !dc_file_finish(fp) || !dc_replace_file(tmp, p)) {
        if (fp) remove(tmp);
        fprintf(stderr, "modes: %s - %s could not be written\n", s_cur.id, p);
    }
    return 1;
}

int dc_modes_saves_found(int i)
{
    if (i < 0 || i >= s_nm) return 0;
    int got = 0;
    char d[64], p[96];
    dc_modes_saves_dir(s_m[i].id, d, sizeof d);
    for (int c = 1; c <= 2 && !(got & 1); c++) {           /* a used first block in the directory (frames 1..15) */
        snprintf(p, sizeof p, "%s" MSEP "card%d.mcd", d, c);
        FILE *fp = fopen(p, "rb");
        if (!fp) continue;
        static unsigned char b[16 * 128];
        const size_t n = fread(b, 1, sizeof b, fp);
        fclose(fp);
        if (n != sizeof b || b[0] != 'M' || b[1] != 'C') continue;
        for (int s = 1; s <= 15; s++)
            if (b[s * 128] == 0x51) { got |= 1; break; }
    }
    snprintf(p, sizeof p, "%s" MSEP "quicksave*.dcss", d);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(p, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const size_t L = strlen(fd.cFileName);
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (fd.nFileSizeLow || fd.nFileSizeHigh) && L > 5 &&
                !_stricmp(fd.cFileName + L - 5, ".dcss")) { got |= 2; break; }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    return got;
}

const char *dc_modes_saves_version(int i, char *out, size_t cap)
{
    if (!out || !cap) return "";
    out[0] = 0;
    if (i < 0 || i >= s_nm) return out;
    char d[64], p[96], t[160];
    dc_modes_saves_dir(s_m[i].id, d, sizeof d);
    snprintf(p, sizeof p, "%s" MSEP "mode.txt", d);
    FILE *fp = fopen(p, "rb");
    if (!fp) return out;
    const size_t n = fread(t, 1, sizeof t - 1, fp);
    fclose(fp);
    t[n] = 0;
    const char *v = strstr(t, "version=");
    if (!v || (v != t && v[-1] != '\n')) return out;
    v += 8;
    size_t o = 0;
    while (v[o] && v[o] != '\r' && v[o] != '\n' && o < cap - 1) { out[o] = v[o]; o++; }
    out[o] = 0;
    return out;
}

const char *dc_modes_user_get(const char *key)
{
    if (!s_on || !key) return NULL;
    const int i = kv_find(&s_user, key);
    return i >= 0 ? s_user.e[i].v : NULL;
}
void dc_modes_user_set(const char *key, const char *val) { if (s_on && key && val) kv_put(&s_user, key, val); }
void dc_modes_user_del(const char *key) { if (s_on && key) kv_del(&s_user, key); }
void dc_modes_user_each(DcModesKv cb, void *ud)
{
    if (!s_on || !cb) return;
    for (int i = 0; i < s_user.n; i++) cb(s_user.e[i].k, s_user.e[i].v, ud);
}
void dc_modes_cfg_each(DcModesKv cb, void *ud)
{
    if (!s_on || !cb) return;
    for (int i = 0; i < s_cfg.n; i++) cb(s_cfg.e[i].k, s_cfg.e[i].v, ud);
}
int dc_modes_cfg_count(void) { return s_on ? s_cfg.n : 0; }

const DcModeStart *dc_modes_start(void) { return (s_on && s_has_start) ? &s_start : NULL; }

void dc_modes_layers_get(DcModeLayers *out)
{
    if (!out) return;
    lay_lock();
    *out = s_lay;
    lay_unlock();
}

/* "uses": package names -> their folders in mods (switched off too; mode packages never) */
typedef struct { const Mode *m; DcModeLayers *l; int found[DC_MODES_USES]; } UsesCtx;
static void uses_cb(const char *folder, const char *path, const char *json, size_t n, int on, void *ud)
{
    (void)path; (void)on;
    UsesCtx *c = (UsesCtx *)ud;
    if (dc_modes_json_is_mode(json, n)) return;
    JP j;
    const int r = j_parse(&j, json, n);
    const char *nm = r >= 0 ? jstr(&j, jget(&j, r, "name")) : NULL;
    for (int u = 0; u < c->m->nuses; u++) {
        if (c->found[u]) continue;
        if ((nm && !strcmp(nm, c->m->uses[u])) || !strcmp(folder, c->m->uses[u])) {
            c->found[u] = 1;
            if (c->l->nuses < DC_MODES_USES && strlen(folder) < sizeof c->l->uses[0])
                snprintf(c->l->uses[c->l->nuses++], sizeof c->l->uses[0], "%s", folder);
        }
    }
    if (r >= 0) j_free(&j);
}

static int begin_fail(const Mode *m, const char *why)
{
    fprintf(stderr, "modes: %s did not start: %s\n", m->id, why);
    kv_clear(&s_cfg);
    kv_clear(&s_user);
    s_has_start = 0;
    return 0;
}

int dc_modes_begin(int i)
{
    if (!dc_modes_enabled() || i < 0 || i >= s_nm) return 0;
    if (s_on) dc_modes_end("another mode");
    const Mode m = s_m[i];
    char path[1400], why[200];
    /* settings: the named file must be there; mode.cfg - if it is */
    kv_clear(&s_cfg);
    snprintf(s_set_name, sizeof s_set_name, "%s", m.settings[0] ? m.settings : "mode.cfg");
    snprintf(path, sizeof path, "%s" MSEP "%s", m.dir, s_set_name);
    size_t n = 0;
    char *t = read_u8(path, &n);
    if (!t && m.settings[0]) { snprintf(why, sizeof why, "no settings file %s", s_set_name); return begin_fail(&m, why); }
    if (t) { kv_parse(&s_cfg, t); free(t); }
    /* start */
    s_has_start = 0;
    snprintf(s_start_name, sizeof s_start_name, "%s", m.start[0] ? m.start : "start.json");
    snprintf(path, sizeof path, "%s" MSEP "%s", m.dir, s_start_name);
    t = read_u8(path, &n);
    if (!t && m.start[0]) { snprintf(why, sizeof why, "no start file %s", s_start_name); return begin_fail(&m, why); }
    if (t) {
        const char *bad = start_parse(t, n, &s_start);
        free(t);
        if (bad) { snprintf(why, sizeof why, "%s: %s", s_start_name, bad); return begin_fail(&m, why); }
        s_has_start = 1;
    }
    /* layers */
    DcModeLayers l;
    memset(&l, 0, sizeof l);
    l.on = 1;
    snprintf(l.dir, sizeof l.dir, "%s", m.dir);
    snprintf(l.pack, sizeof l.pack, "%s", m.pack);
    snprintf(l.skip[0], sizeof l.skip[0], "%s", s_set_name);
    snprintf(l.skip[1], sizeof l.skip[1], "%s", s_start_name);
    if (m.nuses) {
        UsesCtx c;
        memset(&c, 0, sizeof c);
        c.m = &m; c.l = &l;
        dc_mods_each_pack(uses_cb, &c);
        for (int u = 0; u < m.nuses; u++)
            if (!c.found[u]) fprintf(stderr, "modes: %s - uses %s: no such package in mods\n", m.id, m.uses[u]);
    }
    s_cur = m;
    s_on = 1;
    user_load(m.id);
    lay_lock();
    s_lay = l;
    lay_unlock();
    fprintf(stderr, "modes: %s on (base %s, uses %d, settings %d keys%s, player's changes %d, start %s)\n", m.id,
            m.base_easy ? "easy" : "normal", l.nuses, s_cfg.n, m.player_cheats ? "" : ", cheats locked", s_user.n,
            s_has_start ? s_start.room : "the game's own");
    return 1;
}

void dc_modes_end(const char *why)
{
    if (!s_on) return;
    dc_modes_user_flush();
    fprintf(stderr, "modes: %s off (%s)\n", s_cur.id, why ? why : "-");
    lay_lock();
    memset(&s_lay, 0, sizeof s_lay);
    lay_unlock();
    s_on = 0;
    s_has_start = 0;
    kv_clear(&s_cfg);
    kv_clear(&s_user);
}
