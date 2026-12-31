// dc_movie.cpp — ролики MP4 из mods вместо роликов игры (05.10.2026).
//
// Игрок (04.10): «видео — вместо STR, в обычном формате, подменяем на нашей стороне, игра не знает»; 05.10: «доделай всё».
// Приложение Dino Crisis ME Studio выгружает ролик в source\movie\<ИМЯ>\<ИМЯ>.mp4 (30 кадров/с, звук — XA ролика с первого
// сектора). Положил такой файл (любого разрешения) в mods\movie\<ИМЯ>\ — игра показывает его:
//  * картинка: игра по-прежнему читает и декодирует свой STR (время, длина, пропуск — её), dc_mods.c по номеру кадра в
//    заголовке видеосектора задаёт время (dc_movie_at), этот модуль в своём потоке декодирует MP4 (Media Foundation) до
//    кадра этого времени, а показ (main.cpp) рисует его вместо 24-битного кадра из VRAM;
//  * звук: dc_movie_audio декодирует звуковую дорожку MP4 целиком при старте, dc_mods.c кладёт её на канал XA ролика
//    (та же подмена, что для речи из WAV).
// DC_MODS=0 / DC_MODS_MOVIE=0 — выключить (dc_mods.c).
//
// 17.11.2026: Linux - the same module over FFmpeg (libavformat/libavcodec/libswscale/libswresample) instead of Media
// Foundation: the Reader and the audio decode below have a POSIX twin; the thread, the timing and the exported calls
// are shared.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#else
#include "dc_platform.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#endif
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <condition_variable>
#include <map>
#include <type_traits>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "dc_perfrec.h"     /* 02.11.2026: имя потока роликов - отчёт записи скорости */

#ifdef _WIN32
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#endif

extern "C" int dc_thread_fail(const char* what);   /* main.cpp: 15.11.2026 (E5) - поток не создан: строка журнала; DC_THREAD_GUARD=0 - игра закрывается, как было */
extern "C" int dc_thread_test_fail(void);          /* main.cpp: дев, DC_TEST_THREAD_FAIL=1 */

namespace {

// ---------------------------------------------------------------- картинка
struct Frame { std::vector<uint32_t> px; int w = 0, h = 0; double t = -1; };

#ifdef _WIN32

// 18.10.2026 (разбор кода): Media Foundation - не статическим импортом, а при первом ролике MP4. В Windows N и KN её нет
// без Media Feature Pack, и exe с mfplat.dll/mfreadwrite.dll в таблице импорта там не запускался вовсе, даже без модов.
// Теперь библиотеки грузятся из System32 при первом ролике; нет их - ролик игры, строка в журнал.
typedef HRESULT (WINAPI* PfnMFStartup)(ULONG, DWORD);
typedef HRESULT (WINAPI* PfnMFCreateAttributes)(IMFAttributes**, UINT32);
typedef HRESULT (WINAPI* PfnMFCreateMediaType)(IMFMediaType**);
typedef HRESULT (WINAPI* PfnMFCreateSourceReaderFromURL)(LPCWSTR, IMFAttributes*, IMFSourceReader**);
PfnMFCreateAttributes          pMFCreateAttributes = nullptr;
PfnMFCreateMediaType           pMFCreateMediaType = nullptr;
PfnMFCreateSourceReaderFromURL pMFCreateSourceReaderFromURL = nullptr;
bool g_mf_ok = false;

std::once_flag g_mf_once;
bool mf_start() {
    std::call_once(g_mf_once, [] {
        HMODULE plat = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        HMODULE rw = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        PfnMFStartup start = plat ? (PfnMFStartup)(void*)GetProcAddress(plat, "MFStartup") : nullptr;
        pMFCreateAttributes = plat ? (PfnMFCreateAttributes)(void*)GetProcAddress(plat, "MFCreateAttributes") : nullptr;
        pMFCreateMediaType = plat ? (PfnMFCreateMediaType)(void*)GetProcAddress(plat, "MFCreateMediaType") : nullptr;
        pMFCreateSourceReaderFromURL = rw ? (PfnMFCreateSourceReaderFromURL)(void*)GetProcAddress(rw, "MFCreateSourceReaderFromURL") : nullptr;
        g_mf_ok = start && pMFCreateAttributes && pMFCreateMediaType && pMFCreateSourceReaderFromURL &&
                  SUCCEEDED(start(MF_VERSION, MFSTARTUP_LITE));
        if (!g_mf_ok)
            std::fprintf(stderr, "mods: Media Foundation is not available (Windows N/KN without the Media Feature Pack?) - "
                                 "the game's own videos are shown%c", 10);
    });
    return g_mf_ok;
}

template <class T> void release(T*& p) { if (p) { p->Release(); p = nullptr; } }

struct MfReader {
    IMFSourceReader* r = nullptr;
    int w = 0, h = 0, stride = 0;
    double dur = 0;             // 28.12.2026: its length, s
    bool eof = false;
    bool open(const std::wstring& path) {
        close();
        IMFAttributes* a = nullptr;
        if (!g_mf_ok || FAILED(pMFCreateAttributes(&a, 2))) return false;
        a->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        HRESULT hr = pMFCreateSourceReaderFromURL(path.c_str(), a, &r);
        release(a);
        if (FAILED(hr)) { r = nullptr; return false; }
        r->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
        r->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
        IMFMediaType* t = nullptr;
        if (FAILED(pMFCreateMediaType(&t))) { close(); return false; }
        t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        hr = r->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, t);
        release(t);
        if (FAILED(hr)) { close(); return false; }
        IMFMediaType* cur = nullptr;
        if (FAILED(r->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur))) { close(); return false; }
        UINT32 fw = 0, fh = 0;
        MFGetAttributeSize(cur, MF_MT_FRAME_SIZE, &fw, &fh);
        UINT32 st = 0;
        if (FAILED(cur->GetUINT32(MF_MT_DEFAULT_STRIDE, &st))) st = fw * 4;
        release(cur);
        w = (int)fw; h = (int)fh; stride = (int)(INT32)st;
        eof = false;
        PROPVARIANT pd; PropVariantInit(&pd); dur = 0;
        if (SUCCEEDED(r->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &pd)) && pd.vt == VT_UI8) dur = (double)pd.uhVal.QuadPart / 1e7;
        PropVariantClear(&pd);
        return w > 0 && h > 0;
    }
    void close() { release(r); eof = false; }
    bool rewind() { return seek(0); }
    bool seek(double t) {
        if (!r) return false;
        PROPVARIANT pv; PropVariantInit(&pv);
        pv.vt = VT_I8; pv.hVal.QuadPart = (LONGLONG)(t * 1e7);
        HRESULT hr = r->SetCurrentPosition(GUID_NULL, pv);
        PropVariantClear(&pv);
        eof = false;
        return SUCCEEDED(hr);
    }
    // следующий кадр: пиксели BGRA сверху вниз и время (с)
    bool next(Frame& f) {
        if (!r || eof) return false;
        for (int guard = 0; guard < 64; guard++) {
            DWORD flags = 0; LONGLONG ts = 0;
            IMFSample* s = nullptr;
            if (FAILED(r->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, &s))) { eof = true; return false; }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { release(s); eof = true; return false; }
            if (!s) continue;
            IMFMediaBuffer* b = nullptr;
            if (FAILED(s->ConvertToContiguousBuffer(&b))) { release(s); continue; }
            BYTE* p = nullptr; DWORD len = 0;
            if (SUCCEEDED(b->Lock(&p, nullptr, &len))) {
                f.w = w; f.h = h; f.t = (double)ts / 1e7;
                f.px.resize((size_t)w * h);
                const int as = stride < 0 ? -stride : stride;
                for (int y = 0; y < h; y++) {
                    const BYTE* row = stride < 0 ? p + (size_t)(h - 1 - y) * as : p + (size_t)y * as;
                    if ((size_t)(row - p) + (size_t)w * 4 > len) break;
                    memcpy(&f.px[(size_t)y * w], row, (size_t)w * 4);
                }
                for (auto& c : f.px) c |= 0xFF000000u;      // RGB32: старший байт не задан
                b->Unlock();
            }
            release(b);
            release(s);
            return true;
        }
        return false;
    }
};

struct ComScope {
    ComScope() { CoInitializeEx(nullptr, COINIT_MULTITHREADED); }
    ~ComScope() { CoUninitialize(); }
};
/* 28.12.2026: A MOVIE WINDOWS CANNOT DECODE. The HD pack made for Dino Crisis Classic REbirth (a player on itch.io asked for it) is H.264 High 4:4:4 in six files of eight: Media Foundation opens them and gives
 * no picture, and the game's own movies were shown. Such a file is read by dcme_av.dll (dcme_av.cpp: FFmpeg with only what a movie needs) beside the game or in data; which of the two reads a file is found out
 * once, by its first picture. What Windows decodes goes as before. No library - as before too. DC_MOVIE_AV=0 - without it */
struct AvLib {
    void* (*open)(const wchar_t*, int*, int*, double*) = nullptr; int (*seek)(void*, double) = nullptr; const uint32_t* (*next)(void*, int*, int*, double*) = nullptr; void (*close)(void*) = nullptr;
    int (*audio)(const wchar_t*, int16_t**, uint32_t*, int*, int*) = nullptr; void (*free)(void*) = nullptr; bool ok = false;
};
const AvLib* av_lib() {
    static AvLib L; static std::once_flag once;
    std::call_once(once, [] {
        const char* e = getenv("DC_MOVIE_AV"); if (e && *e == '0') { std::fprintf(stderr, "mods: dcme_av.dll is not asked (DC_MOVIE_AV=0)%c", 10); return; }
        wchar_t p[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, p, MAX_PATH); wchar_t* s = n && n < MAX_PATH ? wcsrchr(p, L'\\') : nullptr; if (!s) return;
        s[1] = 0; const std::wstring d = p; HMODULE m = nullptr;
        for (const wchar_t* f : { L"dcme_av.dll", L"data\\dcme_av.dll" }) if ((m = LoadLibraryExW((d + f).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) != nullptr) break;
        if (!m) { std::fprintf(stderr, "mods: no dcme_av.dll (error %lu) - a movie Windows cannot decode is not shown%c", GetLastError(), 10); return; }
        auto get = [&](auto& fn, const char* name) { fn = (std::remove_reference_t<decltype(fn)>)(void*)GetProcAddress(m, name); return fn != nullptr; };
        int (*version)(void) = nullptr; const char* (*ffmpeg)(void) = nullptr;
        L.ok = get(version, "dcme_av_version") && version() == 1 && get(ffmpeg, "dcme_av_ffmpeg") && get(L.open, "dcme_av_open") && get(L.seek, "dcme_av_seek") && get(L.next, "dcme_av_next") && get(L.close, "dcme_av_close") &&
               get(L.audio, "dcme_av_audio") && get(L.free, "dcme_av_free");
        std::fprintf(stderr, "mods: dcme_av.dll %s%s for the movies Windows cannot decode%c", L.ok ? "is ready, FFmpeg " : "is of another kind and is not used", L.ok ? ffmpeg() : "", 10);
    });
    return L.ok ? &L : nullptr;
}
std::mutex g_by_mu; std::map<std::wstring, int> g_by;      // who reads a file: 1 - Windows, 2 - dcme_av.dll
struct Reader {
    MfReader m; void* a = nullptr;
    int w = 0, h = 0; double dur = 0; bool eof = false;
    bool open(const std::wstring& path) {
        close();
        int by = 0; { std::lock_guard<std::mutex> lk(g_by_mu); const auto it = g_by.find(path); if (it != g_by.end()) by = it->second; }
        auto known = [&](int k) { std::lock_guard<std::mutex> lk(g_by_mu); g_by[path] = k; };
        if (by != 2 && m.open(path)) {
            Frame f; const bool sees = by == 1 || (m.next(f) && m.rewind());
            if (sees) { if (!by) known(1); w = m.w; h = m.h; dur = m.dur; return true; }
            m.close();
        }
        const AvLib* L = av_lib(); if (!L) return false;
        a = L->open(path.c_str(), &w, &h, &dur); if (!a) return false;
        if (by != 2) {
            int fw = 0, fh = 0; double t = 0;
            if (!L->next(a, &fw, &fh, &t) || !L->seek(a, 0)) { L->close(a); a = nullptr; return false; }
            known(2); const size_t sl = path.find_last_of(L"\\/");
            std::fprintf(stderr, "mods: movie %ls - Windows cannot decode it, dcme_av.dll reads it%c", path.c_str() + (sl == std::wstring::npos ? 0 : sl + 1), 10);
        }
        return true;
    }
    void close() { m.close(); if (a) { av_lib()->close(a); a = nullptr; } eof = false; }
    bool rewind() { return seek(0); }
    bool seek(double t) { eof = false; return a ? av_lib()->seek(a, t) != 0 : m.seek(t); }
    bool next(Frame& f) {
        if (eof) return false;
        if (!a) { const bool ok = m.next(f); eof = m.eof; return ok; }
        const uint32_t* p = av_lib()->next(a, &f.w, &f.h, &f.t); if (!p) { eof = true; return false; }
        f.px.assign(p, p + (size_t)f.w * f.h); w = f.w; h = f.h;
        return true;
    }
};
bool movie_backend_start() { const bool mf = mf_start(); return mf || av_lib() != nullptr; }      // Windows N without its media pack: dcme_av.dll alone
#else
// ---------------------------------------------------------------- FFmpeg (Linux)
struct ComScope {};
bool movie_backend_start() { return true; }

std::string utf8_path(const std::wstring& w) {
    char p[MAX_PATH];
    return dc_posix_wpath(w.c_str(), p, sizeof p);
}

#include "dc_movie_av.inl"           // 28.12.2026: the reader and the sound - a file of their own, dcme_av.dll of Windows has them too
typedef AvReader Reader;
#endif

std::mutex g_mu;
std::condition_variable g_cv;
std::thread g_thr;
int g_req_id = -1;               // ролик, который сейчас читает игра (−1 — нет)
std::wstring g_req_path;
double g_req_t = 0;
ULONGLONG g_req_tick = 0;        // когда пришёл последний видеосектор
Frame g_show;                    // кадр для показа (под g_mu)
uint64_t g_show_serial = 0;

bool g_stop = false;             // выход из игры: поток заканчивает работу (под g_mu)

// 28.12.2026: WHICH MOVIE OF THE GAME A VIDEO IS, BY ITS PICTURE (dc_mods.c vmovies_put: "these movies not by the names, not only by the name told and recognised"). 32 places of the file are looked at, each as 9 x 9 cells of brightness, and
// the row of them is laid along each movie of the game (dc_movie_prints.inc, a print every 0.5 s) at every shift from -20 to +40 s: the right one is 11-45 bits of 128 off (the movies of the PC version as they are, cut to 16:9, squeezed, in other
// colours, with a sign and subtitles over them, with a title before them), any other 54 and more. The shift is where the game's movie starts in the file: the picture and the sound go from there.
// In the same look - the black bars it carries: the movies of the PC version are 640x480 with the picture of the disc (2:1) in the middle; shown whole on a wide screen such a frame is smaller than the game's own movie, whose bars are left out
// (main.cpp dc_fmv_fill_on). The part of the frame that ever has a picture is shown alone; no bars, or dark throughout - the whole frame. DC_MOVIE_BARS=0 - always the whole frame
#include "dc_movie_prints.inc"
struct Told { int fw = 0, fh = 0, x = 0, y = 0, w = 0, h = 0, movie = -1; double off = 0; float diff = 999.f, next = 999.f; };
struct Key { std::wstring p; uint64_t size, mt; bool operator<(const Key& o) const { return size != o.size ? size < o.size : mt != o.mt ? mt < o.mt : false; } };      // a file is known by its size and time: the view holds the same one by another path
std::map<Key, Told> g_told;                // under g_mu
Told g_part;                               // of the movie that plays, under g_mu

Key key_of(const std::wstring& p) {
    WIN32_FILE_ATTRIBUTE_DATA a; Key k{p, 0, 0};
    if (GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a)) { k.size = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow; k.mt = ((uint64_t)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime; }
    return k;
}
int bits64(uint64_t v) { int n = 0; for (; v; v &= v - 1) n++; return n; }
struct Print { double t = 0; uint64_t a = 0, b = 0; };
struct Small { double t = 0; int h = 0; std::vector<float> y; };      // 160 wide

Print print_of(const Small& s, double x0, double y0, double x1, double y1) {      // the part of it, in its points
    enum { W = 160 }; const int H = s.h; Print p; p.t = s.t;
    std::vector<double> I((size_t)(W + 1) * (H + 1), 0.0);
    for (int y = 0; y < H; y++) { double r = 0; for (int x = 0; x < W; x++) { r += s.y[(size_t)y * W + x]; I[(size_t)(y + 1) * (W + 1) + x + 1] = I[(size_t)y * (W + 1) + x + 1] + r; } }
    auto at = [&](double x, double y) {
        int i = (int)x, j = (int)y; if (i > W - 1) i = W - 1; if (j > H - 1) j = H - 1;
        const double fx = x - i, fy = y - j; const double* a = &I[(size_t)j * (W + 1) + i]; const double* b = a + W + 1;
        return (a[0] * (1 - fx) + a[1] * fx) * (1 - fy) + (b[0] * (1 - fx) + b[1] * fx) * fy;
    };
    double c[9][9], m = 0, q = 0; const double dx = (x1 - x0) / 9, dy = (y1 - y0) / 9;
    for (int j = 0; j < 9; j++) for (int i = 0; i < 9; i++) {
        const double ax = x0 + i * dx, ay = y0 + j * dy;
        c[j][i] = (at(ax + dx, ay + dy) - at(ax, ay + dy) - at(ax + dx, ay) + at(ax, ay)) / (dx * dy); m += c[j][i]; q += c[j][i] * c[j][i];
    }
    m /= 81; if (q / 81 - m * m < 25) return p;                              // next to nothing in it
    for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) { if (c[j][i + 1] > c[j][i]) p.a |= 1ull << (j * 8 + i); if (c[j + 1][i] > c[j][i]) p.b |= 1ull << (j * 8 + i); }
    return p;
}

Told told_scan(const std::wstring& path) {
    Told o; Reader rd; Frame f;
    if (!movie_backend_start() || !rd.open(path)) return o;
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<int> row, col, lc; std::vector<Small> sm; int fw = 0, fh = 0;      // row, col - in how many places it has a picture
    auto take = [&] {
        if (f.w != fw || f.h != fh) { fw = f.w; fh = f.h; row.assign((size_t)fh, 0); col.assign((size_t)fw, 0); sm.clear(); }
        Small s; s.t = f.t; s.h = std::max(16, (int)((double)fh * 160 / fw + 0.5)); s.y.assign((size_t)160 * s.h, 0.f); std::vector<int> cnt(s.y.size(), 0);
        const int st = fw >= 2560 ? 4 : fw >= 1280 ? 2 : 1; lc.assign((size_t)fw, 0);
        for (int y = 0; y < fh; y += st) {
            const uint32_t* px = &f.px[(size_t)y * fw]; const int sy = std::min(s.h - 1, (int)((int64_t)y * s.h / fh)); int lit = 0;
            for (int x = 0; x < fw; x += st) {
                const uint32_t c = px[x]; const int b = (int)(c & 255u), g = (int)((c >> 8) & 255u), r = (int)((c >> 16) & 255u); const size_t i = (size_t)sy * 160 + (size_t)((int64_t)x * 160 / fw);
                s.y[i] += 0.299f * r + 0.587f * g + 0.114f * b; cnt[i]++;
                if (b > 20 || g > 20 || r > 20) { lit += st; lc[(size_t)x] += st; }
            }
            if (lit * 50 >= fw) for (int q = 0; q < st && y + q < fh; q++) row[(size_t)(y + q)]++;
        }
        for (int x = 0; x < fw; x += st) if (lc[(size_t)x] * 50 >= fh) for (int q = 0; q < st && x + q < fw; q++) col[(size_t)(x + q)]++;
        for (size_t i = 0; i < s.y.size(); i++) s.y[i] = cnt[i] ? s.y[i] / cnt[i] : i ? s.y[i - 1] : 0.f;
        sm.push_back(std::move(s));
    };
    const double step = rd.dur / 32.0; double last = -1;
    for (int k = 0; k < 32 && rd.dur > 0; k++) {                             // the whole pictures of the file nearest to 32 places of it: no reading on
        if (!rd.seek(step * (k + 0.5)) || !rd.next(f)) break;
        if (f.t > last + 0.2) { last = f.t; take(); }
    }
    if (sm.size() < 10 && rd.dur > 0 && rd.seek(0)) {                        // too few of them in it (a short one, or they are far apart): read through, 3 s of work at the most
        const std::vector<Small> sm1 = sm; const std::vector<int> row1 = row, col1 = col; const int fw1 = fw, fh1 = fh;
        sm.clear(); fw = fh = 0; double want = std::min(step * 0.5, 2.0);
        while (rd.next(f)) {
            if (f.t >= want) { take(); want += std::min(step, 4.0); }
            if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(3)) break;
        }
        if (sm.size() <= sm1.size()) { sm = sm1; row = row1; col = col1; fw = fw1; fh = fh1; }
    }
    rd.close();
    o.fw = fw; o.fh = fh; o.w = fw; o.h = fh;
    if (sm.size() < 4) { std::fprintf(stderr, "mods: a movie of %.1f s cannot be looked through (%d places)%c", rd.dur, (int)sm.size(), 10); return o; }
    int y0 = 0, y1 = fh, x0 = 0, x1 = fw; const int need = std::max(2, (int)sm.size() / 10);      // a row of the picture: 1 point of 50 is not black, in a tenth of the places (a title before the movie may cover the bars)
    while (y0 < y1 && row[(size_t)y0] < need) y0++;
    while (y1 > y0 && row[(size_t)y1 - 1] < need) y1--;
    while (x0 < x1 && col[(size_t)x0] < need) x0++;
    while (x1 > x0 && col[(size_t)x1 - 1] < need) x1--;
    if ((x1 - x0) * 2 > fw && (y1 - y0) * 5 > fh * 2) {
        if ((x1 - x0) * 50 < fw * 49) { o.x = x0; o.w = x1 - x0; }
        if ((y1 - y0) * 50 < fh * 49) { o.y = y0; o.h = y1 - y0; }
    }
    std::vector<Print> pr;
    for (const Small& s : sm) { const double kx = 160.0 / fw, ky = (double)s.h / fh; const Print p = print_of(s, o.x * kx, o.y * ky, (o.x + o.w) * kx, (o.y + o.h) * ky); if (p.a | p.b) pr.push_back(p); }
    const int nm = (int)(sizeof k_mprint / sizeof k_mprint[0]); float best[16]; double at[16]; int bn[16] = {};
    for (int m = 0; m < nm; m++) {
        best[m] = 999.f; at[m] = 0; float d[241];
        for (int s = 0; s <= 240; s++) {
            const double sh = -20.0 + s * 0.25; int n = 0, sum = 0; d[s] = 999.f;
            for (const Print& p : pr) {
                const int i = (int)std::floor((p.t - sh) * 2 + 0.5); if (i < 0 || i >= k_mprint[m].n) continue;
                const uint64_t a = k_mprint[m].p[i * 2], b = k_mprint[m].p[i * 2 + 1]; if (!(a | b)) continue;
                sum += bits64(p.a ^ a) + bits64(p.b ^ b); n++;
            }
            if (n >= 5 && n * 2 >= (int)pr.size()) { d[s] = (float)sum / n; if (d[s] < best[m]) { best[m] = d[s]; bn[m] = n; } }
        }
        double w = 0, c = 0; for (int s = 0; s <= 240; s++) if (d[s] < best[m] + 2.f) { w += -20.0 + s * 0.25; c += 1; }      // the middle of the shifts as good
        if (c > 0) at[m] = w / c;
    }
    int b = -1; for (int m = 0; m < nm; m++) if (best[m] < 999.f && (b < 0 || best[m] < best[b])) b = m;
    if (b >= 0) {
        o.diff = best[b]; for (int m = 0; m < nm; m++) if (strcmp(k_mprint[m].stem, k_mprint[b].stem)) o.next = std::min(o.next, best[m]);
        const float lim = bn[b] >= 16 ? 48.f : bn[b] >= 8 ? 40.f : 32.f;      // the fewer the places, the nearer it must be: another movie may come out at 47 by chance on six of them
        if (o.diff <= lim && o.next - o.diff >= 6.f) { o.movie = b; o.off = std::fabs(at[b]) < 0.4 ? 0.0 : at[b]; }
        if (o.movie >= 0 && !strcmp(k_mprint[b].stem, "STUFF")) { o.x = o.y = 0; o.w = fw; o.h = fh; }      // the credits: a whole screen with margins of its own
    }
    const size_t sl = path.find_last_of(L"\\/");
    std::fprintf(stderr, "mods: movie %ls %dx%d, %.1f s - looked at in %d places: picture %dx%d at %d,%d%s; most like %s (%.1f of 128 off, the next %.1f), %.0f ms%c", path.c_str() + (sl == std::wstring::npos ? 0 : sl + 1), fw, fh, rd.dur, (int)sm.size(), o.w, o.h, o.x, o.y,
                 o.w == fw && o.h == fh ? "" : ", its black bars are left out (DC_MOVIE_BARS=0 - shown)", b >= 0 ? k_mprint[b].stem : "none", o.diff, o.next, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), 10);
    return o;
}
bool told_get(const std::wstring& path, Told& o) { const Key k = key_of(path); std::lock_guard<std::mutex> lk(g_mu); const auto it = g_told.find(k); if (it == g_told.end()) return false; o = it->second; return true; }

void worker() {
    dcpr_thread_name(L"dc_movie");
#ifdef _WIN32
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    mf_start();
#else
    movie_backend_start();
#endif
    Reader rd;
    int cur_id = -1;
    Frame have, ahead;          // показанный и следующий кадр
    bool ahead_ok = false;
    for (;;) {
        int id; std::wstring path; double t;
        {
            std::unique_lock<std::mutex> lk(g_mu);
            g_cv.wait_for(lk, std::chrono::milliseconds(15));
            if (g_stop) break;
            id = g_req_id; path = g_req_path; t = g_req_t;
            if (id >= 0 && GetTickCount64() - g_req_tick > 1500) { id = -1; g_req_id = -1; g_show.t = -1; }
        }
        if (id < 0) {
            if (cur_id >= 0) { rd.close(); cur_id = -1; ahead_ok = false; have.t = -1; }
            continue;
        }
        if (id != cur_id) {
            ahead_ok = false; have.t = -1;
            if (!rd.open(path)) {
                std::fprintf(stderr, "mods: movie %ls - cannot decode the video, the game's own is shown%c", path.c_str(), 10);
                cur_id = id;    // не пытаться снова, пока не сменится ролик
                rd.eof = true;
                continue;
            }
            cur_id = id;
            { Told b; if (!told_get(path, b)) b = Told(); std::lock_guard<std::mutex> lk(g_mu); g_part = b; }
            if (t > 1.0) rd.seek(t);                                    // 28.12.2026: a title before the movie
            std::fprintf(stderr, "mods: movie %ls %dx%d - shown instead of the game's%c", path.c_str(), rd.w, rd.h, 10);
        }
        if (have.t >= 0 && t + 0.25 < have.t) {             // ролик пошёл сначала
            rd.seek(t > 1.0 ? t : 0); ahead_ok = false; have.t = -1;
        }
        bool changed = false;
        double from = 0; { std::lock_guard<std::mutex> lk(g_mu); from = g_part.off - 0.02; }      // 28.12.2026: what comes before the movie in the file is passed at once and never shown
        for (int k = 0; k < 8 || (have.t >= 0 && have.t < from && k < 1200); k++) {      // догнать время игры (не больше 8 кадров за проход)
            if (!ahead_ok) ahead_ok = rd.next(ahead);
            if (!ahead_ok) break;
            if (have.t >= 0 && ahead.t > t + 0.001) break;
            std::swap(have, ahead); ahead_ok = false; changed = true;
        }
        if (changed && have.t >= from) {
            std::lock_guard<std::mutex> lk(g_mu);
            if (g_req_id == cur_id) { g_show = have; g_show_serial++; }
        }
    }
    rd.close();
}

// 18.10.2026 (разбор кода): поток роликов жил до конца процесса, и при выходе из игры после MP4-мода деструктор
// std::thread с живым потоком звал std::terminate - игра падала на выходе. Объект объявлен после g_thr, значит
// разрушается раньше него: останавливает и дожидается поток.
struct WorkerStop {
    ~WorkerStop() {
        { std::lock_guard<std::mutex> lk(g_mu); g_stop = true; }
        g_cv.notify_one();
        if (g_thr.joinable()) g_thr.join();
    }
} g_worker_stop;

}  // namespace

// ролик id (номер в таблице dc_mods.c) читается игрой; t — время его текущего кадра (с)
extern "C" void dc_movie_at(int id, const wchar_t* path, double t) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_thr.joinable()) {
        try { if (dc_thread_test_fail()) throw 1; g_thr = std::thread(worker); }
        catch (...) { dc_thread_fail("the movie reader"); return; }   /* 15.11.2026 (E5): идёт ролик игры */
    }
    if (id != g_req_id) { g_req_id = id; g_req_path = path ? path : L""; g_show.t = -1; }
    g_req_t = t;
    g_req_tick = GetTickCount64();
    g_cv.notify_one();
}

// 28.12.2026: the files looked through, several at once; movie - which of k_mprint each is, -1 - none, off - where the game's movie starts in it, s, diff - how far off it is, of 128
extern "C" void dc_movie_tell(const wchar_t* cache, const wchar_t* const* path, int n, int* movie, double* off, float* diff) {
    std::vector<std::wstring> todo;
    static bool kept = false;                                                // what was found out before: data\movies.txt, by the size and the time of the file
    static const char k_head[] = "# Dino Crisis ME - the movies of the mods as they were looked through (the game writes it) v1";
    if (cache && !kept) {
        kept = true; char l[300]; bool ok = false;
        if (FILE* fp = _wfopen(cache, L"rb")) {
            while (fgets(l, sizeof l, fp)) {
                if (l[0] == '#') { ok = !strncmp(l, k_head, sizeof k_head - 1); continue; }
                Key k{L"", 0, 0}; Told t; unsigned long long a = 0, b = 0;
                if (ok && sscanf(l, "%llu %llu %d %d %d %d %d %d %d %lf %f %f", &a, &b, &t.fw, &t.fh, &t.x, &t.y, &t.w, &t.h, &t.movie, &t.off, &t.diff, &t.next) == 12) { k.size = a; k.mt = b; std::lock_guard<std::mutex> lk(g_mu); g_told[k] = t; }
            }
            fclose(fp);
        }
        if (!ok) if (FILE* fp = _wfopen(cache, L"wb")) { fprintf(fp, "%s%c", k_head, 10); fclose(fp); }
    }
    for (int i = 0; i < n; i++) { Told t; if (path[i] && !told_get(path[i], t)) todo.push_back(path[i]); }
    std::mutex mu; size_t next = 0;
    auto job = [&] {
#ifdef _WIN32
        struct Com { Com() { CoInitializeEx(nullptr, COINIT_MULTITHREADED); } ~Com() { CoUninitialize(); } } com;
#endif
        for (;;) {
            std::wstring p; { std::lock_guard<std::mutex> lk(mu); if (next >= todo.size()) return; p = todo[next++]; }
            const Told t = told_scan(p); const Key k = key_of(p); std::lock_guard<std::mutex> lk(g_mu); g_told[k] = t;
        }
    };
    if (!todo.empty()) {
        std::vector<std::thread> th; const unsigned hw = std::thread::hardware_concurrency(); const size_t nt = std::min<size_t>(todo.size(), hw > 2 ? std::min(8u, hw - 1) : 1u);
        try { if (dc_thread_test_fail()) throw 1; for (size_t i = 0; i < nt; i++) th.emplace_back(job); }
        catch (...) { dc_thread_fail("the look through the movies"); }
        for (auto& x : th) x.join();
        if (cache) if (FILE* fp = _wfopen(cache, L"ab")) {
            for (const auto& p : todo) { const Key k = key_of(p); Told t; if (told_get(p, t) && t.fw > 0) fprintf(fp, "%llu %llu %d %d %d %d %d %d %d %.3f %.1f %.1f%c", (unsigned long long)k.size, (unsigned long long)k.mt, t.fw, t.fh, t.x, t.y, t.w, t.h, t.movie, t.off, t.diff, t.next, 10); }
            fclose(fp);
        }
    }
    for (int i = 0; i < n; i++) { Told t; if (!path[i] || !told_get(path[i], t)) t = Told(); movie[i] = t.movie; off[i] = t.off; diff[i] = t.diff; }
}
extern "C" const char* dc_movie_stem(int movie) { return movie >= 0 && movie < (int)(sizeof k_mprint / sizeof k_mprint[0]) ? k_mprint[movie].stem : ""; }
// the part of the frame dc_movie_frame has given that is to be shown: x, y, w, h
extern "C" void dc_movie_part(int fw, int fh, int r[4]) {
    static int on = -1; if (on < 0) { const char* e = getenv("DC_MOVIE_BARS"); on = (e && *e == '0') ? 0 : 1; }
    std::lock_guard<std::mutex> lk(g_mu);
    const bool ok = on && g_part.w > 0 && g_part.fw == fw && g_part.fh == fh;
    r[0] = ok ? g_part.x : 0; r[1] = ok ? g_part.y : 0; r[2] = ok ? g_part.w : fw; r[3] = ok ? g_part.h : fh;
}

// кадр подмены для показа (BGRA сверху вниз): NULL — подмены нет (ролик игры или не ролик). Копия — в буфер вызывающего.
extern "C" const uint32_t* dc_movie_frame(int* w, int* h) {
    static std::vector<uint32_t> out;
    static uint64_t got = ~0ull;
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_req_id < 0 || g_show.t < 0 || g_show.px.empty() || GetTickCount64() - g_req_tick > 1500) return nullptr;
    if (got != g_show_serial) { out = g_show.px; got = g_show_serial; }
    *w = g_show.w; *h = g_show.h;
    return out.data();
}

// звуковая дорожка MP4 целиком: стерео/моно int16 на своей частоте (*ch, *rate); 0 — дорожки нет или не читается
extern "C" int dc_movie_audio(const wchar_t* path, int16_t** pcm, uint32_t* frames, int* ch, int* rate) {
    *pcm = nullptr; *frames = 0; *ch = 0; *rate = 0;
#ifndef _WIN32
    std::vector<int16_t> all;
    int oc = 0, sr = 0;
    if (!path || !decode_audio(path, all, oc, sr)) return 0;
    const uint32_t fr = (uint32_t)(all.size() / (size_t)oc);
    int16_t* out = (int16_t*)malloc(all.size() * 2);
    if (!out || !fr) { free(out); return 0; }
    memcpy(out, all.data(), all.size() * 2);
    *pcm = out; *frames = fr; *ch = oc; *rate = sr;
    return 1;
#else
    int ok = 0;
    auto job = [&] {                                         // свой поток: COM-апартамент вызывающего не трогаем
        struct Com { Com() { CoInitializeEx(nullptr, COINIT_MULTITHREADED); } ~Com() { CoUninitialize(); } } com;
        IMFSourceReader* r = nullptr;
        if (!mf_start() || FAILED(pMFCreateSourceReaderFromURL(path, nullptr, &r))) return;
        r->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
        if (FAILED(r->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE))) { release(r); return; }
        IMFMediaType* t = nullptr;
        if (FAILED(pMFCreateMediaType(&t))) { release(r); return; }
        t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        HRESULT hr = r->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, t);
        release(t);
        IMFMediaType* cur = nullptr;
        if (FAILED(hr) || FAILED(r->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur))) { release(r); return; }
        UINT32 c = 0, sr = 0;
        cur->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &c);
        cur->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr);
        release(cur);
        if (c < 1 || c > 8 || sr < 4000) { release(r); return; }
        std::vector<int16_t> all;
        for (;;) {
            DWORD flags = 0; LONGLONG ts = 0;
            IMFSample* s = nullptr;
            if (FAILED(r->ReadSample((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, &ts, &s))) break;
            if (s) {
                IMFMediaBuffer* b = nullptr;
                if (SUCCEEDED(s->ConvertToContiguousBuffer(&b))) {
                    BYTE* p = nullptr; DWORD len = 0;
                    if (SUCCEEDED(b->Lock(&p, nullptr, &len))) {
                        const size_t n = len / 2;
                        const size_t o = all.size();
                        all.resize(o + n);
                        memcpy(&all[o], p, n * 2);
                        b->Unlock();
                    }
                    release(b);
                }
                release(s);
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        }
        release(r);
        if (all.empty()) return;
        // больше двух каналов — берём первые два
        const uint32_t fr = (uint32_t)(all.size() / c);
        const int oc = c >= 2 ? 2 : 1;
        int16_t* out = (int16_t*)malloc((size_t)fr * oc * 2);
        if (!out) return;
        for (uint32_t i = 0; i < fr; i++)
            for (int k = 0; k < oc; k++) out[(size_t)i * oc + k] = all[(size_t)i * c + k];
        *pcm = out; *frames = fr; *ch = oc; *rate = (int)sr;
        ok = 1;
    };
    try { if (dc_thread_test_fail()) throw 1; std::thread th(job); th.join(); }
    catch (...) { dc_thread_fail("the movie sound reader"); }   /* 15.11.2026 (E5): дорожки нет - звук ролика игры */
    if (!ok) if (const AvLib* L = av_lib()) {                /* 28.12.2026: a sound Windows cannot decode, or no Media Foundation at all */
        int16_t* p = nullptr; uint32_t n = 0; int c = 0, r = 0;
        if (L->audio(path, &p, &n, &c, &r)) {
            int16_t* out = (int16_t*)malloc((size_t)n * c * 2);      // the caller lets it go by our own free
            if (out) { memcpy(out, p, (size_t)n * c * 2); *pcm = out; *frames = n; *ch = c; *rate = r; ok = 1; }
            L->free(p);
        }
    }
    return ok;
#endif
}
