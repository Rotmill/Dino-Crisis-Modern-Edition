/* dc_ra.cpp - RetroAchievements for Dino Crisis ME (13.12.2026).
 *
 * The player asked for RetroAchievements support in Dino Crisis ME (Project-Veronica, a recompiled RE CVX, has it).
 * Since December 2026 RetroAchievements lets recompiled ports use the original game's achievement set in
 * Casual (softcore) without any approval; Hardcore is not open to such ports, so it is off here
 * (rc_client_set_hardcore_enabled 0). Nothing of the game is limited while signed in (his word: cheats, quick saves and
 * every option work as usual).
 *
 * How: rcheevos 12.5.0 (MIT, runtime/rcheevos) checks the official Dino Crisis set itself. Our game runs the original code
 * on the PS1's own RAM (memory.c), so the set's addresses are the PS1's: 0x000000-0x1FFFFF main RAM, 0x200000-0x2003FF
 * the scratchpad (rcheevos consoleinfo.c, RC_CONSOLE_PLAYSTATION). The set is found by the disc's hash, the way emulators
 * find it (the boot file of SYSTEM.CNF and its bytes); a disc RetroAchievements does not know - "THE OTHER DISCS" below.
 *
 * The password is never stored: after the sign-in the game keeps only the login token (data\dc_ra.cfg), as emulators do.
 * The sign-in window is a plain Windows dialog (its texts in English, as the game's other service windows).
 * HTTP: WinHTTP on worker threads; the answers go to rcheevos on the game's thread (dc_ra_vblank / dc_ra_pump), so
 * rcheevos is only ever called from one thread. A quickload starts the achievements' state over (rc_client_reset): the
 * memory jumped, and a half-met condition must not carry across it.
 * DC_RA=0 - off entirely (no network at all).
 *
 * 13.12.2026 evening - THE CARDS (the player: "I did not see any achievement pop up"; "the set already comes with the icons,
 * the texts and so on, you only need to sort out how they are shown - in an emulator it all works"). rcheevos only raises
 * events with the set's data (the badge picture's address, the name, the description, the points, the rarity, the type);
 * every emulator draws its own cards. Before, an unlock here was one short yellow line at the top left. Now the cards
 * emulators show, filled with that data: an unlock slides in at the top left (the player: "from the left corner"; under the
 * frame counter and the toasts) - the badge, the name, the description, the points, "Unlocked by N% of players", the type
 * tag of the RetroAchievements site; the set's start (the game's icon, N of M achievements and points), the sign-in (the
 * avatar), the whole set unlocked; at the bottom right the progress of a measured achievement and the badges of the
 * challenges under way. The leaderboards' cards and trackers are here too, but rcheevos runs leaderboards only in Hardcore
 * (rc_client_activate_leaderboards), so in our Casual they never come.
 * The pictures come from the server's addresses over the same HTTP (a worker of their own, so they never hold back an
 * unlock), PNG decoded by stb_image (public domain, a private static copy from texpacks' deps); the text is the interface
 * font (dc_font_line_cov - no glyph cache, the game's own text is not touched). A card is composed on the game's thread
 * into one picture and drawn by dc_ra_overlay_draw on every present path (dbg_present, the present job, the frames between
 * ticks) in window pixels, so it is sharp at any size. ra.notify Off - no cards (the status lines stay lines, as before).
 * DC_RA_HOST=<http://host:port> - another server (the tests' local stand-in); DC_RA_CARDS=0 - the lines as before.
 * Linux (the same evening): libcurl loaded at run time (libcurl.so.4), the sign-in window by zenity or kdialog.
 */
#include "dc_ra.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <SDL.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#define DC_RA_HAVE 1
#define DC_RA_OS "Windows"
#elif defined(__linux__)
#include <dlfcn.h>
#include <unistd.h>
#define DC_RA_HAVE 1
#define DC_RA_OS "Linux"
#else
#define DC_RA_HAVE 0
#endif

#if DC_RA_HAVE
#include "rc_client.h"
#include "rc_consoles.h"
#include "rc_error.h"
/* the badges are PNG: stb_image of the texture pack import's deps (public domain), our own static copy - nothing shared */
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_FAILURE_STRINGS
#include "../texpacks/deps/stb/stb_image.h"
#include "dc_ra_maps.h"                                        /* 28.12.2026: where another disc keeps the variables of the set */
#endif

extern "C" void dc_osd(const char* fmt, ...);
extern "C" void dc_osd_ms(unsigned ms, const char* text);      /* main.cpp: a line held ms */
extern "C" int dc_font_ready(void);
extern "C" float dc_font_line_cov(const char* utf8, float px, float x0, int baseline, float* cov, int w, int h);
extern "C" void dc_font_vmetrics(float px, float* asc, float* desc);
extern "C" int dc_topleft_taken_px(int oh);                    /* main.cpp: the frame counter and the toasts - the cards go under */
extern int g_dc_ren_gen;                                       /* main.cpp: the output device was reset - textures again */

/* the version RetroAchievements sees in the User-Agent: numeric and growing with each release (rc_client wiki) */
#define DC_RA_CLIENT_VERSION "1.09"

static int s_notify = 1;   /* ra.notify */

extern "C" float dc_ra_notify_get(void) { return (float)s_notify; }

#if !DC_RA_HAVE

extern "C" void dc_ra_notify_set(float v) { s_notify = v >= 0.5f; }
extern "C" void dc_ra_init(const char*) { std::fprintf(stderr, "ra: RetroAchievements are not in this build\n"); }
extern "C" void dc_ra_vblank(void) {}
extern "C" void dc_ra_pump(void) {}
extern "C" int dc_ra_signed_in(void) { return 0; }
extern "C" int dc_ra_enabled(void) { return 0; }
extern "C" void dc_ra_account_action(void) { dc_osd("RetroAchievements: not in this build"); }
extern "C" void dc_ra_overlay_draw(SDL_Renderer*) {}

#else

extern "C" uint8_t* memory_get_ram_ptr(void);
extern "C" uint8_t* memory_get_scratchpad_ptr(void);
#if defined(_WIN32)
extern "C" void* dc_window_hwnd(void);                         /* main.cpp: the game window, the owner of the dialog */
#endif
extern "C" int g_savestate_loads;                              /* savestate.c */

namespace {

rc_client_t* s_client = nullptr;
std::string s_disc;              /* UTF-8 */
std::string s_ua;
std::string s_cfg_user, s_cfg_token;
Uint32 s_last_vb = 0, s_last_idle = 0, s_retry_at = 0;
int s_loads_seen = -1;
int s_login_busy = 0;

void wipe(void* p, size_t n) {
    volatile unsigned char* v = (volatile unsigned char*)p;
    while (n--) *v++ = 0;
}

/* ---------------- the token file (data\dc_ra.cfg): user=, token= - never the password ---------------- */
const char* kCfg = "dc_ra.cfg";

void cfg_read() {
    s_cfg_user.clear(); s_cfg_token.clear();
    FILE* f = std::fopen(kCfg, "rb");
    if (!f) return;
    char line[512];
    while (std::fgets(line, sizeof line, f)) {
        size_t n = std::strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0;
        if (!std::strncmp(line, "user=", 5)) s_cfg_user = line + 5;
        else if (!std::strncmp(line, "token=", 6)) s_cfg_token = line + 6;
    }
    std::fclose(f);
    if (s_cfg_user.empty()) s_cfg_token.clear();
}
void cfg_write(const char* user, const char* token) {
    const std::string tmp = std::string(kCfg) + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) { std::fprintf(stderr, "ra: cannot write %s\n", kCfg); return; }
    std::fprintf(f, "# RetroAchievements sign-in of Dino Crisis ME: the login token, not the password\nuser=%s\ntoken=%s\n",
                 user, token);
    std::fclose(f);
#if defined(_WIN32)
    MoveFileExA(tmp.c_str(), kCfg, MOVEFILE_REPLACE_EXISTING);
#else
    std::rename(tmp.c_str(), kCfg);
#endif
    s_cfg_user = user; s_cfg_token = token;
}
void cfg_clear() {
    std::remove(kCfg);
    s_cfg_token.clear();
}

void osd_long(unsigned ms, const char* fmt, ...) {
    char t[512];
    va_list ap; va_start(ap, fmt); std::vsnprintf(t, sizeof t, fmt, ap); va_end(ap);
    dc_osd_ms(ms, t);
}

std::string fmt(const char* f, ...) {
    char t[1024];
    va_list ap; va_start(ap, f); std::vsnprintf(t, sizeof t, f, ap); va_end(ap);
    return t;
}

#if defined(_WIN32)
std::wstring wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, NULL, 0);
    std::wstring w(n > 0 ? (size_t)(n - 1) : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    return w;
}
std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    std::string s(n > 0 ? (size_t)(n - 1) : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, NULL, NULL);
    return s;
}
#endif

/* ---------------- 28.12.2026: THE OTHER DISCS ----------------
 * The player: "I thought we could fit those achievements to the other versions of the game ourselves, locally ... let them all be in English, and that is it. But let them work."
 * The Dino Crisis set of RetroAchievements is linked to two discs (USA v1.0 and the Russian one of Paradox); the server does not know the others. On such a disc the same set is asked for by the hash of
 * the USA v1.0 disc and rcheevos checks it as it is; the memory it reads is taken from where this disc keeps the same variables (dc_ra_maps.h). What is earned stays on this PC, in data\dc_ra_local.cfg:
 * nothing but the sign-in, the set and its pictures is asked of the server - no session, no presence, no unlock (local_answer gives those answers itself), so nothing is counted there under the name of
 * another disc. A disc the server knows works as before, into the player's profile. DC_RA_LOCAL=0 - no achievements on the other discs, as before */
const char* const kSetDisc = "a594e06a07a00075c76dacf25a17d0cb";      /* USA v1.0 as RetroAchievements hashes a disc: the boot file's name and bytes */
const char* const kMine = "dc_ra_local.cfg";
int s_local = 0, s_local_ask = 0;             /* 1 - the set of USA v1.0 on another disc; 1 - it has to be asked for */
std::map<uint32_t, long long> s_mine;         /* what is earned on this PC: the achievement and when */
std::vector<uint32_t> s_core;                 /* the achievements of the set */
uint32_t s_score[2] = { 0, 0 };               /* the player's points at the sign-in: they do not change here */

const RaDisc* ra_here() {
    static const RaDisc* d = nullptr; static int asked = 0;
    if (!asked) {
        asked = 1;
        const char* e = SDL_getenv("DC_RA_LOCAL");
        const int32_t key = (int32_t)(kRaAnchorHere - kRaAnchorUsa11);
        if (!(e && *e == '0')) for (const RaDisc& x : kRaDiscs) if (x.key == key) d = &x;
        std::fprintf(stderr, "ra: a disc the server does not know takes the set of USA v1.0, kept on this PC: %s (the variables of this disc %+d from USA v1.1: %s)\n", d ? "on" : "off", (int)key, d ? d->discs : "no table");
    }
    return d;
}
/* the set's address -> this disc's; n - how many bytes from it go together */
uint32_t ra_at(uint32_t a, uint32_t* n) {
    const RaDisc* d = s_local ? ra_here() : nullptr;
    if (d) for (int i = 0; i < d->n; i++) {
        const RaPiece& p = d->p[i];
        if (a >= p.from && a < p.to) { if (*n > p.to - a) *n = p.to - a; return a + (uint32_t)p.by; }
        if (a < p.from && *n > p.from - a) *n = p.from - a;
    }
    return a;
}
void mine_read() {
    s_mine.clear();
    FILE* f = std::fopen(kMine, "rb");
    if (!f) return;
    char line[256]; unsigned id = 0; long long t = 0;
    while (std::fgets(line, sizeof line, f)) if (line[0] != '#' && std::sscanf(line, "%u=%lld", &id, &t) == 2 && id) s_mine[id] = t;
    std::fclose(f);
}
void mine_write() {
    const std::string tmp = std::string(kMine) + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) { std::fprintf(stderr, "ra: cannot write %s\n", kMine); return; }
    std::fprintf(f, "# Dino Crisis ME: the achievements earned on this PC with a disc RetroAchievements does not know (its number = when). A line taken out can be earned again\n");
    for (const auto& m : s_mine) std::fprintf(f, "%u=%lld\n", m.first, m.second);
    std::fclose(f);
#if defined(_WIN32)
    MoveFileExA(tmp.c_str(), kMine, MOVEFILE_REPLACE_EXISTING);
#else
    std::rename(tmp.c_str(), kMine);
#endif
}

/* ---------------- the PS1's memory as RetroAchievements addresses it ---------------- */
uint32_t RC_CCONV ra_read(uint32_t address, uint8_t* buffer, uint32_t num_bytes, rc_client_t*) {
    uint8_t* ram = memory_get_ram_ptr();
    uint8_t* sp = memory_get_scratchpad_ptr();
    uint32_t done = 0;
    while (done < num_bytes) {
        const uint32_t a = address + done;
        uint32_t k;
        if (a < 0x200000u && ram) {
            k = num_bytes - done; if (k > 0x200000u - a) k = 0x200000u - a;
            const uint32_t here = ra_at(a, &k);
            std::memcpy(buffer + done, ram + here, k);
        } else if (a >= 0x200000u && a < 0x200400u && sp) {
            k = num_bytes - done; if (k > 0x200400u - a) k = 0x200400u - a;
            std::memcpy(buffer + done, sp + (a - 0x200000u), k);
        } else {
            break;
        }
        done += k;
    }
    return done;
}

/* ---------------- HTTP: the server's requests on one worker, the pictures on another ---------------- */
struct Req { std::string url, post, ctype; rc_client_server_callback_t cb; void* data; int img; };
struct Done {
    rc_client_server_callback_t cb = nullptr; void* data = nullptr; int status = 0; std::string body;
    int img = 0; std::string url; int w = 0, h = 0; std::vector<uint8_t> rgba;
};
struct Queue { std::deque<Req> q; std::condition_variable cv; bool on = false; };
std::mutex s_mx;
Queue s_qs, s_qi;                /* the server's requests; the pictures (badges, the game's icon, the avatar) */
std::deque<Done> s_done;

#if defined(_WIN32)
HINTERNET s_session = NULL;
std::once_flag s_session_once;

int http_do(const Req& r, std::string& body) {
    std::call_once(s_session_once, [] {
        s_session = WinHttpOpen(wide(s_ua).c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
        if (s_session) WinHttpSetTimeouts(s_session, 10000, 10000, 15000, 30000);
    });
    if (!s_session) return RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    const std::wstring url = wide(r.url);
    URL_COMPONENTS uc; ZeroMemory(&uc, sizeof uc); uc.dwStructSize = sizeof uc;
    static thread_local wchar_t host[256], path[2048], extra[8192];
    host[0] = path[0] = extra[0] = 0;
    uc.lpszHostName = host; uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2047;
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 8191;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    const std::wstring object = std::wstring(path) + extra;
    HINTERNET con = WinHttpConnect(s_session, host, uc.nPort, 0);
    if (!con) return RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    const bool post = !r.post.empty();
    HINTERNET req = WinHttpOpenRequest(con, post ? L"POST" : L"GET", object.c_str(), NULL, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    int status = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    if (req) {
        std::wstring hdr;
        if (post) hdr = L"Content-Type: " + wide(r.ctype.empty() ? std::string("application/x-www-form-urlencoded") : r.ctype) + L"\r\n";
        BOOL ok = WinHttpSendRequest(req, hdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdr.c_str(),
                                     hdr.empty() ? 0 : (DWORD)-1L,
                                     post ? (LPVOID)r.post.data() : WINHTTP_NO_REQUEST_DATA,
                                     post ? (DWORD)r.post.size() : 0, post ? (DWORD)r.post.size() : 0, 0);
        if (ok) ok = WinHttpReceiveResponse(req, NULL);
        if (ok) {
            DWORD code = 0, sz = sizeof code;
            WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                &code, &sz, WINHTTP_NO_HEADER_INDEX);
            for (;;) {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(req, &avail) || avail == 0) break;
                const size_t old = body.size();
                body.resize(old + avail);
                DWORD got = 0;
                if (!WinHttpReadData(req, &body[old], avail, &got)) { body.resize(old); break; }
                body.resize(old + got);
                if (!got || body.size() > (16u << 20)) break;
            }
            status = (int)code;
        }
        WinHttpCloseHandle(req);
    }
    WinHttpCloseHandle(con);
    return status;
}
#else
/* Linux: libcurl, loaded at run time (libcurl.so.4 - on every desktop distribution and on SteamOS); the build needs no
 * curl headers. Only the stable C entry points and option numbers of curl.h. */
typedef void CURL;
struct curl_slist;
struct Curl {
    void* lib = nullptr;
    int (*global_init)(long) = nullptr;
    CURL* (*easy_init)(void) = nullptr;
    int (*easy_setopt)(CURL*, int, ...) = nullptr;
    int (*easy_perform)(CURL*) = nullptr;
    int (*easy_getinfo)(CURL*, int, ...) = nullptr;
    void (*easy_cleanup)(CURL*) = nullptr;
    curl_slist* (*slist_append)(curl_slist*, const char*) = nullptr;
    void (*slist_free_all)(curl_slist*) = nullptr;
} s_curl;
enum { CU_WRITEDATA = 10001, CU_URL = 10002, CU_POSTFIELDS = 10015, CU_USERAGENT = 10018, CU_HTTPHEADER = 10023,
       CU_ACCEPT_ENCODING = 10102, CU_WRITEFUNCTION = 20011, CU_TIMEOUT = 13, CU_FOLLOWLOCATION = 52,
       CU_POSTFIELDSIZE = 60, CU_CONNECTTIMEOUT = 78, CU_NOSIGNAL = 99, CU_INFO_RESPONSE_CODE = 0x200002 };

bool curl_load() {
    static const char* names[] = { "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so" };
    for (const char* n : names) {
        void* h = dlopen(n, RTLD_NOW | RTLD_LOCAL);
        if (!h) continue;
        Curl c;
        c.lib = h;
        c.global_init = (int (*)(long))dlsym(h, "curl_global_init");
        c.easy_init = (CURL * (*)(void))dlsym(h, "curl_easy_init");
        c.easy_setopt = (int (*)(CURL*, int, ...))dlsym(h, "curl_easy_setopt");
        c.easy_perform = (int (*)(CURL*))dlsym(h, "curl_easy_perform");
        c.easy_getinfo = (int (*)(CURL*, int, ...))dlsym(h, "curl_easy_getinfo");
        c.easy_cleanup = (void (*)(CURL*))dlsym(h, "curl_easy_cleanup");
        c.slist_append = (curl_slist * (*)(curl_slist*, const char*))dlsym(h, "curl_slist_append");
        c.slist_free_all = (void (*)(curl_slist*))dlsym(h, "curl_slist_free_all");
        if (c.global_init && c.easy_init && c.easy_setopt && c.easy_perform && c.easy_getinfo && c.easy_cleanup &&
            c.slist_append && c.slist_free_all) {
            if (c.global_init(3 /* CURL_GLOBAL_DEFAULT */) == 0) {
                s_curl = c;
                std::fprintf(stderr, "ra: HTTP through %s\n", n);
                return true;
            }
        }
        dlclose(h);
    }
    return false;
}

size_t curl_body(char* p, size_t sz, size_t n, void* ud) {
    std::string* s = (std::string*)ud;
    if (s->size() + sz * n > (16u << 20)) return 0;
    s->append(p, sz * n);
    return sz * n;
}

int http_do(const Req& r, std::string& body) {
    if (!s_curl.lib) return RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    CURL* c = s_curl.easy_init();
    if (!c) return RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    curl_slist* hdr = nullptr;
    s_curl.easy_setopt(c, CU_URL, r.url.c_str());
    s_curl.easy_setopt(c, CU_USERAGENT, s_ua.c_str());
    s_curl.easy_setopt(c, CU_NOSIGNAL, 1L);
    s_curl.easy_setopt(c, CU_CONNECTTIMEOUT, 10L);
    s_curl.easy_setopt(c, CU_TIMEOUT, 30L);
    s_curl.easy_setopt(c, CU_FOLLOWLOCATION, 1L);
    s_curl.easy_setopt(c, CU_ACCEPT_ENCODING, "");
    s_curl.easy_setopt(c, CU_WRITEFUNCTION, &curl_body);
    s_curl.easy_setopt(c, CU_WRITEDATA, (void*)&body);
    if (!r.post.empty()) {
        const std::string ct = "Content-Type: " + (r.ctype.empty() ? std::string("application/x-www-form-urlencoded") : r.ctype);
        hdr = s_curl.slist_append(hdr, ct.c_str());
        s_curl.easy_setopt(c, CU_HTTPHEADER, hdr);
        s_curl.easy_setopt(c, CU_POSTFIELDSIZE, (long)r.post.size());
        s_curl.easy_setopt(c, CU_POSTFIELDS, r.post.c_str());
    }
    int status = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    if (s_curl.easy_perform(c) == 0) {
        long code = 0;
        s_curl.easy_getinfo(c, CU_INFO_RESPONSE_CODE, &code);
        status = (int)code;
    }
    s_curl.easy_cleanup(c);
    if (hdr) s_curl.slist_free_all(hdr);
    return status;
}
#endif

void worker(Queue* Q) {
    for (;;) {
        Req r;
        {
            std::unique_lock<std::mutex> lk(s_mx);
            Q->cv.wait(lk, [Q] { return !Q->q.empty(); });
            r = std::move(Q->q.front());
            Q->q.pop_front();
        }
        std::string body;
        const int st = http_do(r, body);
        if (!r.post.empty()) wipe(&r.post[0], r.post.size());   /* a sign-in carries the password */
        Done d;
        d.cb = r.cb; d.data = r.data; d.status = st; d.img = r.img; d.url = r.url;
        if (r.img) {
            int w = 0, h = 0, n = 0;
            unsigned char* px = (st == 200 && !body.empty())
                ? stbi_load_from_memory((const stbi_uc*)body.data(), (int)body.size(), &w, &h, &n, 4) : nullptr;
            if (px && w > 0 && h > 0 && w <= 1024 && h <= 1024) {
                d.w = w; d.h = h;
                d.rgba.assign(px, px + (size_t)w * (size_t)h * 4u);
            }
            if (px) stbi_image_free(px);
        } else {
            d.body = std::move(body);
        }
        std::lock_guard<std::mutex> lk(s_mx);
        s_done.push_back(std::move(d));
    }
}

void enqueue(Queue& Q, Req&& r, bool front) {
    {
        std::lock_guard<std::mutex> lk(s_mx);
        if (front) Q.q.push_front(std::move(r)); else Q.q.push_back(std::move(r));
        if (!Q.on) { Q.on = true; std::thread(worker, &Q).detach(); }
    }
    Q.cv.notify_one();
}

std::string param(const std::string& s, const char* k) {       /* k - "r=": its value in the fields of a request */
    const size_t n = std::strlen(k);
    for (size_t p = s.find(k); p != std::string::npos; p = s.find(k, p + n))
        if (p == 0 || s[p - 1] == '&' || s[p - 1] == '?') { const size_t e = s.find('&', p + n); return s.substr(p + n, e == std::string::npos ? e : e - p - n); }
    return std::string();
}
/* a disc the server does not know: what is about the player's progress is answered here, from dc_ra_local.cfg, and never sent */
bool local_answer(const Req& r) {
    std::string api = param(r.post, "r="); if (api.empty()) api = param(r.url, "r=");
    if (api == "login2" || api == "achievementsets" || api == "gameid" || api == "patch") return false;
    std::string b = "{\"Success\":true}";
    if (api == "startsession") {
        b = "{\"Success\":true,\"HardcoreUnlocks\":[],\"Unlocks\":["; int n = 0;
        for (const auto& m : s_mine) b += fmt("%s{\"ID\":%u,\"When\":%lld}", n++ ? "," : "", m.first, m.second);
        b += fmt("],\"ServerNow\":%lld}", (long long)std::time(nullptr));
    } else if (api == "awardachievement") {
        const uint32_t id = (uint32_t)std::strtoul(param(r.post, "a=").c_str(), nullptr, 10); unsigned left = 0;
        if (id) { s_mine[id] = (long long)std::time(nullptr); mine_write(); }
        for (uint32_t c : s_core) if (!s_mine.count(c)) left++;
        b = fmt("{\"Success\":true,\"Score\":%u,\"SoftcoreScore\":%u,\"AchievementID\":%u,\"AchievementsRemaining\":%u}", s_score[0], s_score[1], id, left);
        std::fprintf(stderr, "ra: achievement %u is kept on this PC (%s), %u left; nothing is sent\n", id, kMine, left);
    } else if (api != "ping") {
        b = "{\"Success\":false,\"Error\":\"not sent\"}";
        std::fprintf(stderr, "ra: a request '%s' is not sent: the achievements of this disc stay on this PC\n", api.c_str());
    }
    Done d; d.cb = r.cb; d.data = r.data; d.status = 200; d.body = b;
    std::lock_guard<std::mutex> lk(s_mx);
    s_done.push_back(std::move(d));
    return true;
}

void RC_CCONV server_call(const rc_api_request_t* request, rc_client_server_callback_t cb, void* data, rc_client_t*) {
    Req r;
    r.url = request->url ? request->url : "";
    r.post = request->post_data ? request->post_data : "";
    r.ctype = request->content_type ? request->content_type : "";
    r.cb = cb; r.data = data; r.img = 0;
    if (s_local && local_answer(r)) return;
    enqueue(s_qs, std::move(r), false);
}

/* ---------------- the cards ---------------- */
struct Img { int state = 0; int w = 0, h = 0; std::vector<uint8_t> rgba; };   /* state 0 - asked, 1 - here, 2 - none */
std::map<std::string, Img> s_imgs;              /* the game's thread only */

/* what a card is; the colours - the tint of its body, its small top line and its rarity label */
enum { K_UNLOCK = 1, K_GAME, K_LOGIN, K_DONE, K_LB, K_NOTE, K_PROGRESS, K_CHALLENGE, K_TRACKER };
const uint32_t C_GOLD = 0xF2C14E, C_TEAL = 0x7FE3D6, C_RED = 0xE8605A, C_GREY = 0x9AA3AD;
/* the rarity grades (the player, 13.12.2026: "different kinds of cards - how rare the achievement is"). RetroAchievements
 * gives only the share of the players who have it (Casual: rarity); the four grades by that share are ours */
const uint32_t C_COMMON = 0xB8C2CC, C_UNCOMMON = 0x6CCB7E, C_RARE = 0x5AA8FF, C_ULTRA = 0xB98CFF;
const char* rarity_grade(float r, uint32_t* col) {
    if (r <= 0.0f) { *col = C_GOLD; return ""; }           /* the server gave no share */
    if (r < 5.0f)  { *col = C_ULTRA; return "ULTRA RARE"; }
    if (r < 20.0f) { *col = C_RARE; return "RARE"; }
    if (r < 50.0f) { *col = C_UNCOMMON; return "UNCOMMON"; }
    *col = C_COMMON; return "COMMON";
}

struct Item {
    /* what it shows - the game's thread writes and reads these */
    int kind = 0;
    int area = 0;                /* 0 - the cards at the top right (they go by themselves), 1 - the boxes at the bottom right */
    uint32_t key = 0;            /* area 1: what the box is (kind << 24 | id); area 0: the leaderboard of a submit */
    std::string img, head, right, title, text, tag, foot;
    std::string grade, foot_short;   /* the rarity label (a filled chip in the accent colour); the foot line when short of room */
    uint32_t accent = C_GOLD;
    Uint32 hold_ms = 5000;
    Uint32 wait_img_until = 0;   /* the card waits for its picture this long (it is fetched meanwhile) */
    int comp_h = 0;              /* the output height it was composed for */
    bool dirty = true;
    /* the composed picture (straight RGBA) - under s_ov_mx */
    std::vector<uint8_t> px;
    int pw = 0, ph = 0, ver = 0;
    /* the drawing side - under s_ov_mx */
    Uint32 t0 = 0, t_last = 0, t_hide = 0;
    float y = 0.0f;
    bool hide = false, gone = false;
    SDL_Texture* tex = nullptr;
    SDL_Renderer* tex_r = nullptr;
    int tex_ver = -1, tex_gen = -1, tex_w = 0, tex_h = 0;
};
std::mutex s_ov_mx;
std::vector<std::shared_ptr<Item>> s_items;     /* the game's thread adds and removes (under s_ov_mx), the drawing reads */
std::atomic<int> s_out_h{ 0 };                  /* the window's height in pixels, from the drawing */
int s_cards_env = -1;

bool cards_on() {
    if (s_cards_env < 0) {
        const char* e = SDL_getenv("DC_RA_CARDS");
        s_cards_env = (e && *e == '0') ? 0 : 1;
    }
    return s_cards_env && s_notify && dc_font_ready();
}

void img_want(const std::string& url, bool front) {
    if (url.empty() || s_imgs.count(url)) return;
    s_imgs[url].state = 0;
    Req r;
    r.url = url; r.cb = nullptr; r.data = nullptr; r.img = 1;
    enqueue(s_qi, std::move(r), front);
}

std::shared_ptr<Item> card_add(int kind, const std::string& img, const std::string& head, const std::string& right,
                               const std::string& title, const std::string& text, uint32_t accent, Uint32 hold_ms) {
    auto it = std::make_shared<Item>();
    it->kind = kind; it->area = 0; it->img = img; it->head = head; it->right = right; it->title = title; it->text = text;
    it->accent = accent; it->hold_ms = hold_ms;
    if (!img.empty()) {
        img_want(img, true);
        if (s_imgs[img].state == 0) it->wait_img_until = SDL_GetTicks() + 1500;
    }
    std::lock_guard<std::mutex> lk(s_ov_mx);
    /* too many cards waiting (a burst): the oldest not yet shown go */
    int waiting = 0;
    for (auto& x : s_items) if (x->area == 0 && !x->t0) waiting++;
    for (size_t i = 0; waiting > 8 && i < s_items.size();) {
        if (s_items[i]->area == 0 && !s_items[i]->t0) { s_items.erase(s_items.begin() + (long)i); waiting--; }
        else i++;
    }
    s_items.push_back(it);
    return it;
}

void box_show(int kind, uint32_t key, const std::string& img, const std::string& title, const std::string& text) {
    for (auto& x : s_items)
        if (x->area == 1 && x->key == key && !x->hide) {     /* hide is written only here, on the game's thread */
            if (x->img != img || x->title != title || x->text != text) {
                x->img = img; x->title = title; x->text = text; x->dirty = true;
                img_want(img, true);
            }
            return;
        }
    auto it = std::make_shared<Item>();
    it->kind = kind; it->area = 1; it->key = key; it->img = img; it->title = title; it->text = text;
    it->accent = kind == K_TRACKER ? C_TEAL : C_GOLD;
    img_want(img, true);
    std::lock_guard<std::mutex> lk(s_ov_mx);
    s_items.push_back(it);
}

void box_hide(uint32_t key) {
    std::lock_guard<std::mutex> lk(s_ov_mx);
    for (auto& x : s_items)
        if (x->area == 1 && x->key == key) x->hide = true;
}

void boxes_hide_all() {
    std::lock_guard<std::mutex> lk(s_ov_mx);
    for (auto& x : s_items)
        if (x->area == 1) x->hide = true;
}

/* -------- composing a card: premultiplied float RGBA, then straight RGBA8 for SDL -------- */
struct Canvas {
    int w = 0, h = 0;
    std::vector<float> p;
    void init(int W, int H) { w = W; h = H; p.assign((size_t)W * (size_t)H * 4u, 0.0f); }
    void over(int x, int y, float r, float g, float b, float a) {   /* r g b straight 0..1, a 0..1 */
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0.0f) return;
        float* d = &p[((size_t)y * (size_t)w + (size_t)x) * 4u];
        const float ia = 1.0f - a;
        d[0] = r * a + d[0] * ia; d[1] = g * a + d[1] * ia; d[2] = b * a + d[2] * ia; d[3] = a + d[3] * ia;
    }
};
inline float cr(uint32_t c) { return (float)((c >> 16) & 255) / 255.0f; }
inline float cg(uint32_t c) { return (float)((c >> 8) & 255) / 255.0f; }
inline float cb(uint32_t c) { return (float)(c & 255) / 255.0f; }

/* how much of the pixel centre (px, py) lies inside the rectangle: rad > 0 - rounded corners with an anti-aliased edge;
 * rad 0 - square corners, hard edges (the cards since 13.12.2026) */
float rrect_cov(float px, float py, float x0, float y0, float x1, float y1, float rad) {
    if (rad <= 0.0f) return (px >= x0 && px < x1 && py >= y0 && py < y1) ? 1.0f : 0.0f;
    const float cx = std::max(x0 + rad, std::min(px, x1 - rad));
    const float cy = std::max(y0 + rad, std::min(py, y1 - rad));
    const float dx = px - cx, dy = py - cy;
    const float d = std::sqrt(dx * dx + dy * dy) - rad;
    return std::min(1.0f, std::max(0.0f, 0.5f - d));
}

/* the card's body (the player, 13.12.2026: "no outline", no smoothed edges): one plain box, square corners, no border */
void fill_box(Canvas& c, uint32_t fill, float a) {
    for (size_t i = 0; i < (size_t)c.w * (size_t)c.h; i++) {
        float* d = &c.p[i * 4u];
        d[0] = cr(fill) * a; d[1] = cg(fill) * a; d[2] = cb(fill) * a; d[3] = a;
    }
}

/* a picture (straight RGBA) into a size x size square with rounded corners: bilinear taps 4x4 per pixel (good both ways,
 * a 64-pixel badge on a 4K window and on a small one); a picture that is not square is cut to its middle square */
void draw_picture(Canvas& c, const Img* im, int x0, int y0, int size, float rad, float alpha) {
    const float S = (float)size;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            const float cov = rrect_cov((float)x + 0.5f, (float)y + 0.5f, 0.0f, 0.0f, S, S, rad);
            if (cov <= 0.0f) continue;
            if (!im || im->state != 1) {                      /* no picture (yet): a plain tile */
                c.over(x0 + x, y0 + y, 0.17f, 0.19f, 0.23f, cov * alpha);
                continue;
            }
            const int side = std::min(im->w, im->h);
            const float ox = (float)(im->w - side) * 0.5f, oy = (float)(im->h - side) * 0.5f;
            float r = 0, g = 0, b = 0, a = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    const float u = ox + ((float)x + ((float)sx + 0.5f) / 4.0f) * (float)side / S - 0.5f;
                    const float v = oy + ((float)y + ((float)sy + 0.5f) / 4.0f) * (float)side / S - 0.5f;
                    int ix = (int)std::floor(u), iy = (int)std::floor(v);
                    const float fu = u - (float)ix, fv = v - (float)iy;
                    for (int k = 0; k < 4; k++) {
                        const int tx = std::min(im->w - 1, std::max(0, ix + (k & 1)));
                        const int ty = std::min(im->h - 1, std::max(0, iy + (k >> 1)));
                        const float wgt = ((k & 1) ? fu : 1.0f - fu) * ((k >> 1) ? fv : 1.0f - fv);
                        const uint8_t* s = &im->rgba[((size_t)ty * (size_t)im->w + (size_t)tx) * 4u];
                        const float sa = (float)s[3] / 255.0f;
                        r += (float)s[0] / 255.0f * sa * wgt; g += (float)s[1] / 255.0f * sa * wgt;
                        b += (float)s[2] / 255.0f * sa * wgt; a += sa * wgt;
                    }
                }
            r /= 16.0f; g /= 16.0f; b /= 16.0f; a /= 16.0f;
            if (a <= 0.0f) continue;
            c.over(x0 + x, y0 + y, r / a, g / a, b / a, a * cov * alpha);
        }
}

/* one line of text: the interface font's coverage, thickened by `bold` pixels for the bold lines, in colour col */
float text_w(const std::string& s, float px, int bold) {
    return s.empty() ? 0.0f : dc_font_line_cov(s.c_str(), px, 0.0f, 0, nullptr, 0, 0) + (float)bold;
}
void draw_text(Canvas& c, const std::string& s, float x, float baseline, float px, int bold, uint32_t col, float alpha,
               float clip_x1) {
    if (s.empty()) return;
    float asc = 0, desc = 0;
    dc_font_vmetrics(px, &asc, &desc);
    const int top = (int)std::floor(baseline - asc) - 1;
    const int lh = (int)std::ceil(asc + desc) + 3;
    const int w = c.w;
    std::vector<float> cov((size_t)w * (size_t)lh, 0.0f);
    dc_font_line_cov(s.c_str(), px, x, (int)std::lround(baseline) - top, cov.data(), w, lh);
    const int x1 = std::min(w, (int)std::ceil(clip_x1));
    for (int y = 0; y < lh; y++) {
        const float* row = &cov[(size_t)y * (size_t)w];
        for (int xx = 0; xx < x1; xx++) {
            float a = row[xx];
            for (int k = 1; k <= bold && xx - k >= 0; k++) a = std::max(a, row[xx - k]);
            if (a > 0.0f) c.over(xx, top + y, cr(col), cg(col), cb(col), a * alpha);
        }
    }
}

/* the UTF-8 text cut to maxw with "..." */
std::string ellipsize(const std::string& s, float px, int bold, float maxw) {
    if (text_w(s, px, bold) <= maxw) return s;
    std::string t = s;
    while (!t.empty()) {
        size_t n = t.size() - 1;
        while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80) n--;   /* a whole UTF-8 character off the end */
        t.erase(n);
        while (!t.empty() && t.back() == ' ') t.pop_back();
        if (text_w(t + "...", px, bold) <= maxw) return t + "...";
    }
    return "...";
}

/* the text into at most `lines` lines of maxw by words; the last line takes the rest, cut with "..." */
std::vector<std::string> wrap(const std::string& s, float px, int bold, float maxw, int lines) {
    std::vector<std::string> out, words;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && s[i] == ' ') i++;
        size_t j = i;
        while (j < s.size() && s[j] != ' ') j++;
        if (j > i) words.push_back(s.substr(i, j - i));
        i = j;
    }
    size_t k = 0;
    while (k < words.size() && (int)out.size() < lines) {
        if ((int)out.size() == lines - 1) {                       /* the last line: everything left */
            std::string rest;
            for (size_t m = k; m < words.size(); m++) { if (!rest.empty()) rest += ' '; rest += words[m]; }
            out.push_back(ellipsize(rest, px, bold, maxw));
            break;
        }
        std::string line = words[k++];
        while (k < words.size() && text_w(line + " " + words[k], px, bold) <= maxw) line += " " + words[k++];
        out.push_back(ellipsize(line, px, bold, maxw));
    }
    return out;
}

void to_rgba8(const Canvas& c, std::vector<uint8_t>& out) {
    out.resize((size_t)c.w * (size_t)c.h * 4u);
    for (size_t i = 0, n = (size_t)c.w * (size_t)c.h; i < n; i++) {
        const float* s = &c.p[i * 4u];
        const float a = std::min(1.0f, std::max(0.0f, s[3]));
        uint8_t* d = &out[i * 4u];
        if (a <= 0.0f) { d[0] = d[1] = d[2] = d[3] = 0; continue; }
        for (int k = 0; k < 3; k++) d[k] = (uint8_t)std::lround(std::min(1.0f, std::max(0.0f, s[k] / a)) * 255.0f);
        d[3] = (uint8_t)std::lround(a * 255.0f);
    }
}

const uint32_t C_FILL = 0x0F1116, C_WHITE = 0xF2F5F6, C_TEXT = 0xB7BEC7, C_DIM = 0x8C949E;

/* the dark body tinted with the card's colour: each kind and each rarity grade is a card of its own colour */
uint32_t tint(uint32_t accent, float k) {
    uint32_t o = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        const float f = (float)((C_FILL >> sh) & 255u) * (1.0f - k) + (float)((accent >> sh) & 255u) * k;
        o |= (uint32_t)std::min(255L, std::max(0L, std::lround(f))) << sh;
    }
    return o;
}

/* a small filled label, square corners, no frame: the rarity grade and the type of the RetroAchievements site.
 * Gives the x where it ends */
float draw_chip(Canvas& c, const std::string& t, float x, float base, float px, float s, uint32_t bg, float bg_a,
                uint32_t fg, float clip) {
    const float tw = text_w(t, px, 0), padx = std::round(6.0f * s);
    float asc = 0, dsc = 0;
    dc_font_vmetrics(px, &asc, &dsc);
    const int x0 = (int)std::lround(x), x1 = (int)std::lround(x + tw + padx * 2.0f);
    const int y0 = (int)std::lround(base - asc * 0.78f - std::round(4.0f * s)), y1 = (int)std::lround(base + std::round(5.0f * s));
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) c.over(xx, yy, cr(bg), cg(bg), cb(bg), bg_a);
    draw_text(c, t, x + padx, base, px, 0, fg, 1.0f, clip);
    return (float)x1;
}

/* a card of the top right: picture | small top line in the accent colour (+ the points on the right), the bold title,
 * the description in two lines at most, a small foot line (the rarity) and the type tag */
void compose_card(const Item& it, int oh, Canvas& c) {
    const float s = std::min(3.0f, std::max(0.5f, (float)oh / 1080.0f));
    const int bold = std::max(1, (int)std::lround(s));
    const float P = std::round(14.0f * s), B = std::round(68.0f * s), G = std::round(14.0f * s);
    const float W = std::round(480.0f * s);
    const float hpx = 14.0f * s, tpx = 22.0f * s, dpx = 17.0f * s, fpx = 14.0f * s;
    const float tx = P + B + G, tmax = W - tx - P;
    std::vector<std::string> desc = wrap(it.text, dpx, 0, tmax, 2);
    float y = P + std::round(12.0f * s);                       /* the small top line's baseline */
    const float head_base = y;
    y += std::round(26.0f * s);
    const float title_base = y;
    std::vector<float> desc_base;
    for (size_t i = 0; i < desc.size(); i++) { y += std::round((i ? 20.0f : 23.0f) * s); desc_base.push_back(y); }
    float foot_base = 0.0f;
    if (!it.foot.empty() || !it.tag.empty() || !it.grade.empty()) { y += std::round(22.0f * s); foot_base = y; }
    const float H = std::max(P * 2.0f + B, y + std::round(7.0f * s) + P);
    c.init((int)W, (int)H);
    fill_box(c, tint(it.accent, 0.18f), 0.93f);
    const Img* im = nullptr;
    if (!it.img.empty()) { auto f = s_imgs.find(it.img); if (f != s_imgs.end()) im = &f->second; }
    draw_picture(c, im, (int)P, (int)std::round((H - B) * 0.5f), (int)B, 0.0f, 1.0f);
    float rx = W - P;
    if (!it.right.empty()) {
        const float rw = text_w(it.right, hpx, 0);
        draw_text(c, it.right, rx - rw, head_base, hpx, 0, C_WHITE, 0.85f, W);
        rx -= rw + std::round(12.0f * s);
    }
    draw_text(c, ellipsize(it.head, hpx, 0, rx - tx), tx, head_base, hpx, 0, it.accent, 1.0f, rx);
    draw_text(c, ellipsize(it.title, tpx, bold, tmax), tx, title_base, tpx, bold, C_WHITE, 1.0f, W - P);
    for (size_t i = 0; i < desc.size(); i++) draw_text(c, desc[i], tx, desc_base[i], dpx, 0, C_TEXT, 1.0f, W - P);
    if (foot_base > 0.0f) {
        float fx = tx;
        if (!it.grade.empty())                                   /* the rarity grade: filled in the card's colour */
            fx = draw_chip(c, it.grade, fx, foot_base, fpx, s, it.accent, 1.0f, C_FILL, W - P) + std::round(7.0f * s);
        if (!it.tag.empty())                                     /* the type of the RetroAchievements site: a light chip */
            fx = draw_chip(c, it.tag, fx, foot_base, fpx, s, C_WHITE, 0.16f, C_WHITE, W - P) + std::round(10.0f * s);
        if (!it.foot.empty()) {
            const std::string& f = (fx + text_w(it.foot, fpx, 0) > W - P && !it.foot_short.empty()) ? it.foot_short : it.foot;
            draw_text(c, ellipsize(f, fpx, 0, W - P - fx), fx, foot_base, fpx, 0, C_TEXT, 1.0f, W - P);
        }
    }
}

/* a box of the bottom right: the progress (badge | 3/10 over the name), a challenge (the badge alone), a tracker (the value) */
void compose_box(const Item& it, int oh, Canvas& c) {
    const float s = std::min(3.0f, std::max(0.5f, (float)oh / 1080.0f));
    const int bold = std::max(1, (int)std::lround(s));
    const float P = std::round(8.0f * s);
    const Img* im = nullptr;
    if (!it.img.empty()) { auto f = s_imgs.find(it.img); if (f != s_imgs.end()) im = &f->second; }
    if (it.kind == K_CHALLENGE) {
        const float B = std::round(44.0f * s);
        c.init((int)(B + P), (int)(B + P));
        fill_box(c, tint(it.accent, 0.18f), 0.90f);
        draw_picture(c, im, (int)(P * 0.5f), (int)(P * 0.5f), (int)B, 0.0f, 1.0f);
        return;
    }
    if (it.kind == K_TRACKER) {
        const float vpx = 22.0f * s;
        const float vw = text_w(it.title, vpx, bold);
        const float W = std::round(vw + P * 2.0f + 6.0f * s), H = std::round(34.0f * s + P);
        c.init((int)W, (int)H);
        fill_box(c, tint(it.accent, 0.18f), 0.90f);
        draw_text(c, it.title, P + 3.0f * s, std::round(H * 0.5f + 8.0f * s), vpx, bold, C_WHITE, 1.0f, W);
        return;
    }
    /* K_PROGRESS */
    const float B = std::round(40.0f * s), G = std::round(10.0f * s);
    const float vpx = 20.0f * s, npx = 13.0f * s;
    const std::string name = ellipsize(it.text, npx, 0, std::round(230.0f * s));
    const float tw = std::max(text_w(it.title, vpx, bold), text_w(name, npx, 0));
    const float W = std::round(P * 2.0f + B + G + tw + 4.0f * s), H = std::round(P * 2.0f + B);
    c.init((int)W, (int)H);
    fill_box(c, tint(it.accent, 0.18f), 0.90f);
    draw_picture(c, im, (int)P, (int)P, (int)B, 0.0f, 1.0f);
    const float tx = P + B + G;
    draw_text(c, it.title, tx, P + std::round(19.0f * s), vpx, bold, C_WHITE, 1.0f, W);
    draw_text(c, name, tx, P + std::round(36.0f * s), npx, 0, C_TEXT, 1.0f, W);
}

/* the game's thread, every pass: drop the cards that are done, compose what is new, waits no more for its picture, or
 * was composed for another window size */
void ov_tick() {
    const int oh = s_out_h.load();
    std::vector<std::shared_ptr<Item>> todo;
    {
        std::lock_guard<std::mutex> lk(s_ov_mx);
        s_items.erase(std::remove_if(s_items.begin(), s_items.end(), [](const std::shared_ptr<Item>& x) { return x->gone; }),
                      s_items.end());
        if (oh <= 0) return;
        for (auto& x : s_items)
            if (x->dirty || x->comp_h != oh) todo.push_back(x);
    }
    const Uint32 now = SDL_GetTicks();
    for (auto& x : todo) {
        if (x->wait_img_until) {
            auto f = s_imgs.find(x->img);
            if (f != s_imgs.end() && f->second.state == 0 && (int)(now - x->wait_img_until) < 0) continue;
            x->wait_img_until = 0;
        }
        Canvas c;
        if (x->area == 0) compose_card(*x, oh, c); else compose_box(*x, oh, c);
        std::vector<uint8_t> px;
        to_rgba8(c, px);
        {
            std::lock_guard<std::mutex> lk(s_ov_mx);
            x->px.swap(px);
            x->pw = c.w; x->ph = c.h; x->ver++;
        }
        x->comp_h = oh;
        x->dirty = false;
    }
}

/* the answers -> rcheevos (and the pictures -> the cards), on the game's thread */
void dispatch() {
    for (;;) {
        Done d;
        {
            std::lock_guard<std::mutex> lk(s_mx);
            if (s_done.empty()) return;
            d = std::move(s_done.front());
            s_done.pop_front();
        }
        if (d.img) {
            Img& im = s_imgs[d.url];
            if (!d.rgba.empty()) { im.state = 1; im.w = d.w; im.h = d.h; im.rgba.swap(d.rgba); }
            else {
                im.state = 2;
                std::fprintf(stderr, "ra: no picture from %s (HTTP %d)\n", d.url.c_str(), d.status);
            }
            for (auto& x : s_items) if (x->img == d.url) x->dirty = true;
            continue;
        }
        rc_api_server_response_t resp;
        std::memset(&resp, 0, sizeof resp);
        resp.body = d.body.c_str();
        resp.body_length = d.body.size();
        resp.http_status_code = d.status;
        d.cb(&resp, d.data);
    }
}

void RC_CCONV ra_log(const char* message, const rc_client_t*) { std::fprintf(stderr, "ra: %s\n", message); }

std::string ach_badge(const rc_client_achievement_t* a) {
    char url[512] = "";
    if (a && rc_client_achievement_get_image_url(a, RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED, url, sizeof url) == RC_OK) return url;
    return std::string();
}
std::string game_icon(rc_client_t* client) {
    char url[512] = "";
    const rc_client_game_t* g = rc_client_get_game_info(client);
    if (g && g->id && rc_client_game_get_image_url(g, url, sizeof url) == RC_OK) return url;
    return std::string();
}
std::string points_str(uint32_t p) { return p == 1 ? std::string("1 point") : fmt("%u points", p); }

/* ---------------- what happens: the cards (the lines without them) ---------------- */
void RC_CCONV on_event(const rc_client_event_t* ev, rc_client_t* client) {
    switch (ev->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED: {
        const rc_client_achievement_t* a = ev->achievement;
        std::fprintf(stderr, "ra: achievement %u '%s' (%u points) earned\n", a->id, a->title, a->points);
        if (cards_on()) {
            /* the rarity in Casual (rarity; rarity_hardcore is Hardcore's) and the type, as the RetroAchievements site shows
             * them; the server gives the rarity from the players who played the game. The grade colours the card */
            uint32_t col = C_GOLD;
            const char* grade = rarity_grade(a->rarity, &col);
            auto it = card_add(K_UNLOCK, ach_badge(a), "ACHIEVEMENT UNLOCKED", points_str(a->points),
                               a->title ? a->title : "", a->description ? a->description : "", col, 5500);
            it->grade = grade;
            if (a->rarity > 0.0f) {
                it->foot = fmt("Unlocked by %.1f%% of players", (double)a->rarity);
                it->foot_short = fmt("%.1f%% of players", (double)a->rarity);
            }
            it->tag = a->type == RC_CLIENT_ACHIEVEMENT_TYPE_PROGRESSION ? "Progression"
                    : a->type == RC_CLIENT_ACHIEVEMENT_TYPE_WIN ? "Win Condition"
                    : a->type == RC_CLIENT_ACHIEVEMENT_TYPE_MISSABLE ? "Missable" : "";
        } else if (s_notify) {
            osd_long(6000, "Achievement unlocked: %s (%u)", a->title, a->points);
        }
        break; }
    case RC_CLIENT_EVENT_GAME_COMPLETED: {
        const rc_client_game_t* g = rc_client_get_game_info(client);
        rc_client_user_game_summary_t s;
        std::memset(&s, 0, sizeof s);
        rc_client_get_user_game_summary(client, &s);
        std::fprintf(stderr, "ra: every achievement of the set earned\n");
        if (cards_on())
            card_add(K_DONE, game_icon(client), "GAME COMPLETED", "Casual", g && g->title ? g->title : "Dino Crisis",
                     fmt("All %u achievements unlocked, %u points", s.num_core_achievements, s.points_core), C_GOLD, 8000);
        else if (s_notify)
            osd_long(8000, "All achievements unlocked: %s", g && g->title ? g->title : "Dino Crisis");
        break; }
    case RC_CLIENT_EVENT_LEADERBOARD_STARTED:
        std::fprintf(stderr, "ra: leaderboard %u '%s' started\n", ev->leaderboard->id, ev->leaderboard->title);
        if (cards_on())
            card_add(K_LB, game_icon(client), "LEADERBOARD ATTEMPT STARTED", "", ev->leaderboard->title,
                     ev->leaderboard->description ? ev->leaderboard->description : "", C_TEAL, 4000);
        else if (s_notify) osd_long(4000, "Leaderboard started: %s", ev->leaderboard->title);
        break;
    case RC_CLIENT_EVENT_LEADERBOARD_FAILED:
        std::fprintf(stderr, "ra: leaderboard %u '%s' failed\n", ev->leaderboard->id, ev->leaderboard->title);
        if (cards_on())
            card_add(K_LB, game_icon(client), "LEADERBOARD ATTEMPT FAILED", "", ev->leaderboard->title,
                     ev->leaderboard->description ? ev->leaderboard->description : "", C_RED, 4000);
        else if (s_notify) osd_long(4000, "Leaderboard failed: %s", ev->leaderboard->title);
        break;
    case RC_CLIENT_EVENT_LEADERBOARD_SUBMITTED: {
        const char* v = ev->leaderboard->tracker_value ? ev->leaderboard->tracker_value : "";
        std::fprintf(stderr, "ra: leaderboard %u '%s' submitted: %s\n", ev->leaderboard->id, ev->leaderboard->title, v);
        if (cards_on()) {
            auto it = card_add(K_LB, game_icon(client), "LEADERBOARD SUBMITTED", "", ev->leaderboard->title,
                               fmt("Your result: %s", v), C_TEAL, 6000);
            it->key = ev->leaderboard->id;
        } else if (s_notify) {
            osd_long(5000, "Leaderboard submitted: %s %s", ev->leaderboard->title, v);
        }
        break; }
    case RC_CLIENT_EVENT_LEADERBOARD_SCOREBOARD: {
        const rc_client_leaderboard_scoreboard_t* sb = ev->leaderboard_scoreboard;
        std::fprintf(stderr, "ra: leaderboard %u: rank %u of %u\n", sb->leaderboard_id, sb->new_rank, sb->num_entries);
        if (!cards_on()) break;
        const std::string t = fmt("Your result: %s, rank %u of %u", sb->submitted_score, sb->new_rank, sb->num_entries);
        bool upd = false;
        for (auto& x : s_items)
            if (x->area == 0 && x->kind == K_LB && x->key == sb->leaderboard_id) { x->text = t; x->dirty = true; upd = true; }
        if (!upd)
            card_add(K_LB, game_icon(client), "LEADERBOARD SUBMITTED", "", ev->leaderboard ? ev->leaderboard->title : "", t,
                     C_TEAL, 6000);
        break; }
    case RC_CLIENT_EVENT_ACHIEVEMENT_CHALLENGE_INDICATOR_SHOW:
        if (cards_on()) box_show(K_CHALLENGE, (1u << 24) | ev->achievement->id, ach_badge(ev->achievement), "", "");
        break;
    case RC_CLIENT_EVENT_ACHIEVEMENT_CHALLENGE_INDICATOR_HIDE:
        box_hide((1u << 24) | ev->achievement->id);
        break;
    case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_SHOW:
    case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_UPDATE:
        if (cards_on() && ev->achievement)
            box_show(K_PROGRESS, 2u << 24, ach_badge(ev->achievement), ev->achievement->measured_progress,
                     ev->achievement->title ? ev->achievement->title : "");
        break;
    case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_HIDE:
        box_hide(2u << 24);
        break;
    case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_SHOW:
    case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_UPDATE:
        if (cards_on()) box_show(K_TRACKER, (3u << 24) | ev->leaderboard_tracker->id, "", ev->leaderboard_tracker->display, "");
        break;
    case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_HIDE:
        box_hide((3u << 24) | ev->leaderboard_tracker->id);
        break;
    case RC_CLIENT_EVENT_SERVER_ERROR:
        std::fprintf(stderr, "ra: server error (%s): %s\n", ev->server_error->api ? ev->server_error->api : "?",
                     ev->server_error->error_message ? ev->server_error->error_message : "");
        osd_long(5000, "RetroAchievements: %s", ev->server_error->error_message ? ev->server_error->error_message : "server error");
        break;
    case RC_CLIENT_EVENT_DISCONNECTED:
        std::fprintf(stderr, "ra: no connection - the unlocks wait\n");
        osd_long(5000, "RetroAchievements: no connection, unlocks will be sent later");
        break;
    case RC_CLIENT_EVENT_RECONNECTED:
        std::fprintf(stderr, "ra: connected again - the waiting unlocks are sent\n");
        osd_long(4000, "RetroAchievements: connected again");
        break;
    default:
        break;   /* RESET only follows turning Hardcore on (never here); no subsets in this set */
    }
}

/* ---------------- sign-in and the game's set ---------------- */
void RC_CCONV on_game(int result, const char* err, rc_client_t* client, void*) {
    if ((result == RC_NO_GAME_LOADED || result == RC_INVALID_STATE) && !s_local && ra_here()) {      /* the server does not know this disc (or it has no hash at all): the set of USA v1.0, kept here */
        const rc_client_game_t* g = rc_client_get_game_info(client);
        std::fprintf(stderr, "ra: RetroAchievements does not know this disc (hash %s) - the set of USA v1.0 is taken, what is earned stays on this PC\n", g && g->hash ? g->hash : "?");
        s_local_ask = 1;
        return;
    }
    if (result == RC_OK) {
        const rc_client_game_t* g = rc_client_get_game_info(client);
        rc_client_user_game_summary_t s;
        std::memset(&s, 0, sizeof s);
        rc_client_get_user_game_summary(client, &s);
        std::fprintf(stderr, "ra: game %u '%s' (hash %s): %u of %u achievements earned, %u unsupported\n",
                     g ? g->id : 0, g && g->title ? g->title : "?", g && g->hash ? g->hash : "?",
                     s.num_unlocked_achievements, s.num_core_achievements, s.num_unsupported_achievements);
        const char* title = g && g->title ? g->title : "Dino Crisis";
        s_core.clear();
        if (s_local) {
            rc_client_achievement_list_t* list = rc_client_create_achievement_list(client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
            if (list) {
                for (uint32_t b = 0; b < list->num_buckets; b++) for (uint32_t i = 0; i < list->buckets[b].num_achievements; i++) if (list->buckets[b].achievements[i]) s_core.push_back(list->buckets[b].achievements[i]->id);
                rc_client_destroy_achievement_list(list);
            }
        }
        if (cards_on()) {
            std::string t = s.num_core_achievements
                ? fmt("%u of %u achievements unlocked, %u of %u points", s.num_unlocked_achievements, s.num_core_achievements,
                      s.points_unlocked, s.points_core)
                : std::string("This game has no achievements yet");
            if (s.num_unsupported_achievements) t += fmt(", %u not supported", s.num_unsupported_achievements);
            if (s_local) t += ". Kept on this PC, not in your profile";
            card_add(K_GAME, game_icon(client), "RETROACHIEVEMENTS", s_local ? "On this PC" : "Casual", title, t, C_TEAL, s_local ? 8000 : 6000);
            /* the badges of the achievements still locked - fetched now, behind the cards' own pictures, so an unlock
             * shows its badge at once (emulators fetch them the same way) */
            rc_client_achievement_list_t* list = rc_client_create_achievement_list(client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE,
                                                                                   RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
            if (list) {
                for (uint32_t b = 0; b < list->num_buckets; b++)
                    for (uint32_t i = 0; i < list->buckets[b].num_achievements; i++) {
                        const rc_client_achievement_t* a = list->buckets[b].achievements[i];
                        if (a && a->state != RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED) img_want(ach_badge(a), false);
                    }
                rc_client_destroy_achievement_list(list);
            }
        } else if (g && g->id) {
            osd_long(5000, "RetroAchievements: %s, %u of %u achievements%s", title, s.num_unlocked_achievements,
                     s.num_core_achievements, s_local ? ", kept on this PC" : "");
        } else {
            osd_long(5000, "RetroAchievements: no achievements for this disc");
        }
    } else if (result == RC_NO_GAME_LOADED) {
        /* the server does not know this disc's hash (13.12.2026: the Dino Crisis set, game 11318, is linked to the USA v1.0
         * disc and one more; USA v1.1, the European and the Japanese discs are not - only RetroAchievements can link them) */
        const rc_client_game_t* g = rc_client_get_game_info(client);
        s_local = 0;
        std::fprintf(stderr, "ra: RetroAchievements does not know this disc (hash %s) - no achievements for it\n",
                     g && g->hash ? g->hash : "?");
        if (cards_on())
            card_add(K_NOTE, "", "RETROACHIEVEMENTS", "", "No achievements for this disc version",
                     "The Dino Crisis achievement set is made for the USA v1.0 disc", C_GREY, 8000);
        else
            osd_long(6000, "RetroAchievements: no achievements for this disc version");
    } else {
        std::fprintf(stderr, "ra: the game's set did not load: %d %s\n", result, err ? err : "");
        if (cards_on())
            card_add(K_NOTE, "", "RETROACHIEVEMENTS", "", "The achievements did not load",
                     err && *err ? err : "No answer from the server", C_RED, 6000);
        else
            osd_long(5000, "RetroAchievements: %s", err && *err ? err : "the game's set did not load");
    }
}

void load_game() {
    if (s_disc.empty()) { std::fprintf(stderr, "ra: no disc image path - no achievements\n"); return; }
    if (rc_client_get_game_info(s_client)) return;
    s_local = s_local_ask = 0;                        /* the disc itself is asked about first: once RetroAchievements links it, it counts there */
    rc_client_begin_identify_and_load_game(s_client, RC_CONSOLE_PLAYSTATION, s_disc.c_str(), NULL, 0, on_game, NULL);
}

void load_local() {                                   /* not inside the answer about the disc: the game it was about is let go here */
    s_local_ask = 0;
    rc_client_unload_game(s_client);
    s_local = 1; mine_read();
    rc_client_begin_load_game(s_client, kSetDisc, on_game, NULL);
}

/* ud: 0 - the saved token, 1 - the window (stay signed in), 2 - the window (only this run) */
void RC_CCONV on_login(int result, const char* err, rc_client_t* client, void* ud) {
    const int how = (int)(intptr_t)ud;
    s_login_busy = 0;
    if (result == RC_OK) {
        const rc_client_user_t* u = rc_client_get_user_info(client);
        if (how == 1 && u && u->username && u->token) cfg_write(u->username, u->token);
        if (how == 2) cfg_clear();
        std::fprintf(stderr, "ra: signed in (%s)\n", how ? "with the password" : "with the saved token");
        s_score[0] = u ? u->score : 0u; s_score[1] = u ? u->score_softcore : 0u;
        const char* name = u && u->display_name ? u->display_name : "?";
        if (cards_on()) {
            char url[512] = "";
            if (u) rc_client_user_get_image_url(u, url, sizeof url);
            card_add(K_LOGIN, url, "SIGNED IN", "", name, fmt("%u points in Casual", u ? u->score_softcore : 0u), C_TEAL, 4500);
        } else {
            osd_long(4000, "RetroAchievements: signed in as %s", name);
        }
        load_game();
        return;
    }
    std::fprintf(stderr, "ra: sign-in failed: %d %s\n", result, err ? err : "");
    if (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || result == RC_ACCESS_DENIED) {
        if (how == 0) {
            cfg_clear();
            osd_long(6000, "RetroAchievements: the saved sign-in no longer works, sign in again (GAME tab)");
        } else {
            osd_long(6000, "RetroAchievements: %s", err && *err ? err : "wrong username or password");
        }
    } else {
        osd_long(6000, "RetroAchievements: could not sign in (%s)", err && *err ? err : "no connection");
        if (how == 0) s_retry_at = SDL_GetTicks() + 60000;   /* the network: try the saved token again in a minute */
    }
}

void login_token() {
    if (s_cfg_user.empty() || s_cfg_token.empty() || s_login_busy) return;
    s_login_busy = 1;
    rc_client_begin_login_with_token(s_client, s_cfg_user.c_str(), s_cfg_token.c_str(), on_login, (void*)(intptr_t)0);
}

void login_password(const std::string& user, std::string& pass, int how) {
    s_login_busy = 1;
    osd_long(3000, "RetroAchievements: signing in...");
    rc_client_begin_login_with_password(s_client, user.c_str(), pass.c_str(), on_login, (void*)(intptr_t)how);
    if (!pass.empty()) wipe(&pass[0], pass.size());
}

#if defined(_WIN32)
/* ---------------- the sign-in window: a dialog template made in memory ---------------- */
struct SignIn { wchar_t user[128]; wchar_t pass[256]; int remember; };
enum { ID_USER = 101, ID_PASS = 102, ID_KEEP = 103 };

struct Tpl {
    std::vector<WORD> v;
    void w(WORD x) { v.push_back(x); }
    void dw(DWORD x) { w(LOWORD(x)); w(HIWORD(x)); }
    void str(const wchar_t* s) { while (*s) w((WORD)*s++); w(0); }
    void align() { if (v.size() & 1) w(0); }
    void item(DWORD style, short x, short y, short cx, short cy, WORD id, WORD atom, const wchar_t* text) {
        align();
        dw(style | WS_CHILD | WS_VISIBLE); dw(0);
        w((WORD)x); w((WORD)y); w((WORD)cx); w((WORD)cy); w(id);
        w(0xFFFF); w(atom);
        str(text);
        w(0);
    }
};

INT_PTR CALLBACK signin_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(h, DWLP_USER, lp);
        SignIn* s = (SignIn*)lp;
        SetDlgItemTextW(h, ID_USER, s->user);
        SendDlgItemMessageW(h, ID_USER, EM_LIMITTEXT, 127, 0);
        SendDlgItemMessageW(h, ID_PASS, EM_LIMITTEXT, 255, 0);
        CheckDlgButton(h, ID_KEEP, BST_CHECKED);
        /* no SetForegroundWindow: the player opens it from the game's own window, which is in front - the dialog it owns is
         * activated with it; a window started behind (the test runs) does not steal the focus */
        SetFocus(GetDlgItem(h, s->user[0] ? ID_PASS : ID_USER));
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            SignIn* s = (SignIn*)GetWindowLongPtrW(h, DWLP_USER);
            GetDlgItemTextW(h, ID_USER, s->user, 128);
            GetDlgItemTextW(h, ID_PASS, s->pass, 256);
            s->remember = IsDlgButtonChecked(h, ID_KEEP) == BST_CHECKED;
            if (!s->user[0] || !s->pass[0]) { MessageBeep(MB_ICONWARNING); return TRUE; }
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

int signin_window(SignIn* s) {
    Tpl t;
    t.dw(DS_MODALFRAME | DS_SETFONT | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU); t.dw(0);
    t.w(9);                                  /* controls */
    t.w(0); t.w(0); t.w(236); t.w(126);
    t.w(0); t.w(0);                          /* no menu, the standard class */
    t.str(L"RetroAchievements - Sign In");
    t.w(9); t.str(L"Segoe UI");
    const WORD BTN = 0x0080, EDIT = 0x0081, STATIC = 0x0082;
    t.item(SS_LEFT, 8, 7, 220, 26, (WORD)-1, STATIC,
           L"Sign in with your retroachievements.org account to earn the achievements of Dino Crisis (Casual). "
           L"The game keeps only a login token, never your password.");
    t.item(SS_LEFT, 8, 40, 50, 10, (WORD)-1, STATIC, L"Username");
    t.item(WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 62, 38, 166, 13, ID_USER, EDIT, L"");
    t.item(SS_LEFT, 8, 58, 50, 10, (WORD)-1, STATIC, L"Password");
    t.item(WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD, 62, 56, 166, 13, ID_PASS, EDIT, L"");
    t.item(WS_TABSTOP | BS_AUTOCHECKBOX, 62, 74, 166, 11, ID_KEEP, BTN, L"Stay signed in on this PC");
    t.item(SS_LEFT, 8, 90, 220, 10, (WORD)-1, STATIC, L"No account yet? Create one at retroachievements.org");
    t.item(WS_TABSTOP | BS_DEFPUSHBUTTON, 120, 105, 52, 14, IDOK, BTN, L"Sign In");
    t.item(WS_TABSTOP | BS_PUSHBUTTON, 176, 105, 52, 14, IDCANCEL, BTN, L"Cancel");
    std::vector<DWORD> mem((t.v.size() + 1) / 2 + 1, 0);
    std::memcpy(mem.data(), t.v.data(), t.v.size() * sizeof(WORD));
    const INT_PTR r = DialogBoxIndirectParamW(GetModuleHandleW(NULL), (LPCDLGTEMPLATEW)mem.data(),
                                              (HWND)dc_window_hwnd(), signin_proc, (LPARAM)s);
    if (r == -1) std::fprintf(stderr, "ra: the sign-in window did not open (%lu)\n", (unsigned long)GetLastError());
    return r == IDOK;
}
#else
/* ---------------- Linux: the sign-in window of the desktop (zenity, or kdialog), on a thread of its own ----------------
 * The game keeps running meanwhile; dc_ra_pump picks the answer up. The token is always kept (data/dc_ra.cfg), as
 * emulators do on Linux; sign out from the same row. */
std::mutex s_lx_mx;
int s_lx_state = 0;              /* 0 - nothing, 1 - the window is open, 2 - an answer, 3 - cancelled, 4 - no window program */
std::string s_lx_user, s_lx_pass;

bool lx_have(const char* prog) {
    std::string c = std::string("command -v ") + prog + " >/dev/null 2>&1";
    return std::system(c.c_str()) == 0;
}
std::string lx_run(const char* cmd, int* ok) {
    std::string out;
    *ok = 0;
    FILE* p = popen(cmd, "r");
    if (!p) return out;
    char buf[512];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
    wipe(buf, sizeof buf);
    *ok = pclose(p) == 0;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}
void lx_signin_thread() {
    std::string user, pass;
    int st = 3, ok = 0;
    if (lx_have("zenity")) {
        std::string r = lx_run("zenity --forms --title='RetroAchievements - Sign In' "
                               "--text='Sign in with your retroachievements.org account to earn the achievements of Dino "
                               "Crisis (Casual). The game keeps only a login token, never your password.' "
                               "--add-entry='Username' --add-password='Password' 2>/dev/null", &ok);
        const size_t bar = r.find('|');                   /* a RetroAchievements name has letters and digits only */
        if (ok && bar != std::string::npos) { user = r.substr(0, bar); pass = r.substr(bar + 1); st = 2; }
        if (!r.empty()) wipe(&r[0], r.size());
    } else if (lx_have("kdialog")) {
        user = lx_run("kdialog --title 'RetroAchievements - Sign In' --inputbox 'retroachievements.org username' 2>/dev/null", &ok);
        if (ok && !user.empty()) {
            pass = lx_run("kdialog --title 'RetroAchievements - Sign In' --password 'Password (the game keeps only a login "
                          "token, never your password)' 2>/dev/null", &ok);
            if (ok && !pass.empty()) st = 2;
        }
    } else {
        st = 4;
    }
    if (st == 2 && (user.empty() || pass.empty())) st = 3;
    std::lock_guard<std::mutex> lk(s_lx_mx);
    s_lx_user = user; s_lx_pass = pass;
    if (!pass.empty()) wipe(&pass[0], pass.size());
    s_lx_state = st;
}
void lx_poll() {
    std::string user, pass;
    int st;
    {
        std::lock_guard<std::mutex> lk(s_lx_mx);
        st = s_lx_state;
        if (st < 2) return;
        s_lx_state = 0;
        user.swap(s_lx_user); pass.swap(s_lx_pass);
    }
    if (st == 2) login_password(user, pass, 1);
    else if (st == 4)
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "RetroAchievements",
                                 "The sign-in window needs zenity or kdialog. Install one of them (for example: "
                                 "sudo apt install zenity) and choose the RetroAchievements row again.", NULL);
}
#endif

}   /* namespace */

extern "C" void dc_ra_notify_set(float v) {
    s_notify = v >= 0.5f;
    if (!s_notify && s_client) boxes_hide_all();   /* the boxes of the bottom right go with the switch */
}

extern "C" void dc_ra_init(const char* disc_path_utf8) {
    const char* e = SDL_getenv("DC_RA");
    if (e && *e == '0') { std::fprintf(stderr, "ra: RetroAchievements off (DC_RA=0)\n"); return; }
    if (s_client) return;
#if !defined(_WIN32)
    if (!curl_load()) {
        std::fprintf(stderr, "ra: no libcurl (libcurl.so.4) - RetroAchievements off; install libcurl to use them\n");
        return;
    }
#endif
    s_disc = disc_path_utf8 ? disc_path_utf8 : "";
    s_client = rc_client_create(ra_read, server_call);
    if (!s_client) { std::fprintf(stderr, "ra: rc_client_create failed\n"); return; }
    rc_client_enable_logging(s_client, RC_CLIENT_LOG_LEVEL_INFO, ra_log);
    rc_client_set_event_handler(s_client, on_event);
    rc_client_set_hardcore_enabled(s_client, 0);   /* recompiled ports: Casual only (RetroAchievements, December 2026) */
    const char* host = SDL_getenv("DC_RA_HOST");    /* the tests' local stand-in of the server */
    if (host && *host) {
        rc_client_set_host(s_client, host);
        std::fprintf(stderr, "ra: server %s (DC_RA_HOST)\n", host);
    }
    char clause[96] = "";
    rc_client_get_user_agent_clause(s_client, clause, sizeof clause);
    s_ua = std::string("DinoCrisisME/") + DC_RA_CLIENT_VERSION + " (" DC_RA_OS ") " + clause;
    cfg_read();
    s_loads_seen = g_savestate_loads;
    std::fprintf(stderr, "ra: RetroAchievements ready (Casual), User-Agent \"%s\", disc %s; %s; cards %s\n", s_ua.c_str(),
                 s_disc.empty() ? "(none)" : s_disc.c_str(),
                 s_cfg_token.empty() ? "not signed in (GAME tab, RetroAchievements)" : "signing in with the saved token",
                 cards_on() ? "on" : (s_notify ? "off (DC_RA_CARDS=0 or no interface font)" : "off (ra.notify 0)"));
    if (!s_cfg_token.empty()) login_token();
}

extern "C" void dc_ra_vblank(void) {
    if (!s_client) return;
    dispatch();
    if (s_local_ask) load_local();
    s_last_vb = SDL_GetTicks();
    if (s_loads_seen != g_savestate_loads) {
        s_loads_seen = g_savestate_loads;
        if (rc_client_get_game_info(s_client)) {
            rc_client_reset(s_client);
            std::fprintf(stderr, "ra: a quickload - the achievements' state starts over\n");
        }
    }
    rc_client_do_frame(s_client);
    ov_tick();
}

extern "C" void dc_ra_pump(void) {
    if (!s_client) return;
    dispatch();
    if (s_local_ask) load_local();
#if !defined(_WIN32)
    lx_poll();
#endif
    const Uint32 now = SDL_GetTicks();
    if (s_retry_at && (int)(now - s_retry_at) >= 0) {
        s_retry_at = 0;
        if (!rc_client_get_user_info(s_client)) login_token();
    }
    if (now - s_last_vb > 500 && now - s_last_idle > 1000) {   /* the game stands (menus): keep the session alive */
        s_last_idle = now;
        rc_client_idle(s_client);
    }
    ov_tick();
}

extern "C" int dc_ra_signed_in(void) { return s_client && rc_client_get_user_info(s_client) ? 1 : 0; }
extern "C" int dc_ra_enabled(void) { return s_client ? 1 : 0; }

extern "C" void dc_ra_account_action(void) {
    if (!s_client) { dc_osd("RetroAchievements: off (DC_RA=0)"); return; }
    const rc_client_user_t* u = rc_client_get_user_info(s_client);
    if (u) {
        bool yes = false;
#if defined(_WIN32)
        std::wstring q = L"Sign out of RetroAchievements (" + wide(u->display_name ? u->display_name : "") +
                         L")?\n\nThe saved sign-in on this PC is removed.";
        yes = MessageBoxW((HWND)dc_window_hwnd(), q.c_str(), L"RetroAchievements", MB_YESNO | MB_ICONQUESTION) == IDYES;
#else
        const std::string q = std::string("Sign out of RetroAchievements (") + (u->display_name ? u->display_name : "") +
                              ")?\n\nThe saved sign-in on this PC is removed.";
        const SDL_MessageBoxButtonData b[2] = { { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "No" },
                                                { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Yes" } };
        const SDL_MessageBoxData md = { SDL_MESSAGEBOX_INFORMATION, NULL, "RetroAchievements", q.c_str(), 2, b, NULL };
        int hit = 0;
        yes = SDL_ShowMessageBox(&md, &hit) == 0 && hit == 1;
#endif
        if (yes) {
            rc_client_logout(s_client);
            s_local = s_local_ask = 0;
            cfg_clear();
            boxes_hide_all();
            std::fprintf(stderr, "ra: signed out\n");
            osd_long(4000, "RetroAchievements: signed out");
        }
        return;
    }
    if (s_login_busy) { dc_osd("RetroAchievements: signing in..."); return; }
#if defined(_WIN32)
    SignIn s;
    std::memset(&s, 0, sizeof s);
    if (!s_cfg_user.empty()) {
        const std::wstring w = wide(s_cfg_user);
        wcsncpy(s.user, w.c_str(), 127);
    }
    if (signin_window(&s)) {
        std::string user = narrow(s.user), pass = narrow(s.pass);
        login_password(user, pass, s.remember ? 1 : 2);
    }
    SecureZeroMemory(s.pass, sizeof s.pass);
#else
    {
        std::lock_guard<std::mutex> lk(s_lx_mx);
        if (s_lx_state == 1) { dc_osd("RetroAchievements: the sign-in window is open"); return; }
        s_lx_state = 1;
    }
    std::thread(lx_signin_thread).detach();
#endif
}

/* ---------------- drawing: every present path calls it last (window pixels, past the renderer's logical size) ---------------- */
extern "C" void dc_ra_overlay_draw(SDL_Renderer* r) {
    if (!r || !s_client) return;
    int ow = 0, oh = 0;
    if (SDL_GetRendererOutputSize(r, &ow, &oh) != 0 || ow <= 0 || oh <= 0) return;
    s_out_h.store(oh);
    std::lock_guard<std::mutex> lk(s_ov_mx);
    bool any = false;
    for (auto& x : s_items) if (x->ver > 0 && !x->gone) { any = true; break; }
    if (!any) return;
    int lw = 0, lh = 0;
    float sx = 1.0f, sy = 1.0f;
    SDL_Rect vp;
    SDL_RenderGetLogicalSize(r, &lw, &lh);
    SDL_RenderGetScale(r, &sx, &sy);
    SDL_RenderGetViewport(r, &vp);
    SDL_RenderSetLogicalSize(r, 0, 0);                         /* 1:1 - the card is composed for these pixels */
    const float s = std::min(3.0f, std::max(0.5f, (float)oh / 1080.0f));
    const int margin = (int)std::lround(22.0f * s), gap = (int)std::lround(10.0f * s);
    const Uint32 now = SDL_GetTicks();
    const Uint32 TIN = 280, TOUT = 450, BIN = 200, BOUT = 300;
    /* the cards: the top LEFT corner (the player, 13.12.2026: "they must come not from the right corner but from the left"),
     * under the frame counter and the toasts when they are there (the stack glides down and back) */
    const int taken = dc_topleft_taken_px(oh);
    float ytop = (float)std::max(margin, taken > 0 ? taken + gap : 0), ybot = (float)(oh - margin);
    int shown = 0;
    for (auto& xp : s_items) {
        Item& x = *xp;
        if (x.gone || x.ver == 0) continue;
        float a = 1.0f, slide = 0.0f, ytarget;
        if (x.area == 0) {
            if (!x.t0) {
                if (shown >= 3) continue;                          /* three at once; the rest wait their turn */
                x.t0 = now ? now : 1; x.t_last = x.t0; x.y = ytop;
            }
            const Uint32 t = now - x.t0;
            if (t >= TIN + x.hold_ms + TOUT) {
                if (x.tex) { SDL_DestroyTexture(x.tex); x.tex = nullptr; }
                x.gone = true;
                continue;
            }
            if (t < TIN) {
                const float u = (float)t / (float)TIN, e = 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u);
                slide = 1.0f - e; a = std::min(1.0f, u * 1.6f);
            } else if (t > TIN + x.hold_ms) {
                const float u = (float)(t - TIN - x.hold_ms) / (float)TOUT;
                a = 1.0f - u; slide = u * u * 0.4f;
            }
            ytarget = ytop;
            shown++;
        } else {
            if (!x.t0) { x.t0 = now ? now : 1; x.t_last = x.t0; x.y = ybot - (float)x.ph; }
            if (x.hide && !x.t_hide) x.t_hide = now ? now : 1;
            if (x.t_hide) {
                const Uint32 t = now - x.t_hide;
                if (t >= BOUT) {
                    if (x.tex) { SDL_DestroyTexture(x.tex); x.tex = nullptr; }
                    x.gone = true;
                    continue;
                }
                a = 1.0f - (float)t / (float)BOUT;
            } else {
                a = std::min(1.0f, (float)(now - x.t0) / (float)BIN);
            }
            ytarget = ybot - (float)x.ph;
        }
        const float dt = (float)(now - x.t_last) * 0.001f;
        x.t_last = now;
        x.y += (ytarget - x.y) * (1.0f - std::exp(-dt * 14.0f));    /* the others move up when one goes */
        /* the texture: made here (the renderer's thread), again after an output reset or a new composition */
        if (x.tex && x.tex_r != r) x.tex = nullptr;                 /* another renderer: its textures went with it */
        if (x.tex && (x.tex_gen != g_dc_ren_gen || x.tex_w != x.pw || x.tex_h != x.ph)) { SDL_DestroyTexture(x.tex); x.tex = nullptr; }
        if (!x.tex) {
            x.tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, x.pw, x.ph);
            if (!x.tex) continue;
            SDL_SetTextureBlendMode(x.tex, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(x.tex, SDL_ScaleModeNearest);
            x.tex_r = r; x.tex_gen = g_dc_ren_gen; x.tex_w = x.pw; x.tex_h = x.ph; x.tex_ver = -1;
        }
        if (x.tex_ver != x.ver) { SDL_UpdateTexture(x.tex, nullptr, x.px.data(), x.pw * 4); x.tex_ver = x.ver; }
        const int dx = x.area == 0 ? margin - (int)std::lround(slide * (float)(x.pw + margin))   /* in from the left edge */
                                   : ow - margin - x.pw;                                              /* the boxes: bottom right */
        const SDL_Rect d = { dx, (int)std::lround(x.y), x.pw, x.ph };
        SDL_SetTextureAlphaMod(x.tex, (Uint8)std::lround(std::min(1.0f, std::max(0.0f, a)) * 255.0f));
        SDL_RenderCopy(r, x.tex, nullptr, &d);
        if (x.area == 0) ytop = ytarget + (float)x.ph + (float)gap;
        else ybot = ytarget - (float)gap;
    }
    if (lw > 0 && lh > 0) SDL_RenderSetLogicalSize(r, lw, lh);
    else { SDL_RenderSetScale(r, sx, sy); SDL_RenderSetViewport(r, &vp); }
}

#endif
