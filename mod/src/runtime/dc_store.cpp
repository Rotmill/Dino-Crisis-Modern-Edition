/* dc_store.cpp - 25.12.2026: the data of the rooms is read once, when the game starts (dc_store.h) */
#include "dc_store.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <share.h>
#else
#include "dc_win32_posix.h"
#endif

extern "C" const char* dc_mods_dir(void);
extern "C" const char* dc_room_bake_dir(void);
extern "C" const char* dc_relight_bake_dir(void);
extern "C" void dc_camcoll_dir(char* out, size_t n);
#ifdef DCME_RELEASE
/* 28.12.2026 - A RELEASE HAS NO FOLDERS WITH THE DATA OF THE ROOMS: it lies in the program (dc_pak.c), and an entry of the pack answers under the path its loader asks for. "roombake/...", "exported_rooms/..." and the
 * tuning files - from the folder the game works in. "roomedit/..." - what the package of the author has in the dev (mods\Lights): a layer under the folder of the mods, so a file of the player with the same name
 * goes first, as over that package. The maps lie packed (dc_mappack.h) and come out of it bit for bit when a loader opens one */
#include "dc_mappack.h"
extern "C" { int dc_pak_count(void); const char* dc_pak_name(int i); const unsigned char* dc_pak_data(int i, size_t* n); }
#endif

namespace {
namespace fs = std::filesystem;
using Key = fs::path::string_type;

struct Ent { fs::path path; long long mt = -1, sz = -1; char* data = nullptr; size_t n = 0; int want = 0; const unsigned char* pk = nullptr; size_t pkn = 0; };      /* pk - a packed map of the program (a release) */
/* a folder the store answers for: what is not in it - is not there. kind: 0 - every file, 1 - the tuning files beside the game */
struct Root { fs::path dir; Key key; int deep = 0, kind = 0, mods = 0; };

std::shared_mutex g_mx;                                                /* the index and the roots */
std::unordered_map<Key, Ent*> g_ix;
std::vector<Root> g_roots;
std::atomic<unsigned> g_gen{ 1 };
std::atomic<int> g_state{ 0 }, g_watch{ 0 };                           /* 0 - not started, 1 - reads, 2 - ready; g_watch: 1 - the folder of the game is watched */
std::mutex g_wmx;
std::condition_variable g_wcv;

int env_on(void) {
    static const int v = [] {
        const char* e = getenv("DC_STORE"); const int on = (e && *e == '0') ? 0 : 1;
        std::fprintf(stderr, "store: the data of the rooms is read once, when the game starts: %s (DC_STORE=0 - from the disk every time, as before)%c", on ? "on" : "off", 10);
        return on;
    }();
    return v;
}
double now_ms(void) { return (double)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() / 1000.0; }
void low(Key& k) {
#ifdef _WIN32
    for (wchar_t& c : k) c = c == L'/' ? L'\\' : (wchar_t)towlower(c);
#else
    (void)k;
#endif
}
const Key::value_type kSep = fs::path::preferred_separator;
#ifdef _WIN32
Key key_of(const fs::path& p) { std::error_code ec; fs::path a = fs::absolute(p, ec); Key k = (ec ? p : a).lexically_normal().native(); low(k); return k; }
#else
Key key_of(const fs::path& p0) {                                       /* 28.12.2026: the loaders write their paths with '\\' and in any case */
    std::string s = p0.native(); for (char& c : s) if (c == '\\') c = '/';
    const fs::path p(s); std::error_code ec; fs::path a = fs::absolute(p, ec); Key k = (ec ? p : a).lexically_normal().native();
    for (char& c : k) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return k;
}
#endif
bool has(const Key& k, const char* a) { const size_t n = strlen(a); if (k.size() < n) return false; for (size_t i = 0; i < n; i++) if ((char)k[k.size() - n + i] != a[i]) return false; return true; }
/* the files whose content is kept: the small ones the loaders read as text, and the shaders */
bool wants(const Key& k, long long sz) { return sz >= 0 && sz < (24ll << 20) && (has(k, ".json") || has(k, ".txt") || has(k, ".obj") || has(k, ".cfg") || has(k, ".dctint") || has(k, ".spv")); }
/* a tuning file beside the game: dc_*.cfg, camera_boxes.txt */
bool tuning(const Key& name) {
    static const char a[] = "dc_";
    if (name.size() > 7 && has(name, ".cfg")) { for (int i = 0; i < 3; i++) if ((char)name[(size_t)i] != a[i]) return false; return true; }
    return name.size() == 16 && has(name, "camera_boxes.txt");
}
bool covers(const Root& r, const Key& k) {
    if (k.size() <= r.key.size() || k.compare(0, r.key.size(), r.key) != 0) return false;
    const Key name = k.substr(r.key.size());
    if (!r.deep && name.find(kSep) != Key::npos) return false;
    return r.kind == 0 || tuning(name);
}
void root_add(std::vector<Root>& v, const fs::path& dir, int deep, int kind, int mods) {
    if (dir.empty()) return;
    Root r; r.dir = dir; r.deep = deep; r.kind = kind; r.mods = mods; r.key = key_of(dir); if (r.key.empty()) return;
    if (r.key.back() != kSep) r.key.push_back(kSep);
    for (const Root& q : v) if (q.key == r.key && q.kind == r.kind) return;
    v.push_back(r);
}
/* the folders - on the thread of the caller: the names come from the statics of the loaders */
void roots_mods(std::vector<Root>& v) { if (const char* m = dc_mods_dir()) { root_add(v, fs::path(m) / "rooms", 1, 0, 1); root_add(v, fs::path(m) / "collision", 0, 0, 1); } }
void roots_rest(std::vector<Root>& v) {
    if (const char* d = dc_room_bake_dir()) {
        const fs::path b(d); root_add(v, b, 0, 0, 0);
        for (const char* s : { "export", "tint", "zfight", "ao", "lamps", "light", "light_v107" }) root_add(v, b / ".." / s, 0, 0, 0);
    }
    if (const char* d = dc_relight_bake_dir()) root_add(v, d, 0, 0, 0);
    char c[600] = ""; dc_camcoll_dir(c, sizeof c); if (c[0]) { root_add(v, c, 0, 0, 0); root_add(v, fs::path(c) / ".." / "library", 0, 0, 0); }
    root_add(v, fs::current_path(), 0, 1, 0);
#ifndef DCME_RELEASE
    root_add(v, fs::current_path() / "shaders", 0, 0, 0);               /* the release has them inside the exe */
#endif
}
#ifdef DCME_RELEASE
void list_pack(const Root& r, std::unordered_map<Key, Ent*>& out) {    /* what the program has for a root */
    static const char own[] = "roomedit/"; const size_t ol = sizeof own - 1u;
    Key base = key_of(r.mods ? r.dir.parent_path() : fs::current_path()); if (base.empty()) return;
    if (base.back() != kSep) base.push_back(kSep);
    for (int i = 0, n = dc_pak_count(); i < n; i++) {
        const char* nm = dc_pak_name(i); const bool his = !strncmp(nm, own, ol); if (his != (r.mods != 0)) continue;
        Key k = base; for (const char* c = his ? nm + ol : nm; *c; c++) k.push_back(*c == '/' ? kSep : (Key::value_type)(unsigned char)*c);
        if (!covers(r, k) || has(k, ".dat") || out.count(k)) continue;      /* the rooms themselves - dc_mods.c */
        size_t pn = 0; const unsigned char* p = dc_pak_data(i, &pn); if (!p) continue;
        Ent* q = new Ent; q->path = fs::path(k); q->mt = 1;
        if (dcpk::is(p, pn)) { q->pk = p; q->pkn = pn; q->sz = (long long)dcpk::size(p); } else { q->data = (char*)p; q->n = pn; q->sz = (long long)pn; }
        out.emplace(std::move(k), q);
    }
}
#endif
/* the files of a root: name, time, size */
void list(const Root& r, std::unordered_map<Key, Ent*>& out) {
    std::error_code ec;
#ifdef DCME_RELEASE
    if (!r.mods) list_pack(r, out);                                    /* ours is what the program has; of the mods the files of the player go first */
#endif
    auto one = [&](const fs::directory_entry& e) {
        std::error_code x; if (!e.is_regular_file(x)) return;
        const Key k = key_of(e.path()); if (!covers(r, k) || out.count(k)) return;
        Ent* q = new Ent; q->path = e.path(); q->sz = (long long)e.file_size(x); q->mt = (long long)e.last_write_time(x).time_since_epoch().count(); q->want = wants(k, q->sz);
        out.emplace(k, q);
    };
    if (r.deep) { for (fs::recursive_directory_iterator i(r.dir, fs::directory_options::skip_permission_denied, ec), z; !ec && i != z; i.increment(ec)) one(*i); }
    else for (fs::directory_iterator i(r.dir, fs::directory_options::skip_permission_denied, ec), z; !ec && i != z; i.increment(ec)) one(*i);
#ifdef DCME_RELEASE
    if (r.mods) list_pack(r, out);
#endif
}
FILE* open_path(const fs::path& p) {
#ifdef _WIN32
    return _wfsopen(p.c_str(), L"rb", _SH_DENYNO);
#else
    return fopen(p.c_str(), "rb");
#endif
}
void read_one(Ent* q) {
    FILE* f = open_path(q->path); if (!f) return;
    char* b = (char*)malloc((size_t)q->sz + 1u); size_t n = b ? fread(b, 1, (size_t)q->sz, f) : 0u; fclose(f);
    if (b) { b[n] = 0; q->data = b; q->n = n; }
}
void read_all(const std::vector<Ent*>& v) {
    std::atomic<size_t> at{ 0 }; const unsigned hw = std::thread::hardware_concurrency(); const int nt = (int)(hw < 4u ? 2u : hw > 12u ? 8u : hw - 2u);
    auto run = [&] { for (size_t i; (i = at.fetch_add(1)) < v.size();) read_one(v[i]); };
    std::vector<std::thread> t; for (int i = 1; i < nt && (size_t)i * 8u < v.size(); i++) { try { t.emplace_back(run); } catch (...) { break; } }
    run(); for (std::thread& q : t) q.join();
}
/* the folders again: what is new or changed is read, what is gone goes; the content given before stays in the memory (a loader may hold it). mods: 1 - the roots r are those of the mods, the others
 * stay as they are, 0 - the others, 2 - all. How many files changed; *left - how many could not be read now (being written) */
int rescan(const std::vector<Root>& r, int mods, int* left) {
    std::unordered_map<Key, Ent*> now; for (const Root& q : r) list(q, now);
    std::vector<Ent*> rd; int n = 0;
    { std::shared_lock<std::shared_mutex> lk(g_mx);
      for (auto& kv : now) {
          const auto it = g_ix.find(kv.first);
          if (it != g_ix.end() && it->second->mt == kv.second->mt && it->second->sz == kv.second->sz && (it->second->data || !kv.second->want)) { kv.second->data = it->second->data; kv.second->n = it->second->n; }
          else { n++; if (kv.second->want) rd.push_back(kv.second); }
      } }
    read_all(rd);
    if (left) { *left = 0; for (const Ent* q : rd) *left += !q->data; }
    std::unique_lock<std::shared_mutex> lk(g_mx);
    std::vector<Root> all; for (const Root& q : g_roots) if (mods != 2 && q.mods != mods) all.push_back(q);
    const size_t kept = all.size(); all.insert(all.end(), r.begin(), r.end());
    for (auto& kv : g_ix) {
        if (now.count(kv.first)) continue;
        int keep = 0; for (size_t i = 0; i < kept && !keep; i++) keep = covers(all[i], kv.first);
        if (keep) now.emplace(kv.first, kv.second); else n++;
    }
    g_ix.swap(now); g_roots.swap(all);
    return n;
}
void ready(void) {
    if (g_state.load(std::memory_order_acquire) == 2) return;
    dc_store_start();
    std::unique_lock<std::mutex> lk(g_wmx); g_wcv.wait(lk, [] { return g_state.load() == 2; });
}
#if defined(_WIN32) && !defined(DCME_RELEASE)
/* RoomBake and the folder of the game (the studio and the tools write there while the game runs): the thread sleeps till the system tells of a change (the mods have a watcher of their own, dc_mods.c) */
void watch(const std::string& bake) {
    struct W { HANDLE h = INVALID_HANDLE_VALUE; OVERLAPPED o = {}; BOOL sub = FALSE; int kind = 0; DWORD buf[8192]; }; static W w[3]; int n = 0;
    auto add = [&](const fs::path& d, BOOL sub, int kind) {
        if (d.empty() || n >= 3) return;
        W& q = w[n]; q.h = CreateFileW(d.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        if (q.h == INVALID_HANDLE_VALUE) return;
        q.sub = sub; q.kind = kind; q.o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr); n++;
    };
    if (!bake.empty()) add(fs::path(bake) / "..", TRUE, 0);
    add(fs::current_path(), FALSE, 1);
    auto arm = [&](W& q) { ResetEvent(q.o.hEvent); return ReadDirectoryChangesW(q.h, q.buf, sizeof q.buf, q.sub, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE, nullptr, &q.o, nullptr); };
    HANDLE ev[3]; for (int i = 0; i < n; i++) { if (!arm(w[i])) return; ev[i] = w[i].o.hEvent; if (w[i].kind == 1) g_watch.store(1); }
    ULONGLONG last = 0; int pend = 0;
    while (n) {
        const DWORD r = WaitForMultipleObjects((DWORD)n, ev, FALSE, pend ? 300 : INFINITE);
        if (pend && GetTickCount64() - last >= 600u) {                 /* quiet for 0.6 s */
            std::vector<Root> r; { std::shared_lock<std::shared_mutex> lk(g_mx); for (const Root& q : g_roots) if (!q.mods) r.push_back(q); }
            int left = 0; const int k = rescan(r, 0, &left); pend = left > 0; last = GetTickCount64();      /* one that is being written - once more */
            if (k) { g_gen.fetch_add(1); std::fprintf(stderr, "store: %d file(s) of the rooms' data changed while the game runs - read again%c", k, 10); }
        }
        if (r == WAIT_TIMEOUT) continue;
        if (r >= WAIT_OBJECT_0 + (DWORD)n) return;
        W& q = w[r - WAIT_OBJECT_0]; DWORD got = 0; if (!GetOverlappedResult(q.h, &q.o, &got, FALSE)) return;
        int hit = got == 0;
        for (const uint8_t* p = (const uint8_t*)q.buf; got && !hit;) {
            const FILE_NOTIFY_INFORMATION* f = (const FILE_NOTIFY_INFORMATION*)p; Key k(f->FileName, f->FileNameLength / sizeof(WCHAR)); low(k);
            if (q.kind == 1 ? tuning(k) : (wants(k, 0) || has(k, ".dclm") || has(k, ".dcao") || has(k, ".dcll"))) hit = 1;
            if (!f->NextEntryOffset) break; p += f->NextEntryOffset;
        }
        if (hit) { pend = 1; last = GetTickCount64(); }
        if (!arm(q)) return;
    }
}
#endif
void first(std::vector<Root> r, std::string bake) {
    const double t0 = now_ms(); int n = 0; double mb = 0.0; size_t nread = 0;
    rescan(r, 2, nullptr);
    { std::shared_lock<std::shared_mutex> lk(g_mx); for (auto& kv : g_ix) { n++; if (kv.second->data) { nread++; mb += (double)kv.second->n / 1048576.0; } } }
    const double t1 = now_ms();
    { std::lock_guard<std::mutex> lk(g_wmx); g_state.store(2, std::memory_order_release); }
    g_wcv.notify_all();
    std::fprintf(stderr, "store: read once at the start - %d files of the rooms' data (%.1f MB), %d more known by name (the light maps, the baked AO), %.0f ms%c", (int)nread, mb, n - (int)nread, t1 - t0, 10);
#if defined(_WIN32) && !defined(DCME_RELEASE)
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); watch(bake); g_watch.store(0);
#else
    (void)bake;
#endif
}
}      /* namespace */

struct DcSF { const char* p = nullptr; size_t n = 0, i = 0; int text = 0; FILE* f = nullptr; char* own = nullptr; };      /* own - came out of a packed map: its place in the memory goes with it */

extern "C" {
void dc_store_start(void) {
    if (!env_on()) return;
    int z = 0; if (!g_state.compare_exchange_strong(z, 1)) return;
    std::vector<Root> r; roots_mods(r); roots_rest(r); const char* b = dc_room_bake_dir(); const std::string bake = b ? b : "";
    std::thread(first, std::move(r), bake).detach();
}
void dc_store_wait(void) { if (env_on()) ready(); }
int dc_store_on(void) { return env_on(); }
int dc_store_started(void) { return env_on() && g_state.load() != 0; }
int dc_store_watches(void) { return !env_on() || g_watch.load(std::memory_order_relaxed); }      /* DC_STORE=0: dc_store_gen() is the clock */
void dc_store_mods_changed(void) {
    if (!env_on() || g_state.load() == 0) return;
    ready(); std::vector<Root> r; roots_mods(r); const int k = rescan(r, 1, nullptr);
    if (k) { g_gen.fetch_add(1); std::fprintf(stderr, "store: the folder of the mods changed - %d file(s) read again%c", k, 10); }
}
void dc_store_touch(const char* path) {
    if (!path || !*path || !env_on() || g_state.load() != 2) return;
    const fs::path p(path); const Key k = key_of(p); std::error_code ec;
    { std::shared_lock<std::shared_mutex> lk(g_mx); bool in = false; for (const Root& r : g_roots) in = in || covers(r, k); if (!in) return; }
    Ent* q = nullptr; const fs::directory_entry e(p, ec);
    if (!ec && e.is_regular_file(ec)) { q = new Ent; q->path = p; q->sz = (long long)e.file_size(ec); q->mt = (long long)e.last_write_time(ec).time_since_epoch().count(); q->want = wants(k, q->sz); if (q->want) read_one(q); }
    { std::unique_lock<std::shared_mutex> lk(g_mx); if (q) g_ix[k] = q; else g_ix.erase(k); }
    g_gen.fetch_add(1);
}
unsigned dc_store_gen(void) {
    if (env_on()) return g_gen.load(std::memory_order_relaxed);
    return (unsigned)(now_ms() / 1000.0);                              /* as before: a look once a second */
}
int dc_store_stat(const char* path, long long* mt, long long* sz) {
    if (mt) *mt = -1; if (sz) *sz = -1;
    if (!path || !*path) return 0;
    if (env_on()) {
        ready(); const Key k = key_of(fs::path(path)); std::shared_lock<std::shared_mutex> lk(g_mx);
        const auto it = g_ix.find(k); if (it != g_ix.end()) { if (mt) *mt = it->second->mt; if (sz) *sz = it->second->sz; return 1; }
        for (const Root& r : g_roots) if (covers(r, k)) return 0;
    }
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fa) || (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    if (mt) *mt = (long long)(((unsigned long long)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime);
    if (sz) *sz = (long long)(((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow);
    return 1;
}
int dc_store_any(const char* pattern) {
    const char* s = pattern ? strchr(pattern, '*') : nullptr;
    if (!s || !env_on()) return 1;
    ready(); const Key a = key_of(fs::path(std::string(pattern, s))), z = [&] { Key q = fs::path(std::string(s + 1)).native(); low(q); return q; }();
    std::shared_lock<std::shared_mutex> lk(g_mx); bool in = false; for (const Root& r : g_roots) in = in || covers(r, a);
    if (!in) return 1;
    for (auto& kv : g_ix) if (kv.first.size() >= a.size() + z.size() && !kv.first.compare(0, a.size(), a) && !kv.first.compare(kv.first.size() - z.size(), z.size(), z)) return 1;
    return 0;
}
DcSF* dc_sf_open(const char* path, const char* mode) {
    if (!path || !*path) return nullptr;
    const int text = !(mode && strchr(mode, 'b'));
    if (env_on()) {
        ready(); const Key k = key_of(fs::path(path)); std::shared_lock<std::shared_mutex> lk(g_mx);
        const auto it = g_ix.find(k);
        if (it != g_ix.end() && it->second->data) { DcSF* s = new DcSF; s->p = it->second->data; s->n = it->second->n; s->text = text; return s; }
#ifdef DCME_RELEASE
        if (it != g_ix.end() && it->second->pk) {
            const Ent* e = it->second; lk.unlock();                    /* an entry is never taken away */
            const unsigned hw = std::thread::hardware_concurrency(); const int nt = hw < 4u ? 2 : hw >= 8u ? 4 : (int)hw / 2;
            char* b = (char*)malloc((size_t)e->sz + 1u);
            if (!b || !dcpk::unpack(e->pk, e->pkn, (uint8_t*)b, nt)) { free(b); std::fprintf(stderr, "store: %s - the map of the program cannot be unpacked%c", path, 10); return nullptr; }
            b[e->sz] = 0; DcSF* s = new DcSF; s->p = s->own = b; s->n = (size_t)e->sz; s->text = text; return s;
        }
#endif
        if (it == g_ix.end()) for (const Root& r : g_roots) if (covers(r, k)) return nullptr;
    }
    FILE* f = fopen(path, mode); if (!f) return nullptr;
    DcSF* s = new DcSF; s->f = f; return s;
}
char* dc_sf_gets(char* b, int cap, DcSF* f) {
    if (!f || !b || cap < 1) return nullptr;
    if (f->f) return fgets(b, cap, f->f);
    if (f->i >= f->n) return nullptr;
    int o = 0;
    while (o < cap - 1 && f->i < f->n) {
        const char c = f->p[f->i++];
        if (f->text && c == '\r' && f->i < f->n && f->p[f->i] == '\n') continue;
        b[o++] = c; if (c == '\n') break;
    }
    b[o] = 0; return b;
}
size_t dc_sf_read(void* d, size_t size, size_t n, DcSF* f) {
    if (!f || !d || !size) return 0;
    if (f->f) return fread(d, size, n, f->f);
    const size_t have = (f->n - f->i) / size, k = n < have ? n : have; memcpy(d, f->p + f->i, k * size); f->i += k * size; return k;
}
int dc_sf_seek(DcSF* f, long o, int whence) {
    if (!f) return -1;
    if (f->f) return fseek(f->f, o, whence);
    const long long a = (whence == SEEK_SET ? 0ll : whence == SEEK_CUR ? (long long)f->i : (long long)f->n) + o; if (a < 0 || a > (long long)f->n) return -1;
    f->i = (size_t)a; return 0;
}
long dc_sf_tell(DcSF* f) { return !f ? -1L : f->f ? ftell(f->f) : (long)f->i; }
void dc_sf_close(DcSF* f) { if (!f) return; if (f->f) fclose(f->f); free(f->own); delete f; }
int dc_arm_files(void) { static const int v = [] { const char* e = getenv("DC_ARM_FILES"); return e && *e == '1' ? 1 : 0; }(); return v; }
}
