/* dc_mappack.h - 28.12.2026: THE READY MAPS OF THE ROOMS IN THE PROGRAM, SMALL AND WITHOUT A LOSS.
 *
 * The light the studio bakes for the rooms is 1.8 GB (half floats, a map for each room). In the installer the maps lie packed: a value is told from its neighbours (left, above), what is left is written
 * by how often it comes in places as busy as this one (rANS). A map comes out of it bit for bit as the studio wrote it, at 15 % of its size, in the background while a door opens (dc_store.cpp).
 *
 * A packed file: "DCMAPK01", u32 regions, u64 size of the whole; a region: u32 kind, w, ch, rows of a band, u64 its size, u64 size of what is packed; then the packed parts one after another.
 *   kind 0 - as it is; 1 - 16 bit numbers, ch a point (the second one first: the others go with it); 2 - bytes, ch a point.
 *   the packed part of 1 and 2: u16 freq[ch][CTX][TOK], u32 bands, { u32 at of the numbers, u32 at of the bits } a band, the bands.
 * The writer is tools\mappack.cpp of the package; the game only reads. */
#ifndef DC_MAPPACK_H
#define DC_MAPPACK_H
#include <stdint.h>
#include <string.h>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>
#ifdef _MSC_VER
#include <intrin.h>
#endif

namespace dcpk {
enum { TOK = 72, CTX = 16, PB = 12, MAXCH = 4 };
struct Reg { uint32_t kind, w, ch, band; uint64_t raw, pak; };
inline int bl(uint32_t x) {                                            /* its length in bits */
#ifdef _MSC_VER
    unsigned long i; return _BitScanReverse(&i, x) ? (int)i + 1 : 0;
#else
    return x ? 32 - __builtin_clz(x) : 0;
#endif
}
inline int ctx_of(uint32_t zl, uint32_t zu) { const int n = bl(zl + zu); return n > CTX - 1 ? CTX - 1 : n; }
template <class T> inline int med(int a, int u, int c) { const int lo = a < u ? a : u, hi = a < u ? u : a; return c >= hi ? lo : c <= lo ? hi : a + u - c; }
inline uint32_t zig(int v) { return v >= 0 ? (uint32_t)v << 1 : ((uint32_t)(-(v + 1)) << 1) | 1u; }
inline int unzig(uint32_t z) { return (z & 1u) ? -(int)(z >> 1) - 1 : (int)(z >> 1); }

struct Tab { uint16_t f[TOK], c[TOK]; uint8_t s[1 << PB]; };           /* how often, from where, whose place it is */
inline bool tab_make(const uint16_t* f, Tab& t) {
    uint32_t c = 0;
    for (int i = 0; i < TOK; i++) { if (c + f[i] > (1u << PB)) return false; t.f[i] = f[i]; t.c[i] = (uint16_t)c; memset(t.s + c, i, f[i]); c += f[i]; }
    return c == (1u << PB) || c == 0;                                  /* c == 0: the context never comes */
}

/* one band: rows y0..y1 of the picture d (w points of ch numbers a row) */
template <class T> bool band(T* d, size_t w, int ch, size_t y0, size_t y1, const Tab* tab, const uint8_t* p, const uint8_t* pe, const uint8_t* q, const uint8_t* qe) {
    if (pe - p < 4) return false;
    uint32_t x; memcpy(&x, p, 4); p += 4;
    uint64_t bits = 0; int nb = 0;
    const size_t n = w * (size_t)ch; const int sh = (int)sizeof(T) * 8; const uint32_t mask = sh == 16 ? 0xFFFFu : 0xFFu;
    std::vector<uint32_t> zu(n, 0u); std::vector<T> zero(n, (T)0);
    const int first = ch > 1 ? 1 : 0;
    for (size_t y = y0; y < y1; y++) {
        T* o = d + y * n; const T* up = y > y0 ? o - n : zero.data();
        uint32_t zl[MAXCH] = { 0, 0, 0, 0 }; int a[MAXCH] = { 0, 0, 0, 0 }, c[MAXCH] = { 0, 0, 0, 0 };
        for (size_t i = 0; i < n; i += (size_t)ch) {
            int g = 0;
            for (int k = 0; k < ch; k++) {
                const int m = k == 0 ? first : k == first ? 0 : k;      /* the second number of a point first */
                const size_t at = i + (size_t)m; const int u = up[at];
                const Tab& t = tab[m * CTX + ctx_of(zl[m], zu[at])];
                const uint32_t v = x & ((1u << PB) - 1u); const int s = t.s[v];
                x = (uint32_t)t.f[s] * (x >> PB) + v - t.c[s];
                if (x < (1u << 16)) { if (pe - p < 2) return false; uint16_t r; memcpy(&r, p, 2); p += 2; x = (x << 16) | r; }
                uint32_t z = (uint32_t)s;
                if (s >= 16) {
                    const int e = ((s - 16) >> 2) + 2;                  /* the bits after the first three */
                    if (nb < e) { while (nb <= 48) { bits |= (uint64_t)(q < qe ? *q : 0) << nb; q++; nb += 8; } }
                    z = ((4u | (uint32_t)((s - 16) & 3)) << e) | (uint32_t)(bits & ((1ull << e) - 1ull)); bits >>= e; nb -= e;
                }
                int r = unzig(z);
                if (m != first) r += g; else g = r;
                const int val = (int)(((uint32_t)(med<T>(a[m], u, c[m]) + r)) & mask);
                o[at] = (T)val; a[m] = val; c[m] = u; zl[m] = z; zu[at] = z;
            }
        }
    }
    return true;
}
template <class T> bool image(uint8_t* out, const Reg& R, const uint8_t* b, int threads) {
    const size_t nt = (size_t)R.ch * CTX, ft = nt * TOK * 2u, n = (size_t)R.w * R.ch;
    if (!R.w || !R.ch || R.ch > MAXCH || !R.band || R.pak < ft + 4 || !n || R.raw % (n * sizeof(T))) return false;
    std::unique_ptr<Tab[]> tab(new Tab[nt]); std::vector<uint16_t> f(nt * TOK); memcpy(f.data(), b, ft);
    for (size_t i = 0; i < nt; i++) if (!tab_make(&f[i * TOK], tab[i])) return false;
    uint32_t nb; memcpy(&nb, b + ft, 4); const size_t rows = (size_t)(R.raw / (n * sizeof(T)));
    if (nb != (rows + R.band - 1u) / R.band || R.pak < ft + 4u + (uint64_t)nb * 8u) return false;
    std::vector<uint32_t> at((size_t)nb * 2u + 1u); memcpy(at.data(), b + ft + 4, (size_t)nb * 8u); at[(size_t)nb * 2u] = (uint32_t)R.pak;
    for (size_t i = 0; i < (size_t)nb * 2u; i++) if (at[i] > at[i + 1] || at[i + 1] > R.pak) return false;
    std::vector<T> own; T* d = (T*)out; const bool odd = ((uintptr_t)out % sizeof(T)) != 0; if (odd) { own.resize(rows * n); d = own.data(); }
    std::atomic<uint32_t> next{ 0 }; std::atomic<bool> ok{ true };
    auto run = [&] { for (uint32_t i; ok.load(std::memory_order_relaxed) && (i = next.fetch_add(1)) < nb;) { const size_t y0 = (size_t)i * R.band, y1 = y0 + R.band < rows ? y0 + R.band : rows;
        if (!band<T>(d, R.w, (int)R.ch, y0, y1, tab.get(), b + at[i * 2u], b + at[i * 2u + 1u], b + at[i * 2u + 1u], b + at[i * 2u + 2u])) ok = false; } };
    auto help = [&] {
#ifdef THREAD_PRIORITY_BELOW_NORMAL                                    /* <windows.h> before this file: the helpers give way to the game */
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
        run(); };
    std::vector<std::thread> t; for (int i = 1; i < threads && (uint32_t)i < nb; i++) { try { t.emplace_back(help); } catch (...) { break; } }
    run(); for (std::thread& q : t) q.join();
    if (ok && odd) memcpy(out, d, (size_t)R.raw);
    return ok;
}
inline bool is(const void* b, size_t n) { return n > 20 && !memcmp(b, "DCMAPK01", 8); }
inline uint64_t size(const void* b) { uint64_t s; memcpy(&s, (const uint8_t*)b + 12, 8); return s; }      /* of the file as it was */
/* the file as it was into out (size() bytes); threads - how many at once */
inline bool unpack(const uint8_t* b, size_t n, uint8_t* out, int threads) {
    if (!is(b, n)) return false;
    uint32_t nr; memcpy(&nr, b + 8, 4); const uint64_t whole = size(b); if (nr > 4096u || n < 20u + (size_t)nr * 32u) return false;
    size_t at = 20u + (size_t)nr * 32u; uint64_t o = 0;
    for (uint32_t i = 0; i < nr; i++) {
        Reg R; memcpy(&R.kind, b + 20 + i * 32u, 16); memcpy(&R.raw, b + 20 + i * 32u + 16, 16);
        if (R.pak > n - at || R.raw > whole - o) return false;
        const bool ok = R.kind == 0 ? R.pak == R.raw && (memcpy(out + o, b + at, (size_t)R.raw), true) : R.kind == 1 ? image<uint16_t>(out + o, R, b + at, threads) : R.kind == 2 ? image<uint8_t>(out + o, R, b + at, threads) : false;
        if (!ok) return false;
        at += (size_t)R.pak; o += R.raw;
    }
    return o == whole;
}
}      /* namespace dcpk */
#endif
